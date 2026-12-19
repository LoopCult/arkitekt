#include "PluginProcessor.h"
#include "PluginEditor.h"

const char* const ChainProcessor::bandNames[3]  = { "lo", "mid", "hi" };
const char* const ChainProcessor::bandFields[8] = { "in", "bt", "br", "at", "ar", "att", "rel", "out" };

namespace
{
juce::String fmtDb (float v, int)    { return juce::String (v, 1) + " dB"; }
juce::String fmtDb2 (float v, int)   { return juce::String (v, 2) + " dB"; }
juce::String fmtInt (float v, int)   { return juce::String (juce::roundToInt (v)); }
juce::String fmtMacro (float v, int) { return v < 0.5f ? juce::String ("OFF") : juce::String (juce::roundToInt (v / 127.0f * 100.0f)) + "%"; }
juce::String fmtPct (float v, int)   { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
juce::String fmtQ (float v, int)     { return juce::String (v, 2); }
juce::String fmtMs (float v, int)    { return v < 10.0f ? juce::String (v, 2) + " ms" : juce::String (v, 1) + " ms"; }
juce::String fmtRatio (float v, int) { return v >= 500.0f ? juce::String ("1:Inf") : "1:" + juce::String (v, 2); }
juce::String fmtHz (float v, int)    { return v < 1000.0f ? juce::String (v, 1) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz"; }

struct BandDefaults { float in[3], bt[3], br[3], at[3], ar[3], att[3], rel[3], out[3]; };   // lo, mid, hi

// Values read off the Ableton Multiband Dynamics "OTT" and "Punch" devices in the Instant Bass Chain rack.
const BandDefaults ottDefaults {
    { 5.2f, 5.2f, 5.2f }, { -40.8f, -41.8f, -40.8f }, { 4.17f, 4.17f, 4.17f }, { -33.8f, -30.2f, -35.5f },
    { 66.7f, 66.7f, 1000.0f }, { 47.8f, 22.4f, 13.5f }, { 282.0f, 282.0f, 132.0f }, { 8.8f, 5.7f, 10.3f } };
const BandDefaults punchDefaults {
    { 0.0f, 0.0f, 0.0f }, { -80.0f, -80.0f, -80.0f }, { 1.0f, 1.0f, 1.0f }, { -20.0f, -20.0f, -20.0f },
    { 0.56f, 0.55f, 0.55f }, { 40.4f, 0.1f, 0.1f }, { 364.0f, 307.0f, 307.0f }, { -3.0f, -10.0f, -10.0f } };

constexpr float limiterCeilingDefault = 0.0f;
}

juce::AudioProcessorValueTreeState::ParameterLayout ChainProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> v;

    auto F = [&] (const String& id, const String& name, float lo, float hi, float def,
                  String (*fmt) (float, int), float skew = 1.0f, float step = 0.0f)
    {
        v.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name,
                                                           NormalisableRange<float> (lo, hi, step, skew), def,
                                                           AudioParameterFloatAttributes().withStringFromValueFunction (fmt)));
    };
    auto B = [&] (const String& id, const String& name, bool def)
    {
        v.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    B ("bypass", "Bypass", false);
    v.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "view", 1 }, "Display", StringArray { "Spectrum", "Scope" }, 0));
    v.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "boost", 1 }, "Intensity", StringArray { "X1", "X2", "X4" }, 0));

    // macros (0-127 like Ableton macros, except Gain In which is a plain dB value); everything starts at zero
    
    F ("mHarm",   "Harmonics",    0.0f, 127.0f, 0.0f, fmtMacro, 1.0f, 1.0f);
    F ("mDrive",  "Drive",        0.0f, 127.0f, 0.0f, fmtMacro, 1.0f, 1.0f);
    F ("mMs",     "Focus",   0.0f, 127.0f, 0.0f, fmtMacro, 1.0f, 1.0f);
    F ("mNoise",  "Grit",         0.0f, 127.0f, 0.0f,   fmtMacro, 1.0f, 1.0f);
    F ("mNotch",  "Scoop",         0.0f, 127.0f, 0.0f,   fmtMacro, 1.0f, 1.0f);
    F ("mOtt",    "OTT",           0.0f, 127.0f, 0.0f, fmtMacro, 1.0f, 1.0f);
    F ("mPunch",  "Heft",         0.0f, 127.0f, 0.0f, fmtMacro, 1.0f, 1.0f);
    F ("mMore",   "Fizz",    0.0f, 127.0f, 0.0f,   fmtMacro, 1.0f, 1.0f);

    // harmonics
    v.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "harmChar", 1 }, "Harmonics Character", StringArray { "Even", "Both", "Odd" }, 1));
    B ("harmAuto", "Harmonics Auto Gain", true);
    B ("harmDelta", "Harmonics Delta", false);
    F ("harmLow", "Harmonics Low Edge", 80.0f, 400.0f, 150.0f, fmtHz, 0.5f);
    F ("harmHigh", "Harmonics High Edge", 1500.0f, 12000.0f, 6000.0f, fmtHz, 0.5f);

    // utility
    B ("bassMono", "Bass Mono", false);
    F ("bassMonoFreq", "Bass Mono Freq", 20.0f, 500.0f, 120.0f, fmtHz, 0.5f);
    F ("width", "Width", 0.0f, 2.0f, 1.0f, fmtPct);
    B ("monoSum", "Mono", false);

    // mid/side eq
    F ("midFreq", "Focus Mid Freq", 200.0f, 4000.0f, 938.0f, fmtHz, 0.5f);
    F ("midGain", "Focus Mid Gain", -12.0f, 12.0f, 6.32f, fmtDb2);
    F ("midQ", "Focus Mid Q", 0.3f, 3.0f, 0.71f, fmtQ);
    F ("sideHp", "Focus Side Low Cut", 20.0f, 400.0f, 100.0f, fmtHz, 0.5f);
    F ("sideFreq", "Focus Side Freq", 500.0f, 8000.0f, 1800.0f, fmtHz, 0.5f);
    F ("sideGain", "Focus Side Gain", -12.0f, 12.0f, -4.0f, fmtDb2);

    // notch
    F ("notchFreq", "Scoop Freq", 50.0f, 1000.0f, 212.0f, fmtHz, 0.5f);
    F ("notchGain", "Scoop Gain", -24.0f, 0.0f, -15.0f, fmtDb2);
    F ("notchQ", "Scoop Q", 0.2f, 8.0f, 1.46f, fmtQ, 0.5f);

    // noise layers
    F ("nAFreq", "Grit Freq", 500.0f, 16000.0f, 6000.0f, fmtHz, 0.4f);
    F ("nAWidth", "Grit Width", 0.3f, 6.0f, 1.0f, fmtQ);
    F ("nAAmount", "Grit Amount", 0.0f, 200.0f, 100.0f, fmtInt, 1.0f, 1.0f);
    F ("nAHp", "Grit Low Cut", 500.0f, 8000.0f, 2780.0f, fmtHz, 0.5f);
    F ("nAStereo", "Grit Width", 0.0f, 1.0f, 0.0f, fmtPct);
    F ("nBFreq", "Fizz Freq", 500.0f, 16000.0f, 8960.0f, fmtHz, 0.4f);
    F ("nBWidth", "Fizz Width", 0.3f, 6.0f, 2.5f, fmtQ);
    F ("nBAmount", "Fizz Amount", 0.0f, 200.0f, 122.0f, fmtInt, 1.0f, 1.0f);
    F ("nBHp", "Fizz Low Cut", 500.0f, 8000.0f, 2780.0f, fmtHz, 0.5f);
    B ("nBWide", "Fizz Wide", true);

    // multiband dynamics
    auto bands = [&] (const String& prefix, const String& title, double xo1, double xo2, bool highSplit, float amount, const BandDefaults& d)
    {
        B (prefix + "_xo1on", title + " Low Split On", true);
        B (prefix + "_xo2on", title + " High Split On", highSplit);
        F (prefix + "_xo1", title + " Low Split", 40.0f, 400.0f, (float) xo1, fmtHz, 0.5f);
        F (prefix + "_xo2", title + " High Split", 800.0f, 8000.0f, (float) xo2, fmtHz, 0.5f);
        F (prefix + "_amount", title + " Amount", 0.0f, 1.0f, amount, fmtPct);
        F (prefix + "_time", title + " Time", 0.1f, 4.0f, 1.0f, fmtPct);
        F (prefix + "_out", title + " Output", -24.0f, 12.0f, -3.0f, fmtDb2);
        for (int k = 0; k < 3; ++k)
        {
            const String p = prefix + "_" + bandNames[k] + "_";
            const String t = title + " " + bandNames[k] + " ";
            F (p + "in",  t + "Input",       -24.0f, 24.0f, d.in[k],  fmtDb2);
            F (p + "bt",  t + "Below Thr",   -80.0f, 0.0f,  d.bt[k],  fmtDb);
            F (p + "br",  t + "Below Ratio", 1.0f, 20.0f,   d.br[k],  fmtRatio, 0.5f);
            F (p + "at",  t + "Above Thr",   -80.0f, 0.0f,  d.at[k],  fmtDb);
            F (p + "ar",  t + "Above Ratio", 0.2f, 1000.0f, d.ar[k],  fmtRatio, 0.25f);
            F (p + "att", t + "Attack",      0.05f, 500.0f, d.att[k], fmtMs, 0.35f);
            F (p + "rel", t + "Release",     5.0f, 2000.0f, d.rel[k], fmtMs, 0.35f);
            F (p + "out", t + "Output",      -24.0f, 24.0f, d.out[k], fmtDb2);
        }
    };
    bands ("ott", "OTT", 88.3, 2500.0, true, 0.4f, ottDefaults);
    bands ("pun", "Heft", 120.0, 2500.0, false, 0.47f, punchDefaults);   // the screenshot has the high split off

    // output section (not part of the macro chain)
    F ("mix", "Mix", 0.0f, 1.0f, 1.0f, fmtPct);
    {
        NormalisableRange<float> r (-60.0f, 6.0f, 0.1f);
        r.setSkewForCentre (-12.0f);
        F ("outGain", "Output", r.start, r.end, 0.0f, fmtDb, r.skew, 0.1f);
    }

    // limiter
    F ("limCeil", "Limiter Ceiling", -12.0f, 0.0f, limiterCeilingDefault, fmtDb);
    F ("limRel", "Limiter Release", 10.0f, 1000.0f, 300.0f, fmtMs, 0.5f);

    return { v.begin(), v.end() };
}

