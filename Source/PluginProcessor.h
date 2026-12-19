#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Dsp.h"

class ChainProcessor : public juce::AudioProcessor
{
public:
    ChainProcessor();
    ~ChainProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { processBlock (b, m); }   // bypass is a crossfade inside processBlock
    void resetAllToDefaults();
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Arkitekt"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static const char* const bandNames[3];     // "lo", "mid", "hi"
    static const char* const bandFields[8];    // "in", "bt", "br", "at", "ar", "att", "rel", "out"

    // feeds for the editor's scope and meters: the audio thread writes, the UI reads
    static constexpr int scopeRing = 4096;
    static constexpr double scopeColumnSeconds = 0.008;
    std::array<std::atomic<float>, scopeRing> scopeIn, scopeOut;   // peak per column, linear
    std::atomic<int> scopeWrite { 0 };
    // feed for the spectrum view: mono samples before (in) and after (out) the chain
    static constexpr int specRing = 16384;
    std::array<std::atomic<float>, specRing> specIn, specOut;
    std::atomic<int> specWrite { 0 };
    std::atomic<int> editorWidth { 688 };   // remembered between sessions; the editor keeps a fixed aspect ratio
    // Phone check: what you hear goes through a small phone speaker. Only the monitoring changes; it is not saved with the project
    // and starts off every time, so it can never end up in a bounce by accident. The editor shades what the speaker cannot play.
    static constexpr double phoneCutoffHz = 150.0;
    std::atomic<bool> phoneCheck { false };
    std::atomic<float> meterPeak[2];                               // max since last taken, linear
    float takeMeterPeak (int ch) { return meterPeak[ch].exchange (0.0f); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    float val (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    void loadBands (chain::MultibandDyn& dyn, const juce::String& prefix) const;
    void resetDsp();

    double sr = 44100.0;
    float lastOutGain = 1.0f;
    int scopeCount = 0;
    float scopeAccIn = 0.0f, scopeAccOut = 0.0f;

    // utility
    chain::LR4 monoLp, monoHp;
    // mid/side eq
    chain::Biquad midShelf, sideHp, sideShelf;
    // noise layers
    chain::Erosion erosionA, erosionB;
    chain::Biquad noiseHpA[2], noiseHpB[2];
    // notch
    chain::Biquad notch;
    // dynamics
    chain::MultibandDyn ott, punch;
    // harmonics: bass band in, waveshaper, high band out, added back to the signal
    chain::Biquad harmIn1, harmIn2, harmHp1, harmHp2, harmAir;
    juce::AudioBuffer<float> harmBuf;
    float harmGain = 0.0f, harmAuto = 1.0f;
    double harmEIn = 0.0, harmEOut = 0.0;
    juce::AudioBuffer<float> noiseBuf, dryBuf, fadeBuf;
    juce::AudioBuffer<float> mixDry;
    chain::Biquad dryApOtt[2], dryApPun[2];   // keep the dry mix phase-aligned with the crossovers' allpass
    float fadeMs = 0.0f, fadeOtt = 0.0f, fadePunch = 0.0f, lastMix = 1.0f, boostK = 1.0f;
    // per multiband module: smoothed macro (scales the level offsets) and a slow loudness match
    struct Leveler { float smooth = 0.0f, makeup = 1.0f; double in = 0.0, out = 0.0; void reset() { *this = Leveler(); } };
    Leveler levOtt, levPun;
    // bypass: the dry signal runs through a delay equal to the limiter latency so the crossfade stays phase aligned
    std::vector<float> dryRing[2];
    int dryPos = 0;
    float bypassMix = 0.0f;
    // limiter
    chain::LookaheadLimiter limiter;
    // phone speaker model: 4th-order low cut, a small bump in the mids, a soft top end, summed to mono
    chain::Biquad phoneHp1, phoneHp2, phoneBell, phoneLp;
    float phoneMix = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainProcessor)
};
