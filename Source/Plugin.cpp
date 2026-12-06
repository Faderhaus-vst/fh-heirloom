#include "HeirloomProcessor.h"
#include "HeirloomEditor.h"

using namespace juce;

namespace
{
    constexpr float rateMin = 44.0f, rateMax = 44100.0f, rateCurve = 0.6f;

    String hzText (float hz)
    {
        if (hz >= 1000.0f) return String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
        return String (roundToInt (hz)) + " Hz";
    }

    struct Preset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values;   // Werte wie angezeigt (Hz, %, Index, 0/1)
    };

    const std::vector<Preset>& heirloomPresets()
    {
        static const std::vector<Preset> list {
            { "Init", {} },
            { "Worn Cassette", { { "rate", 26000 }, { "satMode", 1 }, { "satDepth", 0.30f }, { "moveDepth", 0.35f },
                                 { "noiseType", 0 }, { "noiseLevel", 0.30f }, { "tapeLoss", 0.35f } } },
            { "Old Reel", { { "satMode", 1 }, { "satDepth", 0.45f }, { "moveMode", 1 }, { "moveDepth", 0.15f },
                            { "noiseType", 2 }, { "noiseLevel", 0.25f }, { "tapeLoss", 0.15f } } },
            { "Dusty Record", { { "rate", 32000 }, { "satDepth", 0.25f }, { "moveMode", 1 }, { "moveDepth", 0.2f },
                                { "noiseType", 4 }, { "noiseLevel", 0.4f }, { "tapeLoss", 0.25f }, { "hpf", 1 } } },
            { "Shellac 78", { { "rate", 11025 }, { "satDepth", 0.4f }, { "moveDepth", 0.3f }, { "noiseType", 6 },
                              { "noiseLevel", 0.45f }, { "tapeLoss", 0.5f }, { "hpf", 1 } } },
            { "AM Radio", { { "rate", 8000 }, { "bits", 10 }, { "satDepth", 0.5f }, { "noiseType", 10 },
                            { "noiseLevel", 0.35f }, { "hpf", 1 } } },
            { "Crunchy Sampler", { { "rate", 26040 }, { "bits", 12 }, { "pre", 0 }, { "satDepth", 0.15f } } },
            { "Wobble Keys", { { "satMode", 1 }, { "satDepth", 0.2f }, { "moveMode", 1 }, { "moveDepth", 0.6f },
                               { "chorusDepth", 0.4f }, { "noiseType", 1 }, { "noiseLevel", 0.2f } } },
            { "Lo-Fi Beat", { { "rate", 16000 }, { "bits", 12 }, { "satMode", 1 }, { "satDepth", 0.35f },
                              { "moveDepth", 0.25f }, { "noiseType", 5 }, { "noiseLevel", 0.3f }, { "tapeLoss", 0.2f },
                              { "hpf", 1 }, { "autoGain", 1 } } },
            { "Tube Warmth", { { "satDepth", 0.45f }, { "noiseType", 9 }, { "noiseLevel", 0.18f } } },
            { "Shortwave Ghost", { { "rate", 6000 }, { "bits", 8 }, { "satDepth", 0.3f }, { "chorusMode", 1 },
                                   { "chorusDepth", 0.3f }, { "noiseType", 11 }, { "noiseLevel", 0.4f }, { "hpf", 1 } } },
        };
        return list;
    }
}

NormalisableRange<float> HeirloomProcessor::rateRange()
{
    const float span = std::log (rateMax / rateMin);
    return { rateMin, rateMax,
             [span] (float, float, float p) { return rateMin * std::exp (span * std::pow (jlimit (0.0f, 1.0f, p), 1.0f / rateCurve)); },
             [span] (float, float, float hz) { return std::pow (std::log (jlimit (rateMin, rateMax, hz) / rateMin) / span, rateCurve); },
             [] (float, float, float hz) { return jlimit (rateMin, rateMax, hz); } };
}

HeirloomProcessor::HeirloomProcessor() : pb::Processor (createLayout()) {}

