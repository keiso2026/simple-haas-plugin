#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
class SimpleHaasAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SimpleHaasAudioProcessorEditor (SimpleHaasAudioProcessor& processor);
    ~SimpleHaasAudioProcessorEditor() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
private:
    void timerCallback() override;
    void setupRotarySlider (juce::Slider& slider, juce::Label& label, const juce::String& name);
    SimpleHaasAudioProcessor& audioProcessor;
    juce::Label titleLabel, modeLabel, sideLabel, versionLabel;
    juce::ComboBox modeBox, sideBox;
    juce::ToggleButton powerToggle { "ON" };
    juce::ToggleButton monoCheckToggle { "Mono Check" };
    struct SliderWithLabel { juce::Slider slider; juce::Label label; };
    SliderWithLabel delaySlider, delayLevelSlider, outputSlider;
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboBoxAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAttachment> delayAttachment, delayLevelAttachment, outputAttachment;
    std::unique_ptr<ComboBoxAttachment> modeAttachment, sideAttachment;
    std::unique_ptr<ButtonAttachment> monoCheckAttachment;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SimpleHaasAudioProcessorEditor)
};
