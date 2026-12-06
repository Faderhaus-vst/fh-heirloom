#pragma once

// Oberfläche von FH Heirloom: Familienerbstück aus den 60ern - Röhrenradio / Tonbandgerät.
// Nussbaum-Gehäuse, lackierte Frontplatte, beleuchtetes Skalenfenster für die Resample-Frequenz,
// Bakelit-Knöpfe, Chrom-Kippschalter, Schiebeschalter, Klaviertasten, Lämpchen.
// Texturen (Holz, Lack, Messing, Papier, Glasstaub) und Schriften (Barlow Condensed, Special Elite, Yesteryear)
// liegen als BinaryData bei. Statische Ebenen werden einmal in ein Bild gerendert, Bedienelemente live.

#include "HeirloomProcessor.h"

namespace heirloom
{
    //==============================================================================
    /** Bakelit-Drehknopf mit Riffelrand und Elfenbein-Zeiger. */
    class Knob : public juce::Slider
    {
    public:
        enum class Variant { main, module, small };
        enum class Scale { none, pct, bits, db };

        Knob (juce::RangedAudioParameter&, Variant, Scale, const juce::String& name);

        /** Gesamtgröße der Komponente (inkl. Rand für den Kontaktschatten). */
        int componentSize() const;
        void setDimmed (bool);

        void paint (juce::Graphics&) override;
        void resized() override;
        bool hitTest (int x, int y) override;
        juce::String getTooltip() override;

        // Hauptregler: Skala logarithmisch (44 Hz .. 44,1 kHz gleichmäßig über den Drehweg)
        double proportionOfLengthToValue (double proportion) override;
        double valueToProportionOfLength (double value) override;

    private:
        void renderLayers();

        juce::RangedAudioParameter& parameter;
        Variant variant;
        Scale scale;
        juce::String name;
        float size;          // Knopf-Durchmesser
        float root;          // Fläche des Mockups (ohne zusätzlichen Rand)
        bool dimmed = false;
        juce::Image under, knurl, over, gloss;
        juce::SliderParameterAttachment attachment;
    };

    //==============================================================================
    /** Chrom-Kippschalter 48 x 76 (Hebel oben = an). */
    class ToggleSwitch : public juce::Button
    {
    public:
        ToggleSwitch (juce::RangedAudioParameter&, const juce::String& top, const juce::String& bottom);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        juce::String top, bottom;
        juce::ButtonParameterAttachment attachment;
    };

    //==============================================================================
    /** Schiebeschalter 92 x 40. Schieber rechts = zweite Beschriftung. */
    class SlideSwitch : public juce::Button
    {
    public:
        /** rightWhenOn: true = Schieber rechts, wenn der Parameter 1 ist. */
        SlideSwitch (juce::RangedAudioParameter&, const juce::String& a, const juce::String& b, bool rightWhenOn);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        static constexpr int margin = 4;

    private:
        juce::String a, b;
        bool rightWhenOn;
        juce::ButtonParameterAttachment attachment;
    };

    //==============================================================================
    /** Klaviertaste 62 x 46 mit Leuchtstreifen. */
    class PianoKey : public juce::Button
    {
    public:
        PianoKey (juce::RangedAudioParameter&, const juce::String& label);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void setPowered (bool);
        static constexpr int extra = 8;   // Platz unter der Taste für den Schatten

    private:
        bool powered = true;
        juce::ButtonParameterAttachment attachment;
    };

    //==============================================================================
    /** Power-Knopf mit rotem Juwel. Juwel leuchtet = Plugin aktiv (Bypass aus). */
    class PowerJewel : public juce::Button
    {
    public:
        explicit PowerJewel (juce::RangedAudioParameter&);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool hitTest (int x, int y) override;
        static constexpr int margin = 14;

    private:
        juce::ButtonParameterAttachment attachment;
    };

    //==============================================================================
    /** Bakelit-Pfeiltaste. */
    class BakeliteArrow : public juce::Button
    {
    public:
        BakeliteArrow (bool right, bool small);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool hitTest (int x, int y) override;
        static constexpr int margin = 6;

    private:
        bool right, small;
    };

    //==============================================================================
    /** Papier-Etikett im Holzrahmen (Preset bzw. Rauschquelle). */
    class PaperLabel : public juce::Component
    {
    public:
        explicit PaperLabel (bool preset);
        void setTexts (const juce::String& main, const juce::String& number = {});
        void paint (juce::Graphics&) override;
        static constexpr int margin = 2;

    private:
        bool preset;
        juce::String mainText, numberText;
    };

    //==============================================================================
    /** Beleuchtetes Skalenfenster (Glas) mit Zeiger. Ziehen verstellt die Resample-Frequenz. */
    class ScaleWindow : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit ScaleWindow (juce::RangedAudioParameter&);
        void setPowered (bool);
        void refresh();
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void renderStatic();
        void setFromX (float x);

        juce::RangedAudioParameter& parameter;
        bool powered = true;
        float shownHz = -1.0f;
        juce::Image staticOn, staticOff, overlay;
    };
}

//==============================================================================
class HeirloomEditor : public juce::AudioProcessorEditor,
                    private juce::Timer,
                    private pb::i18n::Listener
{
public:
    explicit HeirloomEditor (HeirloomProcessor&);
    ~HeirloomEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void languageChanged() override { pb::applyLanguage (*this); }   // nur Tooltips sind übersetzt
    void stepNoise (int delta);
    void stepPreset (int delta);
    void renderBackground();
    float value (const char* id) const;

    HeirloomProcessor& proc;
    juce::Image background;

    heirloom::Knob rate, sat, move, chorus, noise, bits, loss, mix, output;
    heirloom::ToggleSwitch satOn, moveOn, chorusOn, autoGain;
    heirloom::SlideSwitch satMode, moveMode, chorusMode, noisePost;
    heirloom::PianoKey pre, post, hpf;
    heirloom::PowerJewel power;
    heirloom::BakeliteArrow presetPrev { false, false }, presetNext { true, false }, noisePrev { false, true }, noiseNext { true, true };
    heirloom::PaperLabel presetLabel { true }, noiseLabel { false };
    heirloom::ScaleWindow window;
    juce::TooltipWindow tooltips { this, 600 };

    // Zustand, den der Editor selbst zeichnet (Lämpchen, Titel, Werte)
    struct Shown
    {
        bool bypass = false, satOn = true, moveOn = true, chorusOn = true, noiseLit = false;
        juce::String bits, loss, mix, out;
        bool operator== (const Shown& o) const
        {
            return bypass == o.bypass && satOn == o.satOn && moveOn == o.moveOn && chorusOn == o.chorusOn
                && noiseLit == o.noiseLit && bits == o.bits && loss == o.loss && mix == o.mix && out == o.out;
        }
    };
    Shown shown;
    bool shownValid = false;
    float logoX = 160.0f, modelX = 374.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HeirloomEditor)
};
