#include "PluginEditor.h"
#include <BinaryData.h>

namespace
{
const auto cBg       = juce::Colour (0xff111111);   // site background, also the scope
const auto cHeader   = juce::Colour (0xff1a1a1a);   // grey bar; the window behind the tiles stays black
const auto cTile     = juce::Colour (0xff1a1a1a);
const auto cTileEdge = juce::Colour (0xff2c2c2c);
const auto cPanel    = juce::Colour (0xff1a1a1a);
const auto cAccent   = juce::Colour (0xffffe066);
const auto cText     = juce::Colour (0xfff3f3ef);
const auto cDim      = juce::Colour (0xff8d8d87);
const auto cOrange   = juce::Colour (0xffffe066);
const auto cLineBtn  = juce::Colour (0xff4a4a4a);   // outline of the inactive buttons

constexpr int W = 860, H = 660;
constexpr int headerH = 38;

// Instrument Sans (SIL OFL, licence in Resources/Fonts), embedded so it renders the same on every machine.
juce::Typeface::Ptr typeface (bool bold)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansRegular_ttf, (size_t) BinaryData::InstrumentSansRegular_ttfSize);
    static const auto heavy   = juce::Typeface::createSystemTypefaceFor (BinaryData::InstrumentSansBold_ttf, (size_t) BinaryData::InstrumentSansBold_ttfSize);
    return bold ? heavy : regular;
}

juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (typeface (bold)).withHeight (size));
}

// Piecewise-linear lookup, clamped at both ends.
float interpolate (const float* xs, const float* ys, int n, float x)
{
    if (x <= xs[0]) return ys[0];
    for (int i = 1; i < n; ++i)
        if (x <= xs[i])
            return ys[i - 1] + (ys[i] - ys[i - 1]) * (x - xs[i - 1]) / (xs[i] - xs[i - 1]);
    return ys[n - 1];
}

float toDb (float amp) { return 20.0f * std::log10 (juce::jmax (amp, 1.0e-6f)); }

// Scope amplitude axis: 0 at the centre line, 1 at the outer edge (0 dBFS).
float scopePos (float amp)
{
    static const float db[]  = { -60.0f, -36.0f, -24.0f, -18.0f, -12.0f, -6.0f, 0.0f };
    static const float pos[] = { 0.0f, 0.07f, 0.12f, 0.167f, 0.34f, 0.594f, 1.0f };
    return interpolate (db, pos, 7, toDb (amp));
}

// Meter axis: 0 at the top (0 dBFS), 1 at the bottom (-inf).
float meterFrac (float dB)
{
    static const float db[]   = { -80.0f, -50.0f, -40.0f, -30.0f, -20.0f, -15.0f, -10.0f, -6.0f, -3.0f, 0.0f };
    static const float frac[] = { 1.0f, 0.9f, 0.7887f, 0.621f, 0.419f, 0.3194f, 0.2145f, 0.129f, 0.0645f, 0.0f };
    return interpolate (db, frac, 10, dB);
}

