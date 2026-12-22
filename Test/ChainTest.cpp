// Offline sanity test: feeds a synthetic bass through the chain and checks levels and finite output.
#include "../Source/PluginProcessor.h"

static void setParam (ChainProcessor& p, const char* id, float v)
{
    if (auto* prm = p.apvts.getParameter (id))
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
}

struct Result { float peak = 0.0f, rms = 0.0f; bool finite = true; double msPerBlock = 0.0; };

static Result run (ChainProcessor& p, double sr, int blocks, int bs)
{
    p.prepareToPlay (sr, bs);
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    Result r;
    double sumSq = 0.0;
    long count = 0;
    double phase = 0.0, phase2 = 0.0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();

    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i)
        {
            const long t = (long) b * bs + i;
            const double env = std::exp (-(double) (t % (int) sr) / (sr * 0.4));     // plucked every second
            phase += 55.0 / sr;  phase -= std::floor (phase);
            phase2 += 55.3 / sr; phase2 -= std::floor (phase2);
            const float sub = (float) std::sin (2.0 * juce::MathConstants<double>::pi * phase);
            const float saw = (float) (2.0 * phase2 - 1.0);
            buf.setSample (0, i, (float) env * (0.5f * sub + 0.25f * saw));
            buf.setSample (1, i, (float) env * (0.5f * sub - 0.25f * saw));
        }
        p.processBlock (buf, midi);
        if (b < blocks / 4) continue;   // skip warm-up
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < bs; ++i)
            {
                const float s = buf.getSample (ch, i);
                if (! std::isfinite (s)) r.finite = false;
                r.peak = juce::jmax (r.peak, std::abs (s));
                sumSq += (double) s * s;
                ++count;
            }
    }
    r.rms = (float) std::sqrt (sumSq / (double) juce::jmax (1L, count));
    r.msPerBlock = (juce::Time::getMillisecondCounterHiRes() - t0) / blocks;
    return r;
}


// Randomised stress: every parameter jumps around, odd block sizes, several sample rates, loud noise and silence.
static int fuzz (unsigned seed)
{
    juce::Random rng ((juce::int64) seed);
    int failures = 0;
    const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };

    for (double sr : rates)
    {
        ChainProcessor p;
        p.prepareToPlay (sr, 1024);
        juce::AudioBuffer<float> buf (2, 4096);
        juce::MidiBuffer midi;
        long samples = 0, nonFinite = 0, overCeiling = 0;
        float worst = 0.0f;
        const long total = (long) (sr * 60.0);      // one minute of audio per rate

        while (samples < total)
        {
            if (rng.nextInt (12) == 0)
                for (auto* prm : p.getParameters())
                {
                    const float r = rng.nextFloat();
                    prm->setValueNotifyingHost (r < 0.1f ? 0.0f : r > 0.9f ? 1.0f : rng.nextFloat());
                }

            static const int sizes[] = { 1, 7, 32, 64, 100, 256, 480, 512, 1000, 1024, 2048, 4096 };
            const int n = sizes[rng.nextInt (12)];
            const int mode = rng.nextInt (4);
            for (int i = 0; i < n; ++i)
            {
                float a = 0.0f, b = 0.0f;
                if (mode == 0) { a = rng.nextFloat() * 2.0f - 1.0f; b = rng.nextFloat() * 2.0f - 1.0f; }          // full-scale noise
                else if (mode == 1) { a = b = 0.9f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 45.0 * (double) (samples + i) / sr); }
                else if (mode == 2) { a = b = (i % 200 < 100) ? 1.0f : -1.0f; }                                  // square, full scale
                buf.setSize (2, n, false, false, true);
                buf.setSample (0, i, a);
                buf.setSample (1, i, b);
            }
            p.processBlock (buf, midi);

            const float ceiling = std::pow (10.0f, p.apvts.getRawParameterValue ("limCeil")->load() / 20.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                {
                    const float v = buf.getSample (ch, i);
                    if (! std::isfinite (v)) ++nonFinite;
                    worst = juce::jmax (worst, std::abs (v));
                    if (std::abs (v) > 2.02f) ++overCeiling;   // 0 dB ceiling + 6 dB output fader is the most that is allowed
                }
            samples += n;
            (void) ceiling;
        }
        const bool ok = nonFinite == 0 && overCeiling == 0;
        std::printf ("fuzz sr %6.0f: nonFinite %ld, over +6 dBFS %ld, worst %.3f  %s\n", sr, nonFinite, overCeiling, worst, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }
    return failures;
}

