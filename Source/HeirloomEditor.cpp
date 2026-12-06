#include "HeirloomEditor.h"
#include "HeirloomData.h"

using namespace juce;
using namespace heirloom;

// Alle Maße und Farben aus dem Design-Handoff (mockup/*.dc.html). CSS-Schatten werden mit juce::DropShadow
// nachgebildet, CSS-Verläufe mit ColourGradient (radial-elliptisch über eine Transformation).

namespace
{
    //==============================================================================
    // Farben und Grundbausteine

    Colour rgba (int r, int g, int b, float a = 1.0f) { return Colour ((uint8) r, (uint8) g, (uint8) b, a); }
    Colour hex (uint32 rgb) { return Colour (0xff000000 | rgb); }

    const Colour ink        = hex (0x3a2e24);
    const Colour inkTitle   = hex (0x2f251d);
    const Colour inkFaded   = hex (0x9a8d76);
    const Colour scaleFaded = hex (0xa3967f);
    const Colour valueInk   = hex (0x5a4a38);
    const Colour switchDark = hex (0x2b2119);
    const Colour switchFade = hex (0xa2967f);
    const Colour amberOn    = hex (0xf3c27a);
    const Colour amberOff   = hex (0x6a5440);

    constexpr float knobStart = MathConstants<float>::pi * 1.25f;
    constexpr float knobEnd   = MathConstants<float>::pi * 2.75f;
    constexpr float rateMin = 44.0f, rateMax = 44100.0f;

    float hzToScale (float hz) { return std::log (jlimit (rateMin, rateMax, hz) / rateMin) / std::log (rateMax / rateMin); }
    float scaleToHz (float v)  { return rateMin * std::pow (rateMax / rateMin, jlimit (0.0f, 1.0f, v)); }

    struct Stop { float pos; Colour colour; };

    ColourGradient makeGradient (Point<float> p1, Point<float> p2, bool radial, std::initializer_list<Stop> stops)
    {
        ColourGradient g;
        g.point1 = p1;
        g.point2 = p2;
        g.isRadial = radial;
        for (auto& s : stops)
            g.addColour (s.pos, s.colour);
        return g;
    }

    /** CSS linear-gradient(deg, ...) über dem Rechteck. 180 = von oben nach unten, 90 = von links nach rechts. */
    FillType linear (Rectangle<float> r, float deg, std::initializer_list<Stop> stops)
    {
        const float a = degreesToRadians (deg);
        const Point<float> dir (std::sin (a), -std::cos (a));
        const float len = std::abs (r.getWidth() * std::sin (a)) + std::abs (r.getHeight() * std::cos (a));
        const auto c = r.getCentre();
        return FillType (makeGradient (c - dir * (len * 0.5f), c + dir * (len * 0.5f), false, stops));
    }

    /** CSS radial-gradient mit Mittelpunkt und Radien (elliptisch). */
    FillType radial (Point<float> centre, float rx, float ry, std::initializer_list<Stop> stops)
    {
        auto g = makeGradient ({ 0.0f, 0.0f }, { 1.0f, 0.0f }, true, stops);
        FillType f (g);
        f.transform = AffineTransform::scale (rx, ry).translated (centre);
        return f;
    }

    /** CSS "radial-gradient(circle at X% Y%, ...)" (Größe farthest-corner). */
    FillType radialCircleAt (Rectangle<float> r, float relX, float relY, std::initializer_list<Stop> stops)
    {
        const auto c = r.getRelativePoint (relX, relY);
        const float dx = jmax (c.x - r.getX(), r.getRight() - c.x), dy = jmax (c.y - r.getY(), r.getBottom() - c.y);
        const float rad = std::sqrt (dx * dx + dy * dy);
        return radial (c, rad, rad, stops);
    }

    Path ellipsePath (Rectangle<float> r) { Path p; p.addEllipse (r); return p; }
    Path roundPath (Rectangle<float> r, float radius) { Path p; p.addRoundedRectangle (r, radius); return p; }

    Path roundPath4 (Rectangle<float> r, float top, float bottom)
    {
        const float x = r.getX(), y = r.getY(), rt = r.getRight(), bt = r.getBottom();
        Path p;
        p.startNewSubPath (x + top, y);
        p.lineTo (rt - top, y);
        p.quadraticTo (rt, y, rt, y + top);
        p.lineTo (rt, bt - bottom);
        p.quadraticTo (rt, bt, rt - bottom, bt);
        p.lineTo (x + bottom, bt);
        p.quadraticTo (x, bt, x, bt - bottom);
        p.lineTo (x, y + top);
        p.quadraticTo (x, y, x + top, y);
        p.closeSubPath();
        return p;
    }

    int blurRadius (float cssBlur) { return jmax (1, roundToInt (cssBlur * 0.9f)); }

    /** CSS box-shadow (außen). */
    void shadow (Graphics& g, const Path& shape, Colour c, float dx, float dy, float blur, float spread = 0.0f)
    {
        Path p (shape);
        if (spread != 0.0f)
        {
            const auto b = p.getBounds();
            p.applyTransform (AffineTransform::scale ((b.getWidth() + 2 * spread) / b.getWidth(),
                                                      (b.getHeight() + 2 * spread) / b.getHeight(), b.getCentreX(), b.getCentreY()));
        }
        if (blur <= 0.0f)
        {
            g.setColour (c);
            g.fillPath (p, AffineTransform::translation (dx, dy));
            return;
        }
        p.applyTransform (AffineTransform::translation (dx, dy));
        DropShadow (c, blurRadius (blur), {}).drawForPath (g, p);
    }