// Line icons for the centre of the macro knobs. Coordinates are in a -1..1 box; `u` scales it to pixels.
void drawMacroIcon (juce::Graphics& g, int index, juce::Point<float> c, float u, juce::Colour colour)
{
    // optical centring per icon, in icon units (+x right, +y down)
    static const juce::Point<float> nudge[8] = { { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, -0.10f }, { 0.0f, 0.0f },
                                                 { 0.0f, -0.18f }, { 0.0f, 0.0f }, { 0.0f, -0.14f }, { 0.0f, 0.0f } };
    if (index >= 0 && index < 8)
        c += nudge[index] * u;

    auto P = [&] (float x, float y) { return juce::Point<float> (c.x + x * u, c.y + y * u); };
    juce::Path p;
    auto line = [&] (float x1, float y1, float x2, float y2) { p.startNewSubPath (P (x1, y1)); p.lineTo (P (x2, y2)); };
    auto circle = [&] (float cx, float cy, float r) { p.addEllipse (P (cx - r, cy - r).x, P (cx - r, cy - r).y, 2.0f * r * u, 2.0f * r * u); };

    switch (index)
    {
        case 0:   // Harmonics: a slow wave with faster ones stacked above it
        {
            auto wave = [&] (float y0, float amp, float cycles)
            {
                p.startNewSubPath (P (-0.9f, y0));
                for (int i = 1; i <= 40; ++i)
                    p.lineTo (P (-0.9f + 1.8f * (float) i / 40.0f, y0 + amp * std::sin (6.2832f * cycles * (float) i / 40.0f)));
            };
            wave (0.42f, 0.36f, 1.0f); wave (-0.42f, 0.2f, 3.0f);
            break;
        }
        case 1:   // Drive: a soft-clipped wave
        {
            p.startNewSubPath (P (-0.9f, 0.0f));
            for (int i = 1; i <= 40; ++i)
            {
                const float t = (float) i / 40.0f;
                p.lineTo (P (-0.9f + 1.8f * t, 0.8f * std::tanh (2.6f * std::sin (6.2832f * 1.0f * t))));
            }
            break;
        }
        case 2:   // Focus: crosshair
            circle (0.0f, 0.0f, 0.42f);
            line (-0.9f, 0.0f, -0.42f, 0.0f); line (0.42f, 0.0f, 0.9f, 0.0f);
            line (0.0f, -0.9f, 0.0f, -0.42f); line (0.0f, 0.42f, 0.0f, 0.9f);
            break;
        case 3:   // Grit: jagged, noisy waveform
        {
            const float ys[] = { 0.0f, -0.45f, 0.35f, -0.8f, 0.6f, -0.25f, 0.85f, -0.55f, 0.3f, -0.7f, 0.4f, -0.2f, 0.0f };
            p.startNewSubPath (P (-0.9f, ys[0]));
            for (int i = 1; i < 13; ++i) p.lineTo (P (-0.9f + 0.15f * (float) i, ys[i]));
            break;
        }
        case 4:   // Scoop: an EQ curve with a dip
            p.startNewSubPath (P (-0.9f, -0.25f));
            p.cubicTo (P (-0.3f, -0.25f), P (-0.35f, 0.7f), P (0.0f, 0.7f));
            p.cubicTo (P (0.35f, 0.7f), P (0.3f, -0.25f), P (0.9f, -0.25f));
            break;
        case 5:   // OTT: squeezed waveform between two chevrons
            p.startNewSubPath (P (-0.4f, -0.78f)); p.lineTo (P (0.0f, -0.4f)); p.lineTo (P (0.4f, -0.78f));
            p.startNewSubPath (P (-0.4f, 0.78f));  p.lineTo (P (0.0f, 0.4f));  p.lineTo (P (0.4f, 0.78f));
            p.startNewSubPath (P (-0.9f, 0.0f));
            for (int i = 1; i <= 24; ++i)
                p.lineTo (P (-0.9f + 1.8f * (float) i / 24.0f, 0.16f * std::sin ((float) i * 0.9f)));
            break;
        case 6:   // Heft: a weight with a handle
            p.startNewSubPath (P (-0.34f, -0.22f));
            p.cubicTo (P (-0.34f, -0.9f), P (0.34f, -0.9f), P (0.34f, -0.22f));
            p.startNewSubPath (P (-0.78f, 0.78f)); p.lineTo (P (-0.56f, -0.22f)); p.lineTo (P (0.56f, -0.22f));
            p.lineTo (P (0.78f, 0.78f)); p.closeSubPath();
            break;
        case 7:   // Fizz: rising bubbles
            circle (-0.38f, 0.38f, 0.28f); circle (0.28f, 0.08f, 0.2f);
            circle (-0.12f, -0.5f, 0.14f); circle (0.52f, -0.5f, 0.1f);
            break;
        default: return;
    }
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (juce::jmax (1.8f, u * 0.14f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}

// ---------------------------------------------------------------------------

class ArkLook : public juce::LookAndFeel_V4
{
public:
    ArkLook()
    {
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff0d0e11));
        setColour (juce::BubbleComponent::outlineColourId, juce::Colour (0xff4a4a4e));
        setColour (juce::TooltipWindow::textColourId, juce::Colours::white);
        setDefaultSansSerifTypeface (typeface (false));
    }

    juce::Font getSliderPopupFont (juce::Slider&) override { return font (14.0f, true); }
    int getSliderThumbRadius (juce::Slider&) override { return 7; }   // half the fader handle, keeps it inside the track

    // Arc knob: grey track, coloured value arc, white pointer dot and an optional line icon in the dark face.
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);
        const int icon = (int) s.getProperties().getWithDefault ("icon", -1);
        const auto b = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto c = b.getCentre();
        const float R = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 2.0f;
        const float stroke = juce::jmax (3.0f, R * 0.07f);
        const float arcR = R - stroke * 0.5f;
        const float angle = startAngle + pos * (endAngle - startAngle);

        // face
        const float faceR = arcR - stroke * 1.4f;
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (c.x - faceR, c.y - faceR + 2.0f, faceR * 2.0f, faceR * 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2e2e30), c.x, c.y - faceR, juce::Colour (0xff19191a), c.x, c.y + faceR, false));
        g.fillEllipse (c.x - faceR, c.y - faceR, faceR * 2.0f, faceR * 2.0f);
        g.setColour (juce::Colour (0xff3a3a3c));
        g.drawEllipse (c.x - faceR, c.y - faceR, faceR * 2.0f, faceR * 2.0f, 1.0f);

        // arcs
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colour (0xff3a3a3c));
        g.strokePath (track, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (pos > 0.002f)
        {
            value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);
            g.setColour (colour);
            g.strokePath (value, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
        {
            g.setColour (colour);
            g.fillEllipse (c.x + std::sin (startAngle) * arcR - stroke * 0.5f, c.y - std::cos (startAngle) * arcR - stroke * 0.5f, stroke, stroke);
        }

        // pointer dot just inside the ring
        const float dr = arcR - stroke * 1.9f, dotR = R < 16.0f ? 1.5f : juce::jmax (2.5f, R * 0.04f);   // smaller dot on the small corner knob
        g.setColour (juce::Colours::white);
        g.fillEllipse (c.x + std::sin (angle) * dr - dotR, c.y - std::cos (angle) * dr - dotR, dotR * 2.0f, dotR * 2.0f);

        if (icon >= 0)
            drawMacroIcon (g, icon, c, faceR * 0.46f, colour);
    }

    // Thin level fader: slim track filled up to a pill-shaped handle, with a tick at 0 dB.
    // small, thin resize grip in the bottom-right corner
    void drawCornerResizer (juce::Graphics& g, int w, int h, bool over, bool dragging) override
    {
        g.setColour (cDim.withAlpha (over || dragging ? 1.0f : 0.7f));
        for (int i = 1; i <= 3; ++i)
        {
            const float o = (float) i * 3.0f;
            g.drawLine ((float) w - 1.0f, (float) h - o, (float) w - o, (float) h - 1.0f, 1.0f);
        }
    }

    void drawLinearSlider (juce::Graphics& g, int, int y, int, int h, float pos, float, float,
                           const juce::Slider::SliderStyle, juce::Slider& s) override
    {
        if (s.isHorizontal())      // small width slider in a tile: thin track, coloured up to a round handle
        {
            const auto b = s.getLocalBounds().toFloat();
            const float cy = b.getCentreY();
            const juce::Rectangle<float> track (b.getX() + 6.0f, cy - 2.0f, b.getWidth() - 12.0f, 4.0f);
            g.setColour (juce::Colour (0xff0e0e0f));
            g.fillRoundedRectangle (track, 2.0f);
            g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
            g.fillRoundedRectangle (track.withRight (juce::jlimit (track.getX(), track.getRight(), pos)), 2.0f);
            g.setColour (juce::Colour (0xffe6e6e8));
            g.fillEllipse (pos - 5.0f, cy - 5.0f, 10.0f, 10.0f);
            return;
        }
        const auto lb = s.getLocalBounds().toFloat();
        const float cx = lb.getCentreX();
        const juce::Rectangle<float> track (cx - 3.0f, lb.getY(), 6.0f, lb.getHeight());

        g.setColour (juce::Colour (0xff0e0e0f));
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (cAccent);
        g.fillRoundedRectangle (track.withTop (juce::jlimit ((float) y, (float) (y + h), pos)), 3.0f);

        // unity tick, just left of the track
        const float zero = (float) y + (1.0f - (float) s.valueToProportionOfLength (0.0)) * (float) h;
        g.setColour (juce::Colour (0xff6a6a6d));
        g.fillRect (track.getX() - 9.0f, zero - 0.75f, 6.0f, 1.5f);

        // handle
        const juce::Rectangle<float> handle (cx - 11.0f, pos - 7.0f, 22.0f, 14.0f);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (handle.translated (0.0f, 1.5f), 5.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe6e6e8), 0.0f, handle.getY(), juce::Colour (0xffa8a8ac), 0.0f, handle.getBottom(), false));
        g.fillRoundedRectangle (handle, 5.0f);
        g.setColour (juce::Colour (0xff6a6a6e));
        g.fillRect (handle.getX() + 5.0f, handle.getCentreY() - 2.0f, handle.getWidth() - 10.0f, 1.0f);
        g.fillRect (handle.getX() + 5.0f, handle.getCentreY() + 1.0f, handle.getWidth() - 10.0f, 1.0f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const auto r = b.getLocalBounds().toFloat();
        const bool on = b.getToggleState();
        const auto box = r.reduced (0.5f);
        if (on)
        {
            g.setColour (cOrange);
            g.fillRoundedRectangle (box, 4.0f);
        }
        else
        {
            g.setColour (over ? cDim : cLineBtn);              // thin outline like the site's outlined buttons
            g.drawRoundedRectangle (box, 4.0f, 1.0f);
        }
        g.setColour (on ? juce::Colours::black : cText);
        g.setFont (font (13.0f, true));
        g.drawText (b.getButtonText(), r.toNearestInt(), juce::Justification::centred);
    }
};