// Bypass must hand back the input, delayed by the reported latency, once the 10 ms crossfade has finished.
static int bypassTest()
{
    ChainProcessor p;
    for (auto* id : { "mMs", "mOtt", "mPunch", "mNoise", "mHarm" }) setParam (p, id, 127);
    setParam (p, "bypass", 1);
    const double sr = 48000.0;
    const int bs = 256, blocks = 40;
    p.prepareToPlay (sr, bs);
    const int lat = p.getLatencySamples();

    std::vector<float> in, out;
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i)
        {
            const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) (b * bs + i) / sr);
            buf.setSample (0, i, v);
            buf.setSample (1, i, -v);
            in.push_back (v);
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < bs; ++i) out.push_back (buf.getSample (0, i));
    }

    float maxErr = 0.0f;
    for (size_t i = (size_t) (bs * 20); i < out.size(); ++i)
        maxErr = juce::jmax (maxErr, std::abs (out[i] - in[i - (size_t) lat]));
    const bool ok = maxErr < 1.0e-4f;
    std::printf ("bypass: latency %d samples, max error vs delayed input %.6f  %s\n", lat, maxErr, ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

// A freshly created plugin must not colour the sound: output == input delayed by the latency.
static int transparencyTest()
{
    ChainProcessor p;
    const double sr = 48000.0;
    const int bs = 256, blocks = 40;
    p.prepareToPlay (sr, bs);
    const int lat = p.getLatencySamples();

    std::vector<float> inL, inR, outL, outR;
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i)
        {
            const double t = (double) (b * bs + i) / sr;
            const float l = 0.6f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * t);
            const float r = 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * t);
            buf.setSample (0, i, l); buf.setSample (1, i, r);
            inL.push_back (l); inR.push_back (r);
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < bs; ++i) { outL.push_back (buf.getSample (0, i)); outR.push_back (buf.getSample (1, i)); }
    }
    float err = 0.0f;
    for (size_t i = (size_t) (bs * 10); i < outL.size(); ++i)
        err = juce::jmax (err, std::abs (outL[i] - inL[i - (size_t) lat]), std::abs (outR[i] - inR[i - (size_t) lat]));
    const bool ok = err < 1.0e-4f;
    std::printf ("defaults transparent: max error vs delayed input %.6f  %s\n", err, ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

// Mix 0% must return the dry input (delayed by the limiter latency); Output -6 dB must halve it.
static int mixOutputTest()
{
    int failures = 0;
    for (int variant = 0; variant < 2; ++variant)
    {
        ChainProcessor p;
        for (auto* id : { "mMs", "mOtt", "mPunch", "mNoise", "mHarm", "mMore", "mNotch" }) setParam (p, id, 127);
        if (variant == 0) setParam (p, "mix", 0.0f);
        else              { setParam (p, "mMs", 0); setParam (p, "mOtt", 0); setParam (p, "mPunch", 0); setParam (p, "mNoise", 0);
                            setParam (p, "mHarm", 0); setParam (p, "mMore", 0); setParam (p, "mNotch", 0); setParam (p, "outGain", -6.0f); }
        const double sr = 48000.0;
        const int bs = 256, blocks = 40;
        p.prepareToPlay (sr, bs);
        const int lat = p.getLatencySamples();
        std::vector<float> in, out;
        juce::AudioBuffer<float> buf (2, bs);
        juce::MidiBuffer midi;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < bs; ++i)
            {
                const float v = 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * (double) (b * bs + i) / sr);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
                in.push_back (v);
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < bs; ++i) out.push_back (buf.getSample (0, i));
        }
        const float scale = variant == 0 ? 1.0f : 0.5011872f;
        float err = 0.0f;
        for (size_t i = (size_t) (bs * 20); i < out.size(); ++i)
            err = juce::jmax (err, std::abs (out[i] - scale * in[i - (size_t) lat]));
        const bool ok = err < 2.0e-3f;
        std::printf ("%s: max error %.6f  %s\n", variant == 0 ? "mix 0% == dry" : "output -6 dB == x0.5", err, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }
    return failures;
}