ChainProcessor::ChainProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (auto& v : scopeIn) v.store (0.0f);
    for (auto& v : scopeOut) v.store (0.0f);
    for (auto& v : specIn) v.store (0.0f);
    for (auto& v : specOut) v.store (0.0f);
    meterPeak[0].store (0.0f);
    meterPeak[1].store (0.0f);
}

void ChainProcessor::resetAllToDefaults()
{
    for (auto* prm : getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getDefaultValue());
            p->endChangeGesture();
        }
}

bool ChainProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void ChainProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    sr = sampleRate;

    erosionA.prepare (sr);
    erosionB.prepare (sr);
    ott.prepare (sr);
    punch.prepare (sr);

    noiseBuf.setSize (2, blockSize);

    limiter.prepare (sr, 3.0);
    setLatencySamples (limiter.latency());
    dryBuf.setSize (2, blockSize);
    for (auto& d : dryRing) d.assign ((size_t) limiter.latency() + 1, 0.0f);
    dryPos = 0;
    bypassMix = val ("bypass") > 0.5f ? 1.0f : 0.0f;
    resetDsp();
    harmGain = 0.0f; harmAuto = 1.0f; harmEIn = harmEOut = 0.0;
    harmBuf.setSize (2, blockSize);
    lastOutGain = juce::Decibels::decibelsToGain (val ("outGain"), -59.9f);
    lastMix = val ("mix");
    boostK = (float) (1 << juce::jlimit (0, 2, (int) val ("boost")));
    fadeMs = fadeOtt = fadePunch = 0.0f;
    levOtt.reset(); levPun.reset();
    scopeCount = 0;
    scopeAccIn = scopeAccOut = 0.0f;
}