// ---------------------------------------------------------------------------

// Scrolling waveform of the output (bright) over the input (pale), on a dB-style amplitude axis.
class ScopeView : public juce::Component, private juce::Timer
{
public:
    explicit ScopeView (ChainProcessor& p) : proc (p)
    {
        lastRead = proc.scopeWrite.load (std::memory_order_acquire);
        startTimerHz (30);
    }

    void resized() override
    {
        const int n = juce::jmax (2, getWidth());
        inHist.assign ((size_t) n, 0.0f);
        outHist.assign ((size_t) n, 0.0f);
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (cBg);
        g.fillRoundedRectangle (b, 4.0f);

        const float cy = b.getCentreY();
        const float half = b.getHeight() * 0.5f - 14.0f;
        const float left = 38.0f, right = b.getWidth() - 6.0f;

        // grid + labels (upper half 0..-18 dB, lower half mirrored)
        const float labelDb[] = { 0.0f, -6.0f, -12.0f, -18.0f };
        g.setFont (font (11.0f));
        for (int side = -1; side <= 1; side += 2)
            for (float db : labelDb)
            {
                const float y = cy + (float) side * half * scopePos (std::pow (10.0f, db / 20.0f));
                g.setColour (juce::Colour (0xff1f1f20));
                g.drawHorizontalLine ((int) y, left, right);
                g.setColour (juce::Colour (0xff8a8a8c));
                g.drawText (db == 0.0f ? "0" : juce::String ((int) db), 4, (int) y - 7, 30, 14, juce::Justification::centredRight);
            }
        g.setColour (juce::Colour (0xff8a8a8c));
        g.drawText ("[dB]", 4, (int) (cy - half) + 6, 30, 14, juce::Justification::centredRight);
        g.drawText (juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")), 4, (int) cy - 7, 30, 14, juce::Justification::centredRight);

        // no fade at the start (left); toward the newest end (right) the colour eases out over the last 45%
        auto fadeGradient = [] (juce::Colour colour, float x0, float x1)
        {
            juce::ColourGradient grad (colour, x0, 0.0f, colour.withAlpha (0.0f), x1, 0.0f, false);
            for (int k = 1; k < 12; ++k)
            {
                const float t = 0.55f + 0.45f * (float) k / 12.0f, u = (float) k / 12.0f;
                const float smooth = u * u * (3.0f - 2.0f * u);
                grad.addColour ((double) t, colour.withMultipliedAlpha (1.0f - smooth));
            }
            return grad;
        };

        // waveforms
        auto fillWave = [&] (const std::vector<float>& hist, juce::Colour colour)
        {
            const int n = (int) hist.size();
            const float x0 = left, dx = (right - left) / (float) (n - 1);
            juce::Path path;
            path.startNewSubPath (x0, cy);
            for (int i = 0; i < n; ++i)
                path.lineTo (x0 + dx * (float) i, cy - half * scopePos (hist[(size_t) i]));
            for (int i = n - 1; i >= 0; --i)
                path.lineTo (x0 + dx * (float) i, cy + half * scopePos (hist[(size_t) i]));
            path.closeSubPath();

            const auto grad = fadeGradient (colour, x0, right);
            g.setGradientFill (grad);
            g.fillPath (path);
        };
        fillWave (inHist, cAccent.withAlpha (0.28f).interpolatedWith (juce::Colours::white, 0.12f));
        fillWave (outHist, cAccent);

        g.setGradientFill (fadeGradient (juce::Colour (0xffd8e2ea).withAlpha (0.9f), left, right));   // the zero line fades like the waveform
        g.fillRect (left, (float) (int) cy, right - left, 1.0f);
    }

private:
    void timerCallback() override
    {
        const int write = proc.scopeWrite.load (std::memory_order_acquire);
        int fresh = write - lastRead;
        if (fresh <= 0) return;
        if (fresh > ChainProcessor::scopeRing / 2)       // the UI fell far behind: jump ahead
        {
            lastRead = write - 64;
            fresh = 64;
        }

        const int n = (int) outHist.size();
        const int shift = juce::jmin (fresh, n);
        std::memmove (inHist.data(), inHist.data() + shift, sizeof (float) * (size_t) (n - shift));
        std::memmove (outHist.data(), outHist.data() + shift, sizeof (float) * (size_t) (n - shift));
        for (int k = 0; k < shift; ++k)
        {
            const size_t idx = (size_t) ((lastRead + fresh - shift + k) % ChainProcessor::scopeRing);
            inHist[(size_t) (n - shift + k)]  = proc.scopeIn[idx].load (std::memory_order_relaxed);
            outHist[(size_t) (n - shift + k)] = proc.scopeOut[idx].load (std::memory_order_relaxed);
        }
        lastRead = write;
        repaint();
    }

    ChainProcessor& proc;
    std::vector<float> inHist, outHist;
    int lastRead = 0;
};

// Spectrum of the input (pale) and the output (bright) on a log frequency axis.
class SpectrumView : public juce::Component, private juce::Timer
{
public:
    explicit SpectrumView (ChainProcessor& p) : proc (p), fft (order), window ((size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false)
    {
        for (auto* d : { &dbIn, &dbOut }) d->assign ((size_t) fftSize / 2, floorDb);
        startTimerHz (30);
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (cBg);
        g.fillRoundedRectangle (b, 4.0f);

        const float left = 38.0f, right = b.getWidth() - 8.0f, top = 28.0f, bottom = b.getHeight() - 22.0f;
        const double sr = juce::jmax (8000.0, proc.getSampleRate());
        auto xOf = [&] (double f) { return left + (right - left) * (float) (std::log (f / fLo) / std::log (fHi / fLo)); };
        auto yOf = [&] (float db) { return bottom - (bottom - top) * juce::jlimit (0.0f, 1.0f, (db - floorDb) / (ceilDb - floorDb)); };

        g.setFont (font (11.0f));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            const float x = xOf (f);
            g.setColour (juce::Colour (0xff1f1f20));
            g.fillRect (x - 0.5f, top, 1.0f, bottom - top);
            g.setColour (cDim);
            const juce::String t = f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f);
            g.drawText (t, juce::Rectangle<float> (x - 20.0f, bottom + 4.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centred);
        }
        for (float db = ceilDb; db >= floorDb + 1.0f; db -= 20.0f)
        {
            const float y = yOf (db);
            g.setColour (juce::Colour (0xff1f1f20));
            g.drawHorizontalLine ((int) y, left, right);
            g.setColour (cDim);
            g.drawText (juce::String ((int) db), 0, (int) y - 7, 34, 14, juce::Justification::centredRight);
        }

        auto draw = [&] (const std::vector<float>& d, juce::Colour fill, bool outline)
        {
            juce::Path path;
            const int cols = juce::jmax (2, (int) (right - left));
            const double binHz = sr / (double) fftSize;
            bool started = false;
            for (int px = 0; px < cols; ++px)
            {
                const double f0 = fLo * std::pow (fHi / fLo, (double) px / cols), f1 = fLo * std::pow (fHi / fLo, (double) (px + 1) / cols);
                if (f0 > sr * 0.5) break;
                float v;
                const double p0 = f0 / binHz, p1 = f1 / binHz;
                if (p1 - p0 < 1.0)       // fewer than one bin per pixel: interpolate
                {
                    const double pc = 0.5 * (p0 + p1);
                    const int i0 = juce::jlimit (0, fftSize / 2 - 2, (int) pc);
                    const float fr = (float) (pc - i0);
                    v = d[(size_t) i0] + fr * (d[(size_t) i0 + 1] - d[(size_t) i0]);
                }
                else
                {
                    v = floorDb;
                    for (int i = juce::jmax (1, (int) p0); i <= juce::jmin (fftSize / 2 - 1, (int) p1); ++i) v = juce::jmax (v, d[(size_t) i]);
                }
                const float x = left + (float) px, y = yOf (v);
                if (! started) { path.startNewSubPath (x, bottom); path.lineTo (x, y); started = true; }
                else path.lineTo (x, y);
            }
            if (! started) return;
            juce::Path line (path);
            path.lineTo (path.getCurrentPosition().x, bottom);
            path.closeSubPath();
            g.setColour (fill);
            g.fillPath (path);
            if (outline) { g.setColour (cAccent); g.strokePath (line, juce::PathStrokeType (1.4f)); }
        };
        draw (dbIn, cAccent.withAlpha (0.22f).interpolatedWith (juce::Colours::white, 0.12f), false);
        draw (dbOut, cAccent.withAlpha (0.30f), true);

        // Phone check: the part of the spectrum a small phone speaker does not play is dimmed and hatched
        if (proc.phoneCheck.load (std::memory_order_relaxed))
        {
            const float xc = xOf (ChainProcessor::phoneCutoffHz);
            const juce::Rectangle<float> zone (left, top, xc - left, bottom - top);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillRect (zone);
            {
                juce::Graphics::ScopedSaveState keep (g);
                g.reduceClipRegion (zone.toNearestInt());
                g.setColour (cDim.withAlpha (0.2f));
                for (float x = zone.getX() - zone.getHeight(); x < zone.getRight(); x += 9.0f)
                    g.drawLine (x, bottom, x + zone.getHeight(), top, 1.0f);
            }
            g.setColour (cAccent.withAlpha (0.8f));
            g.fillRect (xc - 0.5f, top, 1.0f, bottom - top);
            g.setFont (font (11.0f, true));
            g.setColour (cText.withAlpha (0.85f));
            g.drawText ("a phone can't play this", juce::Rectangle<float> (left, top + 30.0f, xc - left, 14.0f).toNearestInt(), juce::Justification::centred);
            g.setColour (cAccent);
            g.drawText ("a phone plays this", juce::Rectangle<float> (xc + 8.0f, top + 30.0f, 130.0f, 14.0f).toNearestInt(), juce::Justification::centredLeft);
        }

        // Harmonics display: the strongest low note of the input is taken as the fundamental; its multiples are marked on the output.
        // Even harmonics (2, 4, 6...) are orange, odd ones (3, 5, 7...) are teal, the fundamental is white.
        if (f0 > 0.0 && ! dbOut.empty())
        {
            const double binHz = sr / (double) fftSize;
            g.setFont (font (11.0f, true));
            float lastLabel = -100.0f;
            for (int n = 1; n <= 12; ++n)
            {
                const double f = f0 * n;
                if (f > 19000.0 || f > sr * 0.45) break;
                const float x = xOf (f);
                const int bin = juce::jlimit (1, fftSize / 2 - 2, (int) std::lround (f / binHz));
                const float lvl = juce::jmax (dbOut[(size_t) bin - 1], dbOut[(size_t) bin], dbOut[(size_t) bin + 1]);
                const auto col = n == 1 ? cText : (n % 2 == 0 ? juce::Colour (0xffe8903a) : juce::Colour (0xff5ee0c1));
                g.setColour (col.withAlpha (0.35f));
                g.fillRect (x - 0.5f, top + 14.0f, 1.0f, juce::jmax (0.0f, yOf (lvl) - top - 14.0f));
                g.setColour (col);
                g.fillEllipse (x - 3.0f, yOf (lvl) - 3.0f, 6.0f, 6.0f);
                if (x - lastLabel >= 15.0f)         // numbers that would overlap are left out
                {
                    g.drawText (juce::String (n), juce::Rectangle<float> (x - 10.0f, top - 1.0f, 20.0f, 14.0f).toNearestInt(), juce::Justification::centred);
                    lastLabel = x;
                }
            }
        }
    }

private:
    static constexpr int order = 13, fftSize = 1 << order;
    static constexpr float floorDb = -90.0f, ceilDb = 0.0f;
    static constexpr double fLo = 20.0, fHi = 20000.0;