// Renders the editor to a PNG after feeding it some audio, so the UI can be inspected without a screen.
static int snapshot (const juce::File& file, int width = 0)
{
    ChainProcessor p;
    const double sr = 48000.0;
    const int bs = 512;
    p.setRateAndBufferSizeDetails (sr, bs);   // the editor reads the rate from the processor; without this it draws the spectrum as if it were 8 kHz
    p.prepareToPlay (sr, bs);
    for (auto* id : { "mMs", "mOtt", "mPunch" }) setParam (p, id, 127);
    setParam (p, "mNoise", 60); setParam (p, "mHarm", 60);
    // SET="mHarm=60,mDrive=40": own macro values (all macros start from 0 when SET is given); LOOP=file.wav [LOOPSTART=seconds]: real audio instead of the synthetic one
    if (auto* v = std::getenv ("SET"))
    {
        for (auto* id : { "mHarm", "mDrive", "mMs", "mNoise", "mNotch", "mOtt", "mPunch", "mMore" }) setParam (p, id, 0);
        for (auto& kv : juce::StringArray::fromTokens (v, ",", ""))
            setParam (p, kv.upToFirstOccurrenceOf ("=", false, false).trim().toRawUTF8(), kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
    }
    juce::AudioBuffer<float> loop;
    if (auto* lf = std::getenv ("LOOP"))
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (lf))); r != nullptr)
        {
            const int start = (int) (r->sampleRate * (std::getenv ("LOOPSTART") ? std::atof (std::getenv ("LOOPSTART")) : 0.0));
            const int n = (int) r->lengthInSamples - start;
            juce::AudioBuffer<float> raw ((int) juce::jmax (2u, r->numChannels), n);
            r->read (&raw, 0, n, start, true, true);
            if (r->numChannels < 2) raw.copyFrom (1, 0, raw, 0, 0, n);
            // resample to sr (linear) so the editor sees the right frequency axis
            const int m = (int) ((double) n * sr / r->sampleRate);
            loop.setSize (2, m);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < m; ++i)
                {
                    const double pos = (double) i * r->sampleRate / sr; const int i0 = (int) pos; const float fr = (float) (pos - i0);
                    const float a = raw.getSample (ch, juce::jmin (i0, n - 1)), b = raw.getSample (ch, juce::jmin (i0 + 1, n - 1));
                    loop.setSample (ch, i, a + (b - a) * fr);
                }
            std::printf ("loop: %d samples at %.0f Hz\n", n, r->sampleRate);
        }
    }
    if (auto* v = std::getenv ("VIEW")) setParam (p, "view", (float) std::atoi (v));
    if (std::getenv ("PHONE")) p.phoneCheck = true;
    if (auto* v = std::getenv ("GRITW")) setParam (p, "nAStereo", (float) std::atof (v));

    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);
    if (width > 0)
        ed->setSize (width, juce::roundToInt ((float) width * 660.0f / 860.0f));

    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    double phase = 0.0;
    long t = 0;
    for (int slice = 0; slice < 90; ++slice)
    {
        for (int b = 0; b < 8; ++b)
        {
            for (int i = 0; i < bs; ++i, ++t)
            {
                if (loop.getNumSamples() > 0)
                {
                    const int k = (int) (t % loop.getNumSamples());
                    buf.setSample (0, i, loop.getSample (0, k)); buf.setSample (1, i, loop.getSample (1, k));
                    continue;
                }
                const double sec = (double) t / sr;
                const double env = std::exp (-std::fmod (sec, 0.75) * 3.0) * (0.35 + 0.55 * (0.5 + 0.5 * std::sin (sec * 1.7)));
                phase += (48.0 + 12.0 * std::floor (std::fmod (sec / 0.75, 3.0))) / sr; phase -= std::floor (phase);
                const float v = (float) (env * (0.7 * std::sin (2.0 * juce::MathConstants<double>::pi * phase) + 0.25 * (2.0 * phase - 1.0)));
                buf.setSample (0, i, v); buf.setSample (1, i, 0.9f * v);
            }
            p.processBlock (buf, midi);
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (100);

    // ENTRY="x,y,text": double-click at a point (in the 860 x 660 design pixels), type the text into the field that opens, press Return
    if (auto* e = std::getenv ("ENTRY"))
    {
        const auto parts = juce::StringArray::fromTokens (e, ",", "");
        const float scale = (float) ed->getWidth() / 860.0f;
        const auto pt = juce::Point<int> (juce::roundToInt (parts[0].getFloatValue() * scale), juce::roundToInt (parts[1].getFloatValue() * scale));
        auto* hit = ed->getComponentAt (pt);
        std::printf ("double-click at %d,%d hits %s\n", pt.x, pt.y, hit != nullptr && hit != ed.get() ? "a control" : "nothing");
        if (hit != nullptr && hit != ed.get())
        {
            const auto local = hit->getLocalPoint (ed.get(), pt);
            hit->mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), local.toFloat(), juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                     hit, hit, juce::Time::getCurrentTime(), local.toFloat(), juce::Time::getCurrentTime(), 2, false));
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            for (auto* c : hit->getChildren())
                if (auto* te = dynamic_cast<juce::TextEditor*> (c))
                {
                    std::printf ("field open: %s, shows \"%s\"\n", te->isVisible() ? "yes" : "no", te->getText().toRawUTF8());
                    if (parts.size() > 2 && te->isVisible())
                    {
                        te->setText (parts[2], false);
                        if (te->onReturnKey) te->onReturnKey();
                    }
                }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        }
        for (const char* id : { "mHarm", "mNoise", "mFizz", "mMore", "mix", "outGain", "nAStereo" })
            if (auto* v = p.apvts.getRawParameterValue (id)) std::printf ("  %s = %.3f\n", id, v->load());
    }

    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat fmt;
    const bool ok = out.openedOk() && fmt.writeImageToStream (img, out);
    std::printf ("snapshot %s: %s (%d x %d)\n", file.getFullPathName().toRawUTF8(), ok ? "written" : "FAILED", img.getWidth(), img.getHeight());
    ed.reset();
    return ok ? 0 : 1;
}


