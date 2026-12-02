#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "AnalogVoice.h"
#include "Effects.h"
#include "EffectRackPanel.h"
#include "ModulationPanel.h"
#include "ScopeCapture.h"
#include "FactoryPresets.h"
#include <atomic>
#include <type_traits>

using namespace juce;
namespace {
const Colour chassis(0xff17191b), panel(0xff292d30), ivory(0xffede4d2), amber(0xffe1ad60);
const Colour scopeRight(0xff79bdd2);
constexpr int presetSchemaVersion = 9;
using Engine=room::Patch::Engine;
struct Event { enum Type { down, up, bend, wheel, sustain, audition, panic } type; int key; float value; };
constexpr std::array auditionNotes{60,64,67};

bool readBoundedNumber(const var& entry, double lo, double hi, double& value) {
    if (!(entry.isInt() || entry.isInt64() || entry.isDouble())) return false;
    value=double(entry);
    return std::isfinite(value) && value>=lo && value<=hi;
}

Result readModulation(const var& parameters, room::ModulationSettings& modulation) {
    double fm=0;
    if (!readBoundedNumber(parameters.getProperty("fmDepth",{}),0,1,fm))
        return Result::fail("Invalid or missing parameter: fmDepth");

    const auto entries=parameters.getProperty("modBuses",{});
    const auto* buses=entries.getArray();
    if (buses==nullptr || buses->size()!=int(modulation.buses.size()))
        return Result::fail("The preset must define two modulation buses.");
    for (int i=0;i<buses->size();++i) {
        const auto& bus=buses->getReference(i);
        const auto source=bus.getProperty("source",{});
        const auto destination=bus.getProperty("destination",{});
        double amount=0;
        if (!bus.isObject() || !source.isInt() || int(source)<0 || int(source)>=int(room::ModSource::count)
            || !destination.isInt() || int(destination)<0 || int(destination)>=int(room::ModDestination::count)
            || !readBoundedNumber(bus.getProperty("amount",{}),-1,1,amount))
            return Result::fail("Invalid modulation bus "+String(i+1)+".");
        modulation.buses[std::size_t(i)]={static_cast<room::ModSource>(int(source)),
            static_cast<room::ModDestination>(int(destination)),float(amount)};
    }
    modulation.fmDepth=float(fm);
    return Result::ok();
}
// One producer per queue. Overflow discards stale input and silences the voice.
template<class Item, int Capacity> struct Queue {
    std::array<Item, Capacity> data;
    std::atomic<unsigned> read{0}, write{0};
    std::atomic<bool> overflow{false};
    void push(Item item) {
        auto w = write.load();
        if (w-read.load() >= Capacity) { overflow = true; return; }
        data[w % Capacity] = item;
        write.store(w+1);
    }
    bool pop(Item& item) {
        auto r = read.load();
        if (r == write.load()) return false;
        item = data[r % Capacity];
        read.store(r+1);
        return true;
    }
    void clear() { read.store(write.load()); }
};
struct Dial {
    Slider knob;
    Label label;
    Identifier presetKey;
    int firstPresetVersion = 1;
    std::function<void(room::Patch&, double)> apply;
};
class AudioSettingsPanel final : public Component, private Timer {
    AudioDeviceSelectorComponent selector;
    Viewport viewport;
    Label heading;
    std::array<Label,4> readings;
    Label explanation;
    std::function<std::array<String,4>()> getReadings;

    void timerCallback() override {
        const auto values=getReadings();
        for (std::size_t i=0;i<values.size();++i)
            readings[i].setText(values[i],dontSendNotification);
    }

public:
    AudioSettingsPanel(AudioDeviceManager& devices, std::function<std::array<String,4>()> read)
        : selector(devices,0,0,1,2,false,false,false,false), getReadings(std::move(read)) {
        viewport.setViewedComponent(&selector,false);
        viewport.setScrollBarsShown(true,false);
        addAndMakeVisible(viewport);
        heading.setText("Audio diagnostics",dontSendNotification);
        heading.setColour(Label::textColourId,amber);
        addAndMakeVisible(heading);
        for (auto& label : readings) addAndMakeVisible(label);
        explanation.setText("Driver latency does not measure key-to-sound latency.",dontSendNotification);
        explanation.setColour(Label::textColourId,ivory.withAlpha(0.75f));
        addAndMakeVisible(explanation);
        setSize(540,420);
        timerCallback();
        startTimerHz(5);
    }