    void analyse (const std::array<std::atomic<float>, ChainProcessor::specRing>& ring, int end, std::vector<float>& smoothed)
    {
        std::vector<float> data ((size_t) fftSize * 2, 0.0f);
        for (int i = 0; i < fftSize; ++i)
            data[(size_t) i] = ring[(size_t) (((end - fftSize + i) % ChainProcessor::specRing + ChainProcessor::specRing) % ChainProcessor::specRing)].load (std::memory_order_relaxed);
        window.multiplyWithWindowingTable (data.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (data.data());
        const double binHz = juce::jmax (8000.0, proc.getSampleRate()) / (double) fftSize;
        for (int i = 1; i < fftSize / 2; ++i)
        {
            const float amp = data[(size_t) i] * 4.0f / (float) fftSize;                      // a full-scale sine reads about 0 dB
            float db = 20.0f * std::log10 (juce::jmax (amp, 1.0e-7f));
            db += 3.0f * (float) std::log2 (juce::jmax (20.0, (double) i * binHz) / 1000.0);   // mild tilt so the highs stay visible
            auto& s = smoothed[(size_t) i];
            s += (db - s) * (db > s ? 0.5f : 0.12f);
        }
    }

    // the fundamental: the strongest peak of the input between 28 and 300 Hz; it only changes when another peak is clearly stronger
    void findFundamental()
    {
        const double binHz = juce::jmax (8000.0, proc.getSampleRate()) / (double) fftSize;
        const int lo = juce::jmax (2, (int) std::ceil (28.0 / binHz)), hi = (int) std::floor (300.0 / binHz);
        int best = -1;
        for (int i = lo; i <= hi; ++i)
            if (dbIn[(size_t) i] > dbIn[(size_t) i - 1] && dbIn[(size_t) i] >= dbIn[(size_t) i + 1] && (best < 0 || dbIn[(size_t) i] > dbIn[(size_t) best])) best = i;
        const bool peak = best >= 0;
        if (! peak) { if (++quiet > 20) f0 = 0.0; return; }
        const float lvl = dbIn[(size_t) best];
        if (! peak || lvl < -62.0f) { if (++quiet > 20) f0 = 0.0; return; }        // no clear note: no markers
        quiet = 0;
        const float a = dbIn[(size_t) best - 1], c = dbIn[(size_t) best + 1];
        const double off = (a - c) / juce::jmax (0.01f, 2.0f * (a - 2.0f * lvl + c));         // parabolic interpolation of the peak
        const double cand = ((double) best + juce::jlimit (-0.5, 0.5, off)) * binHz;
        if (f0 <= 0.0) { f0 = cand; return; }
        const int cur = juce::jlimit (lo, hi, (int) std::lround (f0 / binHz));
        if (std::abs (cand - f0) < binHz * 1.5) f0 += (cand - f0) * 0.3;
        else if (lvl > dbIn[(size_t) cur] + 6.0f) f0 = cand;
    }

    void timerCallback() override
    {
        if (! isVisible()) return;
        const int end = proc.specWrite.load (std::memory_order_acquire);
        analyse (proc.specIn, end, dbIn);
        analyse (proc.specOut, end, dbOut);
        findFundamental();
        repaint();
    }

    double f0 = 0.0;
    int quiet = 0;

    ChainProcessor& proc;
    juce::dsp::FFT fft;
    juce::dsp::WindowingFunction<float> window;
    std::vector<float> dbIn, dbOut;
};

// Two text tabs without outline (grey, white when active) for switching between Scope and Spectrum.
class ViewTabs : public juce::Component
{
public:
    explicit ViewTabs (juce::RangedAudioParameter& p)
        : att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override { att.setValueAsCompleteGesture (e.x < getWidth() * 3 / 5 ? 0.0f : 1.0f); }
    void paint (juce::Graphics& g) override
    {
        static const char* labels[2] = { "Spectrum", "Scope" };
        g.setFont (font (13.0f, true));
        const int w0 = getWidth() * 3 / 5;
        for (int i = 0; i < 2; ++i)
        {
            g.setColour (i == index ? juce::Colours::white : cDim.withAlpha (0.75f));
            g.drawText (labels[i], i == 0 ? juce::Rectangle<int> (0, 0, w0, getHeight()) : juce::Rectangle<int> (w0, 0, getWidth() - w0, getHeight()),
                        juce::Justification::centred);
        }
    }
private:
    int index = 0;
    juce::ParameterAttachment att;
};

// Stereo peak meter with a hold line, a dB scale and a peak read-out (click to reset the read-out).
class MeterView : public juce::Component, private juce::Timer
{
public:
    explicit MeterView (ChainProcessor& p) : proc (p) { startTimerHz (30); }