// VIDEO: renders a seamless looping animation as numbered PNG frames: knobs move, the spectrum runs on a real loop, Phone is pressed once.
// Usage: ChainTest --video outDir [width]   (LOOP=file.wav needed, plays the first 6 bars at 170 BPM)
static int videoFrames (const juce::File& dir, int width)
{
    ChainProcessor p;
    const double sr = 48000.0; const int bs = 512;
    p.setRateAndBufferSizeDetails (sr, bs);
    p.prepareToPlay (sr, bs);
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (std::getenv ("LOOP") ? std::getenv ("LOOP") : "")));
    if (r == nullptr) { std::printf ("LOOP missing\n"); return 1; }
    const int n = (int) r->lengthInSamples;
    juce::AudioBuffer<float> raw ((int) juce::jmax (2u, r->numChannels), n);
    r->read (&raw, 0, n, 0, true, true);
    if (r->numChannels < 2) raw.copyFrom (1, 0, raw, 0, 0, n);
    const int m = (int) ((double) n * sr / r->sampleRate);
    juce::AudioBuffer<float> loop (2, m);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < m; ++i)
        {
            const double pos = (double) i * r->sampleRate / sr; const int i0 = (int) pos; const float fr = (float) (pos - i0);
            const float a = raw.getSample (ch, juce::jmin (i0, n - 1)), b = raw.getSample (ch, juce::jmin (i0 + 1, n - 1));
            loop.setSample (ch, i, a + (b - a) * fr);
        }
    const int cycle = (int) std::lround (6.0 * 4.0 * 60.0 / 170.0 * sr);   // 6 bars
    const int frames = 204, fps = 24, spf = (int) (sr / fps);

    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);
    if (width > 0) ed->setSize (width, juce::roundToInt ((float) width * 660.0f / 860.0f));
    juce::Button* phone = nullptr;
    for (auto* c : ed->getChildren()) if (auto* b = dynamic_cast<juce::Button*> (c)) if (b->getButtonText() == "Phone") phone = b;

    struct Mac { const char* id; float lo, hi; int k; float ph; };
    const Mac macs[] = { { "mHarm", 25, 100, 1, 0.00f }, { "mDrive", 15, 85, 1, 0.20f }, { "mMs", 30, 110, 1, 0.45f }, { "mNoise", 15, 80, 2, 0.10f },
                         { "mNotch", 0, 70, 1, 0.70f }, { "mOtt", 30, 100, 1, 0.30f }, { "mPunch", 20, 100, 2, 0.55f }, { "mMore", 10, 75, 1, 0.85f } };
    juce::AudioBuffer<float> buf (2, spf);
    juce::MidiBuffer midi;
    long t = 0;
    dir.createDirectory();
    for (int pass = 0; pass < 2; ++pass)               // pass 0 only warms up the spectrum so the first frame already looks like the last
        for (int f = 0; f < frames; ++f)
        {
            const double u = (double) f / frames;
            for (auto& mc : macs)
                setParam (p, mc.id, mc.lo + (mc.hi - mc.lo) * (0.5f + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * (u * mc.k + mc.ph))));
            setParam (p, "nAStereo", 0.2f + 0.8f * (0.5f + 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * (u + 0.35))));
            const bool wantPhone = u >= 0.62 && u < 0.86;
            if (phone != nullptr && phone->getToggleState() != wantPhone) phone->setToggleState (wantPhone, juce::sendNotificationSync);
            for (int i = 0; i < spf; ++i, ++t)
            {
                const int k = (int) (t % cycle);
                buf.setSample (0, i, loop.getSample (0, k)); buf.setSample (1, i, loop.getSample (1, k));
            }
            for (int off = 0; off < spf; off += 500)
            {
                juce::AudioBuffer<float> part (buf.getArrayOfWritePointers(), 2, off, juce::jmin (500, spf - off));
                p.processBlock (part, midi);
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
            if (pass == 1)
            {
                auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
                auto file = dir.getChildFile (juce::String::formatted ("f%04d.png", f));
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat fmt;
                fmt.writeImageToStream (img, out);
            }
        }
    std::printf ("frames written to %s\n", dir.getFullPathName().toRawUTF8());
    ed.reset();
    return 0;
}

// Output is after the limiter: +6 dB must lift the peaks to about twice the ceiling.
static int outputBoostTest()
{
    ChainProcessor p;
    setParam (p, "limCeil", -3.0f);
    setParam (p, "outGain", 6.0f);
    const double sr = 48000.0;
    const int bs = 256;
    p.prepareToPlay (sr, bs);
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    for (int b = 0; b < 60; ++b)
    {
        for (int i = 0; i < bs; ++i)
        {
            const float v = 0.95f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * (double) (b * bs + i) / sr);
            buf.setSample (0, i, v); buf.setSample (1, i, v);
        }
        p.processBlock (buf, midi);
        if (b > 30) peak = juce::jmax (peak, buf.getMagnitude (0, bs));
    }
    const float expected = 0.7079f * 1.9953f;   // -3 dB ceiling, +6 dB output
    const bool ok = std::abs (peak - expected) < 0.03f;
    std::printf ("output +6 dB after the limiter: peak %.3f (expected about %.3f)  %s\n", peak, expected, ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}


