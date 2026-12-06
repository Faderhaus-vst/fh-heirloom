// FH Heirloom: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: PB Kit\I18N.md.
// Die Frontplatte ist bewusst englisch graviert (Röhrenradio-Design) und die Presets englisch benannt -
// übersetzt werden Parameternamen im Host und die Tooltips.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter (Host)
        { "param.rate",         "Resample",          "Resample" },
        { "param.pre",          "Pre Filter",        "Pre Filter" },
        { "param.post",         "Post Filter",       "Post Filter" },
        { "param.hpf",          "HPF",               "HPF" },
        { "param.bits",         "Bits",              "Bits" },
        { "param.satOn",        "Saturation On",     "Saturation an" },
        { "param.satMode",      "Saturation Mode",   "Saturation Modus" },
        { "param.satDepth",     "Saturation",        "Saturation" },
        { "param.moveOn",       "Movement On",       "Movement an" },
        { "param.moveMode",     "Movement Mode",     "Movement Modus" },
        { "param.moveDepth",    "Movement",          "Movement" },
        { "param.chorusOn",     "Chorus On",         "Chorus an" },
        { "param.chorusMode",   "Chorus Mode",       "Chorus Modus" },
        { "param.chorusDepth",  "Chorus",            "Chorus" },
        { "param.noiseType",    "Noise Source",      "Rauschquelle" },
        { "param.noiseLevel",   "Noise",             "Noise" },
        { "param.noisePost",    "Noise Post",        "Noise Post" },
        { "param.tapeLoss",     "Tape Loss",         "Tape Loss" },
        { "param.autoGain",     "Auto Gain",         "Auto-Gain" },
        { "param.mix",          "Mix",               "Mix" },
        { "param.output",       "Output",            "Output" },

        // Tooltips
        { "tip.power",        "On / bypass",  "Ein / Bypass" },
        { "tip.scale",        "Resample frequency: 44 Hz to 44.1 kHz. Drag on the dial or turn the big knob.",
                              "Resample-Frequenz: 44 Hz bis 44,1 kHz. Auf der Skala ziehen oder den großen Knopf drehen." },
        { "tip.pre",          "Pre filter: low-pass before resampling (less aliasing)",
                              "Pre-Filter: Tiefpass vor dem Resampling (weniger Aliasing)" },
        { "tip.post",         "Post filter: low-pass after resampling (smooths the steps)",
                              "Post-Filter: Tiefpass nach dem Resampling (glättet die Stufen)" },
        { "tip.hpf",          "High-pass at 120 Hz",  "Hochpass bei 120 Hz" },
        { "tip.satMode",      "Saturation: tube (even harmonics) or tape (softer)",
                              "Sättigung: Tube (Röhre, gerade Obertöne) oder Tape (Band, weicher)" },
        { "tip.moveMode",     "Wow & flutter: sine or random (up to ±2 %)",
                              "Wow & Flutter: Sinus oder zufällig (bis ±2 %)" },
        { "tip.chorusMode",   "Chorus: slow (wide, gentle) or fast (quick, tight)",
                              "Chorus: Slow (breit, langsam) oder Fast (schnell, eng)" },
        { "tip.noisePost",    "Noise before (PRE) or after (POST) resampling",
                              "Rauschen vor (PRE) oder nach (POST) dem Resampling" },
        { "tip.autoGain",     "Auto gain: matches the loudness to the input",
                              "Auto-Gain: gleicht die Lautstärke an den Eingang an" },
        { "tip.noiseSource",  "Noise source",  "Rauschquelle" },
    };
    return table;
}