    static constexpr int barTop = 52, barH = 396;

    juce::Rectangle<int> barArea (int ch) const { return { 34 + ch * 20, barTop, 16, barH }; }
    int scaleBottom() const { return barTop + barH; }

    void mouseDown (const juce::MouseEvent&) override { maxPeakDb = -100.0f; repaint(); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (maxPeakDb > 0.0f ? juce::Colour (0xffe0475a) : cText);   // red once the signal goes past 0 dBFS
        g.setFont (font (16.0f, true));
        g.drawText (maxPeakDb > -90.0f ? juce::String (maxPeakDb, 1) : juce::String ("-inf"),
                    0, 18, getWidth(), 24, juce::Justification::centred);

        // scale
        static const int marks[] = { 0, -3, -6, -10, -15, -20, -30, -40, -50 };
        g.setFont (font (11.0f));
        for (int m : marks)
        {
            const float y = (float) barTop + (float) barH * meterFrac ((float) m);
            g.setColour (cDim);
            g.drawText (juce::String (m), 0, (int) y - 7, 28, 14, juce::Justification::centredRight);
        }
        g.drawText ("-Inf", 0, barTop + barH - 7, 28, 14, juce::Justification::centredRight);

        for (int ch = 0; ch < 2; ++ch)
        {
            const auto bar = barArea (ch).toFloat();
            g.setColour (juce::Colour (0xff0e0e0f));
            g.fillRect (bar);

            const float y = bar.getY() + bar.getHeight() * meterFrac (level[ch]);
            g.setColour (juce::Colour (0xffc8c8ca));
            g.fillRect (bar.withTop (y));

            const float hy = bar.getY() + bar.getHeight() * meterFrac (hold[ch]);
            g.setColour (juce::Colour (0xffe8e8ea));
            g.fillRect (bar.getX(), hy - 1.0f, bar.getWidth(), 2.0f);

            // 0 dB tick
            g.setColour (juce::Colour (0xff2a2a2b));
            g.fillRect (bar.getX(), bar.getY(), bar.getWidth(), 2.0f);
        }

        g.setColour (cText);
        g.setFont (font (13.0f, true));
        g.drawText ("L", barArea (0).getX() - 4, scaleBottom() + 4, 24, 16, juce::Justification::centred);
        g.drawText ("R", barArea (1).getX() - 4, scaleBottom() + 4, 24, 16, juce::Justification::centred);
    }

private:
    void timerCallback() override
    {
        constexpr float dt = 1.0f / 30.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            const float db = toDb (proc.takeMeterPeak (ch));
            level[ch] = db > level[ch] ? db : juce::jmax (db, level[ch] - 30.0f * dt);
            if (db >= hold[ch]) { hold[ch] = db; holdTime[ch] = 1.2f; }
            else if ((holdTime[ch] -= dt) <= 0.0f) hold[ch] = juce::jmax (level[ch], hold[ch] - 20.0f * dt);
            maxPeakDb = juce::jmax (maxPeakDb, db);
        }
        repaint();
    }

    ChainProcessor& proc;
    float level[2] { -100.0f, -100.0f }, hold[2] { -100.0f, -100.0f }, holdTime[2] { 0.0f, 0.0f };
    float maxPeakDb = -100.0f;
};

// Three-segment selector in the Bypass button style: the chosen segment lights up.
class SegmentedChoice : public juce::Component
{
public:
    SegmentedChoice (juce::RangedAudioParameter& p, juce::StringArray labelsIn)
        : labels (std::move (labelsIn)), att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = juce::jlimit (0, labels.size() - 1, (int) ((float) e.x / (float) juce::jmax (1, getWidth()) * (float) labels.size()));
        att.setValueAsCompleteGesture ((float) i);
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float gap = 6.0f;
        const float w = (r.getWidth() - gap * (float) (labels.size() - 1)) / (float) labels.size();
        for (int i = 0; i < labels.size(); ++i)
        {
            const auto seg = juce::Rectangle<float> (r.getX() + (w + gap) * (float) i, r.getY(), w, r.getHeight());
            if (i == index)
            {
                g.setColour (cOrange);
                g.fillRoundedRectangle (seg, 4.0f);
            }
            else
            {
                g.setColour (cLineBtn);
                g.drawRoundedRectangle (seg, 4.0f, 1.0f);
            }
            g.setColour (i == index ? juce::Colours::black : cText);
            g.setFont (font (13.0f, true));
            g.drawText (labels[i], seg.toNearestInt(), juce::Justification::centred);
        }
    }

private:
    juce::StringArray labels;
    int index = 0;
    juce::ParameterAttachment att;
};