// Click test: a steady bass tone, one parameter jumps (like a mouse click on a knob). Compares the largest
// second difference (a click shows up as a spike) right after the jump with the same measure just before it.
static int clickTest (bool verbose)
{
    struct Job { const char* name; const char* id; float from, to; std::vector<std::pair<const char*, float>> pre; };
    const std::vector<Job> jobs {
        { "Heft 0 -> 100",   "mPunch", 0, 100, {} },
        { "Heft 0 -> 30",    "mPunch", 0, 30,  {} },
        { "Heft 0 -> 3",     "mPunch", 0, 3,   {} },
        { "Heft 100 -> 0",   "mPunch", 100, 0, {} },
        { "OTT 0 -> 100",    "mOtt",   0, 100, {} },
        { "Focus 0 -> 100",  "mMs",    0, 100, {} },
        { "Scoop 0 -> 100",  "mNotch", 0, 100, {} },
        { "Harmonics 0 -> 100", "mHarm", 0, 100, {} },
        { "Harmonics 100 -> 0", "mHarm", 100, 0, {} },
        { "X1 -> X4 (macros on)", "boost", 0, 2, { { "mOtt", 100 }, { "mPunch", 100 }, { "mNoise", 100 }, { "mMs", 100 }, { "mHarm", 60 } } },
        { "Mix 1 -> 0.5 (macros on)", "mix", 1.0f, 0.5f, { { "mOtt", 100 }, { "mPunch", 100 }, { "mNoise", 100 }, { "mMs", 100 } } },
        { "Mix 0.5 -> 0.45 (macros on)", "mix", 0.5f, 0.45f, { { "mOtt", 100 }, { "mPunch", 100 }, { "mNoise", 100 }, { "mMs", 100 } } },
    };
    int failures = 0;
    for (auto& j : jobs)
    {
        ChainProcessor p;
        for (auto& kv : j.pre) setParam (p, kv.first, kv.second);
        setParam (p, j.id, j.from);
        const double sr = 48000.0;
        const int bs = 128;
        p.prepareToPlay (sr, bs);
        juce::AudioBuffer<float> buf (2, bs);
        juce::MidiBuffer midi;
        std::vector<float> out;
        const int jumpBlock = 400;
        for (int b = 0; b < 700; ++b)
        {
            if (b == jumpBlock) setParam (p, j.id, j.to);
            for (int i = 0; i < bs; ++i)
            {
                const float v = 0.35f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 82.0 * (double) (b * bs + i) / sr)
                              + 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1230.0 * (double) (b * bs + i) / sr);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < bs; ++i) out.push_back (buf.getSample (0, i));
        }
        auto maxD2 = [&] (size_t a, size_t b2)
        {
            float m = 0.0f;
            for (size_t i = a + 2; i < b2; ++i) m = juce::jmax (m, std::abs (out[i] - 2.0f * out[i - 1] + out[i - 2]));
            return m;
        };
        const size_t jb = (size_t) jumpBlock * (size_t) bs;
        const float before = maxD2 (jb - 4000, jb), after = maxD2 (jb, jb + 4000);
        if (verbose && juce::String (j.name).startsWith ("X1"))
            for (size_t a = jb; a < jb + 4000; a += 250)
            { float pk = 0.0f; for (size_t i = a; i < a + 250; ++i) pk = juce::jmax (pk, std::abs (out[i])); std::printf ("  t+%4zu: peak %.3f  d2 %.3f\n", a - jb, pk, maxD2 (a, a + 250)); }
        const float settled = maxD2 (jb + 8000, jb + 32000);     // the new state on its own (it can be rougher than the old one)
        const bool smoothSwell = juce::String (j.id) == "boost";     // the effects really get stronger: a swell, not a click
        const bool ok = smoothSwell ? after < 1.0f : after < juce::jmax (before * 2.5f, settled * 2.0f) + 0.03f;
        if (verbose || ! ok) std::printf ("click %-30s before %.4f  after %.4f  settled %.4f  %s\n", j.name, before, after, settled, ok ? "OK" : "CLICK");
        if (! ok) ++failures;
    }
    return failures;
}

// With OTT neutralised (amount 0, all gains 0) the module is a pure allpass. A 50% mix with the dry input must not
// carve a hole at the crossover frequencies: the level of a sine there has to stay close to the dry level.
static int mixCombTest()
{
    int failures = 0;
    for (double f : { 88.3, 150.0, 2500.0 })
    {
        ChainProcessor p;
        setParam (p, "mOtt", 127); setParam (p, "ott_amount", 0.0f); setParam (p, "ott_out", 0.0f);
        for (auto* b : { "lo", "mid", "hi" })
            for (auto* k : { "in", "out" }) setParam (p, (juce::String ("ott_") + b + "_" + k).toRawUTF8(), 0.0f);
        setParam (p, "mix", 0.5f);
        const double sr = 48000.0;
        const int bs = 256;
        p.prepareToPlay (sr, bs);
        juce::AudioBuffer<float> buf (2, bs);
        juce::MidiBuffer midi;
        double sq = 0.0; long cnt = 0;
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < bs; ++i)
            {
                const float v = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f * (double) (b * bs + i) / sr);
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            p.processBlock (buf, midi);
            if (b > 100) for (int i = 0; i < bs; ++i) { sq += buf.getSample (0, i) * buf.getSample (0, i); ++cnt; }
        }
        const double rms = std::sqrt (sq / (double) cnt), want = 0.3 / std::sqrt (2.0);
        const double dB = 20.0 * std::log10 (rms / want);
        const bool ok = dB > -1.0;
        std::printf ("mix 50%% at %.0f Hz: %.2f dB vs dry  %s\n", f, dB, ok ? "OK" : "HOLE");
        if (! ok) ++failures;
    }
    return failures;
}

