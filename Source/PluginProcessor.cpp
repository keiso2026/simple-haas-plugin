#include "PluginProcessor.h"
#include "PluginEditor.h"

SimpleHaasAudioProcessor::SimpleHaasAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    bypassParameter     = apvts.getRawParameterValue (bypassParameterID);
    delayParameter      = apvts.getRawParameterValue (delayParameterID);
    sideParameter       = apvts.getRawParameterValue (sideParameterID);
    delayLevelParameter = apvts.getRawParameterValue (delayLevelParameterID);
    outputParameter     = apvts.getRawParameterValue (outputParameterID);
    modeParameter       = apvts.getRawParameterValue (modeParameterID);
    monoCheckParameter  = apvts.getRawParameterValue (monoCheckParameterID);
}
SimpleHaasAudioProcessor::~SimpleHaasAudioProcessor() = default;

juce::AudioProcessorValueTreeState::ParameterLayout SimpleHaasAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { bypassParameterID, 1 }, "Bypass", false));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { delayParameterID, 1 }, "Delay",
        juce::NormalisableRange<float> (0.0f, 40.0f, 0.01f), 12.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + " ms"; })));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { sideParameterID, 1 }, "Side",
        juce::StringArray { "L Delay", "R Delay" }, 1));
    auto levelRange = juce::NormalisableRange<float> (-60.0f, 0.0f, 0.1f);
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { delayLevelParameterID, 1 }, "Delay Level", levelRange, 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; })));
    auto outRange = juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f);
    outRange.setSkewForCentre (0.0f);
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { outputParameterID, 1 }, "Output", outRange, 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; })));
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { modeParameterID, 1 }, "Mode",
        juce::StringArray { "Subtle", "Vocal Wide", "Guitar Wide", "Extreme" }, 1));
    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { monoCheckParameterID, 1 }, "Mono Check", false));
    return layout;
}

void SimpleHaasAudioProcessor::setParameterValue (const char* parameterID, float plainValue)
{
    if (auto* param = apvts.getParameter (parameterID))
        param->setValueNotifyingHost (param->convertTo0to1 (plainValue));
}

void SimpleHaasAudioProcessor::applyModePresetIfChanged()
{
    const int mode = (int) modeParameter->load();
    if (lastMode < 0) { lastMode = mode; return; }
    if (mode == lastMode) return;
    lastMode = mode;
    // Presets: Delay ms / Side (0=L,1=R) / Delay Level dB. Output & Mono Check untouched.
    float ms = 13.0f, lvl = 0.0f; int side = 1;                    // Vocal Wide
    if (mode == 0)      { ms = 8.0f;  lvl = -3.0f; }               // Subtle
    else if (mode == 2) { ms = 18.0f; }                            // Guitar Wide
    else if (mode == 3) { ms = 28.0f; }                            // Extreme
    setParameterValue (delayParameterID, ms);
    setParameterValue (sideParameterID, (float) side);
    setParameterValue (delayLevelParameterID, lvl);
}

void SimpleHaasAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) juce::jmax (1, samplesPerBlock), 1 };
    const int maxDelaySamples = (int) std::ceil (0.060 * sampleRate); // 60 ms headroom (> 40 ms max)
    for (auto* dl : { &delayLineL, &delayLineR })
    {
        dl->setMaximumDelayInSamples (maxDelaySamples);
        dl->prepare (spec);
        dl->reset();
        dl->setDelay ((float) (delayParameter->load() / 1000.0 * sampleRate));
    }
    smoothedDelayMs.reset (sampleRate, 0.03);
    smoothedDelayLevelGain.reset (sampleRate, 0.02);
    smoothedOutputGain.reset (sampleRate, 0.02);
    smoothedBypassGain.reset (sampleRate, 0.04);
    smoothedMonoGain.reset (sampleRate, 0.03);
    smoothedDelayMs.setCurrentAndTargetValue (delayParameter->load());
    smoothedDelayLevelGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (delayLevelParameter->load()));
    smoothedOutputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParameter->load()));
    smoothedBypassGain.setCurrentAndTargetValue (bypassParameter->load() > 0.5f ? 0.0f : 1.0f);
    smoothedMonoGain.setCurrentAndTargetValue (monoCheckParameter->load() > 0.5f ? 1.0f : 0.0f);
    lastMode = -1;
    // Deliberately no setLatencySamples(): latency must be reported as 0,
    // otherwise the host would compensate and cancel the Haas offset.
}

void SimpleHaasAudioProcessor::releaseResources() {}

bool SimpleHaasAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    const bool inOk  = in  == juce::AudioChannelSet::mono() || in  == juce::AudioChannelSet::stereo();
    const bool outOk = out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    return inOk && outOk;
}

void SimpleHaasAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (auto i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    applyModePresetIfChanged();

    smoothedDelayMs.setTargetValue (delayParameter->load());
    smoothedDelayLevelGain.setTargetValue (juce::Decibels::decibelsToGain (delayLevelParameter->load()));
    smoothedOutputGain.setTargetValue (juce::Decibels::decibelsToGain (outputParameter->load()));
    smoothedBypassGain.setTargetValue (bypassParameter->load() > 0.5f ? 0.0f : 1.0f);
    smoothedMonoGain.setTargetValue (monoCheckParameter->load() > 0.5f ? 1.0f : 0.0f);
    const bool delayRight = sideParameter->load() > 0.5f;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();
    if (numIn < 1 || numOut < 1) return;

    const float* inL = buffer.getReadPointer (0);
    const float* inR = numIn > 1 ? buffer.getReadPointer (1) : inL; // mono in: same signal to both sides
    float* outL = buffer.getWritePointer (0);
    float* outR = numOut > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int n = 0; n < numSamples; ++n)
    {
        const float delaySamples = (float) (smoothedDelayMs.getNextValue() / 1000.0 * currentSampleRate);
        const float lvl = smoothedDelayLevelGain.getNextValue();
        const float outGain = smoothedOutputGain.getNextValue();
        const float wet = smoothedBypassGain.getNextValue();
        const float monoAmt = smoothedMonoGain.getNextValue();

        const float dryL = inL[n], dryR = inR[n];
        delayLineL.pushSample (0, dryL);
        delayLineR.pushSample (0, dryR);
        delayLineL.setDelay (delaySamples);
        delayLineR.setDelay (delaySamples);
        const float delL = delayLineL.popSample (0);
        const float delR = delayLineR.popSample (0);

        float wetL = delayRight ? dryL : delL * lvl;
        float wetR = delayRight ? delR * lvl : dryR;
        wetL *= outGain; wetR *= outGain;

        float oL = dryL * (1.0f - wet) + wetL * wet;
        float oR = dryR * (1.0f - wet) + wetR * wet;

        if (monoAmt > 0.0f || smoothedMonoGain.isSmoothing())
        {
            const float mono = (oL + oR) * 0.5f;
            oL = oL * (1.0f - monoAmt) + mono * monoAmt;
            oR = oR * (1.0f - monoAmt) + mono * monoAmt;
        }

        outL[n] = oL;
        if (outR != nullptr) outR[n] = oR;
    }
}

juce::AudioProcessorEditor* SimpleHaasAudioProcessor::createEditor()
{ return new SimpleHaasAudioProcessorEditor (*this); }

void SimpleHaasAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto state = apvts.copyState(); state.isValid())
    {
        std::unique_ptr<juce::XmlElement> xml (state.createXml());
        copyXmlToBinary (*xml, destData);
    }
}
void SimpleHaasAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        lastMode = -1;
    }
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SimpleHaasAudioProcessor(); }
