#pragma once
#include <juce_dsp/juce_dsp.h>
#include <cmath>

// Small allocation-free DSP building blocks for the bass chain.
namespace chain
{
constexpr double butterworthQ = 0.70710678118;

// RBJ biquad, two independent channel states, coefficients set without allocation.
struct Biquad
{
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1[2] { 0.0f, 0.0f }, z2[2] { 0.0f, 0.0f };

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }

    float process (int ch, float x)
    {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }

    void lowpass (double sr, double f, double q)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        set ((1 - cs) / 2, 1 - cs, (1 - cs) / 2, 1 + alpha, -2 * cs, 1 - alpha);
    }
    void highpass (double sr, double f, double q)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        set ((1 + cs) / 2, -(1 + cs), (1 + cs) / 2, 1 + alpha, -2 * cs, 1 - alpha);
    }
    void allpass (double sr, double f, double q)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        set (1 - alpha, -2 * cs, 1 + alpha, 1 + alpha, -2 * cs, 1 - alpha);
    }
    void bandpass (double sr, double f, double q)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        set (alpha, 0.0, -alpha, 1 + alpha, -2 * cs, 1 - alpha);
    }
    void bell (double sr, double f, double q, double gainDb)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        const double A = std::pow (10.0, gainDb / 40.0);
        set (1 + alpha * A, -2 * cs, 1 - alpha * A, 1 + alpha / A, -2 * cs, 1 - alpha / A);
    }
    void highShelf (double sr, double f, double q, double gainDb)
    {
        double cs, alpha; prep (sr, f, q, cs, alpha);
        const double A = std::pow (10.0, gainDb / 40.0);
        const double beta = 2.0 * std::sqrt (A) * alpha;
        set (A * ((A + 1) + (A - 1) * cs + beta),
             -2 * A * ((A - 1) + (A + 1) * cs),
             A * ((A + 1) + (A - 1) * cs - beta),
             (A + 1) - (A - 1) * cs + beta,
             2 * ((A - 1) - (A + 1) * cs),
             (A + 1) - (A - 1) * cs - beta);
    }

private:
    static void prep (double sr, double f, double q, double& cs, double& alpha)
    {
        f = juce::jlimit (10.0, sr * 0.49, f);
        const double w0 = juce::MathConstants<double>::twoPi * f / sr;
        cs = std::cos (w0);
        alpha = std::sin (w0) / (2.0 * juce::jmax (0.05, q));
    }
    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2)
    {
        const double inv = 1.0 / na0;
        b0 = (float) (nb0 * inv); b1 = (float) (nb1 * inv); b2 = (float) (nb2 * inv);
        a1 = (float) (na1 * inv); a2 = (float) (na2 * inv);
    }
};

// Linkwitz-Riley 4th order lowpass/highpass (two cascaded Butterworth biquads)
struct LR4
{
    Biquad a, b;
    void lowpass (double sr, double f)  { a.lowpass (sr, f, butterworthQ);  b.lowpass (sr, f, butterworthQ); }
    void highpass (double sr, double f) { a.highpass (sr, f, butterworthQ); b.highpass (sr, f, butterworthQ); }
    float process (int ch, float x) { return b.process (ch, a.process (ch, x)); }
    void reset() { a.reset(); b.reset(); }
};

// Three-band split, phase-aligned (the low band is passed through an allpass at the upper crossover)
struct Crossover3
{
    LR4 lp1, hp1, lp2, hp2, apLp, apHp;

    void setup (double sr, double f1, double f2)
    {
        lp1.lowpass (sr, f1);  hp1.highpass (sr, f1);
        lp2.lowpass (sr, f2);  hp2.highpass (sr, f2);
        apLp.lowpass (sr, f2); apHp.highpass (sr, f2);
    }
    void reset() { lp1.reset(); hp1.reset(); lp2.reset(); hp2.reset(); apLp.reset(); apHp.reset(); }

    void process (int ch, float x, float& lo, float& mid, float& hi)
    {
        const float l = lp1.process (ch, x);
        const float r = hp1.process (ch, x);
        mid = lp2.process (ch, r);
        hi  = hp2.process (ch, r);
        lo  = apLp.process (ch, l) + apHp.process (ch, l);
    }
};

struct BandSettings
{
    float inDb = 0.0f, outDb = 0.0f;
    float belowThr = -80.0f, belowRatio = 1.0f;
    float aboveThr = 0.0f, aboveRatio = 1.0f;
    float attackMs = 10.0f, releaseMs = 100.0f;
};