// Harmonic character as three small marks without outline, Roman numerals: I = odd, I+II = both, II = even. Grey, white when active.
class CharMarks : public juce::Component
{
public:
    explicit CharMarks (juce::RangedAudioParameter& p)
        : att (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    // parameter order is Even, Both, Odd; shown left to right as 1 (odd), 1+2 (both), 2 (even)
    static constexpr int paramOf[3] = { 2, 1, 0 };

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int slot = juce::jlimit (0, 2, (int) ((float) e.x / (float) juce::jmax (1, getWidth()) * 3.0f));
        att.setValueAsCompleteGesture ((float) paramOf[slot]);
    }

    void paint (juce::Graphics& g) override
    {
        static const char* labels[3] = { "I", "I+II", "II" };
        const float w = (float) getWidth() / 3.0f;
        g.setFont (font (14.0f, true));
        for (int s = 0; s < 3; ++s)
        {
            g.setColour (paramOf[s] == index ? juce::Colours::white : cDim.withAlpha (0.75f));
            g.drawText (labels[s], juce::Rectangle<float> (w * (float) s, 0.0f, w, (float) getHeight()).toNearestInt(), juce::Justification::centred);
        }
    }

private:
    int index = 1;
    juce::ParameterAttachment att;
};

// Small "A" button for the harmonics auto gain, in the style of the X1 / X2 / X4 selector: outlined, yellow when on.
class AutoMark : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit AutoMark (juce::RangedAudioParameter& p)
        : att (p, [this] (float v) { on = v > 0.5f; repaint(); })
    {
        att.sendInitialUpdate();
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Auto gain: keeps the loudness the same when harmonics are added");
    }
    void mouseDown (const juce::MouseEvent&) override { att.setValueAsCompleteGesture (on ? 0.0f : 1.0f); }
    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);        // same look as the X1 / X2 / X4 segments
        if (on) { g.setColour (cOrange); g.fillRoundedRectangle (box, 4.0f); }
        else    { g.setColour (cLineBtn); g.drawRoundedRectangle (box, 4.0f, 1.0f); }
        g.setColour (on ? juce::Colours::black : cText);
        g.setFont (font (13.0f, true));
        g.drawText ("A", getLocalBounds(), juce::Justification::centred);
    }
private:
    bool on = true;
    juce::ParameterAttachment att;
};

// Invisible hit area over a number that sits apart from its knob: double-click opens a small field to type the value.
// Return applies it (clamped to the control's range), Esc or leaving the field cancels. The knob itself resets on double-click.
class NumberEntry : public juce::Component, public juce::SettableTooltipClient
{
public:
    // toText: what the field shows when it opens; fromText: text to the slider's own value (false = not understood)
    NumberEntry (juce::Slider& s, std::function<juce::String()> toText, std::function<bool (const juce::String&, double&)> fromText)
        : slider (s), current (std::move (toText)), parse (std::move (fromText))
    {
        setTooltip ("Double-click to type a value");
        edit.setJustification (juce::Justification::centred);
        edit.setFont (font (14.0f, true));
        edit.setColour (juce::TextEditor::backgroundColourId, cBg);
        edit.setColour (juce::TextEditor::textColourId, cAccent);
        edit.setColour (juce::TextEditor::outlineColourId, cAccent);
        edit.setColour (juce::TextEditor::focusedOutlineColourId, cAccent);
        edit.setColour (juce::CaretComponent::caretColourId, cAccent);
        edit.setColour (juce::TextEditor::highlightColourId, cAccent.withAlpha (0.3f));
        edit.setIndents (2, 3);
        edit.setInputRestrictions (10, "0123456789.,-+% dBdbofOF");
        edit.onReturnKey = [this] { commit(); };
        edit.onEscapeKey = [this] { stop(); };
        edit.onFocusLost = [this] { if (editing) stop(); };
        edit.setVisible (false);
        addChildComponent (edit);
    }

    void resized() override { edit.setBounds (getLocalBounds()); }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        editing = true;
        edit.setText (current(), false);
        edit.setVisible (true);
        edit.grabKeyboardFocus();
        edit.selectAll();
    }

private:
    void commit()
    {
        double v = 0.0;
        if (parse (edit.getText().trim(), v))
            slider.setValue (juce::jlimit (slider.getMinimum(), slider.getMaximum(), v), juce::sendNotificationSync);
        stop();
    }
    void stop()
    {
        editing = false;
        edit.setVisible (false);
        getParentComponent()->repaint();
    }

    juce::Slider& slider;
    std::function<juce::String()> current;
    std::function<bool (const juce::String&, double&)> parse;
    bool editing = false;
    juce::TextEditor edit;
};

// "40", "40 %", "40%" or "off" -> a percentage
static bool parsePercent (const juce::String& text, double& pct)
{
    auto t = text.toLowerCase().replace ("%", "").replace (",", ".").trim();
    if (t == "off") { pct = 0.0; return true; }
    if (t.isEmpty() || ! t.containsOnly ("0123456789.-+")) return false;
    pct = t.getDoubleValue();
    return true;
}

// Invisible hit area over the logo: a click opens the Loop Cult site.
class LogoLink : public juce::Component
{
public:
    LogoLink() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && contains (e.getPosition()))
            juce::URL ("https://loopcult.com").launchInDefaultBrowser();
    }
};

// ---------------------------------------------------------------------------