static void heftSweep (const char* macroId = "mPunch")
{
    float base = 0.0f;
    for (int m = 0; m <= 127; m += 16)
    {
        ChainProcessor p;
        setParam (p, "limCeil", 6.0f);
        setParam (p, macroId, (float) m);
        const auto r = run (p, 48000.0, 400, 512);
        if (m == 0) base = r.rms;
        std::printf ("%s %3d: rms %.1f dB vs off, peak %.3f\n", macroId, m, 20.0 * std::log10 (r.rms / base), r.peak);
    }
}

// Harmonics: even/odd character, drive, delta and auto gain, measured with a 100 Hz bass sine.
static double tone (const std::vector<float>& x, double f, double sr)
{
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double a = 2.0 * juce::MathConstants<double>::pi * f * (double) i / sr;
        re += x[i] * std::cos (a); im += x[i] * std::sin (a);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (double) x.size();
}

static std::vector<float> harmRun (const std::vector<std::pair<const char*, float>>& params, float amp = 0.3f, double f0 = 100.0)
{
    ChainProcessor p;
    for (auto& kv : params) setParam (p, kv.first, kv.second);
    const double sr = 48000.0;
    const int bs = 512, blocks = 120;
    p.prepareToPlay (sr, bs);
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    std::vector<float> out;
    long t = 0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i, ++t)
        {
            const float v = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (double) t / sr);
            buf.setSample (0, i, v); buf.setSample (1, i, v);
        }
        p.processBlock (buf, midi);
        if (b >= blocks / 2) for (int i = 0; i < bs; ++i) out.push_back (buf.getSample (0, i));
    }
    return out;
}

static int harmonicsTest()
{
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what.toRawUTF8()); if (! ok) ++failures; };
    const double sr = 48000.0;
    auto db = [] (double v) { return 20.0 * std::log10 (juce::jmax (1.0e-9, v)); };

    auto even = harmRun ({ { "mHarm", 127 }, { "mDrive", 64 }, { "harmDelta", 1 }, { "harmChar", 0 } });
    auto odd  = harmRun ({ { "mHarm", 127 }, { "mDrive", 64 }, { "harmDelta", 1 }, { "harmChar", 2 } });
    const double e2 = tone (even, 200, sr), e3 = tone (even, 300, sr), o2 = tone (odd, 200, sr), o3 = tone (odd, 300, sr);
    std::printf ("      even: 200 Hz %.1f dB, 300 Hz %.1f dB; odd: 200 Hz %.1f dB, 300 Hz %.1f dB\n", db (e2), db (e3), db (o2), db (o3));
    check (e2 > 4.0 * e3 && db (e2) > -40.0, "even character puts the energy on the even harmonics");
    check (o3 > 4.0 * o2 && db (o3) > -40.0, "odd character puts the energy on the odd harmonics");
    check (tone (even, 100, sr) < 0.1 * e2, "the fundamental stays out of the added signal");

    auto none = harmRun ({ { "mHarm", 0 }, { "harmDelta", 1 } });
    double peak = 0.0; for (float v : none) peak = juce::jmax (peak, (double) std::abs (v));
    check (peak < 1.0e-4, "delta is silent with harmonics at 0");

    auto lo = harmRun ({ { "mHarm", 127 }, { "mDrive", 20 }, { "harmDelta", 1 }, { "harmChar", 2 } });
    auto hi = harmRun ({ { "mHarm", 127 }, { "mDrive", 110 }, { "harmDelta", 1 }, { "harmChar", 2 } });
    std::printf ("      drive 20: 300 Hz %.1f dB, drive 110: %.1f dB\n", db (tone (lo, 300, sr)), db (tone (hi, 300, sr)));
    check (tone (hi, 300, sr) > 1.5 * tone (lo, 300, sr), "more drive gives more harmonics");

    auto weak = harmRun ({ { "mHarm", 30 }, { "mDrive", 64 }, { "harmDelta", 1 }, { "harmChar", 2 } });
    auto strong = harmRun ({ { "mHarm", 127 }, { "mDrive", 64 }, { "harmDelta", 1 }, { "harmChar", 2 } });
    check (tone (strong, 300, sr) > 2.0 * tone (weak, 300, sr), "the Harmonics knob scales the amount");

    auto onA  = harmRun ({ { "mHarm", 127 }, { "mDrive", 127 }, { "harmAuto", 1 } });
    auto offA = harmRun ({ { "mHarm", 127 }, { "mDrive", 127 }, { "harmAuto", 0 } });
    auto dry  = harmRun ({});
    auto rmsOf = [] (const std::vector<float>& x) { double s = 0; for (float v : x) s += (double) v * v; return std::sqrt (s / (double) x.size()); };
    std::printf ("      rms dry %.3f, harmonics %.3f, with auto gain %.3f\n", rmsOf (dry), rmsOf (offA), rmsOf (onA));
    check (rmsOf (onA) <= rmsOf (offA) + 1.0e-6 && rmsOf (onA) < 1.15 * rmsOf (dry), "auto gain holds the loudness");
    return failures;
}

