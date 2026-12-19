#pragma once
#include "PluginProcessor.h"

class ArkLook;
class ScopeView;
class SpectrumView;
class MeterView;
class SegmentedChoice;
class NumberEntry;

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
    std::unique_ptr<SpectrumView> spectrum;
    std::unique_ptr<juce::Component> viewTabs;
    std::unique_ptr<juce::ParameterAttachment> viewAtt;
    std::unique_ptr<MeterView> meters;
    std::unique_ptr<juce::Component> logoLink;
    std::unique_ptr<SegmentedChoice> boostSel;
    std::unique_ptr<juce::ResizableCornerComponent> corner;

    static constexpr int numMacros = 8;
    juce::Slider macro[numMacros];
    std::unique_ptr<SliderAtt> macroAtt[numMacros];

    juce::Slider outFader, mixKnob;
    std::unique_ptr<SliderAtt> outAtt, mixAtt;
    juce::Slider gritWide;                       // Grit stereo width: 0 = mono noise, 100 = independent noise per side
    std::unique_ptr<SliderAtt> gritAtt;
    std::vector<std::unique_ptr<NumberEntry>> entries;   // double-click on a number types a value
    juce::ToggleButton bypass, deltaBtn, initBtn, phoneBtn;
    std::unique_ptr<ButtonAtt> bypassAtt, deltaAtt;
    std::unique_ptr<juce::Component> autoMark;
    juce::TooltipWindow tooltip { this, 500 };
    std::unique_ptr<juce::Component> charSel;

    juce::Image logo;
    juce::Rectangle<int> tile[numMacros];
    juce::Rectangle<int> rightPanel, mixLabelRect, gritCaptionRect;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainEditor)
};