void ChainProcessor::resetDsp()
{
    monoLp.reset(); monoHp.reset();
    midShelf.reset(); sideHp.reset(); sideShelf.reset(); notch.reset();
    harmIn1.reset(); harmIn2.reset(); harmHp1.reset(); harmHp2.reset(); harmAir.reset();
    for (auto& f : noiseHpA) f.reset();
    for (auto& f : noiseHpB) f.reset();
    erosionA.prepare (sr);
    erosionB.prepare (sr);
    ott.reset();
    punch.reset();
    limiter.prepare (sr, 3.0);
    phoneHp1.reset(); phoneHp2.reset(); phoneBell.reset(); phoneLp.reset();
}

void ChainProcessor::loadBands (chain::MultibandDyn& dyn, const juce::String& prefix) const
{
    for (int k = 0; k < 3; ++k)
    {
        const juce::String p = prefix + "_" + bandNames[k] + "_";
        auto& b = dyn.band[k];
        b.inDb = val (p + "in");   b.belowThr = val (p + "bt");  b.belowRatio = val (p + "br");
        b.aboveThr = val (p + "at"); b.aboveRatio = val (p + "ar");
        b.attackMs = val (p + "att"); b.releaseMs = val (p + "rel"); b.outDb = val (p + "out");
    }
    dyn.lowSplitOn = val (prefix + "_xo1on") > 0.5f;
    dyn.highSplitOn = val (prefix + "_xo2on") > 0.5f;
    dyn.masterOutDb = val (prefix + "_out");
    dyn.timeScale = val (prefix + "_time");
}

void ChainProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (buffer.getNumChannels() < 2 || n == 0)
        return;

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getWritePointer (1);

    dryBuf.setSize (2, n, false, false, true);
    dryBuf.copyFrom (0, 0, L, n);
    dryBuf.copyFrom (1, 0, R, n);
    mixDry.setSize (2, n, false, false, true);
    mixDry.copyFrom (0, 0, L, n);
    mixDry.copyFrom (1, 0, R, n);

    const float mMs = val ("mMs") / 127.0f, mNoise = val ("mNoise") / 127.0f, mNotch = val ("mNotch") / 127.0f;
    const float mOtt = val ("mOtt") / 127.0f, mPunch = val ("mPunch") / 127.0f;
    const float mMore = val ("mMore") / 127.0f;

    // intensity switch: x1 / x2 / x4 on the strength of every effect, glided so a switch does not click
    {
        const float target = (float) (1 << juce::jlimit (0, 2, (int) val ("boost")));
        boostK += (target - boostK) * (1.0f - std::exp (-(float) n / (0.03f * (float) sr)));
    }
    const float k = boostK;

    // --- utility: bass mono, width, mono
    {
        const bool bassMono = val ("bassMono") > 0.5f;
        const float width = val ("width");
        const bool monoSum = val ("monoSum") > 0.5f;

        if (bassMono)
        {
            const double f = val ("bassMonoFreq");
            monoLp.lowpass (sr, f);
            monoHp.highpass (sr, f);
        }
        if (bassMono || std::abs (width - 1.0f) > 0.001f || monoSum)
            for (int i = 0; i < n; ++i)
            {
                float lowL = 0.0f, lowR = 0.0f, hiL = L[i], hiR = R[i];
                if (bassMono)
                {
                    lowL = monoLp.process (0, L[i]);  lowR = monoLp.process (1, R[i]);
                    hiL  = monoHp.process (0, L[i]);  hiR  = monoHp.process (1, R[i]);
                    lowL = lowR = 0.5f * (lowL + lowR);
                }
                const float m = 0.5f * (hiL + hiR), s = 0.5f * (hiL - hiR) * width;
                float oL = lowL + m + s, oR = lowR + m - s;
                if (monoSum) oL = oR = 0.5f * (oL + oR);
                L[i] = oL; R[i] = oR;
            }
    }

    // --- harmonics: the bass band drives a waveshaper (even: squared tanh, odd: tanh); whatever lands between the low and high
    // edge is added back to the signal. Drive sets how hard the bass hits the shaper, the macro how much is added.
    harmBuf.setSize (2, n, false, false, true);
    harmBuf.clear();
    const bool delta = val ("harmDelta") > 0.5f;
    {
        const float mHarm = val ("mHarm") / 127.0f, mDrive = val ("mDrive") / 127.0f;
        const float gTarget = mHarm > 0.0f ? juce::Decibels::decibelsToGain (-42.0f * (1.0f - mHarm) - 6.0f) * k : 0.0f;
        if (gTarget > 0.0f || harmGain > 1.0e-5f)
        {
            const double low = val ("harmLow");
            harmIn1.lowpass (sr, juce::jmin (low * 2.0, sr * 0.3), chain::butterworthQ);
            harmIn2.lowpass (sr, juce::jmin (low * 2.0, sr * 0.3), chain::butterworthQ);
            harmHp1.highpass (sr, low, chain::butterworthQ);
            harmHp2.highpass (sr, low, chain::butterworthQ);
            harmAir.lowpass (sr, juce::jmin ((double) val ("harmHigh"), sr * 0.45), chain::butterworthQ);

            const float g = juce::Decibels::decibelsToGain (24.0f * mDrive);
            const int ch = juce::jlimit (0, 2, (int) val ("harmChar"));          // 0 even, 1 both, 2 odd
            // the odd shaper is far quieter than the squared one at the same drive, so it is lifted to match
            const float wEven = ch == 0 ? 1.0f : ch == 1 ? 0.7f : 0.0f, wOdd = (ch == 2 ? 1.0f : ch == 1 ? 0.7f : 0.0f) * 4.0f;
            const float norm = 1.0f / std::sqrt (g);
            const float gStep = (gTarget - harmGain) / (float) n;
            float* hl = harmBuf.getWritePointer (0);
            float* hr = harmBuf.getWritePointer (1);
            double eIn = 0.0, eOut = 0.0;
            const float autoTarget = val ("harmAuto") > 0.5f ? 1.0f : 0.0f;
            for (int i = 0; i < n; ++i)
            {
                harmGain += gStep;
                for (int c = 0; c < 2; ++c)
                {
                    float* s = c == 0 ? L : R;
                    const float x = harmIn2.process (c, harmIn1.process (c, s[i]));
                    const float t = std::tanh (g * x);
                    const float y = (wOdd * t + wEven * t * t) * norm;
                    const float h = harmAir.process (c, harmHp2.process (c, harmHp1.process (c, y))) * harmGain;
                    (c == 0 ? hl : hr)[i] = h;
                    eIn += (double) s[i] * s[i];
                    s[i] += h;
                    eOut += (double) s[i] * s[i];
                }
            }
            harmGain = gTarget;
            // auto gain: only ever turns down, to hold the loudness the harmonics would add
            const double a = 1.0 - std::exp (-(double) n / (0.4 * sr));
            harmEIn += a * (eIn / n - harmEIn);
            harmEOut += a * (eOut / n - harmEOut);
            const float want = harmEOut > 1.0e-10 && harmEIn > 1.0e-10 ? juce::jlimit (0.25f, 1.0f, (float) std::sqrt (harmEIn / harmEOut)) : 1.0f;
            const float aTarget = autoTarget > 0.5f ? want : 1.0f;
            const float aStep = (aTarget - harmAuto) / (float) n;
            for (int i = 0; i < n; ++i) { harmAuto += aStep; L[i] *= harmAuto; R[i] *= harmAuto; }
            harmAuto = aTarget;
        }
        else
        {
            harmIn1.reset(); harmIn2.reset(); harmHp1.reset(); harmHp2.reset(); harmAir.reset();
            harmEIn = harmEOut = 0.0;
        }
    }

    // At 0% mix the output is the untouched input; the phase alignment of the dry mix fades in over the first few percent.
    const float alignDry = juce::jmin (1.0f, 20.0f * juce::jmax (val ("mix"), lastMix));

    // A module that is switched on or off by its macro fades in and out over 20 ms instead of jumping,
    // so clicking a knob from zero does not click in the audio.
    auto faded = [&] (float& e, bool on, auto&& wetFn, auto&& offFn, auto&& dryFn)
    {
        const float tgt = on ? 1.0f : 0.0f;
        if (e <= 0.0f && tgt <= 0.0f) { offFn(); return; }
        if (e >= 1.0f && tgt >= 1.0f)
        {
            wetFn (L, R);
            for (int i = 0; i < n; ++i) dryFn (i, 1.0f);
            return;
        }
        fadeBuf.setSize (2, n, false, false, true);
        float* wl = fadeBuf.getWritePointer (0);
        float* wr = fadeBuf.getWritePointer (1);
        std::copy (L, L + n, wl);
        std::copy (R, R + n, wr);
        wetFn (wl, wr);
        const float step = 1.0f / (0.02f * (float) sr);
        for (int i = 0; i < n; ++i)
        {
            e += juce::jlimit (-step, step, tgt - e);
            dryFn (i, e);
            L[i] += (wl[i] - L[i]) * e;
            R[i] += (wr[i] - R[i]) * e;
        }
    };

    // --- mid/side eq (macro scales the shelf gains)
    faded (fadeMs, mMs > 0.0f,
           [&] (float* l, float* r)
           {
               midShelf.highShelf (sr, val ("midFreq"), val ("midQ"), val ("midGain") * mMs * k);
               sideHp.highpass (sr, val ("sideHp"), chain::butterworthQ);
               sideShelf.highShelf (sr, val ("sideFreq"), chain::butterworthQ, val ("sideGain") * mMs * mMs * k);   // the narrowing comes in late: the first half of the knob is mostly brightness
               for (int i = 0; i < n; ++i)
               {
                   float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]);
                   m = midShelf.process (0, m);
                   s = sideShelf.process (1, sideHp.process (1, s));
                   l[i] = m + s; r[i] = m - s;
               }
           },
           [&] { midShelf.reset(); sideHp.reset(); sideShelf.reset(); },
           [] (int, float) {});

    // --- parallel noise layer (Erosion -> low cut), level from the macro
    auto noiseLayer = [&] (chain::Erosion& er, chain::Biquad* hp, const char* pre, float macro, float extraDb)
    {
        if (macro <= 0.0f)
            return;
        const juce::String p (pre);
        er.setup (val (p + "Freq"), val (p + "Width"), val (p + "Amount"), p == "nA" ? val ("nAStereo") : (val (p + "Wide") > 0.5f ? 1.0f : 0.0f));
        const double hpF = val (p + "Hp");
        hp[0].highpass (sr, hpF, chain::butterworthQ);
        hp[1].highpass (sr, hpF, chain::butterworthQ);
        const float gain = juce::Decibels::decibelsToGain (-48.0f * (1.0f - macro) + extraDb) * k;
        for (int i = 0; i < n; ++i)
        {
            float wl, wr;
            er.process (L[i], R[i], wl, wr);
            wl = hp[1].process (0, hp[0].process (0, wl));
            wr = hp[1].process (1, hp[0].process (1, wr));
            L[i] += wl * gain;
            R[i] += wr * gain;
        }
    };
    noiseLayer (erosionA, noiseHpA, "nA", mNoise, 0.0f);

    // --- notch (macro scales the cut)
    if (mNotch > 0.0f)
    {
        notch.bell (sr, val ("notchFreq"), val ("notchQ"), val ("notchGain") * mNotch * k);
        for (int i = 0; i < n; ++i)
        {
            L[i] = notch.process (0, L[i]);
            R[i] = notch.process (1, R[i]);
        }
    }

    // --- OTT and Punch (macro scales the amount)
    auto multiband = [&] (chain::MultibandDyn& dyn, const juce::String& prefix, float macro, float& fade, chain::Biquad* ap, Leveler& lev)
    {
        loadBands (dyn, prefix);
        // the macro is the amount, so the level offsets follow it (smoothed) instead of switching on
        lev.smooth += (macro - lev.smooth) * (1.0f - std::exp (-(float) n / (0.02f * (float) sr)));
        if (lev.smooth < 0.002f && macro <= 0.0f) lev.smooth = 0.0f;
        for (auto& b : dyn.band) { b.inDb *= lev.smooth; b.outDb *= lev.smooth; }
        dyn.masterOutDb *= lev.smooth;
        const bool engaged = lev.smooth > 0.0f;
        dyn.amount = val (prefix + "_amount") * macro * k;
        dyn.setCrossovers (val (prefix + "_xo1"), val (prefix + "_xo2"));
        dyn.update();
        ap[0].allpass (sr, val (prefix + "_xo1"), chain::butterworthQ);
        ap[1].allpass (sr, val (prefix + "_xo2"), chain::butterworthQ);
        faded (fade, engaged,
               [&] (float* l, float* r)
               {
                   // the module keeps the loudness: the band offsets and the expander would otherwise pull the level down by
                   // several dB, so a slow loudness match (input vs output energy) lifts it back.
                   double eIn = 0.0;
                   for (int i = 0; i < n; ++i) eIn += (double) l[i] * l[i] + (double) r[i] * r[i];
                   dyn.process (l, r, n);
                   double eOut = 0.0;
                   for (int i = 0; i < n; ++i) eOut += (double) l[i] * l[i] + (double) r[i] * r[i];
                   const double a = 1.0 - std::exp (-(double) n / (0.4 * sr));
                   lev.in += a * (eIn / n - lev.in);
                   lev.out += a * (eOut / n - lev.out);
                   const float target = lev.in > 1.0e-8 && lev.out > 1.0e-10
                                          ? juce::jlimit (0.5f, 2.8f, (float) std::sqrt (lev.in / lev.out)) : 1.0f;
                   const float step = (target - lev.makeup) / (float) n;
                   for (int i = 0; i < n; ++i) { lev.makeup += step; l[i] *= lev.makeup; r[i] *= lev.makeup; }
               },
               [&] { dyn.analyze (L, R, n); ap[0].reset(); ap[1].reset(); },     // keep the level detectors warm while it is off
               [&] (int i, float e)
               {
                   // the three bands add up to an allpass of the two crossovers; give the dry mix the same phase
                   float* dl = mixDry.getWritePointer (0);
                   float* dr = mixDry.getWritePointer (1);
                   const float a0 = ap[0].process (0, dl[i]), a1 = ap[1].process (0, a0);
                   const float b0 = ap[0].process (1, dr[i]), b1 = ap[1].process (1, b0);
                   dl[i] += (a1 - dl[i]) * e * alignDry;
                   dr[i] += (b1 - dr[i]) * e * alignDry;
               });
    };
    multiband (ott, "ott", mOtt, fadeOtt, dryApOtt, levOtt);
    multiband (punch, "pun", mPunch, fadePunch, dryApPun, levPun);

    noiseLayer (erosionB, noiseHpB, "nB", mMore, -7.0f);

    // --- limiter
    // mix: parallel blend with the raw input, before the limiter so the blend is limited too
    {
        const float mix = val ("mix");
        if (delta)                                  // Delta: only what the harmonics add, nothing else
        {
            std::copy (harmBuf.getReadPointer (0), harmBuf.getReadPointer (0) + n, L);
            std::copy (harmBuf.getReadPointer (1), harmBuf.getReadPointer (1) + n, R);
        }
        else if (mix < 0.9999f || lastMix < 0.9999f)
        {
            const float* mdL = mixDry.getReadPointer (0);
            const float* mdR = mixDry.getReadPointer (1);
            const float mixStep = (mix - lastMix) / (float) n;     // glide across the block, no zipper noise
            float m = lastMix;
            for (int i = 0; i < n; ++i)
            {
                m += mixStep;
                L[i] = mdL[i] + (L[i] - mdL[i]) * m;
                R[i] = mdR[i] + (R[i] - mdR[i]) * m;
            }
        }
        lastMix = mix;
    }

    limiter.process (L, R, n, val ("limCeil"), val ("limRel"));

    // Output level comes after the limiter, so it really raises or lowers the final signal (up to +6 dB past the ceiling).
    {
        const float outGain = juce::Decibels::decibelsToGain (val ("outGain"), -59.9f);
        buffer.applyGainRamp (0, n, lastOutGain, outGain);
        lastOutGain = outGain;
    }

    // Safety net on the very last stage. A NaN/inf would stay in the filter and reverb state and silence the plugin
    // for good (or reach the speakers as static), so scrub it, restart the DSP, and hard-limit the result to the most the
    // signal can legitimately reach: the 0 dB ceiling plus the +6 dB output fader.
    constexpr float hardMax = 2.01f;
    bool bad = false;
    for (int i = 0; i < n; ++i)
    {
        for (float* ch : { L, R })
        {
            const float v = ch[i];
            if (! (std::abs (v) <= hardMax))
            {
                if (! (std::abs (v) < 1.0e30f)) bad = true;      // false for NaN and inf
                ch[i] = bad ? 0.0f : juce::jlimit (-hardMax, hardMax, v);
            }
        }
    }
    if (bad)
    {
        buffer.clear();
        resetDsp();
    }

    // bypass: crossfade (10 ms) to the dry input, delayed by the same latency as the wet path
    const float target = val ("bypass") > 0.5f ? 1.0f : 0.0f;
    const float step = 1.0f / (0.01f * (float) sr);
    const int ringSize = (int) dryRing[0].size();
    const float* dryL = dryBuf.getReadPointer (0);
    const float* dryR = dryBuf.getReadPointer (1);
    for (int i = 0; i < n; ++i)
    {
        bypassMix += juce::jlimit (-step, step, target - bypassMix);
        dryRing[0][(size_t) dryPos] = dryL[i];
        dryRing[1][(size_t) dryPos] = dryR[i];
        dryPos = (dryPos + 1) % ringSize;                       // oldest entry = latency samples ago
        const float dl = dryRing[0][(size_t) dryPos], dr = dryRing[1][(size_t) dryPos];
        L[i] += (dl - L[i]) * bypassMix;
        R[i] += (dr - R[i]) * bypassMix;
    }

    // feed the editor: one scope column every few milliseconds, and the output peaks for the meters
    const int columnSamples = juce::jmax (1, (int) (sr * scopeColumnSeconds));
    float peakL = 0.0f, peakR = 0.0f;
    int writeIndex = scopeWrite.load (std::memory_order_relaxed);
    int sw = specWrite.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        scopeAccIn = juce::jmax (scopeAccIn, std::abs (dryL[i]), std::abs (dryR[i]));
        scopeAccOut = juce::jmax (scopeAccOut, std::abs (L[i]), std::abs (R[i]));
        specIn[(size_t) (sw % specRing)].store (0.5f * (dryL[i] + dryR[i]), std::memory_order_relaxed);
        specOut[(size_t) (sw % specRing)].store (0.5f * (L[i] + R[i]), std::memory_order_relaxed);
        sw = (sw + 1) % specRing;
        peakL = juce::jmax (peakL, std::abs (L[i]));
        peakR = juce::jmax (peakR, std::abs (R[i]));
        if (++scopeCount >= columnSamples)
        {
            scopeIn[(size_t) (writeIndex % scopeRing)].store (scopeAccIn, std::memory_order_relaxed);
            scopeOut[(size_t) (writeIndex % scopeRing)].store (scopeAccOut, std::memory_order_relaxed);
            ++writeIndex;
            scopeCount = 0;
            scopeAccIn = scopeAccOut = 0.0f;
        }
    }
    // Phone check goes after the feeds, so the meters, scope and spectrum still show the real signal. 10 ms crossfade, no click.
    {
        const float pTarget = phoneCheck.load (std::memory_order_relaxed) ? 1.0f : 0.0f;
        if (pTarget > 0.0f || phoneMix > 0.0f)
        {
            phoneHp1.highpass (sr, phoneCutoffHz, 0.5412);        // two Butterworth sections = 24 dB per octave
            phoneHp2.highpass (sr, phoneCutoffHz, 1.3066);
            phoneBell.bell (sr, 2200.0, 0.8, 3.0);
            phoneLp.lowpass (sr, juce::jmin (9000.0, sr * 0.45), chain::butterworthQ);
            const float pStep = 1.0f / (0.01f * (float) sr);
            for (int i = 0; i < n; ++i)
            {
                phoneMix += juce::jlimit (-pStep, pStep, pTarget - phoneMix);
                const float mono = 0.5f * (L[i] + R[i]);           // one speaker
                float y = phoneLp.process (0, phoneBell.process (0, phoneHp2.process (0, phoneHp1.process (0, mono))));
                y = std::tanh (y * 1.2f) / 1.2f;                    // a small speaker runs out of room
                L[i] += (y - L[i]) * phoneMix;
                R[i] += (y - R[i]) * phoneMix;
            }
        }
        else
        {
            phoneHp1.reset(); phoneHp2.reset(); phoneBell.reset(); phoneLp.reset();
        }
    }

    scopeWrite.store (writeIndex, std::memory_order_release);
    specWrite.store (sw, std::memory_order_release);
    for (int ch = 0; ch < 2; ++ch)
    {
        const float pk = ch == 0 ? peakL : peakR;
        float cur = meterPeak[ch].load();
        while (pk > cur && ! meterPeak[ch].compare_exchange_weak (cur, pk)) {}
    }
}

void ChainProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("uiWidth", editorWidth.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void ChainProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        auto state = juce::ValueTree::fromXml (*xml);
        if (state.isValid())
        {
            apvts.replaceState (state);
            if (state.hasProperty ("uiWidth"))
                editorWidth = juce::jlimit (430, 1720, (int) state.getProperty ("uiWidth"));
        }
    }
}

juce::AudioProcessorEditor* ChainProcessor::createEditor()
{
    return new ChainEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChainProcessor();
}
