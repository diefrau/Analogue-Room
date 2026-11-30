#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include "EffectsDetail.h"

namespace room {

class EffectRackPanel final : public juce::Component, public juce::DragAndDropContainer {
    inline static constexpr std::array names{"Chorus","Delay","Reverb"};
    EffectRack rack;

    class Slot final : public juce::Component, public juce::DragAndDropTarget {
        EffectRackPanel& owner;
        int position;
        bool occupied=false, highlighted=false;
        juce::Label title;
        juce::TextButton add{"Add effect..."}, bypass{"Bypass"}, remove{"Remove"}, up{"^"}, down{"v"};

        bool isInterestedInDragSource(const SourceDetails& source) override {
            const auto* slot=dynamic_cast<Slot*>(source.sourceComponent.get());
            return slot!=nullptr && &slot->owner==&owner && slot!=this && slot->occupied;
        }
        void itemDragEnter(const SourceDetails&) override { highlighted=true; repaint(); }
        void itemDragExit(const SourceDetails&) override { highlighted=false; repaint(); }
        void itemDropped(const SourceDetails& source) override {
            highlighted=false;
            if (isInterestedInDragSource(source)) owner.move(int(source.description),position);
            repaint();
        }
        void mouseDrag(const juce::MouseEvent& event) override {
            if (occupied && event.getDistanceFromDragStart()>5 && !owner.isDragAndDropActive())
                owner.startDragging(position,this);
        }

    public:
        Slot(EffectRackPanel& rackPanel, int index) : owner(rackPanel), position(index) {
            title.setInterceptsMouseClicks(false,false);
            addAndMakeVisible(title);
            for (auto* button : {&add,&bypass,&remove,&up,&down}) addAndMakeVisible(*button);
            bypass.setClickingTogglesState(true);
            add.onClick=[this] { owner.chooseEffect(position,add); };
            bypass.onClick=[this] { owner.setBypass(position,bypass.getToggleState()); };
            remove.onClick=[this] { owner.removeEffect(position); };
            up.onClick=[this] { owner.move(position,position-1); };
            down.onClick=[this] { owner.move(position,position+1); };
        }

        void refresh(EffectStage stage, bool present, bool bypassed, bool hasAvailableEffect) {
            occupied=present;
            title.setText(present ? names[std::size_t(stage)] : "Empty slot",juce::dontSendNotification);
            title.setColour(juce::Label::textColourId,present && !bypassed ? juce::Colour(0xffede4d2) : juce::Colour(0xffa8a6a0));
            setMouseCursor(present ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            for (auto* button : {&bypass,&remove,&up,&down}) button->setVisible(present);
            up.setEnabled(position>0);
            down.setEnabled(position<2);
            up.setTitle("Move "+title.getText()+" up");
            down.setTitle("Move "+title.getText()+" down");
            bypass.setTitle("Bypass "+title.getText());
            remove.setTitle("Remove "+title.getText());
            bypass.setToggleState(bypassed,juce::dontSendNotification);
            add.setVisible(!present);
            add.setEnabled(hasAvailableEffect);
            repaint();
        }

        void paint(juce::Graphics& g) override {
            auto bounds=getLocalBounds().toFloat().reduced(0.5f);
            g.setColour(juce::Colour(occupied ? 0xff363c40 : 0xff24282a));
            g.fillRoundedRectangle(bounds,4);
            g.setColour(juce::Colour(highlighted ? 0xffe1ad60 : 0xff4a5155));
            g.drawRoundedRectangle(bounds,4,highlighted ? 1.5f : 1.0f);
            if (occupied) {
                g.setColour(juce::Colour(0xffa8a6a0));
                for (int column=0;column<2;++column)
                    for (int row=0;row<3;++row)
                        g.fillEllipse(float(8+column*4),float(getHeight()/2-5+row*4),2,2);
            }
        }

        void resized() override {
            auto row=getLocalBounds().reduced(5,3);
            add.setBounds(row.withTrimmedLeft(row.getWidth()-100));
            auto take=[&row](juce::TextButton& button, int width) {
                button.setBounds(row.removeFromRight(width).reduced(2,0));
            };
            take(remove,64);
            take(bypass,61);
            take(down,27);
            take(up,27);
            title.setBounds(row.withTrimmedLeft(13));
        }
    };

    std::array<Slot,3> slots{{{*this,0},{*this,1},{*this,2}}};

    std::size_t stageAt(int position) const {
        return std::size_t(effectOrders[std::size_t(rack.order)][std::size_t(position)]);
    }

    void updateOrder(const std::array<EffectStage,3>& order) {
        rack.order=int(std::find(effectOrders.begin(),effectOrders.end(),order)-effectOrders.begin());
    }

    void changed() {
        setSettings(rack);
        if (onChange) onChange(rack);
    }

    void move(int from, int to) {
        if (from==to || !juce::isPositiveAndBelow(from,3) || !juce::isPositiveAndBelow(to,3)) return;
        auto order=effectOrders[std::size_t(rack.order)];
        if (!rack.installed[stageAt(to)]) {
            std::swap(order[std::size_t(from)],order[std::size_t(to)]);
        } else if (from<to) {
            std::rotate(order.begin()+from,order.begin()+from+1,order.begin()+to+1);
        } else {
            std::rotate(order.begin()+to,order.begin()+from,order.begin()+from+1);
        }
        updateOrder(order);
        changed();
    }

    void removeEffect(int position) {
        rack.installed[stageAt(position)]=false;
        changed();
    }

    void setBypass(int position, bool bypassed) {
        rack.bypassed[stageAt(position)]=bypassed;
        changed();
    }

    void chooseEffect(int position, juce::Component& anchor) {
        juce::PopupMenu menu;
        for (std::size_t i=0;i<names.size();++i)
            if (!rack.installed[i]) menu.addItem(int(i)+1,names[i]);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor),
            [safe=juce::Component::SafePointer<EffectRackPanel>(this),position](int choice) {
                if (!safe || !juce::isPositiveAndBelow(choice-1,int(names.size()))) return;
                auto& rack=safe->rack;
                const auto stage=std::size_t(choice-1);
                if (rack.installed[stage] || rack.installed[safe->stageAt(position)]) return;
                auto order=effectOrders[std::size_t(rack.order)];
                const auto source=std::find(order.begin(),order.end(),static_cast<EffectStage>(stage));
                std::iter_swap(source,order.begin()+position);
                safe->updateOrder(order);
                rack.installed[stage]=true;
                safe->changed();
            });
    }

public:
    std::function<void(EffectRack)> onChange;

    EffectRackPanel() {
        for (auto& slot : slots) addAndMakeVisible(slot);
        setSettings({});
    }

    void setSettings(const EffectRack& settings) {
        rack=settings;
        const bool hasAvailableEffect=std::find(rack.installed.begin(),rack.installed.end(),false)!=rack.installed.end();
        for (std::size_t i=0;i<slots.size();++i) {
            const auto stage=stageAt(int(i));
            slots[i].refresh(static_cast<EffectStage>(stage),rack.installed[stage],rack.bypassed[stage],hasAvailableEffect);
        }
    }

    void resized() override {
        auto area=getLocalBounds().reduced(2,3);
        const int height=area.getHeight()/int(slots.size());
        for (auto& slot : slots) slot.setBounds(area.removeFromTop(height).reduced(0,1));
    }
};

}