// Three-band dynamics with downward ("above") and upward ("below") processing per band.
// Ratios use the "1:R" convention: above the threshold the slope is 1/R (R < 1 expands).
struct MultibandDyn
{
    Crossover3 xo;
    BandSettings band[3];   // 0 = low, 1 = mid, 2 = high
    float masterOutDb = 0.0f, timeScale = 1.0f, amount = 1.0f;
    float kneeDb = 6.0f;
    // With a split switched off its neighbouring bands merge: no high split -> the mid band reaches the top,
    // no low split -> the mid band reaches the bottom (as in Ableton's Multiband Dynamics).
    bool lowSplitOn = true, highSplitOn = true;
    double sr = 44100.0;

    void prepare (double sampleRate) { sr = sampleRate; amtCoef = 1.0f - std::exp (-1.0f / (0.01f * (float) sr)); reset(); }
    void reset() { xo.reset(); for (auto& e : env) e = 0.0f; amtCur = 0.0f; }
    void setCrossovers (double f1, double f2) { xo.setup (sr, f1, f2); }

    void update()
    {
        for (int k = 0; k < 3; ++k)
        {
            inLin[k] = std::pow (10.0f, band[k].inDb / 20.0f);
            outLin[k] = std::pow (10.0f, band[k].outDb / 20.0f);
            attCoef[k] = coef (band[k].attackMs * timeScale);
            relCoef[k] = coef (band[k].releaseMs * timeScale);
        }
        masterLin = std::pow (10.0f, masterOutDb / 20.0f);
    }

    // Follows the signal (crossover and level detectors) without touching it, so the detectors are already
    // settled when the module is switched on instead of starting from silence (which would boost hard).
    void analyze (const float* L, const float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            float b[3][2];
            xo.process (0, L[i], b[0][0], b[1][0], b[2][0]);
            xo.process (1, R[i], b[0][1], b[1][1], b[2][1]);
            if (! highSplitOn) { b[1][0] += b[2][0]; b[1][1] += b[2][1]; b[2][0] = b[2][1] = 0.0f; }
            if (! lowSplitOn)  { b[1][0] += b[0][0]; b[1][1] += b[0][1]; b[0][0] = b[0][1] = 0.0f; }
            for (int k = 0; k < 3; ++k)
            {
                if ((k == 2 && ! highSplitOn) || (k == 0 && ! lowSplitOn))
                    continue;
                const float l = b[k][0] * inLin[k], r = b[k][1] * inLin[k];
                const float p = 0.5f * (l * l + r * r);
                env[k] += (p > env[k] ? attCoef[k] : relCoef[k]) * (p - env[k]);
            }
            amtCur += amtCoef * (amount - amtCur);
        }
    }

    void process (float* L, float* R, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            amtCur += amtCoef * (amount - amtCur);     // the macro can jump; the amount follows it smoothly
            float b[3][2];
            xo.process (0, L[i], b[0][0], b[1][0], b[2][0]);
            xo.process (1, R[i], b[0][1], b[1][1], b[2][1]);

            if (! highSplitOn) { b[1][0] += b[2][0]; b[1][1] += b[2][1]; b[2][0] = b[2][1] = 0.0f; }
            if (! lowSplitOn)  { b[1][0] += b[0][0]; b[1][1] += b[0][1]; b[0][0] = b[0][1] = 0.0f; }

            float outL = 0.0f, outR = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                if ((k == 2 && ! highSplitOn) || (k == 0 && ! lowSplitOn))
                    continue;   // this band no longer exists

                const float l = b[k][0] * inLin[k], r = b[k][1] * inLin[k];
                const float p = 0.5f * (l * l + r * r);
                env[k] += (p > env[k] ? attCoef[k] : relCoef[k]) * (p - env[k]);
                const float lvl = 10.0f * std::log10 (env[k] + 1.0e-12f);

                const auto& s = band[k];
                float g = softKnee (lvl - s.aboveThr, 1.0f / s.aboveRatio - 1.0f, kneeDb)
                        + softKnee (s.belowThr - lvl, 1.0f - 1.0f / s.belowRatio, kneeDb);
                g = juce::jlimit (-60.0f, 30.0f, g * amtCur);

                const float gain = std::pow (10.0f, g / 20.0f) * outLin[k];
                outL += l * gain;
                outR += r * gain;
            }
            L[i] = outL * masterLin;
            R[i] = outR * masterLin;
        }
    }

private:
    // gain change in dB for a level `x` dB past the threshold, with a quadratic knee of width `w`
    static float softKnee (float x, float slope, float w)
    {
        if (2.0f * x < -w) return 0.0f;
        if (2.0f * std::abs (x) <= w) return slope * (x + 0.5f * w) * (x + 0.5f * w) / (2.0f * w);
        return slope * x;
    }

    float coef (float ms) const { return 1.0f - std::exp (-1.0f / (juce::jmax (0.01f, ms) * 0.001f * (float) sr)); }

    float env[3] { 0.0f, 0.0f, 0.0f };
    float inLin[3] { 1, 1, 1 }, outLin[3] { 1, 1, 1 }, attCoef[3] { 0.1f, 0.1f, 0.1f }, relCoef[3] { 0.01f, 0.01f, 0.01f };
    float masterLin = 1.0f;
    float amtCur = 0.0f, amtCoef = 0.002f;
};