    void resized() override {
        auto bounds=getLocalBounds().reduced(12,8);
        auto stats=bounds.removeFromBottom(137);
        viewport.setBounds(bounds);
        selector.setSize(viewport.getWidth()-viewport.getScrollBarThickness(),
                         selector.getHeight());
        heading.setBounds(stats.removeFromTop(25));
        for (auto& label : readings) label.setBounds(stats.removeFromTop(22));
        explanation.setBounds(stats.removeFromTop(23));
    }
};
class Instrument final : public Component, private AudioIODeviceCallback, private MidiInputCallback, private Timer {
    AudioDeviceManager devices;
    Component::SafePointer<DialogWindow> audioDialog;
    TextButton audioSettings{"Audio..."};
    std::unique_ptr<MidiInput> midi;
    Array<MidiDeviceInfo> ports;
    ComboBox midiMenu;
    TextButton refresh{"Scan MIDI"}, stop{"Panic"};
    TextButton presetMenu{"Presets"}, savePreset{"Save preset"};
    ToggleButton syncButton{"OSC 2 Sync"};
    TextButton modulationButton{"Modulation"};
    TextButton effectDetailsButton{"Details"};
    TextButton effectRackButton{"Rack"};
    TextButton engineButton{"Tine EP"};
    TextButton suitcaseView{"Suitcase"};
    ToggleButton suitcaseOn{"Preamp"};
    std::array<TextButton,3> auditionButtons;
    Label auditionLabel;
    room::EffectRackPanel effectRackPanel;
    room::ModulationPanel modulationPanel;
    std::unique_ptr<FileChooser> presetChooser;
    File presetDirectory=File::getSpecialLocation(File::userDocumentsDirectory);
    Label status;
    std::vector<std::unique_ptr<Dial>> dials;
    std::size_t masterDial=0, effectMixStart=0, effectDetailStart=0, tineDialStart=0, suitcaseDialStart=0;
    room::AnalogVoice voice;
    room::TinePiano tinePiano;
    room::SuitcasePreamp suitcase;
    room::Effects effects;
    room::Patch patch;
    room::Patch savedPatch;
    String presetName{"Init patch"};
    Queue<Event,512> fromKeys, fromMidi;
    Queue<room::Patch,128> patches;
    room::ScopeCapture scopeCapture;
    Queue<room::ScopeFrame,4> scopeFrames;
    room::ScopeFrame displayedScope;
    std::atomic<unsigned> scopeGeneration{0};
    std::atomic<float> meter{0};
    std::atomic<double> sampleRate{0};
    std::atomic<int> deviceBufferSamples{0}, outputLatencySamples{0};
    std::atomic<double> meanCallbackMs{0}, peakCallbackMs{0};
    std::atomic<unsigned> callbackOverruns{0};
    const String layout = "AWSEDFTGYHUJK";
    std::array<int,13> held{};
    int octave = 4;
    int auditionSamples=0;
    float peak = 0;
    String audioError;
    std::array<Rectangle<int>,6> panels;
    void addControl(String presetKey, String name, double lo, double hi, double initial, double skew,
                    std::function<void(room::Patch&,double)> apply, String suffix, int firstPresetVersion) {
        auto dial = std::make_unique<Dial>();
        dial->presetKey=Identifier(presetKey);
        dial->firstPresetVersion=firstPresetVersion;
        auto& k = dial->knob;
        k.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle(Slider::TextBoxBelow,false,78,19);
        k.setRange(lo,hi,hi > 100 ? 1.0 : 0.001);
        k.setSkewFactor(skew);
        k.setTextValueSuffix(suffix);
        k.setValue(initial,dontSendNotification);
        k.setDoubleClickReturnValue(true,initial);
        k.setColour(Slider::rotarySliderFillColourId,amber);
        k.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
        k.setWantsKeyboardFocus(false);
        dial->apply = std::move(apply);
        auto* d = dial.get();
        k.onValueChange = [this,d] { d->apply(patch,d->knob.getValue()); publishEdit(); };
        dial->label.setText(name,dontSendNotification);
        dial->label.setJustificationType(Justification::centred);
        dial->label.setColour(Label::textColourId,ivory);
        addAndMakeVisible(dial->label);
        addAndMakeVisible(k);
        dials.push_back(std::move(dial));
    }
    template<class Apply>
    void addDial(String key, String name, double lo, double hi, double initial, double skew,
                 Apply apply, String suffix = {}, int firstPresetVersion = 1) {
        addControl(key,name,lo,hi,initial,skew,[apply](auto& value,double setting) {
            apply(value,static_cast<float>(setting));
        },suffix,firstPresetVersion);
    }
    void addEffectDetail(String key, String name, double minimum, double maximum, double initial,
                         std::function<void(room::Patch&,double)> apply, String suffix = {}) {
        addControl(key,name,minimum,maximum,initial,1,std::move(apply),suffix,5);
        auto& dial=*dials.back();
        dial.knob.setSliderStyle(Slider::LinearHorizontal);
        dial.knob.setTextBoxStyle(Slider::TextBoxRight,false,58,20);
        dial.knob.setTitle(name);
        dial.label.setVisible(false);
        dial.knob.setVisible(false);
    }
    void updateEffectsView() {
        const bool rackOpen=effectRackButton.getToggleState();
        const bool details=effectDetailsButton.getToggleState();
        effectRackButton.setButtonText(rackOpen ? "Close rack" : "Rack");
        effectDetailsButton.setButtonText(details ? "Mix" : "Details");
        effectDetailsButton.setVisible(!rackOpen);
        effectRackPanel.setVisible(rackOpen);
        for (auto i=effectMixStart;i<tineDialStart;++i) {
            const bool visible=!rackOpen && (i>=effectDetailStart)==details;
            dials[i]->knob.setVisible(visible);
            dials[i]->label.setVisible(visible);
        }
        grabKeyboardFocusIfVisible();
    }
    void updateEngineView() {
        const bool tine=patch.engine==Engine::tine;
        const bool modulating=modulationButton.getToggleState();
        const bool showPreamp=suitcaseView.getToggleState();
        engineButton.setButtonText(tine ? "Analogue" : "Tine EP");
        syncButton.setVisible(!tine);
        modulationButton.setVisible(!tine);
        modulationPanel.setVisible(!tine && modulating);
        suitcaseView.setVisible(tine);
        suitcaseView.setButtonText(showPreamp ? "Voicing" : "Suitcase");
        suitcaseOn.setVisible(tine);
        for (auto& button : auditionButtons) button.setVisible(tine);
        auditionLabel.setVisible(tine);
        for (std::size_t i=0;i<masterDial;++i) {
            const bool visible=!tine && (i>=9 || !modulating);
            dials[i]->knob.setVisible(visible);
            dials[i]->label.setVisible(visible);
        }
        for (auto i=tineDialStart;i<dials.size();++i) {
            const bool visible=tine && (i>=suitcaseDialStart)==showPreamp;
            dials[i]->knob.setVisible(visible);
            dials[i]->label.setVisible(visible);
        }
        resized();
        repaint();
    }
    Result writePreset(const File& file) const {
        auto values=var(new DynamicObject);
        for (const auto& dial : dials)
            values.getDynamicObject()->setProperty(dial->presetKey,dial->knob.getValue());
        values.getDynamicObject()->setProperty("oscillatorSync",patch.oscillatorSync);
        values.getDynamicObject()->setProperty("fmDepth",double(patch.modulation.fmDepth));
        Array<var> buses;
        for (const auto& route : patch.modulation.buses) {
            auto bus=var(new DynamicObject);
            bus.getDynamicObject()->setProperty("source",int(route.source));
            bus.getDynamicObject()->setProperty("destination",int(route.destination));
            bus.getDynamicObject()->setProperty("amount",double(route.amount));
            buses.add(bus);
        }
        values.getDynamicObject()->setProperty("modBuses",var(buses));
        values.getDynamicObject()->setProperty("effectOrder",patch.effectRack.order);
        Array<var> bypassed;
        for (bool value : patch.effectRack.bypassed) bypassed.add(value);
        values.getDynamicObject()->setProperty("effectBypass",var(bypassed));
        Array<var> installed;
        for (bool value : patch.effectRack.installed) installed.add(value);
        values.getDynamicObject()->setProperty("effectInstalled",var(installed));
        values.getDynamicObject()->setProperty("engine",patch.engine==Engine::tine ? "tine" : "analogue");
        values.getDynamicObject()->setProperty("suitcaseEnabled",patch.suitcase.enabled);

        auto document=var(new DynamicObject);
        document.getDynamicObject()->setProperty("schemaVersion",presetSchemaVersion);
        document.getDynamicObject()->setProperty("parameters",values);
        TemporaryFile temp(file);
        auto stream=temp.getFile().createOutputStream();
        if (!stream || !stream->writeText(JSON::toString(document)+"\n",false,false,"\n"))
            return Result::fail("Could not write the preset.");
        stream->flush();
        if (stream->getStatus().failed()) return stream->getStatus();
        stream.reset();
        return temp.overwriteTargetFileWithTemporary() ? Result::ok()
            : Result::fail("Could not replace the preset file.");
    }
    Result readPreset(const File& file) {
        if (!file.existsAsFile() || file.getSize()>64*1024)
            return Result::fail("The preset is missing or larger than 64 KB.");
        return readPresetText(file.loadFileAsString(),file.getFileNameWithoutExtension());
    }
    Result readPresetText(const String& text, const String& name) {
        var document;
        if (JSON::parse(text,document).failed() || !document.isObject())
            return Result::fail("The file does not contain a valid preset object.");
        auto version=document.getProperty("schemaVersion",{});
        if (!version.isInt() || int(version)<1 || int(version)>presetSchemaVersion)
            return Result::fail("This preset version is unsupported.");
        auto parameters=document.getProperty("parameters",{});
        if (!parameters.isObject()) return Result::fail("The preset has no parameter object.");
        auto engine=Engine::analogue;
        if (int(version)>=8) {
            const auto setting=parameters.getProperty("engine",{});
            if (!setting.isString() || (setting.toString()!="tine" && setting.toString()!="analogue"))
                return Result::fail("Invalid or missing instrument engine.");
            if (setting.toString()=="tine") engine=Engine::tine;
        }
        const auto preampSetting=parameters.getProperty("suitcaseEnabled",{});
        if (int(version)>=9 && !preampSetting.isBool())
            return Result::fail("Invalid or missing Suitcase preamp switch.");
        auto syncSetting=parameters.getProperty("oscillatorSync",false);
        if (int(version)>=3 && (!parameters.hasProperty("oscillatorSync") || !syncSetting.isBool()))
            return Result::fail("Invalid or missing parameter: oscillatorSync");
        room::ModulationSettings modulation;
        if (int(version)>=4) {
            const auto result=readModulation(parameters,modulation);
            if (result.failed()) return result;
        }
        room::EffectRack rack;
        if (int(version)>=6) {
            const auto order=parameters.getProperty("effectOrder",{});
            const auto bypassSetting=parameters.getProperty("effectBypass",{});
            const auto* bypassed=bypassSetting.getArray();
            if (!order.isInt() || int(order)<0 || int(order)>=int(room::effectOrders.size()))
                return Result::fail("Invalid effect order.");
            if (bypassed==nullptr || bypassed->size()!=int(rack.bypassed.size()))
                return Result::fail("The preset must define three effect bypass flags.");
            rack.order=int(order);
            for (int i=0;i<bypassed->size();++i) {
                const auto& flag=bypassed->getReference(i);
                if (!flag.isBool()) return Result::fail("Invalid effect bypass flag.");
                rack.bypassed[std::size_t(i)]=bool(flag);
            }
        }
        if (int(version)>=7) {
            const auto setting=parameters.getProperty("effectInstalled",{});
            const auto* installed=setting.getArray();
            if (installed==nullptr || installed->size()!=int(rack.installed.size()))
                return Result::fail("The preset must define three effect installation flags.");
            for (int i=0;i<installed->size();++i) {
                const auto& flag=installed->getReference(i);
                if (!flag.isBool()) return Result::fail("Invalid effect installation flag.");
                rack.installed[std::size_t(i)]=bool(flag);
            }
        }

        std::vector<double> values;
        values.reserve(dials.size());
        for (const auto& dial : dials) {
            if (int(version)<dial->firstPresetVersion) {
                values.push_back(dial->knob.getDoubleClickReturnValue());
                continue;
            }
            auto entry=parameters.getProperty(dial->presetKey,{});
            double value=0;
            if (!readBoundedNumber(entry,dial->knob.getMinimum(),dial->knob.getMaximum(),value))
                return Result::fail("Invalid or missing parameter: "+dial->presetKey.toString());
            values.push_back(value);
        }

        applyPreset(values,int(version)>=3 && bool(syncSetting),modulation,rack,engine,
                    int(version)>=9 && bool(preampSetting));
        setPresetName(name);
        return Result::ok();
    }
    void publishEdit() {
        patches.push(patch);
        updatePresetTitle();
    }
    void setPresetName(const String& name) {
        presetName=name;
        savedPatch=patch;
        updatePresetTitle();
    }
    void updatePresetTitle() {
        if (auto* window=findParentComponentOfClass<DocumentWindow>()) {
            const auto title="Analogue Room - "+presetName+(patch==savedPatch ? "" : " *");
            if (window->getName()!=title) window->setName(title);
        }
    }
    void applyPreset(const std::vector<double>& values, bool sync, const room::ModulationSettings& modulation,
                     const room::EffectRack& rack, Engine engine, bool preampEnabled) {
        room::Patch updated;
        updated.engine=engine;
        updated.suitcase.enabled=preampEnabled;
        updated.oscillatorSync=sync;
        updated.effectRack=rack;
        effectRackPanel.setSettings(rack);
        modulationPanel.setSettings(modulation);
        updated.modulation=modulationPanel.settings();
        for (std::size_t i=0;i<dials.size();++i) {
            auto& dial=*dials[i];
            dial.knob.setValue(values[i],dontSendNotification);
            dial.apply(updated,dial.knob.getValue());
        }
        const bool engineChanged=patch.engine!=updated.engine;
        patch=updated;
        if (engineChanged) {
            releaseKeys();
            updateEngineView();
        }
        syncButton.setToggleState(patch.oscillatorSync,dontSendNotification);
        suitcaseOn.setToggleState(patch.suitcase.enabled,dontSendNotification);
        patches.push(patch);
    }
    void showPresetError(const String& title, const Result& result) {
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,title,result.getErrorMessage(),
            {},this,ModalCallbackFunction::create([safe=Component::SafePointer<Instrument>(this)](int) {
                if (safe) safe->grabKeyboardFocusIfVisible();
            }));
    }
    void showPresetMenu() {
        releaseKeys();
        constexpr int init=1, loadFile=2, firstFactory=3;
        PopupMenu menu;
        menu.addItem(init,"Init patch");
        menu.addItem(loadFile,"Load from file...");
        menu.addSeparator();
        menu.addSectionHeader("Factory presets");
        for (int i=0;i<FactoryPresets::namedResourceListSize;++i) {
            const auto label=String::fromUTF8(FactoryPresets::originalFilenames[i]).upToLastOccurrenceOf(".",false,false);
            menu.addItem(firstFactory+i,label);
        }
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(presetMenu),
            [safe=Component::SafePointer<Instrument>(this)](int choice) {
                if (!safe) return;
                if (choice==loadFile) {
                    safe->choosePreset(false);
                    return;
                }
                if (choice==init) {
                    std::vector<double> defaults;
                    defaults.reserve(safe->dials.size());
                    for (const auto& dial : safe->dials)
                        defaults.push_back(dial->knob.getDoubleClickReturnValue());
                    safe->applyPreset(defaults,false,{},{},safe->patch.engine,false);
                    safe->setPresetName("Init patch");
                } else if (isPositiveAndBelow(choice-firstFactory,FactoryPresets::namedResourceListSize)) {
                    int size=0;
                    const auto* data=FactoryPresets::getNamedResource(
                        FactoryPresets::namedResourceList[choice-firstFactory],size);
                    const auto label=String::fromUTF8(FactoryPresets::originalFilenames[choice-firstFactory])
                        .upToLastOccurrenceOf(".",false,false);
                    const auto result=data!=nullptr ? safe->readPresetText(String::fromUTF8(data,size),label)
                                                    : Result::fail("Factory preset unavailable.");
                    if (result.failed()) {
                        safe->showPresetError("Load preset",result);
                        return;
                    }
                }
                safe->grabKeyboardFocusIfVisible();
            });
    }
    void choosePreset(bool saving) {
        releaseKeys();
        presetMenu.setEnabled(false);
        savePreset.setEnabled(false);
        presetChooser=std::make_unique<FileChooser>(saving ? "Save preset" : "Load preset",
            saving ? presetDirectory.getChildFile(presetName+".json") : presetDirectory,"*.json");
        const auto flags=FileBrowserComponent::canSelectFiles | (saving
            ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
            : FileBrowserComponent::openMode);
        presetChooser->launchAsync(flags,[safe=Component::SafePointer<Instrument>(this),saving](const FileChooser& chooser) {
            if (!safe) return;
            safe->presetMenu.setEnabled(true);
            safe->savePreset.setEnabled(true);
            auto file=chooser.getResult();
            if (file!=File{}) {
                safe->presetDirectory=file.getParentDirectory();
                auto result=saving ? safe->writePreset(file) : safe->readPreset(file);
                if (result.failed()) {
                    safe->showPresetError(saving ? "Save preset" : "Load preset",result);
                    return;
                }
                if (saving) safe->setPresetName(file.getFileNameWithoutExtension());
            }
            safe->grabKeyboardFocusIfVisible();
        });
    }
    void scanMidi() {
        auto selected = midi ? midi->getIdentifier() : String{};
        if (midi) midi->stop();
        midi.reset();
        fromKeys.push({Event::wheel,0,0});
        fromKeys.push({Event::panic,0,0});
        ports = MidiInput::getAvailableDevices();
        midiMenu.clear(dontSendNotification);
        midiMenu.addItem("Computer keyboard",1);
        int selection = 1;
        for (int i=0;i<ports.size();++i) {
            midiMenu.addItem(ports[i].name,i+2);
            if (ports[i].identifier == selected) selection=i+2;
        }
        midiMenu.setSelectedId(selection,sendNotificationSync);
    }
    void selectMidi() {
        if (midi) midi->stop();
        midi.reset();
        fromKeys.push({Event::wheel,0,0});
        fromKeys.push({Event::panic,0,0});
        auto index=midiMenu.getSelectedId()-2;
        if (isPositiveAndBelow(index,ports.size())) {
            midi=MidiInput::openDevice(ports[index].identifier,this);
            if (midi) midi->start();
            else midiMenu.setText("MIDI unavailable",dontSendNotification);
        }
        grabKeyboardFocusIfVisible();
    }
    void grabKeyboardFocusIfVisible() { if (isShowing()) grabKeyboardFocus(); }
    std::array<String,4> audioReadings() const {
        const auto rate=sampleRate.load();
        if (rate<=0) return {"Audio device inactive",{}, {}, {}};

        const auto buffer=deviceBufferSamples.load();
        const auto latency=outputLatencySamples.load();
        const auto average=meanCallbackMs.load();
        const auto peakTime=peakCallbackMs.load();
        const auto formatSamples=[rate](int samples) {
            return String(samples)+" samples ("+String(1000.0*samples/rate,2)+" ms)";
        };
        return {
            "Buffer period   "+(buffer>0 ? formatSamples(buffer) : "Unavailable"),
            "Driver output latency   "+(latency>0 ? formatSamples(latency) : "Unavailable"),
            average>0 ? "App processing   "+String(average,3)+" ms average / "+String(peakTime,3)+" ms peak"
                      : "App processing   Waiting for audio",
            "App callbacks over budget   "+String(callbackOverruns.load())
        };
    }
    void showAudioSettings() {
        releaseKeys();
        auto content=std::make_unique<AudioSettingsPanel>(devices,[this]{return audioReadings();});
        DialogWindow::LaunchOptions options;
        options.content.setOwned(content.release());
        options.dialogTitle="Audio settings";
        options.dialogBackgroundColour=panel;
        options.componentToCentreAround=this;
        options.escapeKeyTriggersCloseButton=true;
        options.useNativeTitleBar=true;
        options.resizable=true;
        auto* dialog=options.create();
        dialog->setResizeLimits(460,320,1000,800);
        audioDialog=dialog;
        dialog->enterModalState(true, ModalCallbackFunction::create(
            [safe=Component::SafePointer<Instrument>(this)](int) {
                if (safe) safe->grabKeyboardFocusIfVisible();
            }),true);
    }
    void handleIncomingMidiMessage(MidiInput*, const MidiMessage& m) override {
        if (m.isNoteOn()) fromMidi.push({Event::down,m.getNoteNumber()+128,m.getFloatVelocity()});
        else if (m.isNoteOff()) fromMidi.push({Event::up,m.getNoteNumber()+128,0});
        else if (m.isPitchWheel()) fromMidi.push({Event::bend,0,(m.getPitchWheelValue()-8192)/4096.f});
        else if (m.isControllerOfType(1)) fromMidi.push({Event::wheel,0,m.getControllerValue()/127.f});
        else if (m.isControllerOfType(64)) fromMidi.push({Event::sustain,0,m.getControllerValue()>=64 ? 1.f : 0.f});
        else if (m.isAllNotesOff() || m.isAllSoundOff()) fromMidi.push({Event::panic,0,0});
    }
    room::Patch current;
    void updateVoicePatch() {
        auto synthPatch=current;
        synthPatch.volume=1.0f;
        voice.setPatch(synthPatch);
        tinePiano.setSettings(current.tine);
        suitcase.setSettings(current.suitcase);
    }
    void audioDeviceAboutToStart(AudioIODevice* dev) override {
        fromKeys.clear();
        fromMidi.clear();
        const auto rate=dev->getCurrentSampleRate();
        deviceBufferSamples=dev->getCurrentBufferSizeSamples();
        outputLatencySamples=dev->getOutputLatencyInSamples();
        meanCallbackMs=0;
        peakCallbackMs=0;
        callbackOverruns=0;
        voice.prepare(rate);
        tinePiano.prepare(rate);
        auditionSamples=0;
        suitcase.prepare(rate,current.suitcase);
        updateVoicePatch();
        effects.prepare(rate,current.chorus,current.delay,current.reverb,current.effectsDetail,current.effectRack);
        scopeCapture.prepare(rate,++scopeGeneration);
        sampleRate=rate;
    }
    void audioDeviceStopped() override {
        sampleRate=0;
        meter=0;
        ++scopeGeneration;
    }
    void silence() {
        voice.panic();
        tinePiano.panic();
        auditionSamples=0;
        suitcase.reset();
        effects.clear();
        scopeCapture.reset(++scopeGeneration);
    }
    void consume(Queue<Event,512>& q) {
        if (q.overflow.exchange(false)) { q.clear(); silence(); }
        Event e{};
        const bool tine=current.engine==Engine::tine;
        while(q.pop(e)) {
            switch(e.type) {
                case Event::down: tine ? tinePiano.noteOn(e.key,e.value) : voice.noteOn(e.key,e.value); break;
                case Event::up: tine ? tinePiano.noteOff(e.key) : voice.noteOff(e.key); break;
                case Event::bend: tine ? tinePiano.pitchBend(e.value) : voice.pitchBend(e.value); break;
                case Event::wheel: voice.modWheel(e.value); break;
                case Event::sustain: if (tine) tinePiano.sustainPedal(e.value>0); break;
                case Event::audition:
                    if (tine) {
                        suitcase.reset();
                        for (int note : auditionNotes)
                            tinePiano.noteOn(room::TinePiano::auditionKeyOffset+note,e.value);
                        auditionSamples=jmax(1,roundToInt(0.85*sampleRate.load()));
                    }
                    break;
                case Event::panic: silence(); break;
            }
        }
    }
    void audioDeviceIOCallbackWithContext(const float* const*,int,float* const* out,
        int channels,int samples,const AudioIODeviceCallbackContext&) override {
        const auto started=Time::getMillisecondCounterHiRes();
        ScopedNoDenormals guard;
        room::Patch updated;
        const auto previousEngine=current.engine;
        bool changed=false;
        while (patches.pop(updated)) { current=updated; changed=true; }
        if (changed) {
            if (current.engine!=previousEngine) silence();
            updateVoicePatch();
            effects.setParameters(current.chorus,current.delay,current.reverb,current.effectsDetail,current.effectRack);
        }
        consume(fromMidi);
        consume(fromKeys);
        int activeChannels=0;
        for (int c=0;c<channels;++c)
            if (out[c]) ++activeChannels;
        float level=0;
        for (int i=0;i<samples;++i) {
            if (auditionSamples>0 && --auditionSamples==0)
                for (int note : auditionNotes) tinePiano.noteOff(room::TinePiano::auditionKeyOffset+note,false);
            const auto dry=current.engine==Engine::tine ? suitcase.process(tinePiano.next()) : voice.nextStereo();
            const auto stereo=effects.process(dry);
            const float left=jlimit(-1.f,1.f,stereo[0]*current.volume);
            const float right=jlimit(-1.f,1.f,stereo[1]*current.volume);
            const float mono=(left+right)*0.5f;
            int channelIndex=0;
            for (int c=0;c<channels;++c) if (out[c]) {
                const float sample=activeChannels==1 ? mono
                    : (channelIndex%2==0 ? left : right);
                out[c][i]=sample;
                level=std::max(level,std::abs(sample));
                ++channelIndex;
            }
            const float scopeLeft=activeChannels==1 ? mono : left;
            const float scopeRightSample=activeChannels==1 ? mono : right;
            if (const auto* frame=scopeCapture.push(activeChannels>0 ? scopeLeft : 0.0f,
                                                     activeChannels>0 ? scopeRightSample : 0.0f))
                scopeFrames.push(*frame);
        }
        meter.store(level);
        const auto rate=sampleRate.load();
        if (samples>0 && rate>0) {
            const auto elapsed=Time::getMillisecondCounterHiRes()-started;
            const auto previousMean=meanCallbackMs.load(std::memory_order_relaxed);
            meanCallbackMs.store(previousMean>0 ? std::lerp(previousMean,elapsed,0.05) : elapsed,
                                 std::memory_order_relaxed);
            peakCallbackMs.store(std::max(peakCallbackMs.load(std::memory_order_relaxed),elapsed),
                                 std::memory_order_relaxed);
            if (elapsed>1000.0*samples/rate)
                callbackOverruns.fetch_add(1,std::memory_order_relaxed);
        }
    }
    void timerCallback() override {
        if (patches.overflow.exchange(false)) patches.push(patch);
        room::ScopeFrame nextScope;
        while (scopeFrames.pop(nextScope)) displayedScope=nextScope;
        if (displayedScope.generation!=scopeGeneration.load()) displayedScope={};
        peak = std::max(meter.load(),peak*0.86f);
        status.setText(sampleRate.load()>0 ? String(sampleRate.load()/1000,1)+" kHz   /   C"+String(octave)
                                          : "Audio unavailable  "+audioError,dontSendNotification);
        repaint();
    }
    void releaseKeys() {
        for(auto& note:held) if(note>=0) { fromKeys.push({Event::up,note,0}); note=-1; }
    }
    bool keyStateChanged(bool pressed) override {
        if(!pressed) for(int i=0;i<layout.length();++i)
            if(held[i]>=0 && !KeyPress::isKeyCurrentlyDown(layout[i])) {
                fromKeys.push({Event::up,held[i],0}); held[i]=-1;
            }
        return false;
    }
    bool keyPressed(const KeyPress& k) override {
        int key=k.getKeyCode();
        if(key==KeyPress::escapeKey) { stop.triggerClick(); return true; }
        if(key==KeyPress::leftKey || key==KeyPress::rightKey) {
            octave=jlimit(0,8,octave+(key==KeyPress::rightKey ? 1 : -1)); return true;
        }
        int index=layout.indexOfChar(juce_wchar(key));
        if(index<0) return false;
        if(held[index]<0) {
            held[index]=12*(octave+1)+index;
            fromKeys.push({Event::down,held[index],0.85f});
        }
        return true;
    }
    void focusLost(FocusChangeType) override { releaseKeys(); }
    void paintScope(Graphics& g, Rectangle<int> bounds) const {
        auto graph=bounds.toFloat().reduced(12,8);
        graph.removeFromTop(20);
        g.setColour(chassis);
        g.fillRoundedRectangle(graph,4);
        graph=graph.reduced(4,5);
        g.setColour(ivory.withAlpha(0.13f));
        for (int line=1;line<8;++line)
            g.drawVerticalLine(roundToInt(graph.getX()+graph.getWidth()*float(line)/8),graph.getY(),graph.getBottom());
        for (int line=0;line<=4;++line)
            g.drawHorizontalLine(roundToInt(graph.getY()+graph.getHeight()*float(line)/4),graph.getX(),graph.getRight());

        const auto offset=displayedScope.triggerOffset();
        const auto trace=[&](int channel, Colour colour) {
            Path wave;
            constexpr auto count=room::ScopeFrame::visibleSamples;
            for (std::size_t i=0;i<count;++i) {
                const auto sample=displayedScope.samples[offset+i][channel];
                const float x=graph.getX()+graph.getWidth()*float(i)/float(count-1);
                const float y=graph.getCentreY()-sample*graph.getHeight()*0.5f;
                if (i==0) wave.startNewSubPath(x,y);
                else wave.lineTo(x,y);
            }
            g.setColour(colour);
            g.strokePath(wave,PathStrokeType(1.25f));
        };
        trace(1,scopeRight);
        trace(0,amber);
        g.setFont(13);
        g.drawText("L",bounds.getRight()-55,bounds.getY()+6,18,20,Justification::centred);
        g.setColour(scopeRight);
        g.drawText("R",bounds.getRight()-35,bounds.getY()+6,18,20,Justification::centred);
    }