pb::Layout HeirloomProcessor::createLayout()
{
    pb::Layout layout;
    layout.add (std::make_unique<pb::Translated<AudioParameterFloat>> (
        ParameterID { "rate", 1 }, "param.rate", rateRange(), 44100.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return hzText (v); })
            .withValueFromStringFunction ([] (const String& t) {
                const float v = t.getFloatValue();
                return t.containsIgnoreCase ("k") ? v * 1000.0f : v; })));
    layout.add (pb::boolParam ("pre", "param.pre", true));
    layout.add (pb::boolParam ("post", "param.post", true));
    layout.add (pb::boolParam ("hpf", "param.hpf", false));
    layout.add (pb::floatParam ("bits", "param.bits", 4.0f, 24.0f, 24.0f, "bit", 0.0f, 1));

    layout.add (pb::boolParam ("satOn", "param.satOn", true));
    layout.add (pb::choiceParam ("satMode", "param.satMode", { "Tube", "Tape" }, 0));
    layout.add (pb::percentParam ("satDepth", "param.satDepth", 0.0f));

    layout.add (pb::boolParam ("moveOn", "param.moveOn", true));
    layout.add (pb::choiceParam ("moveMode", "param.moveMode", { "Random", "Sine" }, 0));
    layout.add (pb::percentParam ("moveDepth", "param.moveDepth", 0.0f));

    layout.add (pb::boolParam ("chorusOn", "param.chorusOn", true));
    layout.add (pb::choiceParam ("chorusMode", "param.chorusMode", { "Slow", "Fast" }, 0));
    layout.add (pb::percentParam ("chorusDepth", "param.chorusDepth", 0.0f));

    layout.add (pb::choiceParam ("noiseType", "param.noiseType", heirloom::noiseNames(), 0));
    layout.add (pb::percentParam ("noiseLevel", "param.noiseLevel", 0.0f));
    layout.add (pb::boolParam ("noisePost", "param.noisePost", false));

    layout.add (pb::percentParam ("tapeLoss", "param.tapeLoss", 0.0f));
    layout.add (pb::boolParam ("autoGain", "param.autoGain", false));
    layout.add (pb::percentParam ("mix", "param.mix", 1.0f));
    layout.add (pb::dbParam ("output", "param.output", -24.0f, 12.0f, 0.0f));
    return layout;
}

StringArray HeirloomProcessor::getEditorParameters() const
{
    return { "rate", "pre", "post", "hpf", "bits", "satOn", "satMode", "satDepth", "moveOn", "moveMode", "moveDepth",
             "chorusOn", "chorusMode", "chorusDepth", "noiseType", "noiseLevel", "noisePost", "tapeLoss", "autoGain",
             "mix", "output" };
}

AudioProcessorEditor* HeirloomProcessor::createEditor() { return new HeirloomEditor (*this); }

void HeirloomProcessor::prepareDsp (double newSampleRate, int maxBlockSize, int numChannels)
{
    dsp.prepare (newSampleRate, maxBlockSize, numChannels);
}

void HeirloomProcessor::processDsp (AudioBuffer<float>& buffer)
{
    HeirloomDsp::Settings s;
    s.rateHz = param ("rate");
    s.preFilter = param ("pre") > 0.5f;
    s.postFilter = param ("post") > 0.5f;
    s.hpf = param ("hpf") > 0.5f;
    s.bits = param ("bits");
    s.satOn = param ("satOn") > 0.5f;
    s.satMode = roundToInt (param ("satMode"));
    s.satDepth = param ("satDepth");
    s.moveOn = param ("moveOn") > 0.5f;
    s.moveMode = roundToInt (param ("moveMode"));
    s.moveDepth = param ("moveDepth");
    s.chorusOn = param ("chorusOn") > 0.5f;
    s.chorusMode = roundToInt (param ("chorusMode"));
    s.chorusDepth = param ("chorusDepth");
    s.noiseType = roundToInt (param ("noiseType"));
    s.noiseLevel = param ("noiseLevel");
    s.noisePost = param ("noisePost") > 0.5f;
    s.tapeLoss = param ("tapeLoss");
    s.autoGain = param ("autoGain") > 0.5f;
    s.mix = param ("mix");
    s.outputDb = param ("output");
    dsp.process (buffer, s);
}

int HeirloomProcessor::getNumPrograms() { return (int) heirloomPresets().size(); }

const String HeirloomProcessor::getProgramName (int index)
{
    return isPositiveAndBelow (index, (int) heirloomPresets().size()) ? String (heirloomPresets()[(size_t) index].name) : String();
}

void HeirloomProcessor::setCurrentProgram (int index)
{
    if (! isPositiveAndBelow (index, (int) heirloomPresets().size())) return;
    currentProgram = index;

    // erst alles auf Standard, dann die Werte des Presets
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<RangedAudioParameter*> (p))
            if (r->getParameterID() != "bypass" && r->getParameterID() != "mix" && r->getParameterID() != "output")
                r->setValueNotifyingHost (r->getDefaultValue());

    for (auto& [id, value] : heirloomPresets()[(size_t) index].values)
        if (auto* r = params.getParameter (id))
            r->setValueNotifyingHost (r->convertTo0to1 (value));
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HeirloomProcessor(); }
