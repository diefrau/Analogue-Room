#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "EffectsDetail.h"

namespace room {

class EffectRackPanel final : public juce::Component {
    juce::Label orderLabel, activeLabel;
    juce::ComboBox orderPicker;
    std::array<juce::ToggleButton,3> switches;

    void changed() {
        if (onChange) onChange(settings());
    }

public:
    std::function<void(EffectRack)> onChange;

    EffectRackPanel() {
        constexpr std::array names{"Chorus","Delay","Reverb"};
        orderLabel.setText("Order",juce::dontSendNotification);
        activeLabel.setText("Active effects",juce::dontSendNotification);
        orderPicker.setTitle("Effect order");
        for (std::size_t i=0;i<effectOrders.size();++i) {
            const auto& route=effectOrders[i];
            juce::String text=names[std::size_t(route[0])];
            text+=" > ";
            text+=names[std::size_t(route[1])];
            text+=" > ";
            text+=names[std::size_t(route[2])];
            orderPicker.addItem(text,int(i)+1);
        }
        orderPicker.onChange=[this] { changed(); };
        addAndMakeVisible(orderLabel);
        addAndMakeVisible(activeLabel);
        addAndMakeVisible(orderPicker);
        for (std::size_t i=0;i<switches.size();++i) {
            switches[i].setButtonText(names[i]);
            switches[i].setTooltip("Uncheck to bypass without changing the mix setting.");
            switches[i].onClick=[this] { changed(); };
            addAndMakeVisible(switches[i]);
        }
        setSettings({});
    }

    EffectRack settings() const {
        EffectRack rack;
        rack.order=std::max(0,orderPicker.getSelectedId()-1);
        for (std::size_t i=0;i<switches.size();++i)
            rack.bypassed[i]=!switches[i].getToggleState();
        return rack;
    }

    void setSettings(const EffectRack& rack) {
        orderPicker.setSelectedId(rack.order+1,juce::dontSendNotification);
        for (std::size_t i=0;i<switches.size();++i)
            switches[i].setToggleState(!rack.bypassed[i],juce::dontSendNotification);
    }

    void resized() override {
        auto bounds=getLocalBounds().reduced(4,5);
        auto orderRow=bounds.removeFromTop(28);
        orderLabel.setBounds(orderRow.removeFromLeft(50));
        orderPicker.setBounds(orderRow.reduced(0,2));
        activeLabel.setBounds(bounds.removeFromTop(25));
        auto toggleRow=bounds.removeFromTop(25);
        const auto width=toggleRow.getWidth()/int(switches.size());
        for (auto& toggle : switches) toggle.setBounds(toggleRow.removeFromLeft(width));
    }
};

}