public:
    Instrument() {
        held.fill(-1);
        setWantsKeyboardFocus(true);
        for(int i=0;i<3;++i) {
            auto prefix="OSC "+String(i+1)+" ";
            auto key="osc"+String(i+1);
            addDial(key+"Shape",prefix+"shape",0,1,patch.shape[i],1,[i](auto& p,float v){p.shape[i]=v;});
            addDial(key+"Tune","Tune",-24,24,patch.semitones[i],1,[i](auto& p,float v){p.semitones[i]=v;}," st");
            addDial(key+"Level","Level",0,1,patch.level[i],1,[i](auto& p,float v){p.level[i]=v;});
        }
        addDial("cutoff","Cutoff",30,18000,patch.cutoff,.28f,[](auto& p,float v){p.cutoff=v;}," Hz");
        addDial("resonance","Resonance",0,1,patch.resonance,1,[](auto& p,float v){p.resonance=v;});
        addDial("contour","Contour",-4,6,patch.contour,1,[](auto& p,float v){p.contour=v;}," oct");
        addDial("noise","Noise",0,1,patch.noise,1,[](auto& p,float v){p.noise=v;});
        addDial("filterSpacing","Spacing",-4,4,patch.filterSpacing,1,
            [](auto& p,float v){p.filterSpacing=v;}," oct",3);
        for(bool filter : {false,true}) {
            auto env=filter ? &room::Patch::filter : &room::Patch::amp;
            auto envDial=[&,env](String label,float room::EnvelopeSettings::*member,bool time){
                auto key=String(filter ? "filter" : "amp")+label;
                addDial(key,String(filter ? "Filter " : "Amp ")+label,
                   time?.001f:0.f,time?4.f:1.f,(patch.*env).*member,time?.28f:1.f,
                   [=](auto& p,float v){(p.*env).*member=v;},time?" s":"");
            };
            envDial("A",&room::EnvelopeSettings::attack,true);
            envDial("D",&room::EnvelopeSettings::decay,true);
            envDial("S",&room::EnvelopeSettings::sustain,false);
            envDial("R",&room::EnvelopeSettings::release,true);
        }
        addDial("glide","Glide",0,1,patch.glide,.45f,[](auto& p,float v){p.glide=v;}," s");
        addDial("lfoRate","LFO rate",.1f,15,patch.lfoRate,.6f,[](auto& p,float v){p.lfoRate=v;}," Hz");
        addDial("vibrato","Vibrato",0,1,patch.vibrato,1,[](auto& p,float v){p.vibrato=v;}," st");
        masterDial=dials.size();
        addDial("volume","Master",0,1,patch.volume,1,[](auto& p,float v){p.volume=v;});
        effectMixStart=dials.size();
        addDial("chorus","Chorus",0,1,patch.chorus,1,[](auto& p,float v){p.chorus=v;},{},2);
        addDial("delay","Delay",0,1,patch.delay,1,[](auto& p,float v){p.delay=v;},{},2);
        addDial("reverb","Reverb",0,1,patch.reverb,1,[](auto& p,float v){p.reverb=v;},{},2);
        effectDetailStart=dials.size();
        const auto addDetail=[this](String key, String label, double min, double max, auto member, String unit = {}) {
            addEffectDetail(key,label,min,max,patch.effectsDetail.*member,
                [member](room::Patch& value,double setting) {
                    auto& parameter=value.effectsDetail.*member;
                    parameter=static_cast<std::remove_reference_t<decltype(parameter)>>(setting);
                },unit);
        };
        addDetail("chorusRate","Chorus rate",0.05,5,&room::EffectsDetail::chorusRate," Hz");
        addDetail("delayTimeMs","Delay time",40,1000,&room::EffectsDetail::delayTimeMs," ms");
        addDetail("reverbSize","Reverb size",0,1,&room::EffectsDetail::reverbSize);
        addDetail("chorusDepthMs","Chorus depth",0,9,&room::EffectsDetail::chorusDepthMs," ms");
        addDetail("delayFeedback","Delay feedback",0,0.85,&room::EffectsDetail::delayFeedback);
        addDetail("reverbDamping","Reverb damping",0,1,&room::EffectsDetail::reverbDamping);
        tineDialStart=dials.size();
        addDial("tineBell","Bell",0,1,patch.tine.bell,1,[](auto& p,float v){p.tine.bell=v;},{},8);
        addDial("tinePickup","Pickup",0,1,patch.tine.pickup,1,[](auto& p,float v){p.tine.pickup=v;},{},8);
        addDial("tineDamping","Damping",0,1,patch.tine.damping,1,[](auto& p,float v){p.tine.damping=v;},{},8);
        suitcaseDialStart=dials.size();
        const auto addPreampDial=[this](String key, String label, double lo, double hi,
                                        double room::SuitcaseSettings::*member, String unit = {}) {
            addControl(key,label,lo,hi,patch.suitcase.*member,1,
                [member](auto& value,double setting) { value.suitcase.*member=setting; },unit,9);
        };
        addPreampDial("suitcaseBassDb","Bass",-9,9,&room::SuitcaseSettings::bassDb," dB");
        addPreampDial("suitcaseTrebleDb","Treble",-9,9,&room::SuitcaseSettings::trebleDb," dB");
        addPreampDial("suitcaseTrimDb","Level trim",-12,6,&room::SuitcaseSettings::trimDb," dB");
        addPreampDial("suitcaseRateHz","Tremolo rate",0.1,10,&room::SuitcaseSettings::rateHz," Hz");
        addPreampDial("suitcaseDepth","Tremolo depth",0,1,&room::SuitcaseSettings::depth);
        for(Component* c:std::initializer_list<Component*>{&midiMenu,&refresh,&stop,&status,
                &audioSettings,&presetMenu,&savePreset,&syncButton,&modulationButton,
                &effectDetailsButton,&effectRackButton,&engineButton,&suitcaseView,&suitcaseOn,&auditionLabel})
            addAndMakeVisible(*c);
        suitcaseView.setClickingTogglesState(true);
        suitcaseView.onClick=[this] {
            updateEngineView();
            grabKeyboardFocusIfVisible();
        };
        suitcaseOn.setTooltip("Compare the dry piano with the Suitcase preamp.");
        suitcaseOn.onClick=[this] {
            patch.suitcase.enabled=suitcaseOn.getToggleState();
            publishEdit();
            grabKeyboardFocusIfVisible();
        };
        auditionLabel.setText("Audition C major",dontSendNotification);
        constexpr std::array strikes{"Soft","Medium","Hard"};
        constexpr std::array velocities{32,76,115};
        for (std::size_t i=0;i<auditionButtons.size();++i) {
            auto& button=auditionButtons[i];
            button.setButtonText(strikes[i]);
            button.onClick=[this,velocity=velocities[i]] {
                fromKeys.push({Event::audition,0,velocity/127.f});
                grabKeyboardFocusIfVisible();
            };
            addAndMakeVisible(button);
        }
        engineButton.onClick=[this] {
            releaseKeys();
            patch.engine=patch.engine==Engine::analogue ? Engine::tine : Engine::analogue;
            updateEngineView();
            publishEdit();
            grabKeyboardFocusIfVisible();
        };
        addChildComponent(effectRackPanel);
        effectRackPanel.onChange=[this](room::EffectRack settings) {
            patch.effectRack=settings;
            publishEdit();
            grabKeyboardFocusIfVisible();
        };
        effectRackButton.setClickingTogglesState(true);
        effectRackButton.onClick=[this] { updateEffectsView(); };
        effectDetailsButton.setClickingTogglesState(true);
        effectDetailsButton.onClick=[this] { updateEffectsView(); };
        addChildComponent(modulationPanel);
        modulationPanel.onChange=[this](auto settings) {
            patch.modulation=settings;
            publishEdit();
            grabKeyboardFocusIfVisible();
        };
        modulationButton.setClickingTogglesState(true);
        modulationButton.onClick=[this] {
            const bool visible=modulationButton.getToggleState();
            modulationPanel.setVisible(visible);
            modulationButton.setButtonText(visible ? "Oscillators" : "Modulation");
            for (int i=0;i<9;++i) {
                dials[std::size_t(i)]->knob.setVisible(!visible);
                dials[std::size_t(i)]->label.setVisible(!visible);
            }
            grabKeyboardFocusIfVisible();
            repaint(panels[0]);
        };
        syncButton.setTooltip("Reset oscillator 2 each time oscillator 1 completes a cycle.");
        syncButton.onClick=[this] {
            patch.oscillatorSync=syncButton.getToggleState();
            publishEdit();
            grabKeyboardFocusIfVisible();
        };
        audioSettings.onClick=[this]{showAudioSettings();};
        presetMenu.onClick=[this]{showPresetMenu();};
        savePreset.onClick=[this]{choosePreset(true);};
        stop.onClick=[this]{ releaseKeys(); fromKeys.push({Event::panic,0,0}); grabKeyboardFocusIfVisible(); };
        midiMenu.onChange=[this]{selectMidi();};
        refresh.onClick=[this]{scanMidi();grabKeyboardFocusIfVisible();};
        scanMidi();
        audioError=devices.initialise(0,2,nullptr,true);
        devices.addAudioCallback(this);
        setSize(980,680);
        updateEngineView();
        startTimerHz(24);
    }
    ~Instrument() override {
        stopTimer();
        presetChooser.reset();
        if (audioDialog) delete audioDialog.getComponent();
        if(midi) midi->stop();
        midi.reset();
        devices.removeAudioCallback(this);
        devices.closeAudioDevice();
    }
    void paint(Graphics& g) override {
        g.fillAll(chassis);
        g.setColour(ivory); g.setFont(24); g.drawText("ANALOGUE ROOM",22,13,275,36,Justification::centredLeft);
        const bool tine=patch.engine==Engine::tine;
        const char* names[]={tine ? (suitcaseView.getToggleState() ? "Suitcase preamp" : "Tine EP")
                                  : (modulationPanel.isVisible() ? "Modulation" : "Oscillator bank"),
            "Ladder filters & mixer","Envelopes","Performance","Effects","Output waveform"};
        for(int i=0;i<int(panels.size());++i) {
            auto b=panels[i];
            if (b.isEmpty()) continue;
            g.setColour(panel); g.fillRoundedRectangle(b.toFloat(),7);
            g.setColour(amber); g.setFont(16);
            g.drawText(names[i],b.getX()+12,b.getY()+5,b.getWidth()-24,22,Justification::centredLeft);
        }
        paintScope(g,panels[5]);
        g.setColour(ivory); g.setFont(15);
        g.drawText("Play   A W S E D F T G Y H U J K      |      Octave   <  >      |      Esc   All notes off",
                   22,getHeight()-41,getWidth()-350,29,Justification::centredLeft);
        auto bar=Rectangle<float>(float(getWidth()-145),float(getHeight()-30),120,6);
        g.setColour(panel);g.fillRect(bar);
        g.setColour(amber);g.fillRect(bar.removeFromLeft(120*jlimit(0.f,1.f,peak*2)));
    }
    void resized() override {
        auto bounds=getLocalBounds().reduced(16,8);
        auto head=bounds.removeFromTop(47);
        stop.setBounds(head.removeFromRight(62).reduced(2,8));
        refresh.setBounds(head.removeFromRight(88).reduced(2,8));
        midiMenu.setBounds(head.removeFromRight(190).reduced(2,8));
        audioSettings.setBounds(head.removeFromRight(74).reduced(2,8));
        status.setBounds(head.removeFromRight(155).reduced(2,8));
        bounds.removeFromBottom(44);
        presetMenu.setBounds(getWidth()-325,getHeight()-42,84,28);
        savePreset.setBounds(getWidth()-235,getHeight()-42,84,28);
        auto upper=bounds.removeFromTop(bounds.getHeight()/2);
        panels[0]=upper.removeFromLeft(upper.getWidth()*3/5).reduced(4);
        const bool tine=patch.engine==Engine::tine;
        if (tine) {
            panels[1]={};
            panels[2]={};
            panels[5]=upper.reduced(4);
            panels[3]=bounds.removeFromLeft(bounds.getWidth()/3).reduced(4);
        } else {
            panels[1]=upper.reduced(4);
            auto lowerLeft=bounds.removeFromLeft(bounds.getWidth()*3/5);
            panels[5]=lowerLeft.removeFromBottom(104).reduced(4);
            panels[2]=lowerLeft.reduced(4);
            panels[3]=bounds.removeFromTop(bounds.getHeight()/2).reduced(4);
        }
        panels[4]=bounds.reduced(4);
        effectRackButton.setBounds(panels[4].getRight()-88,panels[4].getY()+4,78,23);
        effectDetailsButton.setBounds(panels[4].getRight()-164,panels[4].getY()+4,69,23);
        effectRackPanel.setBounds(panels[4].reduced(8,3).withTrimmedTop(22));
        syncButton.setBounds(panels[0].getRight()-118,panels[0].getY()+4,108,23);
        modulationButton.setBounds(panels[0].getRight()-220,panels[0].getY()+4,96,23);
        engineButton.setBounds(panels[0].getRight()-(tine ? 98 : 307),panels[0].getY()+4,80,23);
        suitcaseView.setBounds(panels[0].getRight()-187,panels[0].getY()+4,80,23);
        suitcaseOn.setBounds(panels[0].getRight()-277,panels[0].getY()+4,83,23);
        auto auditionRow=panels[0].reduced(12,6).removeFromBottom(30);
        auditionLabel.setBounds(auditionRow.removeFromLeft(132));
        for (auto& button : auditionButtons)
            button.setBounds(auditionRow.removeFromLeft(77).reduced(3,3));
        modulationPanel.setBounds(panels[0].reduced(10,6).withTrimmedTop(24));
        int index=0;
        auto arrange=[&](int group,int cols,int rows,int lastRowColumns=0) {
            auto box=panels[group].reduced(8); box.removeFromTop(22);
            if (tine && group==0) box.removeFromBottom(36);
            for(int y=0;y<rows;++y) {
                const int rowColumns=y==rows-1 && lastRowColumns>0 ? lastRowColumns : cols;
                for(int x=0;x<rowColumns;++x) {
                    Rectangle<int> cell(box.getX()+x*box.getWidth()/rowColumns,box.getY()+y*box.getHeight()/rows,
                                        box.getWidth()/rowColumns,box.getHeight()/rows);
                    auto& d=*dials[index++];
                    d.label.setBounds(cell.removeFromTop(18)); d.knob.setBounds(cell.reduced(1));
                }
            }
        };
        if (tine) {
            if (suitcaseView.getToggleState()) {
                index=int(suitcaseDialStart);
                arrange(0,3,2,2);
            } else {
                index=int(tineDialStart);
                arrange(0,3,1);
            }
            index=int(masterDial);
            arrange(3,1,1);
        } else {
            arrange(0,3,3); arrange(1,3,2,2); arrange(2,4,2); arrange(3,4,1);
        }
        arrange(4,3,1);
        arrange(4,3,2);
    }
};
class App final : public JUCEApplication {
    class Window final : public DocumentWindow {
    public:
        Window():DocumentWindow("Analogue Room - Init patch",chassis,DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new Instrument,true);
            setResizable(true,false); setResizeLimits(830,640,1700,1200);
            centreWithSize(getWidth(),getHeight()); setVisible(true);
            getContentComponent()->grabKeyboardFocus();
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
    std::unique_ptr<Window> window;
public:
    const String getApplicationName() override { return "Analogue Room"; }
    const String getApplicationVersion() override { return "0.2.2-dev"; }
    void initialise(const String&) override { window=std::make_unique<Window>(); }
    void shutdown() override { window.reset(); }
};
}
START_JUCE_APPLICATION(App)