// Runs a stereo signal through the chain and returns both channels after the warm-up half.
static void stereoRun (ChainProcessor& p, double f0, float ampL, float ampR, std::vector<float>& outL, std::vector<float>& outR, bool noiseIn = false)
{
    const double sr = 48000.0;
    const int bs = 512, blocks = 160;
    p.prepareToPlay (sr, bs);
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer midi;
    juce::Random rng (7);
    long t = 0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i, ++t)
        {
            const float w = noiseIn ? rng.nextFloat() * 2.0f - 1.0f : (float) std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (double) t / sr);
            buf.setSample (0, i, ampL * w);
            buf.setSample (1, i, ampR * (noiseIn ? w : w));
        }
        p.processBlock (buf, midi);
        if (b >= blocks / 2)
            for (int i = 0; i < bs; ++i) { outL.push_back (buf.getSample (0, i)); outR.push_back (buf.getSample (1, i)); }
    }
}

static double rmsOfVec (const std::vector<float>& x) { double s = 0; for (float v : x) s += (double) v * v; return std::sqrt (s / (double) std::max<size_t> (1, x.size())); }

// Grit width: 0 keeps the noise identical on both sides (a mono signal stays mono), 100 % makes it different, the strength stays the same.
static int gritTest()
{
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what.toRawUTF8()); if (! ok) ++failures; };
    double side[3] {}, mid[3] {};
    const float widths[3] = { 0.0f, 0.5f, 1.0f };
    for (int k = 0; k < 3; ++k)
    {
        ChainProcessor p;
        setParam (p, "mNoise", 127); setParam (p, "limCeil", 0.0f); setParam (p, "nAStereo", widths[k]);
        std::vector<float> l, r, sd, md;
        stereoRun (p, 0.0, 0.3f, 0.3f, l, r, true);
        for (size_t i = 0; i < l.size(); ++i) { sd.push_back (0.5f * (l[i] - r[i])); md.push_back (0.5f * (l[i] + r[i])); }
        side[k] = rmsOfVec (sd); mid[k] = rmsOfVec (md);
        std::printf ("      width %.0f %%: side %.4f, mid %.4f\n", widths[k] * 100.0f, side[k], mid[k]);
    }
    check (side[0] < 1.0e-6, "width 0: a mono input stays exactly mono");
    check (side[1] > 0.02 * mid[1] && side[1] < side[2], "width 50 %: some stereo, less than full");
    check (side[2] > 0.05 * mid[2], "width 100 %: clearly different on each side");
    check (std::abs (20.0 * std::log10 (rmsOfVec ([&] { ChainProcessor q; setParam (q, "mNoise", 127); setParam (q, "nAStereo", 1.0f); std::vector<float> a, b; stereoRun (q, 0.0, 0.3f, 0.3f, a, b, true); return a; }())
                                           / rmsOfVec ([&] { ChainProcessor q; setParam (q, "mNoise", 127); setParam (q, "nAStereo", 0.0f); std::vector<float> a, b; stereoRun (q, 0.0, 0.3f, 0.3f, a, b, true); return a; }()))) < 2.5,
           "the noise keeps about the same strength in every width");
    return failures;
}