    /** CSS box-shadow inset. */
    void innerShadow (Graphics& g, const Path& shape, Colour c, float dx, float dy, float blur)
    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (shape);
        Path ring;
        ring.addRectangle (shape.getBounds().expanded (blur * 2.0f + std::abs (dx) + std::abs (dy) + 4.0f));
        Path hole (shape);
        hole.applyTransform (AffineTransform::translation (dx, dy));
        ring.addPath (hole);
        ring.setUsingNonZeroWinding (false);
        if (blur <= 0.0f)
        {
            g.setColour (c);
            g.fillPath (ring);
        }
        else
        {
            DropShadow (c, blurRadius (blur), {}).drawForPath (g, ring);
        }
    }

    void fill (Graphics& g, const Path& p, const FillType& f)
    {
        g.setFillType (f);
        g.fillPath (p);
    }

    Image softwareImage (int w, int h)
    {
        return Image (Image::ARGB, jmax (1, w), jmax (1, h), true, SoftwareImageType());
    }

    Image loadImage (const void* data, int size)
    {
        auto img = ImageFileFormat::loadFrom (data, (size_t) size);
        return SoftwareImageType().convert (img);
    }

    const Image& texture (int which)
    {
        static const Image wood      = loadImage (HeirloomData::wood_jpg, HeirloomData::wood_jpgSize);
        static const Image faceplate = loadImage (HeirloomData::faceplate_jpg, HeirloomData::faceplate_jpgSize);
        static const Image brass     = loadImage (HeirloomData::brass_jpg, HeirloomData::brass_jpgSize);
        static const Image paper     = loadImage (HeirloomData::paper_jpg, HeirloomData::paper_jpgSize);
        static const Image dust      = loadImage (HeirloomData::glassdust_png, HeirloomData::glassdust_pngSize);
        switch (which)
        {
            case 0: return wood;
            case 1: return faceplate;
            case 2: return brass;
            case 3: return paper;
            default: return dust;
        }
    }
    const Image& woodTex()      { return texture (0); }
    const Image& faceplateTex() { return texture (1); }
    const Image& brassTex()     { return texture (2); }
    const Image& paperTex()     { return texture (3); }
    const Image& dustTex()      { return texture (4); }

    //==============================================================================
    // Schriften

    enum class Face { semiBold, bold, elite, script };

    Typeface::Ptr typeface (Face f)
    {
        static Typeface::Ptr semi  = Typeface::createSystemTypefaceFor (HeirloomData::BarlowCondensedSemiBold_ttf, (size_t) HeirloomData::BarlowCondensedSemiBold_ttfSize);
        static Typeface::Ptr bold  = Typeface::createSystemTypefaceFor (HeirloomData::BarlowCondensedBold_ttf, (size_t) HeirloomData::BarlowCondensedBold_ttfSize);
        static Typeface::Ptr elite = Typeface::createSystemTypefaceFor (HeirloomData::SpecialEliteRegular_ttf, (size_t) HeirloomData::SpecialEliteRegular_ttfSize);
        static Typeface::Ptr scr   = Typeface::createSystemTypefaceFor (HeirloomData::YesteryearRegular_ttf, (size_t) HeirloomData::YesteryearRegular_ttfSize);
        switch (f)
        {
            case Face::semiBold: return semi;
            case Face::bold:     return bold;
            case Face::elite:    return elite;
            default:             return scr;
        }
    }

    /** px = CSS font-size, spacing = CSS letter-spacing in em. */
    Font font (Face f, float px, float spacing = 0.0f)
    {
        return Font (FontOptions (typeface (f)).withPointHeight (px).withKerningFactor (spacing));
    }

    float textWidth (const Font& f, const String& s) { return GlyphArrangement::getStringWidth (f, s); }

    /** Text mit optionaler heller Kante darunter (gravierter Text: text-shadow 0 1px 0). */
    void engraved (Graphics& g, const String& s, Rectangle<float> r, Justification j, const Font& f, Colour c,
               float highlight = 0.6f, Colour highlightColour = Colours::white)
    {
        g.setFont (f);
        if (highlight > 0.0f)
        {
            g.setColour (highlightColour.withAlpha (highlight));
            g.drawText (s, r.translated (0.0f, 1.0f), j, false);
        }
        g.setColour (c);
        g.drawText (s, r, j, false);
    }

    /** Leuchtender Text (text-shadow 0 0 6px). */
    void glowText (Graphics& g, const String& s, Rectangle<float> r, Justification j, const Font& f, Colour c, Colour glow)
    {
        if (! glow.isTransparent())
        {
            GlyphArrangement ga;
            ga.addFittedText (f, s, r.getX(), r.getY(), r.getWidth(), r.getHeight(), j, 1, 1.0f);
            Path p;
            ga.createPath (p);
            DropShadow (glow, blurRadius (6.0f), {}).drawForPath (g, p);
        }
        g.setFont (f);
        g.setColour (c);
        g.drawText (s, r, j, false);
    }

    //==============================================================================
    // Wiederkehrende Bauteile

    void drawScrew (Graphics& g, Point<float> topLeft, float angleDeg)
    {
        const Rectangle<float> sink (topLeft.x, topLeft.y, 15.0f, 15.0f);
        const auto sinkPath = ellipsePath (sink);
        shadow (g, sinkPath, rgba (255, 255, 255, 0.8f), 0, 1, 0);
        fill (g, sinkPath, radialCircleAt (sink, 0.5f, 0.6f, { { 0.0f, hex (0x8f8370) }, { 0.7f, hex (0x5b5040) }, { 1.0f, hex (0x3b3226) } }));
        innerShadow (g, sinkPath, rgba (0, 0, 0, 0.6f), 0, 1, 2);

        const auto head = sink.withSizeKeepingCentre (11.0f, 11.0f);
        const auto headPath = ellipsePath (head);
        shadow (g, headPath, rgba (0, 0, 0, 0.55f), 0, 1, 1);
        fill (g, headPath, radialCircleAt (head, 0.35f, 0.28f, { { 0.0f, Colours::white }, { 0.3f, hex (0xd8d2c6) },
                                                                 { 0.85f, hex (0x8a8172) }, { 1.0f, hex (0x5e5648) } }));
        const auto c = head.getCentre();
        const auto rot = AffineTransform::rotation (degreesToRadians (angleDeg), c.x, c.y);
        Path slot;
        slot.addRoundedRectangle (c.x - 4.5f, c.y - 1.0f, 9.0f, 2.0f, 1.0f);
        g.setColour (rgba (255, 255, 255, 0.7f));
        g.fillPath (slot, AffineTransform::translation (0, 1).followedBy (rot));
        g.setColour (hex (0x3e362c));
        g.fillPath (slot, rot);
    }

    /** Gravierte Linie: 2 px, erste Hälfte dunkel, zweite hell. */
    void groove (Graphics& g, Rectangle<float> r, bool vertical)
    {
        if (vertical)
        {
            g.setColour (hex (0xb0a284)); g.fillRect (r.withWidth (1.0f));
            g.setColour (hex (0xfbf6ea)); g.fillRect (r.withTrimmedLeft (1.0f));
        }
        else
        {
            g.setColour (hex (0xb0a284)); g.fillRect (r.withHeight (1.0f));
            g.setColour (hex (0xfbf6ea)); g.fillRect (r.withTrimmedTop (1.0f));
        }
    }

    /** Chromfassung für ein Lämpchen (Ø 15), oben links bei p. */
    void drawLampSocket (Graphics& g, Point<float> p)
    {
        const Rectangle<float> r (p.x, p.y, 15.0f, 15.0f);
        const auto path = ellipsePath (r);
        shadow (g, path, rgba (0, 0, 0, 0.55f), 0, 1, 2);
        fill (g, path, radialCircleAt (r, 0.35f, 0.28f, { { 0.0f, Colours::white }, { 0.35f, hex (0xcfc8bb) }, { 1.0f, hex (0x7c7466) } }));
        innerShadow (g, path, rgba (0, 0, 0, 0.3f), 0, -1, 1);
    }

    /** Glas des Lämpchens (Ø 9) - Mitte der Fassung bei c. */
    void drawLampGlass (Graphics& g, Point<float> c, bool lit)
    {
        const auto r = Rectangle<float> (9.0f, 9.0f).withCentre (c);
        const auto path = ellipsePath (r);
        if (lit)
            shadow (g, path, rgba (255, 130, 40, 0.75f), 0, 0, 6, 1);
        fill (g, path, lit ? radialCircleAt (r, 0.35f, 0.35f, { { 0.0f, hex (0xffe2b0) }, { 0.45f, hex (0xff8a2a) }, { 1.0f, hex (0xb2400f) } })
                           : radialCircleAt (r, 0.35f, 0.35f, { { 0.0f, hex (0x8b6a55) }, { 0.6f, hex (0x4d2d1d) }, { 1.0f, hex (0x2a170e) } }));
        if (! lit)
            innerShadow (g, path, rgba (0, 0, 0, 0.6f), 0, 1, 1);
        // Lichtpunkt oben links
        fill (g, path, radialCircleAt (r, 0.35f, 0.28f, { { 0.0f, rgba (255, 255, 255, 0.7f) }, { 0.3f, rgba (255, 255, 255, 0.0f) },
                                                          { 1.0f, rgba (255, 255, 255, 0.0f) } }));
    }

    RangedAudioParameter& par (HeirloomProcessor& p, const char* id)
    {
        auto* r = p.params.getParameter (id);
        jassert (r != nullptr);
        return *r;
    }

    String pctText (float v01) { return String (roundToInt (v01 * 100.0f)) + " %"; }
    String dbText (float db)
    {
        return (db > 0.05f ? "+" : "") + String (db, 1) + " dB";
    }

    constexpr int W = 960, H = 600;
    constexpr int colX[] = { 46, 220, 394, 568, 742 };
    constexpr float colW = 172.0f;
    float colMid (int i) { return (float) colX[i] + colW * 0.5f; }
}

//==============================================================================
// Knopf

Knob::Knob (RangedAudioParameter& p, Variant v, Scale sc, const String& n)
    : parameter (p), variant (v), scale (sc), name (n),
      size (v == Variant::main ? 140.0f : (v == Variant::small ? 44.0f : 62.0f)),
      root (v == Variant::main ? 156.0f : (v == Variant::small ? 64.0f : 110.0f)),
      attachment (p, *this)
{
    setSliderStyle (Slider::RotaryVerticalDrag);
    setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    setRotaryParameters (knobStart, knobEnd, true);
    setMouseDragSensitivity (180);
    setVelocityBasedMode (false);
    setDoubleClickReturnValue (true, p.convertFrom0to1 (p.getDefaultValue()));
    setScrollWheelEnabled (true);
    setMouseCursor (MouseCursor::UpDownResizeCursor);
    setWantsKeyboardFocus (false);
}

int Knob::componentSize() const
{
    // Rand für den Kontaktschatten (Ø 1.45 s, um 0.09 s nach unten versetzt)
    const float ao = size * 1.45f * 0.5f + size * 0.09f;
    return (int) std::ceil (jmax (root, 2.0f * ao + 4.0f));
}

void Knob::setDimmed (bool d)
{
    if (d != dimmed) { dimmed = d; repaint(); }
}

bool Knob::hitTest (int x, int y)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    return c.getDistanceFrom ({ (float) x, (float) y }) <= root * 0.5f;
}

String Knob::getTooltip()
{
    return name + ": " + parameter.getCurrentValueAsText() + (parameter.getLabel().isNotEmpty() && ! parameter.getCurrentValueAsText().contains (parameter.getLabel()) ? " " + parameter.getLabel() : String());
}

double Knob::proportionOfLengthToValue (double proportion)
{
    if (variant == Variant::main)
        return scaleToHz ((float) proportion);
    if (scale == Scale::db)   // dB-Skala linear, damit 0 dB auf dem Hauptstrich bei 2/3 steht
        return getMinimum() + jlimit (0.0, 1.0, proportion) * (getMaximum() - getMinimum());
    return Slider::proportionOfLengthToValue (proportion);
}

double Knob::valueToProportionOfLength (double value)
{
    if (variant == Variant::main)
        return hzToScale ((float) value);
    if (scale == Scale::db)
        return jlimit (0.0, 1.0, (value - getMinimum()) / (getMaximum() - getMinimum()));
    return Slider::valueToProportionOfLength (value);
}

void Knob::resized()
{
    renderLayers();
}

