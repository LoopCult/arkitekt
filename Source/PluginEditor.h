#pragma once
#include "PluginProcessor.h"

class ArkLook;
class ScopeView;
class MeterView;
class SegmentedChoice;

class ChainEditor : public juce::AudioProcessorEditor
{
public:
    explicit ChainEditor (ChainProcessor&);
    ~ChainEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    ChainProcessor& proc;
    std::unique_ptr<ArkLook> look;
    std::unique_ptr<ScopeView> scope;
    std::unique_ptr<MeterView> meters;
    std::unique_ptr<juce::Component> logoLink;
    std::unique_ptr<SegmentedChoice> boostSel;
    std::unique_ptr<juce::ResizableCornerComponent> corner;

    static constexpr int numMacros = 8;
    juce::Slider macro[numMacros];
    std::unique_ptr<SliderAtt> macroAtt[numMacros];

    juce::Slider outFader, mixKnob;
    std::unique_ptr<SliderAtt> outAtt, mixAtt;
    juce::ToggleButton bypass;
    std::unique_ptr<ButtonAtt> bypassAtt;

    juce::Image logo;
    juce::Rectangle<int> tile[numMacros];
    juce::Rectangle<int> rightPanel, mixLabelRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainEditor)
};