ChainEditor::ChainEditor (ChainProcessor& p)
    : AudioProcessorEditor (&p), proc (p), look (std::make_unique<ArkLook>())
{
    setLookAndFeel (look.get());
    logo = juce::ImageCache::getFromMemory (BinaryData::logo_png, BinaryData::logo_pngSize);

    scope = std::make_unique<ScopeView> (proc);
    addAndMakeVisible (*scope);
    spectrum = std::make_unique<SpectrumView> (proc);
    addAndMakeVisible (*spectrum);
    viewTabs = std::make_unique<ViewTabs> (*proc.apvts.getParameter ("view"));
    viewAtt = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("view"), [this] (float v)
    {
        spectrum->setVisible (v < 0.5f);
        scope->setVisible (v >= 0.5f);
    });
    viewAtt->sendInitialUpdate();
    logoLink = std::make_unique<LogoLink>();
    addAndMakeVisible (*logoLink);
    addAndMakeVisible (*viewTabs);
    meters = std::make_unique<MeterView> (proc);
    addAndMakeVisible (*meters);

    static const char* ids[numMacros] = { "mHarm", "mDrive", "mMs", "mNoise", "mNotch", "mOtt", "mPunch", "mMore" };
    static const juce::Colour colours[numMacros] = {
        juce::Colour (0xff5ee0c1), juce::Colour (0xff8a7be8), juce::Colour (0xff5b84e8), juce::Colour (0xffe0475a),
        juce::Colour (0xffe8903a), juce::Colour (0xffe3c447), juce::Colour (0xffd45fbf), juce::Colour (0xff5fd17a) };
    for (int i = 0; i < numMacros; ++i)
    {
        auto& s = macro[i];
        s.getProperties().set ("icon", i);
        s.setColour (juce::Slider::rotarySliderFillColourId, colours[i]);
        s.onValueChange = [this, i] { repaint(); };
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        addAndMakeVisible (s);
        macroAtt[i] = std::make_unique<SliderAtt> (proc.apvts, ids[i], s);
        s.setDoubleClickReturnValue (true, 0.0);          // double-click on the knob resets it; the number below takes a typed value
    }

    // Grit width: small slider in the Grit tile, 0 = mono noise, 100 % = a different noise on each side
    gritWide.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    gritWide.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    gritWide.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    gritWide.setColour (juce::Slider::rotarySliderFillColourId, colours[3]);
    gritWide.setTooltip ("Grit width: 0 is the same noise on both sides (mono), 100 a different noise on each side. Double-click resets");
    gritWide.addMouseListener (this, false);
    gritWide.onValueChange = [this] { repaint(); };
    addAndMakeVisible (gritWide);
    gritAtt = std::make_unique<SliderAtt> (proc.apvts, "nAStereo", gritWide);
    gritWide.setDoubleClickReturnValue (true, 0.0);
    gritWide.setMouseCursor (juce::MouseCursor::PointingHandCursor);

    outFader.setSliderStyle (juce::Slider::LinearVertical);
    outFader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (outFader);
    outAtt = std::make_unique<SliderAtt> (proc.apvts, "outGain", outFader);
    outFader.onValueChange = [this] { repaint(); };

    mixKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    mixKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    mixKnob.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    mixKnob.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff5ee0c1));
    mixKnob.addMouseListener (this, false);
    mixKnob.onValueChange = [this] { repaint(); };
    mixKnob.onDragEnd = [this] { repaint(); };
    addAndMakeVisible (mixKnob);
    mixAtt = std::make_unique<SliderAtt> (proc.apvts, "mix", mixKnob);
    mixKnob.setDoubleClickReturnValue (true, 1.0);
    outFader.setDoubleClickReturnValue (true, 0.0);

    // typed values: percent for the macros, Mix and Grit width, dB for Output
    auto percentEntry = [this] (juce::Slider& sl, double scale)
    {
        entries.push_back (std::make_unique<NumberEntry> (sl,
            [&sl, scale] { return juce::String (juce::roundToInt (sl.getValue() / scale * 100.0)); },
            [scale] (const juce::String& t, double& v) { double pct; if (! parsePercent (t, pct)) return false; v = pct / 100.0 * scale; return true; }));
        addAndMakeVisible (*entries.back());
    };
    for (auto& m : macro) percentEntry (m, 127.0);
    percentEntry (mixKnob, 1.0);
    percentEntry (gritWide, 1.0);
    entries.push_back (std::make_unique<NumberEntry> (outFader,
        [this] { return juce::String (outFader.getValue(), 1); },
        [] (const juce::String& t, double& v)
        {
            auto x = t.toLowerCase().replace ("db", "").replace (",", ".").trim();
            if (x.isEmpty() || ! x.containsOnly ("0123456789.-+")) return false;
            v = x.getDoubleValue();
            return true;
        }));
    addAndMakeVisible (*entries.back());

    bypass.setButtonText ("Bypass");
    deltaBtn.setButtonText ("Delta");
    initBtn.setButtonText ("Init");
    initBtn.setTooltip ("Init: every control back to its default");
    initBtn.setClickingTogglesState (false);
    phoneBtn.setButtonText ("Phone");
    phoneBtn.setTooltip ("Phone check: listen through a small phone speaker (mono, little below about 150 Hz). Only what you hear changes, it is never saved and starts off");
    phoneBtn.setClickingTogglesState (true);
    phoneBtn.onClick = [this] { proc.phoneCheck = phoneBtn.getToggleState(); spectrum->repaint(); };
    phoneBtn.setToggleState (proc.phoneCheck.load(), juce::dontSendNotification);
    initBtn.onClick = [this] { proc.resetAllToDefaults(); };
    deltaBtn.setTooltip ("Delta: listen to only what the harmonics add");
    autoMark = std::make_unique<AutoMark> (*proc.apvts.getParameter ("harmAuto"));
    addAndMakeVisible (*autoMark);
    for (auto* b : { &bypass, &deltaBtn, &initBtn, &phoneBtn })
    {
        b->setMouseCursor (juce::MouseCursor::PointingHandCursor);
        addAndMakeVisible (*b);
    }
    charSel = std::make_unique<CharMarks> (*proc.apvts.getParameter ("harmChar"));
    addAndMakeVisible (*charSel);
    deltaAtt = std::make_unique<ButtonAtt> (proc.apvts, "harmDelta", deltaBtn);
    boostSel = std::make_unique<SegmentedChoice> (*proc.apvts.getParameter ("boost"), juce::StringArray { "X1", "X2", "X4" });
    addAndMakeVisible (*boostSel);
    bypassAtt = std::make_unique<ButtonAtt> (proc.apvts, "bypass", bypass);

    // Resizable at a fixed aspect ratio: the layout stays in W x H "design" pixels and is scaled as a whole.
    const int startW = juce::jlimit (430, 1720, proc.editorWidth.load());   // read before resized() can overwrite it
    setResizable (true, false);
    corner = std::make_unique<juce::ResizableCornerComponent> (this, getConstrainer());
    addAndMakeVisible (*corner);
    setResizeLimits (430, 330, 1720, 1320);
    getConstrainer()->setFixedAspectRatio ((double) W / (double) H);
    setSize (startW, juce::roundToInt ((float) startW * (float) H / (float) W));
}

ChainEditor::~ChainEditor()
{
    setLookAndFeel (nullptr);
}

void ChainEditor::mouseEnter (const juce::MouseEvent& e)
{
    if (e.eventComponent == &mixKnob || e.eventComponent == &gritWide) repaint();
}

void ChainEditor::mouseExit (const juce::MouseEvent& e)
{
    if (e.eventComponent == &mixKnob || e.eventComponent == &gritWide) repaint();
}

