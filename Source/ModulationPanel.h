#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AnalogVoice.h"

namespace room {

class ModulationPanel final : public juce::Component {
    using Label = juce::Label;
    using Slider = juce::Slider;
    using ComboBox = juce::ComboBox;

    struct BusControls {
        Label name;
        ComboBox source, destination;
        Slider amount;
    };
    Label fmLabel, sourceLabel, destinationLabel, amountLabel;
    Slider fm;
    std::array<BusControls,2> buses;

    void addLabel(Label& label, const juce::String& text) {
        label.setText(text,juce::dontSendNotification);
        addAndMakeVisible(label);
    }
    void addDepthSlider(Slider& slider, const juce::String& title, double minimum) {
        slider.setTitle(title);
        slider.setSliderStyle(Slider::LinearHorizontal);
        slider.setTextBoxStyle(Slider::TextBoxRight,false,54,22);
        slider.setRange(minimum,1.0,0.001);
        slider.setDoubleClickReturnValue(true,0);
        slider.setWantsKeyboardFocus(false);
        slider.onValueChange=[this] { notifyChange(); };
        addAndMakeVisible(slider);
    }
    void notifyChange() {
        if (onChange) onChange(settings());
    }

public:
    std::function<void(ModulationSettings)> onChange;

    ModulationPanel() {
        constexpr std::array sources{"Off","LFO","Filter envelope","Velocity","MIDI mod wheel"};
        constexpr std::array destinations{"Pitch","Cutoff","Filter spacing","FM depth"};
        static_assert(sources.size()==static_cast<std::size_t>(ModSource::count));
        static_assert(destinations.size()==static_cast<std::size_t>(ModDestination::count));

        addLabel(fmLabel,"OSC 3 to OSC 1 FM");
        addLabel(sourceLabel,"Source");
        addLabel(destinationLabel,"Destination");
        addLabel(amountLabel,"Amount");
        addDepthSlider(fm,"FM depth",0);
        for (std::size_t i=0;i<buses.size();++i) {
            auto& bus=buses[i];
            const auto prefix="Bus "+juce::String(i+1);
            addLabel(bus.name,prefix);
            bus.source.setTitle(prefix+" source");
            bus.destination.setTitle(prefix+" destination");
            for (std::size_t n=0;n<sources.size();++n) bus.source.addItem(sources[n],int(n)+1);
            for (std::size_t n=0;n<destinations.size();++n) bus.destination.addItem(destinations[n],int(n)+1);
            bus.source.onChange=[this] { notifyChange(); };
            bus.destination.onChange=[this] { notifyChange(); };
            addAndMakeVisible(bus.source);
            addAndMakeVisible(bus.destination);
            addDepthSlider(bus.amount,prefix+" amount",-1);
        }
        setSettings({});
    }

    ModulationSettings settings() const {
        ModulationSettings value;
        value.fmDepth=float(fm.getValue());
        for (std::size_t i=0;i<buses.size();++i) {
            const auto& bus=buses[i];
            value.buses[i]={static_cast<ModSource>(bus.source.getSelectedId()-1),
                            static_cast<ModDestination>(bus.destination.getSelectedId()-1),
                            float(bus.amount.getValue())};
        }
        return value;
    }

    void setSettings(const ModulationSettings& value) {
        fm.setValue(value.fmDepth,juce::dontSendNotification);
        for (std::size_t i=0;i<buses.size();++i) {
            auto& bus=buses[i];
            const auto& route=value.buses[i];
            bus.source.setSelectedId(int(route.source)+1,juce::dontSendNotification);
            bus.destination.setSelectedId(int(route.destination)+1,juce::dontSendNotification);
            bus.amount.setValue(route.amount,juce::dontSendNotification);
        }
    }

    void resized() override {
        auto bounds=getLocalBounds().reduced(4,7);
        auto fmRow=bounds.removeFromTop(34);
        fmLabel.setBounds(fmRow.removeFromLeft(142));
        fm.setBounds(fmRow.reduced(3,4));
        bounds.removeFromTop(14);

        const int choiceWidth=(bounds.getWidth()-60)*35/100;
        auto headers=bounds.removeFromTop(24);
        headers.removeFromLeft(54);
        sourceLabel.setBounds(headers.removeFromLeft(choiceWidth).reduced(3,0));
        destinationLabel.setBounds(headers.removeFromLeft(choiceWidth).reduced(3,0));
        amountLabel.setBounds(headers.reduced(3,0));
        for (auto& bus : buses) {
            auto row=bounds.removeFromTop(38);
            bus.name.setBounds(row.removeFromLeft(54));
            bus.source.setBounds(row.removeFromLeft(choiceWidth).reduced(3,5));
            bus.destination.setBounds(row.removeFromLeft(choiceWidth).reduced(3,5));
            bus.amount.setBounds(row.reduced(3,5));
        }
    }
};

}
