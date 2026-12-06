#pragma once

#include "PbPlugin.h"
#include "HeirloomDsp.h"

/** FH Heirloom: Lo-Fi / Vintage. Kit-Prozessor (Bypass, Speichern, Busse) mit eigener Oberfläche und Presets. */
class HeirloomProcessor : public pb::Processor
{
public:
    HeirloomProcessor();

    static pb::Layout createLayout();

    juce::StringArray getEditorParameters() const override;
    juce::Point<int> getEditorSize() const override { return { 960, 600 }; }
    juce::AudioProcessorEditor* createEditor() override;

    void prepareDsp (double sampleRate, int maxBlockSize, int numChannels) override;
    void resetDsp() override { dsp.reset(); }
    void processDsp (juce::AudioBuffer<float>&) override;

    // Werks-Presets
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;

    /** Skala des Resample-Reglers: 0..1 <-> 44 Hz..44,1 kHz (oben gespreizt, wie eine Abstimmskala). */
    static juce::NormalisableRange<float> rateRange();

private:
    HeirloomDsp dsp;
    int currentProgram = 0;
};