// Erosion-style effect: a short delay modulated by band-limited noise.
struct Erosion
{
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& b : buf) b.assign ((size_t) size, 0.0f);
        write = 0;
        bp.reset();
    }

    // stereo: 0 = the same noise in both channels (mono), 1 = independent noise per channel (wide); in between they are partly correlated
    void setup (double freq, double width, double amountValue, float stereo)
    {
        bp.bandpass (sr, freq, width);
        depth = (float) (amountValue / 200.0 * 24.0);
        corr = 1.0f - juce::jlimit (0.0f, 1.0f, stereo);
        fresh = std::sqrt (juce::jmax (0.0f, 1.0f - corr * corr));
    }

    void process (float inL, float inR, float& outL, float& outR)
    {
        const float nL = rng.nextFloat() * 2.0f - 1.0f;
        // the right noise keeps the same strength, only its likeness to the left one changes
        const float nR = fresh <= 0.0f ? nL : corr * nL + fresh * (rng.nextFloat() * 2.0f - 1.0f);
        const float mL = bp.process (0, nL) * 2.0f * depth;
        const float mR = bp.process (1, nR) * 2.0f * depth;

        buf[0][(size_t) write] = inL;
        buf[1][(size_t) write] = inR;
        outL = read (0, 28.0f + mL);
        outR = read (1, 28.0f + mR);
        write = (write + 1) % size;
    }

private:
    float read (int ch, float delay) const
    {
        if (! (delay == delay)) delay = 28.0f;   // NaN guard
        delay = juce::jlimit (1.0f, (float) size - 3.0f, delay);
        float rp = (float) write - delay;
        if (rp < 0.0f) rp += (float) size;
        // rp can round up to exactly `size`, so wrap the index instead of trusting it
        const int base = (int) rp;
        const int r0 = base % size, r1 = (r0 + 1) % size;
        const float fr = rp - (float) base;
        return buf[ch][(size_t) r0] + fr * (buf[ch][(size_t) r1] - buf[ch][(size_t) r0]);
    }

    static constexpr int size = 1024;
    std::vector<float> buf[2];
    int write = 0;
    double sr = 44100.0;
    Biquad bp;
    juce::Random rng;
    float depth = 12.0f;
    float corr = 1.0f, fresh = 0.0f;
};

// Brickwall limiter with lookahead: a sliding minimum of the required gain, release smoothing and a box
// filter over the lookahead window guarantee the output never exceeds the ceiling.
struct LookaheadLimiter
{
    void prepare (double sampleRate, double lookaheadMs)
    {
        sr = sampleRate;
        n = juce::jmax (1, (int) std::lround (sampleRate * lookaheadMs * 0.001));
        const size_t len = (size_t) n + 1;
        for (auto& d : delayed) d.assign (len, 0.0f);
        req.assign (len, 1.0f);
        smooth.assign (len, 1.0f);
        pos = 0;
        sum = (double) len;
        prevSmooth = 1.0f;
    }

    int latency() const { return n; }

    void process (float* L, float* R, int count, float ceilingDb, float releaseMs)
    {
        const float ceiling = std::pow (10.0f, ceilingDb / 20.0f);
        const float relCoef = 1.0f - std::exp (-1.0f / (juce::jmax (1.0f, releaseMs) * 0.001f * (float) sr));
        const int len = n + 1;

        for (int i = 0; i < count; ++i)
        {
            const float peak = juce::jmax (std::abs (L[i]), std::abs (R[i]));
            req[(size_t) pos] = peak > ceiling ? ceiling / peak : 1.0f;
            delayed[0][(size_t) pos] = L[i];
            delayed[1][(size_t) pos] = R[i];

            float m = 1.0f;
            for (int k = 0; k < len; ++k) m = juce::jmin (m, req[(size_t) k]);

            const float s = juce::jmin (m, prevSmooth + (1.0f - prevSmooth) * relCoef);
            prevSmooth = s;

            sum += (double) s - (double) smooth[(size_t) pos];
            smooth[(size_t) pos] = s;
            if (pos == 0)   // re-sum once per ring cycle so rounding error cannot accumulate
            {
                sum = 0.0;
                for (int k = 0; k < len; ++k) sum += smooth[(size_t) k];
            }

            const int oldest = (pos + 1) % len;        // the sample written n samples ago
            const float g = (float) (sum / (double) len);
            L[i] = delayed[0][(size_t) oldest] * g;
            R[i] = delayed[1][(size_t) oldest] * g;
            pos = oldest;
        }
    }

private:
    double sr = 44100.0;
    int n = 144, pos = 0;
    std::vector<float> delayed[2], req, smooth;
    double sum = 0.0;
    float prevSmooth = 1.0f;
};
}