void Knob::renderLayers()
{
    const float scaleF = 2.0f;
    const int iw = (int) std::ceil ((float) getWidth() * scaleF), ih = (int) std::ceil ((float) getHeight() * scaleF);
    if (iw <= 0 || ih <= 0)
        return;

    const auto c = getLocalBounds().toFloat().getCentre();
    const float s = size;
    const auto knob = Rectangle<float> (s, s).withCentre (c);
    const auto knobPath = ellipsePath (knob);
    const bool isMain = variant == Variant::main;

    // 1) unten: Kontaktschatten, Messingring, Seitenwand
    under = softwareImage (iw, ih);
    {
        Graphics g (under);
        g.addTransform (AffineTransform::scale (scaleF));

        const float ao = (float) roundToInt (s * 1.45f);
        const auto aoR = Rectangle<float> (ao, ao).withCentre (c.translated (0.0f, (float) roundToInt (s * 0.09f)));
        const float far = ao * 0.5f * std::sqrt (2.0f);
        fill (g, ellipsePath (aoR), radial (aoR.getCentre(), far, far, { { 0.0f, rgba (45, 28, 12, 0.42f) }, { 0.48f, rgba (45, 28, 12, 0.18f) },
                                                                          { 0.70f, rgba (45, 28, 12, 0.0f) }, { 1.0f, rgba (45, 28, 12, 0.0f) } }));

        if (isMain)
        {
            const float rs = s + 14.0f;
            const auto ring = Rectangle<float> (rs, rs).withCentre (c);
            fill (g, ellipsePath (ring.translated (0, 3)), linear (ring.translated (0, 3), 180, { { 0.0f, hex (0x8a6428) }, { 1.0f, hex (0x4e3511) } }));

            // Kegelverlauf als Tortenstücke: conic-gradient(from 200deg, ...)
            const Colour cols[] = { hex (0xf1d79a), hex (0xa07a36), hex (0xe7c784), hex (0x7d5a22), hex (0xe9cd8d), hex (0xa07a36), hex (0xf1d79a) };
            constexpr int segs = 180;
            for (int i = 0; i < segs; ++i)
            {
                const float t = ((float) i + 0.5f) / (float) segs;
                const float pos = t * 6.0f;
                const int k = jmin (5, (int) pos);
                const auto col = cols[k].interpolatedWith (cols[k + 1], pos - (float) k);
                const float a0 = degreesToRadians (200.0f) + MathConstants<float>::twoPi * (float) i / (float) segs;
                const float a1 = a0 + MathConstants<float>::twoPi / (float) segs + 0.004f;
                Path seg;
                seg.addPieSegment (ring, a0, a1, 0.0f);
                g.setColour (col);
                g.fillPath (seg);
            }
            const auto ringPath = ellipsePath (ring);
            fill (g, ringPath, radial (ring.getRelativePoint (0.5f, 0.1f), ring.getWidth() * 0.8f, ring.getHeight() * 0.5f,
                                       { { 0.0f, rgba (255, 250, 225, 0.6f) }, { 0.6f, rgba (255, 250, 225, 0.0f) }, { 1.0f, rgba (255, 250, 225, 0.0f) } }));
            innerShadow (g, ringPath, rgba (255, 250, 225, 0.8f), 0, 1, 1);
            innerShadow (g, ringPath, rgba (60, 40, 10, 0.7f), 0, -1, 2);
        }

        // Seitenwand (Zylinder) mit Schlagschatten
        const auto wall = knob.translated (0.0f, (float) jmax (3, roundToInt (s * 0.06f)));
        const auto wallPath = ellipsePath (wall);
        shadow (g, wallPath, rgba (25, 12, 4, 0.6f), 0, (float) roundToInt (s * 0.08f), (float) roundToInt (s * 0.16f));
        shadow (g, wallPath, rgba (0, 0, 0, 0.55f), 0, 2, 3);
        fill (g, wallPath, linear (wall, 90, { { 0.0f, hex (0x0a0604) }, { 0.3f, hex (0x2c2018) }, { 0.5f, hex (0x3a2b21) },
                                               { 0.7f, hex (0x2c2018) }, { 1.0f, hex (0x0a0604) } }));
    }

    // 2) Riffelrand (dreht mit): 72 Rillenpaare zu je 5 Grad
    knurl = softwareImage (iw, ih);
    {
        Graphics g (knurl);
        g.addTransform (AffineTransform::scale (scaleF));
        g.setColour (hex (0x3a2c22));
        g.fillPath (knobPath);
        g.setColour (hex (0x110b07));
        for (int i = 0; i < 72; ++i)
        {
            const float a0 = degreesToRadians (5.0f * (float) i + 2.5f);
            Path seg;
            seg.addPieSegment (knob, a0, a0 + degreesToRadians (2.5f), 0.0f);
            g.fillPath (seg);
        }
    }

    // 3) oben (fest): Randschattierung, Kappe, Messing-Mitte
    over = softwareImage (iw, ih);
    {
        Graphics g (over);
        g.addTransform (AffineTransform::scale (scaleF));
        fill (g, knobPath, radial (knob.getRelativePoint (0.5f, 0.08f), s * 0.75f, s * 0.45f,
                                   { { 0.0f, rgba (255, 236, 210, 0.32f) }, { 0.7f, rgba (255, 236, 210, 0.0f) }, { 1.0f, rgba (255, 236, 210, 0.0f) } }));
        const float far = s * 0.5f * std::sqrt (2.0f);
        fill (g, knobPath, radial (c, far, far, { { 0.0f, rgba (0, 0, 0, 0.0f) }, { 0.6f, rgba (0, 0, 0, 0.0f) }, { 1.0f, rgba (0, 0, 0, 0.5f) } }));
        innerShadow (g, knobPath, rgba (255, 235, 210, 0.35f), 0, 1, 1);
        innerShadow (g, knobPath, rgba (0, 0, 0, 0.6f), 0, -2, 3);

        const float capS = (float) roundToInt (s * 0.74f);
        const auto cap = Rectangle<float> (capS, capS).withCentre (c);
        const auto capPath = ellipsePath (cap);
        shadow (g, capPath, rgba (0, 0, 0, 0.75f), 0, (float) jmax (2, roundToInt (s * 0.035f)), (float) jmax (3, roundToInt (s * 0.06f)));
        fill (g, capPath, radialCircleAt (cap, 0.5f, 0.3f, { { 0.0f, hex (0x56433a) }, { 0.45f, hex (0x2e2119) }, { 1.0f, hex (0x140d09) } }));
        innerShadow (g, capPath, rgba (255, 235, 210, 0.4f), 0, 1, 1);
        innerShadow (g, capPath, rgba (0, 0, 0, 0.6f), 0, -1, 2);

        if (isMain)
        {
            const float inS = (float) roundToInt (s * 0.22f);
            const auto inner = Rectangle<float> (inS, inS).withCentre (c);
            const auto innerPath = ellipsePath (inner);
            shadow (g, innerPath, rgba (0, 0, 0, 0.65f), 0, 2, 3);
            fill (g, innerPath, radialCircleAt (inner, 0.4f, 0.3f, { { 0.0f, hex (0xfff1c4) }, { 0.4f, hex (0xc9a259) },
                                                                     { 0.85f, hex (0x7a5820) }, { 1.0f, hex (0x4e3511) } }));
            g.setColour (rgba (60, 40, 10, 0.5f));
            g.drawEllipse (inner.reduced (0.5f), 1.0f);
            innerShadow (g, innerPath, rgba (255, 250, 225, 0.7f), 0, 1, 0);
        }
    }

    // 4) Glanz auf der Kappe (fest, über dem Zeiger)
    gloss = softwareImage (iw, ih);
    {
        Graphics g (gloss);
        g.addTransform (AffineTransform::scale (scaleF));
        const float capS = (float) roundToInt (s * 0.74f);
        const auto cap = Rectangle<float> (capS, capS).withCentre (c);
        const auto capPath = ellipsePath (cap);
        fill (g, capPath, radial (cap.getRelativePoint (0.46f, 0.18f), capS * 0.62f, capS * 0.36f,
                                  { { 0.0f, rgba (255, 245, 230, 0.36f) }, { 0.72f, rgba (255, 245, 230, 0.0f) }, { 1.0f, rgba (255, 245, 230, 0.0f) } }));
        // zwei schmale Lichtstreifen (Kegelverlauf)
        auto streak = [&] (float from, float peak, float to, float alpha)
        {
            for (float a = from; a < to; a += 1.0f)
            {
                const float m = a + 0.5f;
                const float t = m < peak ? (m - from) / (peak - from) : 1.0f - (m - peak) / (to - peak);
                Path seg;
                seg.addPieSegment (cap, degreesToRadians (a), degreesToRadians (a + 1.05f), 0.0f);
                g.setColour (rgba (255, 240, 220, alpha * jlimit (0.0f, 1.0f, t)));
                g.fillPath (seg);
            }
        };
        streak (300.0f, 320.0f, 345.0f, 0.14f);
        streak (120.0f, 140.0f, 165.0f, 0.08f);
    }
}

void Knob::paint (Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float s = size;
    const Colour scaleInk = dimmed ? scaleFaded : ink;

    // Skala (module/small)
    if (variant != Variant::main)
    {
        const int nT = scale == Scale::db ? 13 : 11;
        const int every = scale == Scale::db ? 4 : 2;
        const float r = s * 0.5f + (variant == Variant::small ? 4.0f : 5.0f);
        const float len = variant == Variant::small ? 3.0f : 4.0f;
        g.setColour (scaleInk);
        for (int i = 0; i < nT; ++i)
        {
            const bool major = i % every == 0;
            const float h = major ? len + 2.0f : len;
            const float w = major ? 2.0f : 1.2f;
            const float a = degreesToRadians (-135.0f + 270.0f * (float) i / (float) (nT - 1));
            Path tick;
            tick.addRectangle (c.x - w * 0.5f, c.y - r - h, w, h);
            g.fillPath (tick, AffineTransform::rotation (a, c.x, c.y));
        }

        if (variant == Variant::module)
        {
            struct L { const char* t; float v; };
            std::vector<L> labels;
            if (scale == Scale::pct)       labels = { { "0", 0.0f }, { "2", 0.2f }, { "4", 0.4f }, { "6", 0.6f }, { "8", 0.8f }, { "10", 1.0f } };
            else if (scale == Scale::bits) labels = { { "4", 0.0f }, { "8", 0.2f }, { "12", 0.4f }, { "16", 0.6f }, { "20", 0.8f }, { "24", 1.0f } };
            else if (scale == Scale::db)   labels = { { "-24", 0.0f }, { "-12", 1.0f / 3.0f }, { "0", 2.0f / 3.0f }, { "+12", 1.0f } };
            const float rl = s * 0.5f + 17.0f;
            g.setFont (font (Face::bold, 11.0f));
            for (auto& l : labels)
            {
                const float a = degreesToRadians (-135.0f + 270.0f * l.v);
                const Point<float> p (c.x + rl * std::sin (a), c.y - rl * std::cos (a));
                g.drawText (l.t, Rectangle<float> (30.0f, 12.0f).withCentre (p), Justification::centred, false);
            }
        }
    }

    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    const auto area = getLocalBounds().toFloat();
    const float angle = knobStart + (float) valueToProportionOfLength (getValue()) * (knobEnd - knobStart);

    g.drawImage (under, area);
    g.drawImageTransformed (knurl, AffineTransform::scale (area.getWidth() / (float) knurl.getWidth(), area.getHeight() / (float) knurl.getHeight())
                                       .rotated (angle, c.x, c.y));
    g.drawImage (over, area);

    // Zeiger (dreht mit): Elfenbein-Strich
    {
        const float pW = (float) jmax (2, roundToInt (s * 0.04f));
        const float pTop = (float) roundToInt (s * 0.07f), pH = (float) roundToInt (s * 0.33f);
        const Rectangle<float> pr (c.x - pW * 0.5f, c.y - s * 0.5f + pTop, pW, pH);
        Graphics::ScopedSaveState st (g);
        g.addTransform (AffineTransform::rotation (angle, c.x, c.y));
        const auto pp = roundPath (pr, jmin (2.0f, pW * 0.5f));
        g.setColour (rgba (0, 0, 0, 0.55f));
        g.fillPath (roundPath (pr.expanded (0.5f), jmin (2.5f, pW * 0.5f + 0.5f)));
        fill (g, pp, linear (pr, 90, { { 0.0f, hex (0xcdbd98) }, { 0.5f, hex (0xfdf7e8) }, { 1.0f, hex (0xcdbd98) } }));
        g.setColour (rgba (0, 0, 0, 0.25f));
        g.fillRect (pr.withHeight (1.0f).reduced (0.5f, 0.0f));
    }

    g.drawImage (gloss, area);
}

//==============================================================================
// Kippschalter