void ChainEditor::resized()
{
    if (corner != nullptr)
        corner->setBounds (getWidth() - 12, getHeight() - 12, 12, 12);

    const int margin = 8, gap = 6, panelW = 128;
    rightPanel = { W - margin - panelW, headerH + margin, panelW, H - headerH - 2 * margin };

    const int leftW = rightPanel.getX() - margin - gap;
    const int scopeH = 248;
    scope->setBounds (margin, headerH + margin, leftW, scopeH);
    spectrum->setBounds (margin, headerH + margin, leftW, scopeH);
    viewTabs->setBounds (margin + leftW - 6 - 150, headerH + margin + 3, 150, 20);

    const int tilesTop = headerH + margin + scopeH + gap;
    const int tileW = (leftW - 3 * gap) / 4, tileH = (H - margin - tilesTop - gap) / 2;
    for (int i = 0; i < numMacros; ++i)
    {
        tile[i] = { margin + (i % 4) * (tileW + gap), tilesTop + (i / 4) * (tileH + gap), tileW, tileH };
        const int knob = juce::jmin (tileW - 24, tileH - 74);
        macro[i].setBounds (tile[i].getCentreX() - knob / 2, tile[i].getY() + 36, knob, knob);
    }
    gritWide.setBounds (tile[3].getRight() - 12 - 26, tile[3].getBottom() - 37, 26, 26);   // bottom right of the Grit tile, like Auto on Harmonics
    gritCaptionRect = { gritWide.getBounds().getCentreX() - 20, tile[3].getBottom() - 49, 40, 12 };   // centred over the knob
    charSel->setBounds (tile[0].getRight() - 12 - 78, tile[0].getY() + 8, 78, 24);   // top right of the Harmonics tile
    autoMark->setBounds (tile[0].getX() + 12, tile[0].getBottom() - 37, 28, 26);      // bottom left

    meters->setBounds (rightPanel.getX(), rightPanel.getY(), 100, rightPanel.getHeight());
    const auto bar = meters->barArea (0);
    outFader.setBounds (rightPanel.getRight() - 40, rightPanel.getY() + bar.getY(), 26, bar.getHeight());

    const int mixTop = rightPanel.getY() + MeterView::barTop + MeterView::barH + 36;
    mixKnob.setBounds (rightPanel.getCentreX() - 24, mixTop, 48, 48);
    bypass.setBounds (W - 16 - 78, 8, 78, 22);                       // in the header, right end
    deltaBtn.setBounds (bypass.getX() - 8 - 62, 8, 62, 22);
    initBtn.setBounds (deltaBtn.getX() - 8 - 54, 8, 54, 22);
    boostSel->setBounds (rightPanel.getX() + 14, rightPanel.getBottom() - 36, rightPanel.getWidth() - 28, 26);
    mixLabelRect = { rightPanel.getX(), mixKnob.getBottom() + 3, rightPanel.getWidth(), 18 };
    phoneBtn.setBounds (initBtn.getX() - 8 - 60, 8, 60, 22);

    // hit areas of the typed values: the macro numbers, the output number, the Mix label, the Grit width caption
    for (int i = 0; i < numMacros; ++i)
        entries[(size_t) i]->setBounds (tile[i].getCentreX() - 40, tile[i].getBottom() - 38, 80, 30);
    entries[(size_t) numMacros]->setBounds (mixLabelRect.getCentreX() - 34, mixLabelRect.getY(), 68, 18);
    entries[(size_t) numMacros + 1]->setBounds (gritCaptionRect.expanded (4, 2));
    entries[(size_t) numMacros + 2]->setBounds (rightPanel.getRight() - 52, rightPanel.getY() + bar.getBottom() + 4, 50, 16);

    // bounds above are in design pixels; scale every child to the real window size
    if (getWidth() > 0)
        proc.editorWidth = getWidth();
    const auto scaleT = juce::AffineTransform::scale ((float) getWidth() / (float) W);
    logoLink->setBounds (8, 3, 38, 32);
    std::vector<juce::Component*> kids { scope.get(), spectrum.get(), viewTabs.get(), meters.get(), logoLink.get(), &outFader, &mixKnob, &gritWide, &bypass, &deltaBtn, &initBtn, &phoneBtn, charSel.get(), autoMark.get(), boostSel.get() };
    for (auto& m : macro) kids.push_back (&m);
    for (auto& en : entries) kids.push_back (en.get());
    for (auto* c : kids) c->setTransform (scaleT);
}

void ChainEditor::paint (juce::Graphics& g)
{
    g.fillAll (cBg);
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) W));

    // header
    g.setColour (cHeader);
    g.fillRect (0, 0, W, headerH);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (0, headerH, W, 2);

    if (logo.isValid())
    {
        g.setColour (juce::Colours::white);
        g.drawImage (logo, juce::Rectangle<float> (12.0f, 9.0f, 28.0f, 20.0f), juce::RectanglePlacement::centred, true);
    }
    g.setColour (cText);
    g.setFont (font (19.0f, true));
    g.drawText ("Arkitekt", 48, 0, 200, headerH, juce::Justification::centredLeft);

    // the version, quiet next to the name (it comes from project(... VERSION ...) in CMake)
    juce::GlyphArrangement ga;
    ga.addLineOfText (font (19.0f, true), "Arkitekt", 0.0f, 0.0f);
    g.setColour (cDim);
    g.setFont (font (11.0f));
    g.drawText ("v" ARKITEKT_VERSION, 48 + juce::roundToInt (ga.getBoundingBox (0, -1, true).getWidth()) + 8, 3, 80, 32, juce::Justification::centredLeft);

    // macro tiles: name on top, knob in the middle, value underneath
    static const char* names[numMacros] = { "Harmonics", "Drive", "Focus", "Grit", "Scoop", "OTT", "Heft", "Fizz" };
    for (int i = 0; i < numMacros; ++i)
    {
        g.setColour (cTile);
        g.fillRoundedRectangle (tile[i].toFloat(), 6.0f);
        g.setColour (cTileEdge);
        g.drawRoundedRectangle (tile[i].toFloat().reduced (0.5f), 6.0f, 1.0f);

        g.setColour (cText);
        g.setFont (font (15.0f));
        if (i == 0)   // the Harmonics tile keeps its name on the left, the character marks sit on the right
            g.drawText (names[i], tile[i].withHeight (30).translated (12, 4), juce::Justification::centredLeft);
        else
            g.drawText (names[i], tile[i].withHeight (30).translated (0, 4), juce::Justification::centred);

        const juce::String text = macro[i].getTextFromValue (macro[i].getValue());
        g.setColour (text == "OFF" ? cDim : cText);
        g.setFont (font (17.0f));
        g.drawText (text, tile[i].withTrimmedTop (tile[i].getHeight() - 38).withHeight (30), juce::Justification::centred);
    }

    // Grit width caption: the word, or the value while the slider is touched
    g.setColour (gritWide.isMouseOverOrDragging() ? cText : cDim);
    g.setFont (font (10.0f));
    g.drawText (gritWide.isMouseOverOrDragging() ? juce::String (juce::roundToInt (gritWide.getValue() * 100.0)) + " %" : juce::String ("Width"),
                gritCaptionRect, juce::Justification::centred);

    // right panel: meters, level fader, mix
    g.setColour (cPanel);
    g.fillRoundedRectangle (rightPanel.toFloat(), 4.0f);
    g.setColour (cTileEdge);
    g.drawRoundedRectangle (rightPanel.toFloat().reduced (0.5f), 4.0f, 1.0f);

    g.setColour (cDim);
    g.setFont (font (11.0f));
    const auto bar = meters->barArea (0);
    g.drawText (juce::String (outFader.getValue(), 1),
                rightPanel.getRight() - 52, rightPanel.getY() + bar.getBottom() + 4, 50, 16, juce::Justification::centred);

    g.setColour (cText);
    g.setFont (font (16.0f));
    g.drawText (mixKnob.isMouseOverOrDragging() ? mixKnob.getTextFromValue (mixKnob.getValue()) : juce::String ("Mix"),
                mixLabelRect, juce::Justification::centred);
}