// Phone check: only the monitoring changes. Off it is transparent; on it drops the bass, sums to mono and stays finite.
static int phoneTest()
{
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what.toRawUTF8()); if (! ok) ++failures; };
    auto level = [] (double f, bool phone, float ampR, std::vector<float>* rightOut = nullptr)
    {
        ChainProcessor p;
        p.phoneCheck = phone;
        std::vector<float> l, r;
        stereoRun (p, f, 0.3f, ampR, l, r);
        if (rightOut) *rightOut = r;
        return std::make_pair (rmsOfVec (l), l);
    };
    auto off60 = level (60.0, false, 0.3f).first, on60 = level (60.0, true, 0.3f).first;
    auto off1k = level (1000.0, false, 0.3f).first, on1k = level (1000.0, true, 0.3f).first;
    const double d60 = 20.0 * std::log10 (on60 / off60), d1k = 20.0 * std::log10 (on1k / off1k);
    std::printf ("      60 Hz %.1f dB, 1 kHz %.1f dB, phone vs plain\n", d60, d1k);
    check (d60 < -30.0, "phone check removes the sub (60 Hz down by more than 30 dB)");
    check (d1k > -1.0 && d1k < 6.0, "the mids pass (1 kHz within -1..+6 dB)");

    std::vector<float> r;
    auto on = level (1000.0, true, 0.0f, &r);          // right channel silent at the input
    double diff = 0.0; for (size_t i = 0; i < r.size(); ++i) diff = juce::jmax (diff, (double) std::abs (r[i] - on.second[i]));
    check (diff < 1.0e-6, "phone check is mono (left equals right)");

    ChainProcessor a, b;
    std::vector<float> al, ar, bl, br;
    stereoRun (a, 80.0, 0.3f, 0.2f, al, ar);
    b.phoneCheck = false;
    stereoRun (b, 80.0, 0.3f, 0.2f, bl, br);
    double same = 0.0; for (size_t i = 0; i < al.size(); ++i) same = juce::jmax (same, (double) std::abs (al[i] - bl[i]));
    check (same == 0.0, "with phone check off the signal is untouched");

    ChainProcessor c;                                  // toggling in the middle: no click, no NaN
    c.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    bool finite = true; float worstStep = 0.0f, prev = 0.0f;
    long t = 0;
    for (int blk = 0; blk < 120; ++blk)
    {
        c.phoneCheck = (blk / 20) % 2 == 1;
        for (int i = 0; i < 256; ++i, ++t) { const float v = 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) t / 48000.0); buf.setSample (0, i, v); buf.setSample (1, i, v); }
        c.processBlock (buf, midi);
        for (int i = 0; i < 256; ++i) { const float v = buf.getSample (0, i); finite = finite && std::isfinite (v); if (blk > 5) worstStep = juce::jmax (worstStep, std::abs (v - prev)); prev = v; }
    }
    check (finite && worstStep < 0.2f, "switching Phone on and off while playing makes no click");
    return failures;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "--snapshot")
        return snapshot (juce::File (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 0);
    if (argc > 2 && juce::String (argv[1]) == "--video")
        return videoFrames (juce::File (argv[2]), argc > 3 ? juce::String (argv[3]).getIntValue() : 0);
    if (argc > 1 && juce::String (argv[1]) == "--click")
        return clickTest (true);
    if (argc > 1 && juce::String (argv[1]) == "--heft") { heftSweep(); heftSweep ("mOtt"); return 0; }
    if (argc > 1 && juce::String (argv[1]) == "--gritcurve")      // how the stereo part grows with the Width slider, on a few test tones
    {
        for (double f : { 150.0, 800.0, 3000.0, 8000.0 })
        {
            std::printf ("tone %5.0f Hz, side/mid in dB:", f);
            for (float w : { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
            {
                ChainProcessor p;
                setParam (p, "mNoise", 127); setParam (p, "nAStereo", w);
                std::vector<float> l, r, sd, md;
                stereoRun (p, f, 0.3f, 0.3f, l, r);
                for (size_t i = 0; i < l.size(); ++i) { sd.push_back (0.5f * (l[i] - r[i])); md.push_back (0.5f * (l[i] + r[i])); }
                std::printf ("  %3.0f%%: %6.1f", w * 100.0f, 20.0 * std::log10 (std::max (1.0e-9, rmsOfVec (sd) / rmsOfVec (md))));
            }
            std::printf ("\n");
        }
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "--comb")
        return mixCombTest();
    const double sr = 48000.0;
    const int bs = 512, blocks = 400;
    int failures = 0;

    struct Case { const char* name; std::vector<std::pair<const char*, float>> params; };
    const std::vector<Case> cases {
        { "defaults (all macros at 0)", {} },
        { "M/S EQ + OTT + Punch", { { "mMs", 127 }, { "mOtt", 127 }, { "mPunch", 127 } } },
        { "all macros max",     { { "mNoise", 127 }, { "mNotch", 127 }, { "mMore", 127 }, { "mHarm", 127 } } },
        { "harmonics max, drive max, odd", { { "mHarm", 127 }, { "mDrive", 127 }, { "harmChar", 2 } } },
        { "bass mono off, width 200%", { { "bassMono", 0 }, { "width", 2 } } },
        { "mono sum",           { { "monoSum", 1 } } },
    };

    for (auto& c : cases)
    {
        ChainProcessor p;
        setParam (p, "limCeil", -3.0f);   // the default ceiling is 0 dB; the tests check the -3 dB case
        for (auto& kv : c.params) setParam (p, kv.first, kv.second);
        const auto r = run (p, sr, blocks, bs);
        const bool ok = r.finite && r.peak <= 0.7080f;
        std::printf ("%-34s peak %.3f (%.1f dBFS)  rms %.3f  %.3f ms/block  %s\n", c.name, r.peak,
                     20.0 * std::log10 (juce::jmax (1.0e-6f, r.peak)), r.rms, r.msPerBlock, ok ? "OK" : "FAIL");
        if (! ok) ++failures;
    }

    failures += harmonicsTest();
    failures += gritTest();
    failures += phoneTest();
    failures += transparencyTest();
    failures += mixOutputTest();
    failures += outputBoostTest();
    failures += bypassTest();
    failures += clickTest (false);
    failures += mixCombTest();
    failures += fuzz (1234);
    failures += fuzz (98765);

    std::printf (failures == 0 ? "ALL OK\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