ToggleSwitch::ToggleSwitch (RangedAudioParameter& p, const String& t, const String& b)
    : Button ({}), top (t), bottom (b), attachment (p, *this)
{
    setClickingTogglesState (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void ToggleSwitch::paintButton (Graphics& g, bool, bool)
{
    const bool on = getToggleState();
    const auto f = font (Face::bold, 11.0f, 0.14f);
    engraved (g, top, { 0.0f, 0.0f, 48.0f, 12.0f }, Justification::centred, f, on ? switchDark : switchFade, 0.55f);
    engraved (g, bottom, { 0.0f, 64.0f, 48.0f, 12.0f }, Justification::centred, f, on ? switchFade : switchDark, 0.55f);

    // weicher Schatten
    {
        const Rectangle<float> r (7.0f, 23.0f, 34.0f, 34.0f);
        const float far = 17.0f * std::sqrt (2.0f);
        fill (g, ellipsePath (r), radial (r.getCentre(), far, far, { { 0.0f, rgba (45, 28, 12, 0.35f) }, { 0.7f, rgba (45, 28, 12, 0.0f) }, { 1.0f, rgba (45, 28, 12, 0.0f) } }));
    }
    // Unterlegscheibe
    {
        const Rectangle<float> r (9.0f, 23.0f, 30.0f, 30.0f);
        const auto p = ellipsePath (r);
        shadow (g, p, rgba (0, 0, 0, 0.45f), 0, 2, 3);
        fill (g, p, radialCircleAt (r, 0.4f, 0.3f, { { 0.0f, Colours::white }, { 0.4f, hex (0xcbc4b6) }, { 1.0f, hex (0x847b6d) } }));
        innerShadow (g, p, rgba (0, 0, 0, 0.3f), 0, -1, 1);
    }
    // Sechskantmutter
    auto hexPath = [] (Rectangle<float> r)
    {
        Path p;
        p.startNewSubPath (r.getRelativePoint (0.25f, 0.03f));
        p.lineTo (r.getRelativePoint (0.75f, 0.03f));
        p.lineTo (r.getRelativePoint (1.0f, 0.5f));
        p.lineTo (r.getRelativePoint (0.75f, 0.97f));
        p.lineTo (r.getRelativePoint (0.25f, 0.97f));
        p.lineTo (r.getRelativePoint (0.0f, 0.5f));
        p.closeSubPath();
        return p;
    };
    g.setColour (rgba (30, 18, 6, 0.55f));
    g.fillPath (hexPath ({ 12.0f, 28.0f, 24.0f, 24.0f }));
    {
        const Rectangle<float> r (12.0f, 26.0f, 24.0f, 24.0f);
        fill (g, hexPath (r), linear (r, 160, { { 0.0f, hex (0xfbfaf6) }, { 0.45f, hex (0xbdb6a8) }, { 1.0f, hex (0x7f776a) } }));
    }
    // Buchse
    {
        const Rectangle<float> r (17.0f, 31.0f, 14.0f, 14.0f);
        fill (g, ellipsePath (r), radialCircleAt (r, 0.4f, 0.35f, { { 0.0f, hex (0xe9e5dc) }, { 0.7f, hex (0x6c655a) }, { 1.0f, hex (0x3c372f) } }));
    }
    // Hebel: weicher Schatten, Hebel, Kugel
    const float shTop = on ? 16.0f : 40.0f, levTop = on ? 20.0f : 38.0f, ballTop = on ? 13.0f : 51.0f;
    {
        Path p = roundPath ({ 24.0f, shTop, 9.0f, 26.0f }, 4.5f);
        DropShadow (rgba (20, 10, 3, 0.35f), 2, {}).drawForPath (g, p);
    }
    {
        const Rectangle<float> r (20.5f, levTop, 7.0f, 18.0f);
        const auto p = roundPath (r, 3.0f);
        shadow (g, p, rgba (0, 0, 0, 0.4f), 0, 1, 1);
        fill (g, p, linear (r, 90, { { 0.0f, hex (0x7d766b) }, { 0.45f, hex (0xf6f3ec) }, { 1.0f, hex (0xa39b8e) } }));
    }
    {
        const Rectangle<float> r (18.0f, ballTop, 12.0f, 12.0f);
        const auto p = ellipsePath (r);
        shadow (g, p, rgba (0, 0, 0, 0.45f), 0, 2, 2);
        fill (g, p, radialCircleAt (r, 0.38f, 0.32f, { { 0.0f, Colours::white }, { 0.4f, hex (0xcfc9bd) }, { 1.0f, hex (0x7a7266) } }));
    }
}

//==============================================================================
// Schiebeschalter

SlideSwitch::SlideSwitch (RangedAudioParameter& p, const String& left, const String& right, bool rightOn)
    : Button ({}), a (left), b (right), rightWhenOn (rightOn), attachment (p, *this)
{
    setClickingTogglesState (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void SlideSwitch::paintButton (Graphics& g, bool, bool)
{
    const bool isRight = getToggleState() == rightWhenOn;
    g.addTransform (AffineTransform::translation ((float) margin, (float) margin));

    const auto f = font (Face::bold, 11.0f, 0.12f);
    engraved (g, a, { 0.0f, 0.0f, 46.0f, 12.0f }, Justification::centred, f, isRight ? switchFade : switchDark, 0.55f);
    engraved (g, b, { 46.0f, 0.0f, 46.0f, 12.0f }, Justification::centred, f, isRight ? switchDark : switchFade, 0.55f);

    {
        const Rectangle<float> r (-2.0f, 15.0f, 96.0f, 26.0f);
        const auto p = roundPath (r, 4.0f);
        shadow (g, p, rgba (0, 0, 0, 0.35f), 0, 2, 3);
        fill (g, p, linear (r, 180, { { 0.0f, hex (0xfbf9f3) }, { 0.5f, hex (0xb7b0a2) }, { 1.0f, hex (0x7d7567) } }));
    }
    {
        const Rectangle<float> r (0.0f, 17.0f, 92.0f, 22.0f);
        const auto p = roundPath (r, 3.0f);
        fill (g, p, linear (r, 180, { { 0.0f, hex (0x0b0705) }, { 0.6f, hex (0x241810) }, { 1.0f, hex (0x3a2a1f) } }));
        innerShadow (g, p, rgba (0, 0, 0, 0.9f), 0, 4, 5);
    }
    const float tx = isRight ? 47.0f : 3.0f;
    {
        Path sh = roundPath ({ tx, 21.0f, 42.0f, 17.0f }, 2.0f);
        DropShadow (rgba (0, 0, 0, 0.6f), 2, {}).drawForPath (g, sh);
    }
    {
        const Rectangle<float> r (tx, 18.0f, 42.0f, 17.0f);
        const auto p = roundPath (r, 2.0f);
        g.setColour (hex (0x5d564b));
        g.fillPath (p, AffineTransform::translation (0, 2));
        Graphics::ScopedSaveState st (g);
        g.reduceClipRegion (p);
        for (float x = 0.0f; x < 42.0f; x += 4.0f)
        {
            g.setColour (hex (0xece8df)); g.fillRect (r.getX() + x, r.getY(), 2.0f, r.getHeight());
            g.setColour (hex (0x8f887b)); g.fillRect (r.getX() + x + 2.0f, r.getY(), 2.0f, r.getHeight());
        }
        g.setFillType (linear (r, 180, { { 0.0f, rgba (255, 255, 255, 0.65f) }, { 0.4f, rgba (255, 255, 255, 0.0f) }, { 1.0f, rgba (0, 0, 0, 0.25f) } }));
        g.fillRect (r);
        g.setColour (rgba (255, 255, 255, 0.8f));
        g.fillRect (r.withHeight (1.0f));
    }
}

//==============================================================================
// Klaviertaste

PianoKey::PianoKey (RangedAudioParameter& p, const String& label)
    : Button (label), attachment (p, *this)
{
    setClickingTogglesState (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void PianoKey::setPowered (bool p)
{
    if (p != powered) { powered = p; repaint(); }
}

void PianoKey::paintButton (Graphics& g, bool, bool)
{
    const bool d = getToggleState();
    const bool lit = d && powered;
    const Rectangle<float> body (0.0f, d ? 5.0f : 0.0f, 62.0f, 41.0f);
    const auto p = roundPath4 (body, 2.0f, 5.0f);

    if (d)
    {
        shadow (g, p, rgba (0, 0, 0, 0.6f), 0, 2, 2);
        shadow (g, p, hex (0xa8997a), 0, 1, 0);
    }
    else
    {
        shadow (g, p, rgba (0, 0, 0, 0.55f), 0, 7, 6);
        shadow (g, p, hex (0xa8997a), 0, 5, 0);
        shadow (g, p, hex (0xc7b996), 0, 2, 0);
    }
    fill (g, p, linear (body, 180, { { 0.0f, hex (0xfdf9ef) }, { 0.65f, hex (0xede4d0) }, { 1.0f, hex (0xd3c5a8) } }));
    fill (g, p, radial (body.getRelativePoint (0.5f, 0.0f), body.getWidth() * 0.9f, body.getHeight() * 0.4f,
                        { { 0.0f, rgba (255, 255, 255, 0.8f) }, { 0.7f, rgba (255, 255, 255, 0.0f) }, { 1.0f, rgba (255, 255, 255, 0.0f) } }));
    innerShadow (g, p, rgba (255, 255, 255, d ? 0.7f : 0.9f), 0, 1, 0);

    // Anzeige-Schlitz mit Leuchtstreifen
    const Rectangle<float> slot (body.getX() + 17.0f, body.getY() + 6.0f, 28.0f, 6.0f);
    const auto slotPath = roundPath (slot, 3.0f);
    shadow (g, slotPath, rgba (255, 255, 255, 0.8f), 0, 1, 0);
    g.setColour (hex (0x3a2c20));
    g.fillPath (slotPath);
    innerShadow (g, slotPath, rgba (0, 0, 0, 0.6f), 0, 1, 1);

    const Rectangle<float> lamp (body.getX() + 18.0f, body.getY() + 7.0f, 26.0f, 4.0f);
    const auto lampPath = roundPath (lamp, 2.0f);
    if (lit)
    {
        shadow (g, lampPath, rgba (255, 150, 40, 0.9f), 0, 0, 6);
        fill (g, lampPath, linear (lamp, 180, { { 0.0f, hex (0xffe0a0) }, { 0.5f, hex (0xffb347) }, { 1.0f, hex (0xe07a1a) } }));
    }
    else
    {
        fill (g, lampPath, linear (lamp, 180, { { 0.0f, hex (0x8a7258) }, { 1.0f, hex (0x5e4a37) } }));
        innerShadow (g, lampPath, rgba (0, 0, 0, 0.5f), 0, 1, 1);
    }

    g.setFont (font (Face::bold, 12.0f, 0.16f));
    g.setColour (ink);
    g.drawText (getButtonText(), Rectangle<float> (body.getX(), body.getBottom() - 7.0f - 12.0f, 62.0f, 12.0f), Justification::centred, false);
}

//==============================================================================
// Power

PowerJewel::PowerJewel (RangedAudioParameter& p)
    : Button ({}), attachment (p, *this)
{
    setClickingTogglesState (true);
    setMouseCursor (MouseCursor::PointingHandCursor);
    pb::setTooltipKey (*this, "tip.power");
}

bool PowerJewel::hitTest (int x, int y)
{
    return getLocalBounds().toFloat().getCentre().getDistanceFrom ({ (float) x, (float) y }) <= 18.0f;
}

void PowerJewel::paintButton (Graphics& g, bool, bool down)
{
    const bool on = ! getToggleState();   // Parameter ist "Bypass"
    const auto c = getLocalBounds().toFloat().getCentre();
    const auto btn = Rectangle<float> (36.0f, 36.0f).withCentre (c.translated (0.0f, down ? 1.0f : 0.0f));
    const auto bp = ellipsePath (btn);

    shadow (g, bp, rgba (0, 0, 0, 0.5f), 0, 4, 6);
    shadow (g, bp, hex (0x5e5648), 0, down ? 1.0f : 2.0f, 0);
    fill (g, bp, radialCircleAt (btn, 0.35f, 0.28f, { { 0.0f, Colours::white }, { 0.3f, hex (0xd6cfc2) }, { 0.75f, hex (0x8c8476) }, { 1.0f, hex (0x5e5648) } }));
    innerShadow (g, bp, rgba (255, 255, 255, 0.9f), 0, 1, 0);
    innerShadow (g, bp, rgba (0, 0, 0, 0.3f), 0, -2, 2);

    const auto sock = Rectangle<float> (22.0f, 22.0f).withCentre (btn.getCentre());
    const auto sp = ellipsePath (sock);
    fill (g, sp, linear (sock, 180, { { 0.0f, hex (0x4e463a) }, { 1.0f, hex (0xb9b1a2) } }));
    innerShadow (g, sp, rgba (0, 0, 0, 0.7f), 0, 1, 2);

    const auto jewel = Rectangle<float> (18.0f, 18.0f).withCentre (btn.getCentre());
    const auto jp = ellipsePath (jewel);
    if (on)
        shadow (g, jp, rgba (255, 80, 30, 0.55f), 0, 0, 12, 3);
    fill (g, jp, on ? radialCircleAt (jewel, 0.5f, 0.55f, { { 0.0f, hex (0xffb08a) }, { 0.4f, hex (0xff4a1a) }, { 0.85f, hex (0x8f1206) }, { 1.0f, hex (0x8f1206) } })
                    : radialCircleAt (jewel, 0.5f, 0.55f, { { 0.0f, hex (0x8a4a3c) }, { 0.5f, hex (0x4a140c) }, { 1.0f, hex (0x220806) } }));
    // 8 Facetten
    for (int i = 0; i < 8; ++i)
    {
        Path seg;
        seg.addPieSegment (jewel, degreesToRadians (45.0f * (float) i), degreesToRadians (45.0f * (float) (i + 1)), 0.0f);
        g.setColour (i % 2 == 0 ? rgba (255, 255, 255, 0.14f) : rgba (0, 0, 0, 0.18f));
        g.fillPath (seg);
    }
    fill (g, jp, radialCircleAt (jewel, 0.36f, 0.28f, { { 0.0f, rgba (255, 255, 255, 0.85f) }, { 0.22f, rgba (255, 255, 255, 0.0f) }, { 1.0f, rgba (255, 255, 255, 0.0f) } }));
    innerShadow (g, jp, rgba (0, 0, 0, on ? 0.45f : 0.6f), 0, -2, 3);
}

//==============================================================================
// Pfeiltaste

BakeliteArrow::BakeliteArrow (bool r, bool s) : Button ({}), right (r), small (s)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
}

bool BakeliteArrow::hitTest (int x, int y)
{
    return getLocalBounds().reduced (margin).contains (x, y);
}

void BakeliteArrow::paintButton (Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced ((float) margin);
    const float edge = small ? 2.0f : 3.0f;
    if (down)
        r = r.translated (0.0f, edge - 1.0f);
    const auto p = roundPath (r, small ? 3.0f : 4.0f);

    shadow (g, p, rgba (0, 0, 0, 0.5f), 0, down ? 2.0f : (small ? 3.0f : 4.0f), small ? 4.0f : 5.0f);
    shadow (g, p, hex (0x0d0805), 0, down ? 1.0f : edge, 0);
    fill (g, p, linear (r, 180, { { 0.0f, hex (0x4d3c31) }, { 1.0f, hex (0x1e1611) } }));
    fill (g, p, radial (r.getRelativePoint (0.5f, 0.15f), r.getWidth() * 0.9f, r.getHeight() * 0.6f,
                        { { 0.0f, rgba (255, 235, 210, highlighted ? 0.36f : 0.28f) }, { 0.7f, rgba (255, 235, 210, 0.0f) }, { 1.0f, rgba (255, 235, 210, 0.0f) } }));
    innerShadow (g, p, rgba (255, 235, 210, 0.35f), 0, 1, 0);

    // Dreieck (SVG 10 x 10: M7 1 L2 5 L7 9)
    const float sz = small ? 8.0f : 10.0f, k = sz / 10.0f;
    const auto o = r.getCentre() - Point<float> (sz * 0.5f, sz * 0.5f);
    Path tri;
    if (right) tri.addTriangle (o.x + 3 * k, o.y + 1 * k, o.x + 8 * k, o.y + 5 * k, o.x + 3 * k, o.y + 9 * k);
    else       tri.addTriangle (o.x + 7 * k, o.y + 1 * k, o.x + 2 * k, o.y + 5 * k, o.x + 7 * k, o.y + 9 * k);
    g.setColour (hex (0xeadfc8));
    g.fillPath (tri);
}

//==============================================================================
// Papier-Etikett

PaperLabel::PaperLabel (bool isPreset) : preset (isPreset)
{
    setInterceptsMouseClicks (false, false);
}

void PaperLabel::setTexts (const String& m, const String& n)
{
    if (m != mainText || n != numberText)
    {
        mainText = m;
        numberText = n;
        repaint();
    }
}

void PaperLabel::paint (Graphics& g)
{
    const auto frame = getLocalBounds().toFloat().reduced ((float) margin);
    const float pad = preset ? 4.0f : 3.0f;
    const auto fp = roundPath (frame, preset ? 3.0f : 2.0f);

    shadow (g, fp, rgba (255, 255, 255, 0.8f), 0, 1, 0);
    fill (g, fp, linear (frame, 180, { { 0.0f, hex (0x1e1209) }, { 0.5f, hex (0x3d2617) }, { 1.0f, hex (0x5a3a24) } }));
    innerShadow (g, fp, rgba (0, 0, 0, 0.8f), 0, preset ? 3.0f : 2.0f, preset ? 4.0f : 3.0f);
    if (preset)
        innerShadow (g, fp, rgba (255, 220, 180, 0.2f), 0, -1, 0);

    const auto paper = frame.reduced (pad);
    Graphics::ScopedSaveState st (g);
    g.addTransform (AffineTransform::rotation (degreesToRadians (preset ? -0.4f : 0.5f), paper.getCentreX(), paper.getCentreY()));
    const auto pp = roundPath (paper, 1.0f);
    g.reduceClipRegion (pp);
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (paperTex(), paper);
    innerShadow (g, pp, rgba (0, 0, 0, 0.45f), 0, preset ? 2.0f : 1.0f, preset ? 3.0f : 2.0f);

    if (preset)
    {
        const auto inner = paper.reduced (10.0f, 0.0f);
        g.setFont (font (Face::elite, 11.0f));
        g.setColour (hex (0x8a3b26));
        g.drawText (numberText, inner, Justification::centredRight, false);
        g.setFont (font (Face::elite, 15.0f));
        g.setColour (hex (0x2b221a).withAlpha (0.9f));
        g.drawText (mainText, inner.withTrimmedRight (40.0f), Justification::centredLeft, true);
    }
    else
    {
        g.setFont (font (Face::elite, 12.0f));
        g.setColour (hex (0x2b221a).withAlpha (0.9f));
        g.drawText (mainText, paper, Justification::centred, false);
    }
}

//==============================================================================
// Skalenfenster

namespace
{
    constexpr float X0 = 36.0f, SW = 554.0f;
}

ScaleWindow::ScaleWindow (RangedAudioParameter& p) : parameter (p)
{
    setMouseCursor (MouseCursor::LeftRightResizeCursor);
    pb::setTooltipKey (*this, "tip.scale");
}

void ScaleWindow::setPowered (bool p)
{
    if (p != powered) { powered = p; repaint(); }
}

void ScaleWindow::refresh()
{
    const float hz = parameter.convertFrom0to1 (parameter.getValue());
    if (std::abs (hz - shownHz) > 1.0e-3f)
    {
        shownHz = hz;
        repaint();
    }
}

void ScaleWindow::resized()
{
    renderStatic();
}

void ScaleWindow::renderStatic()
{
    const float scaleF = 2.0f;
    const auto area = getLocalBounds().toFloat();
    const auto glass = roundPath (area, 4.0f);

    for (int variant = 0; variant < 2; ++variant)
    {
        const bool on = variant == 0;
        auto img = softwareImage (roundToInt (area.getWidth() * scaleF), roundToInt (area.getHeight() * scaleF));
        Graphics g (img);
        g.addTransform (AffineTransform::scale (scaleF));
        g.reduceClipRegion (glass);

        // Glas
        if (on)
        {
            g.setFillType (linear (area, 180, { { 0.0f, hex (0x1d130b) }, { 1.0f, hex (0x2a1a0d) } }));
            g.fillRect (area);
            g.setFillType (radial (area.getRelativePoint (0.5f, 1.05f), area.getWidth() * 0.7f, area.getHeight() * 0.95f,
                                   { { 0.0f, rgba (255, 150, 50, 0.34f) }, { 0.45f, rgba (255, 120, 40, 0.10f) }, { 0.75f, rgba (0, 0, 0, 0.0f) }, { 1.0f, rgba (0, 0, 0, 0.0f) } }));
            g.fillRect (area);
        }
        else
        {
            g.setFillType (linear (area, 180, { { 0.0f, hex (0x140d08) }, { 1.0f, hex (0x1c130c) } }));
            g.fillRect (area);
        }
        innerShadow (g, glass, rgba (0, 0, 0, 0.9f), 0, 5, 10);
        innerShadow (g, glass, rgba (0, 0, 0, 0.6f), 0, -2, 4);

        const Colour amber = on ? amberOn : amberOff;
        const Colour glow = on ? rgba (255, 160, 60, 0.55f) : Colours::transparentBlack;

        // Zahlen
        const char* nums[] = { "44", "86", "172", "345", "690", "1.4k", "2.7k", "5.5k", "11k", "22k", "44.1k" };
        const auto numFont = font (Face::semiBold, 14.0f, 0.02f);
        for (int i = 0; i <= 10; ++i)
        {
            const float x = X0 + (float) i * SW / 10.0f;
            glowText (g, nums[i], { x - 30.0f, 9.0f, 60.0f, 14.0f }, Justification::centred, numFont, amber, glow);
        }

        // Striche
        Path ticks;
        for (int o = 0; o <= 10; ++o)
        {
            ticks.addRectangle (X0 + (float) o * SW / 10.0f - 1.0f, 28.0f, 2.0f, 14.0f);
            if (o < 10)
                for (int m = 1; m < 4; ++m)
                    ticks.addRectangle (X0 + ((float) o + (float) m / 4.0f) * SW / 10.0f - 0.5f, 33.0f, 1.0f, 8.0f);
        }
        if (on)
            DropShadow (glow, blurRadius (6.0f), {}).drawForPath (g, ticks);
        g.setColour (amber);
        g.fillPath (ticks);
        g.setColour (amber.withMultipliedAlpha (0.7f));
        g.fillRect (X0, 46.0f, SW, 1.0f);

        // Sender-Marken
        struct Station { const char* t; float hz; };
        const auto stFont = font (Face::bold, 10.0f, 0.18f);
        for (auto st : { Station { "GHOST", 345.0f }, Station { "TOY", 2700.0f }, Station { "AM", 11025.0f },
                         Station { "SAMPLER", 22050.0f }, Station { "HI-FI", 44100.0f } })
        {
            const float x = X0 + hzToScale (st.hz) * SW;
            g.setColour (amber.withMultipliedAlpha (0.85f));
            g.fillEllipse (x - 2.5f, 60.0f, 5.0f, 5.0f);
            g.setColour (amber.withMultipliedAlpha (0.8f));
            g.setFont (stFont);
            // CSS letter-spacing hängt auch hinter dem letzten Buchstaben Abstand an
            g.drawText (st.t, Rectangle<float> (x - 50.0f, 70.0f, 100.0f + 1.8f, 10.0f), Justification::centred, false);
        }

        g.setColour (amber.withMultipliedAlpha (0.75f));
        g.setFont (font (Face::bold, 10.0f, 0.2f));
        g.drawText ("RESAMPLE FREQUENCY", Rectangle<float> (X0, 99.0f, 300.0f, 10.0f), Justification::centredLeft, false);

        (on ? staticOn : staticOff) = img;
    }

    // Staub + Spiegelung (über dem Zeiger)
    overlay = softwareImage (roundToInt (area.getWidth() * scaleF), roundToInt (area.getHeight() * scaleF));
    {
        Graphics g (overlay);
        g.addTransform (AffineTransform::scale (scaleF));
        g.reduceClipRegion (glass);
        g.setImageResamplingQuality (Graphics::highResamplingQuality);
        g.setOpacity (0.55f);
        g.drawImage (dustTex(), area);
        g.setOpacity (1.0f);
        g.setFillType (radial (area.getRelativePoint (0.3f, -0.2f), area.getWidth() * 1.2f, area.getHeight() * 0.7f,
                               { { 0.0f, rgba (255, 255, 255, 0.16f) }, { 0.55f, rgba (255, 255, 255, 0.04f) }, { 0.56f, rgba (255, 255, 255, 0.0f) }, { 1.0f, rgba (255, 255, 255, 0.0f) } }));
        g.fillRect (area);
        g.setFillType (linear (area, 180, { { 0.0f, rgba (0, 0, 0, 0.0f) }, { 0.7f, rgba (0, 0, 0, 0.0f) }, { 1.0f, rgba (0, 0, 0, 0.35f) } }));
        g.fillRect (area);
        // 1 px schwarze Kante (inset 0 0 0 1px)
        g.setColour (Colours::black);
        g.strokePath (glass, PathStrokeType (2.0f));
    }
}

void ScaleWindow::paint (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    g.drawImage (powered ? staticOn : staticOff, area);

    const float hz = parameter.convertFrom0to1 (parameter.getValue());
    const float v = hzToScale (hz);
    const Colour amber = powered ? amberOn : amberOff;

    // Wert unten rechts
    const String freq = hz >= 1000.0f ? String (hz / 1000.0f, 1) + " kHz" : String (roundToInt (hz)) + " Hz";
    glowText (g, freq, { area.getRight() - 36.0f - 200.0f, 95.0f, 200.0f, 17.0f }, Justification::centredRight,
              font (Face::bold, 17.0f, 0.04f), amber, powered ? rgba (255, 160, 60, 0.55f) : Colours::transparentBlack);

    // Zeiger mit Schatten
    {
        Path sh;
        sh.addRectangle (X0 + v * SW + 2.0f, 8.0f, 3.0f, 112.0f);
        DropShadow (rgba (0, 0, 0, 0.45f), 2, {}).drawForPath (g, sh);
        const auto needle = roundPath ({ X0 + v * SW - 1.0f, 4.0f, 2.0f, 114.0f }, 1.0f);
        if (powered)
            shadow (g, needle, rgba (255, 90, 50, 0.75f), 0, 0, 6);
        g.setColour (powered ? hex (0xe8553b) : hex (0x6e3427));
        g.fillPath (needle);
    }

    g.drawImage (overlay, area);
}

void ScaleWindow::setFromX (float x)
{
    const float v = (x - X0) / SW;
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (scaleToHz (v)));
}

void ScaleWindow::mouseDown (const MouseEvent& e)
{
    parameter.beginChangeGesture();
    setFromX (e.position.x);
}

void ScaleWindow::mouseDrag (const MouseEvent& e) { setFromX (e.position.x); }
void ScaleWindow::mouseUp (const MouseEvent&)    { parameter.endChangeGesture(); }

//==============================================================================
// Editor

HeirloomEditor::HeirloomEditor (HeirloomProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      rate (par (p, "rate"), Knob::Variant::main, Knob::Scale::none, "Resample"),
      sat (par (p, "satDepth"), Knob::Variant::module, Knob::Scale::pct, "Saturation"),
      move (par (p, "moveDepth"), Knob::Variant::module, Knob::Scale::pct, "Movement"),
      chorus (par (p, "chorusDepth"), Knob::Variant::module, Knob::Scale::pct, "Chorus"),
      noise (par (p, "noiseLevel"), Knob::Variant::module, Knob::Scale::pct, "Noise"),
      bits (par (p, "bits"), Knob::Variant::small, Knob::Scale::bits, "Bits"),
      loss (par (p, "tapeLoss"), Knob::Variant::small, Knob::Scale::pct, "Tape Loss"),
      mix (par (p, "mix"), Knob::Variant::small, Knob::Scale::pct, "Mix"),
      output (par (p, "output"), Knob::Variant::small, Knob::Scale::db, "Level"),
      satOn (par (p, "satOn"), "ON", "OFF"),
      moveOn (par (p, "moveOn"), "ON", "OFF"),
      chorusOn (par (p, "chorusOn"), "ON", "OFF"),
      autoGain (par (p, "autoGain"), "AUTO", "OFF"),
      // Auswahl-Parameter: Index 0 = Tube / Random / Slow liegt im Design rechts
      satMode (par (p, "satMode"), "TAPE", "TUBE", false),
      moveMode (par (p, "moveMode"), "SINE", "RANDOM", false),
      chorusMode (par (p, "chorusMode"), "FAST", "SLOW", false),
      noisePost (par (p, "noisePost"), "PRE", "POST", true),
      pre (par (p, "pre"), "PRE"),
      post (par (p, "post"), "POST"),
      hpf (par (p, "hpf"), "HPF"),
      power (par (p, "bypass")),
      window (par (p, "rate"))
{
    for (Component* c : std::initializer_list<Component*> {
             &window, &rate, &sat, &move, &chorus, &noise, &bits, &loss, &mix, &output, &satOn, &moveOn, &chorusOn, &autoGain,
             &satMode, &moveMode, &chorusMode, &noisePost, &pre, &post, &hpf, &power, &presetLabel, &noiseLabel,
             &presetPrev, &presetNext, &noisePrev, &noiseNext })
        addAndMakeVisible (c);

    pb::setTooltipKey (pre, "tip.pre");
    pb::setTooltipKey (post, "tip.post");
    pb::setTooltipKey (hpf, "tip.hpf");
    pb::setTooltipKey (satMode, "tip.satMode");
    pb::setTooltipKey (moveMode, "tip.moveMode");
    pb::setTooltipKey (chorusMode, "tip.chorusMode");
    pb::setTooltipKey (noisePost, "tip.noisePost");
    pb::setTooltipKey (autoGain, "tip.autoGain");
    presetPrev.setTooltip ("Preset");
    presetNext.setTooltip ("Preset");
    pb::setTooltipKey (noisePrev, "tip.noiseSource");
    pb::setTooltipKey (noiseNext, "tip.noiseSource");

    noisePrev.onClick = [this] { stepNoise (-1); };
    noiseNext.onClick = [this] { stepNoise (1); };
    presetPrev.onClick = [this] { stepPreset (-1); };
    presetNext.onClick = [this] { stepPreset (1); };

    setOpaque (true);
    setSize (W, H);
    timerCallback();
    startTimerHz (20);
}

HeirloomEditor::~HeirloomEditor() = default;

float HeirloomEditor::value (const char* id) const
{
    return proc.param (id);
}

void HeirloomEditor::stepNoise (int delta)
{
    auto& p = par (proc, "noiseType");
    const int count = heirloom::noiseNames().size();
    const int idx = (roundToInt (p.convertFrom0to1 (p.getValue())) + delta + count) % count;
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 ((float) idx));
    p.endChangeGesture();
    timerCallback();
}

void HeirloomEditor::stepPreset (int delta)
{
    const int n = proc.getNumPrograms();
    proc.setCurrentProgram ((proc.getCurrentProgram() + delta + n) % n);
    timerCallback();
}

void HeirloomEditor::timerCallback()
{
    // Etiketten
    {
        auto& p = par (proc, "noiseType");
        noiseLabel.setTexts (heirloom::noiseNames()[roundToInt (p.convertFrom0to1 (p.getValue()))]);
        const int prog = proc.getCurrentProgram();
        const int n = proc.getNumPrograms();
        presetLabel.setTexts (proc.getProgramName (prog), String (prog + 1).paddedLeft ('0', 2) + "/" + String (n).paddedLeft ('0', 2));
    }

    Shown now;
    now.bypass   = par (proc, "bypass").getValue() >= 0.5f;
    now.satOn    = value ("satOn") > 0.5f;
    now.moveOn   = value ("moveOn") > 0.5f;
    now.chorusOn = value ("chorusOn") > 0.5f;
    now.noiseLit = ! now.bypass && value ("noiseLevel") > 0.001f;
    now.bits = String (roundToInt (value ("bits"))) + " bit";
    now.loss = pctText (value ("tapeLoss"));
    now.mix  = pctText (value ("mix"));
    now.out  = dbText (value ("output"));

    const bool on = ! now.bypass;
    sat.setDimmed (! now.satOn || ! on);
    move.setDimmed (! now.moveOn || ! on);
    chorus.setDimmed (! now.chorusOn || ! on);
    for (auto* k : { &noise, &bits, &loss, &mix, &output, &rate })
        k->setDimmed (! on);
    for (auto* k : { &pre, &post, &hpf })
        k->setPowered (on);
    window.setPowered (on);
    window.refresh();

    if (! shownValid || ! (now == shown))
    {
        const bool states = ! shownValid || now.bypass != shown.bypass || now.satOn != shown.satOn || now.moveOn != shown.moveOn
                         || now.chorusOn != shown.chorusOn || now.noiseLit != shown.noiseLit;
        shown = now;
        shownValid = true;
        if (states)
            repaint();
        else
        {
            repaint (346, 274, 70, 20);   // Bits
            repaint (489, 274, 70, 20);   // Tape Loss
            repaint (755, 452, 150, 18);  // Mix / Level
        }
    }
}

void HeirloomEditor::resized()
{
    // Kopfzeile: Logo und Modelltext hinter dem Power-Text (wie das Flex-Layout im Mockup)
    {
        const float wPower = jmax (textWidth (font (Face::bold, 12.0f, 0.18f), "POWER"),
                                   textWidth (font (Face::bold, 11.0f, 0.16f), "BYPASS"),
                                   textWidth (font (Face::bold, 11.0f, 0.16f), "ACTIVE"));
        logoX = std::round (92.0f + wPower + 18.0f);
        modelX = logoX + 196.0f + 18.0f;
    }

    const int pm = PowerJewel::margin;
    power.setBounds (46 - pm, 44 - pm, 36 + 2 * pm, 36 + 2 * pm);

    const int am = BakeliteArrow::margin;
    presetPrev.setBounds (642 - am, 49 - am, 26 + 2 * am, 26 + 2 * am);
    presetNext.setBounds (888 - am, 49 - am, 26 + 2 * am, 26 + 2 * am);
    const int lm = PaperLabel::margin;
    presetLabel.setBounds (676 - lm, 44 - lm, 204 + 2 * lm, 36 + 2 * lm);

    window.setBounds (53, 105, 626, 122);

    pre.setBounds (51, 252, 62, 46 + PianoKey::extra);
    post.setBounds (117, 252, 62, 46 + PianoKey::extra);
    hpf.setBounds (183, 252, 62, 46 + PianoKey::extra);

    auto placeKnob = [] (Knob& k, float cx, float cy)
    {
        const int s = k.componentSize();
        k.setBounds (roundToInt (cx - (float) s * 0.5f), roundToInt (cy - (float) s * 0.5f), s, s);
    };
    placeKnob (bits, 276 + 32, 244 + 32);
    placeKnob (loss, 419 + 32, 244 + 32);
    placeKnob (rate, 812, 192.5f);

    // Saturation / Movement / Chorus
    auto module = [&] (int col, Knob& k, ToggleSwitch& t, SlideSwitch& s)
    {
        const float mid = colMid (col);
        placeKnob (k, mid, 365 + 55);
        t.setBounds (roundToInt (mid - 78), 479, 48, 76);
        const int sm = SlideSwitch::margin;
        s.setBounds (roundToInt (mid - 14) - sm, 479 + 18 - sm, 92 + 2 * sm, 40 + 2 * sm);
    };
    module (0, sat, satOn, satMode);
    module (1, move, moveOn, moveMode);
    module (3, chorus, chorusOn, chorusMode);

    // Noise
    {
        const float mid = colMid (2);
        placeKnob (noise, mid, 369 + 55);
        const int x0 = roundToInt (mid - 80);
        noisePrev.setBounds (x0 - am, 485 - am, 20 + 2 * am, 22 + 2 * am);
        noiseLabel.setBounds (x0 + 24 - lm, 485 - lm, 112 + 2 * lm, 22 + 2 * lm);
        noiseNext.setBounds (x0 + 140 - am, 485 - am, 20 + 2 * am, 22 + 2 * am);
        const int sm = SlideSwitch::margin;
        noisePost.setBounds (roundToInt (mid - 46) - sm, 513 - sm, 92 + 2 * sm, 40 + 2 * sm);
    }

    // Output
    placeKnob (mix, 759 + 32, 374.5f + 32);
    placeKnob (output, 833 + 32, 374.5f + 32);
    {
        const float wAg = textWidth (font (Face::bold, 12.0f, 0.18f), "AUTO");
        const float rowW = 48.0f + 10.0f + wAg;
        autoGain.setBounds (roundToInt (colMid (4) - rowW * 0.5f), 471, 48, 76);
    }

    renderBackground();
}

void HeirloomEditor::renderBackground()
{
    const float scaleF = 2.0f;
    background = Image (Image::RGB, roundToInt (W * scaleF), roundToInt (H * scaleF), false, SoftwareImageType());
    Graphics g (background);
    g.addTransform (AffineTransform::scale (scaleF));
    g.setImageResamplingQuality (Graphics::highResamplingQuality);

    const Rectangle<float> full (0.0f, 0.0f, (float) W, (float) H);
    g.fillAll (hex (0x140b06));

    // 1) Nussbaum-Gehäuse
    {
        const auto box = roundPath (full, 18.0f);
        Graphics::ScopedSaveState st (g);
        g.reduceClipRegion (box);
        g.setColour (hex (0x4a2b18));
        g.fillRect (full);
        g.drawImage (woodTex(), full);
        // 2) Lack-Glanz
        g.setFillType (linear (full, 180, { { 0.0f, rgba (255, 226, 190, 0.16f) }, { 0.12f, rgba (255, 226, 190, 0.02f) },
                                            { 0.6f, rgba (0, 0, 0, 0.0f) }, { 1.0f, rgba (0, 0, 0, 0.22f) } }));
        g.fillRect (full);
        innerShadow (g, box, rgba (255, 225, 190, 0.35f), 0, 2, 1);
        innerShadow (g, box, rgba (0, 0, 0, 0.55f), 0, -4, 8);
        innerShadow (g, box, rgba (0, 0, 0, 0.28f), 4, 0, 8);
        innerShadow (g, box, rgba (0, 0, 0, 0.28f), -4, 0, 8);
    }

    // 3) Fuge
    {
        const Rectangle<float> r (14.0f, 14.0f, 932.0f, 572.0f);
        const auto p = roundPath (r, 9.0f);
        shadow (g, p, rgba (255, 220, 180, 0.22f), 0, 1, 0);
        g.setColour (hex (0x1c0f07));
        g.fillPath (p);
        innerShadow (g, p, rgba (0, 0, 0, 0.9f), 0, 3, 6);
    }

    // 4) Frontplatte
    const Rectangle<float> plate (18.0f, 18.0f, 924.0f, 564.0f);
    {
        const auto p = roundPath (plate, 6.0f);
        shadow (g, p, rgba (0, 0, 0, 0.6f), 0, 4, 8);
        shadow (g, p, rgba (0, 0, 0, 0.6f), 0, 1, 2);
        Graphics::ScopedSaveState st (g);
        g.reduceClipRegion (p);
        g.setColour (hex (0xe6dcc6));
        g.fillRect (plate);
        g.drawImage (faceplateTex(), plate);
        innerShadow (g, p, rgba (90, 65, 30, 0.2f), 0, 0, 22);
        innerShadow (g, p, rgba (90, 70, 40, 0.3f), -2, 0, 0);
        innerShadow (g, p, rgba (90, 70, 40, 0.4f), 0, -2, 0);
        innerShadow (g, p, rgba (255, 255, 255, 0.4f), 2, 0, 0);
        innerShadow (g, p, rgba (255, 255, 255, 0.8f), 0, 2, 0);
    }

    // 5) Schrauben
    drawScrew (g, { 24.0f, 24.0f }, 35.0f);
    drawScrew (g, { 921.0f, 24.0f }, -20.0f);
    drawScrew (g, { 24.0f, 561.0f }, 80.0f);
    drawScrew (g, { 921.0f, 561.0f }, 10.0f);

    //--- Kopfzeile ---------------------------------------------------------------
    engraved (g, "POWER", { 92.0f, 49.0f, 80.0f, 13.0f }, Justification::centredLeft, font (Face::bold, 12.0f, 0.18f), ink);

    // Messing-Logoschild
    {
        const Rectangle<float> r (logoX, 42.0f, 196.0f, 40.0f);
        const auto p = roundPath (r, 4.0f);
        shadow (g, p, rgba (0, 0, 0, 0.45f), 0, 4, 6);
        shadow (g, p, hex (0x6e5226), 0, 2, 0);
        {
            Graphics::ScopedSaveState st (g);
            g.reduceClipRegion (p);
            g.setColour (hex (0xc4a161));
            g.fillRect (r);
            g.drawImage (brassTex(), r);
            innerShadow (g, p, rgba (255, 245, 210, 0.4f), 1, 0, 0);
            innerShadow (g, p, rgba (80, 50, 10, 0.4f), -1, 0, 0);
            innerShadow (g, p, rgba (80, 50, 10, 0.6f), 0, -1, 0);
            innerShadow (g, p, rgba (255, 250, 225, 0.85f), 0, 1, 0);
        }
        for (float rx : { r.getX() + 6.0f, r.getRight() - 14.0f })
        {
            const Rectangle<float> rv (rx, r.getY() + 16.0f, 8.0f, 8.0f);
            const auto rp = ellipsePath (rv);
            shadow (g, rp, rgba (0, 0, 0, 0.5f), 0, 1, 1);
            fill (g, rp, radialCircleAt (rv, 0.35f, 0.3f, { { 0.0f, hex (0xfff3cf) }, { 0.55f, hex (0xb38d48) }, { 1.0f, hex (0x5e4317) } }));
        }
        // Faderhaus-Marke (fh-kuerzel-20.svg) eingraviert wie die Schrift: dunkles Messing, helle Kante darunter
        static const Path mark = Drawable::parseSVGPath (
            "M2.5 8.35C2.5 7.88 2.83 7.3 3.23 7.06L9.38 3.37C9.72 3.17 10.28 3.17 10.62 3.37L16.77 7.06C17.17 7.3 17.5 7.88 17.5 8.35"
            "V14.35C17.5 15.26 16.76 16 15.85 16H4.15C3.24 16 2.5 15.26 2.5 14.35ZM7 10.5C6.45 10.5 6 10.95 6 11.5C6 12.05 6.45 12.5 7 12.5"
            "H13C13.55 12.5 14 12.05 14 11.5C14 10.95 13.55 10.5 13 10.5ZM11 17.25V18.5C11 19.05 10.55 19.5 10 19.5C9.45 19.5 9 19.05 9 18.5"
            "V17.25ZM10 0.5C10.55 0.5 11 0.95 11 1.5V2.02L10.81 1.9C10.37 1.61 9.63 1.61 9.19 1.9L9 2.02V1.5C9 0.95 9.45 0.5 10 0.5Z");
        const float markSize = 18.0f;
        float x = r.getX() + 21.0f;
        const auto mt = AffineTransform::scale (markSize / 20.0f).translated (x, std::round (r.getCentreY() - markSize * 0.5f));
        g.setColour (rgba (255, 240, 200, 0.6f));
        g.fillPath (mark, mt.translated (0.0f, 1.0f));
        g.setColour (hex (0x45300c));
        g.fillPath (mark, mt);
        x += markSize + 7.0f;
        g.setColour (rgba (255, 240, 200, 0.5f));
        g.fillRect (x + 1.0f, r.getCentreY() - 10.0f, 1.0f, 20.0f);
        g.setColour (hex (0x6e5020));
        g.fillRect (x, r.getCentreY() - 10.0f, 1.0f, 20.0f);
        x += 11.0f;
        const auto logoFont = font (Face::script, 31.0f);
        const Rectangle<float> lr (x, r.getY(), r.getRight() - x, r.getHeight());
        g.setFont (logoFont);
        g.setColour (rgba (60, 35, 5, 0.45f));
        g.drawText ("Heirloom", lr.translated (0, -1), Justification::centredLeft, false);
        g.setColour (rgba (255, 240, 200, 0.7f));
        g.drawText ("Heirloom", lr.translated (0, 1), Justification::centredLeft, false);
        g.setColour (hex (0x3b2508));
        g.drawText ("Heirloom", lr, Justification::centredLeft, false);
    }

    engraved (g, "MODEL HL-7", { modelX, 48.5f, 160.0f, 13.0f }, Justification::centredLeft, font (Face::bold, 12.0f, 0.2f), inkTitle, 0.7f);
    engraved (g, "SIGNAL AGEING UNIT", { modelX, 63.5f, 200.0f, 12.0f }, Justification::centredLeft, font (Face::semiBold, 11.0f, 0.16f), hex (0x4a3c2d), 0.7f);
    {
        const auto f = font (Face::bold, 12.0f, 0.18f);
        engraved (g, "PROGRAM", { 630.0f - 120.0f, 55.0f, 120.0f + 2.0f, 14.0f }, Justification::centredRight, f, ink);
    }

    //--- Skalenfenster: Chromrahmen ----------------------------------------------------
    {
        const Rectangle<float> r (46.0f, 98.0f, 640.0f, 136.0f);
        const auto p = roundPath (r, 8.0f);
        shadow (g, p, rgba (0, 0, 0, 0.45f), 0, 6, 10);
        shadow (g, p, hex (0x6a6256), 0, 4, 0);
        shadow (g, p, rgba (255, 255, 255, 0.9f), 0, 1, 0);
        fill (g, p, linear (r, 180, { { 0.0f, hex (0xfefcf7) }, { 0.14f, hex (0xd2ccbf) }, { 0.46f, hex (0x9a9284) },
                                      { 0.62f, hex (0xe2ddd2) }, { 0.84f, hex (0xb3ab9d) }, { 1.0f, hex (0x6c6559) } }));
        innerShadow (g, p, Colours::white, 0, 1, 0);
        innerShadow (g, p, rgba (0, 0, 0, 0.35f), 0, -1, 0);
    }

    //--- Tastenleiste ------------------------------------------------------------------
    {
        const Rectangle<float> r (46.0f, 247.0f, 204.0f, 58.0f);
        const auto p = roundPath (r, 5.0f);
        shadow (g, p, rgba (90, 70, 40, 0.35f), 0, -1, 0);
        shadow (g, p, rgba (255, 255, 255, 0.85f), 0, 1, 0);
        fill (g, p, linear (r, 180, { { 0.0f, hex (0x120a05) }, { 0.4f, hex (0x2a1b11) }, { 1.0f, hex (0x3d2a1d) } }));
        innerShadow (g, p, rgba (0, 0, 0, 0.85f), 0, 4, 6);
        innerShadow (g, p, rgba (255, 220, 180, 0.15f), 0, -1, 0);
    }

    //--- Beschriftungen Zeile 2 -----------------------------------------------------------
    const auto label13 = font (Face::bold, 13.0f, 0.18f);
    engraved (g, "BITS", { 348.0f, 262.0f, 80.0f, 13.0f }, Justification::centredLeft, label13, ink);
    engraved (g, "TAPE LOSS", { 491.0f, 262.0f, 120.0f, 13.0f }, Justification::centredLeft, label13, ink);
    engraved (g, "RESAMPLE", { 812.0f - 80.0f, 278.5f, 160.0f + 3.0f, 13.0f }, Justification::centred, font (Face::bold, 13.0f, 0.24f), ink);

    //--- Trennlinien -------------------------------------------------------------------
    groove (g, { 46.0f, 320.0f, 868.0f, 2.0f }, false);
    for (int i = 1; i < 5; ++i)
        groove (g, { (float) colX[i] - 2.0f, 340.0f, 2.0f, 218.0f }, true);

    //--- Lampenfassungen und Output-Beschriftungen ---------------------------------------
    // Titelzeilen (Lämpchen + Text) werden mittig gesetzt; die Fassung ist statisch, Glas und Titel live.
    const auto titleFont = font (Face::bold, 14.0f, 0.2f);
    const char* titles[] = { "SATURATION", "MOVEMENT", "NOISE", "CHORUS", "OUTPUT" };
    const float titleY[] = { 343.0f, 343.0f, 345.0f, 343.0f, 350.5f };
    for (int i = 0; i < 5; ++i)
    {
        const float w = 15.0f + 7.0f + textWidth (titleFont, titles[i]);
        drawLampSocket (g, { colMid (i) - w * 0.5f, titleY[i] + 1.5f });
    }

    const auto label12 = font (Face::bold, 12.0f, 0.18f);
    engraved (g, "MIX", { 791.0f - 40.0f, 440.5f, 80.0f + 2.0f, 12.0f }, Justification::centred, label12, ink);
    engraved (g, "LEVEL", { 865.0f - 40.0f, 440.5f, 80.0f + 2.0f, 12.0f }, Justification::centred, label12, ink);
    {
        const float x = (float) autoGain.getRight() + 10.0f;
        engraved (g, "AUTO", { x, 495.7f - 0.5f, 80.0f, 13.8f }, Justification::centredLeft, label12, ink);
        engraved (g, "GAIN", { x, 509.5f - 0.5f, 80.0f, 13.8f }, Justification::centredLeft, label12, ink);
    }
}

void HeirloomEditor::paint (Graphics& g)
{
    g.setImageResamplingQuality (Graphics::highResamplingQuality);
    if (background.isValid())
        g.drawImage (background, getLocalBounds().toFloat());

    const bool on = ! shown.bypass;

    // ACTIVE / BYPASS
    engraved (g, on ? "ACTIVE" : "BYPASS", { 92.0f, 63.0f, 80.0f, 12.0f }, Justification::centredLeft,
          font (Face::bold, 11.0f, 0.16f), on ? hex (0x5f4f3b) : hex (0x9e321c), 0.0f);

    // Modultitel mit Lämpchen
    const auto titleFont = font (Face::bold, 14.0f, 0.2f);
    const char* titles[] = { "SATURATION", "MOVEMENT", "NOISE", "CHORUS", "OUTPUT" };
    const float titleY[] = { 343.0f, 343.0f, 345.0f, 343.0f, 350.5f };
    const bool moduleOn[] = { shown.satOn, shown.moveOn, true, shown.chorusOn, true };
    const bool lit[] = { shown.satOn && on, shown.moveOn && on, shown.noiseLit, shown.chorusOn && on, on };
    for (int i = 0; i < 5; ++i)
    {
        const float tw = textWidth (titleFont, titles[i]);
        const float x = colMid (i) - (15.0f + 7.0f + tw) * 0.5f;
        drawLampGlass (g, { x + 7.5f, titleY[i] + 9.0f }, lit[i]);
        engraved (g, titles[i], { x + 22.0f, titleY[i] + 2.0f, tw + 6.0f, 14.0f }, Justification::centredLeft, titleFont,
              moduleOn[i] ? inkTitle : inkFaded);
    }

    // Werte (Special Elite)
    g.setColour (valueInk);
    g.setFont (font (Face::elite, 12.0f));
    g.drawText (shown.bits, Rectangle<float> (348.0f, 278.0f, 66.0f, 12.0f), Justification::centredLeft, false);
    g.drawText (shown.loss, Rectangle<float> (491.0f, 278.0f, 66.0f, 12.0f), Justification::centredLeft, false);
    g.setFont (font (Face::elite, 11.0f));
    g.drawText (shown.mix, Rectangle<float> (791.0f - 36.0f, 454.5f, 72.0f, 11.0f), Justification::centred, false);
    g.drawText (shown.out, Rectangle<float> (865.0f - 36.0f, 454.5f, 72.0f, 11.0f), Justification::centred, false);
}
