#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>

/** DSP von FH Heirloom (Lo-Fi / Vintage) - ohne JUCE-Processor, damit der Test ihn direkt messen kann.

    Kette je Kanal (Latenz 0):
      HPF -> Saturation -> Movement (Wow/Flutter) -> Chorus -> Rauschen (vor) -> Pre-Filter -> Resample + Bits
      -> Post-Filter -> Tape-Höhenverlust -> Rauschen (nach) -> Auto-Gain -> Mix -> Output
*/
namespace heirloom
{
    /** Rauschquellen, alle prozedural erzeugt (keine Samples). */
    enum class Noise
    {
        cassette1, cassette2, reel1, reel2, vinyl1, vinyl2, shellac,
        hum50, hum60, tubeAmp, amRadio, shortwave, roomTone, count
    };

    juce::StringArray noiseNames();

    /** Zustandsvariablen-Filter (TPT/SVF), stabil bei moduliertem Cutoff. */
    struct Svf
    {
        float a1 = 1, a2 = 0, a3 = 0, k = 1.414f, ic1 = 0, ic2 = 0;
        void set (float fc, float sr, float q) noexcept;
        void reset() noexcept { ic1 = ic2 = 0; }
        inline void tick (float x, float& lp, float& bp, float& hp) noexcept
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }
        inline float lp (float x) noexcept { float l, b, h; tick (x, l, b, h); return l; }
        inline float hp (float x) noexcept { float l, b, h; tick (x, l, b, h); return h; }
        inline float bp (float x) noexcept { float l, b, h; tick (x, l, b, h); return b; }
    };

    struct OnePole
    {
        float a = 0, z = 0;
        void set (float fc, float sr) noexcept { a = std::exp (-juce::MathConstants<float>::twoPi * fc / sr); }
        inline float lp (float x) noexcept { z = x + a * (z - x); return z; }
        inline float hp (float x) noexcept { return x - lp (x); }
    };

    /** Langsamer Zufallsverlauf: weich (Kosinus) zwischen Zufallszielen in -1..1. */
    struct Walk
    {
        float from = 0, to = 0, pos = 1, step = 0;
    };

    /** Prozeduraler Rauschgenerator, Stereo. Jede Quelle ist auf ca. -20 dBFS RMS normiert. */
    class NoiseGen
    {
    public:
        void prepare (double sampleRate);
        void reset();
        void setType (Noise t) noexcept { type = t; }
        void next (float& l, float& r) noexcept;

    private:
        float raw (int ch) noexcept;
        float white (int ch) noexcept;
        float pink (int ch) noexcept;
        float crackle (int ch, float perSecond, float popsPerSecond) noexcept;
        float monoRandom() noexcept;
        float walk (int idx, float minPeriod, float maxPeriod) noexcept;

        Noise type = Noise::cassette1;
        float sr = 44100.0f;
        std::array<float, (size_t) Noise::count> norm {};

        struct Channel
        {
            uint32_t seed = 1;
            float p0 = 0, p1 = 0, p2 = 0, brown = 0;
            Svf f1, f2, f3, crackleBp, popBp;
            OnePole o1, o2;
            float crackleEnv = 0;
        };
        std::array<Channel, 2> ch;

        // gemeinsam für beide Kanäle (Brummen, langsame Modulation)
        double humPhase = 0.0, whistlePhase = 0.0;
        std::array<Walk, 4> walks;
        float shared[4] {};
        uint32_t monoSeed = 0x9e3779b9u;
    };
}

class HeirloomDsp
{
public:
    struct Settings
    {
        float rateHz = 44100.0f;                    // Resample-Frequenz 44..44100
        bool preFilter = true, postFilter = true, hpf = false;
        float bits = 24.0f;                         // 4..24
        bool satOn = true;    int satMode = 0;    float satDepth = 0.0f;     // 0 Tube, 1 Tape
        bool moveOn = true;   int moveMode = 0;   float moveDepth = 0.0f;    // 0 Random, 1 Sine
        bool chorusOn = true; int chorusMode = 0; float chorusDepth = 0.0f;  // 0 Slow, 1 Fast
        int noiseType = 0;    float noiseLevel = 0.0f; bool noisePost = false;
        float tapeLoss = 0.0f;                      // 0..1
        bool autoGain = false;
        float mix = 1.0f;                           // 0..1
        float outputDb = 0.0f;
    };

    // Kennwerte (auch für den Test)
    static constexpr float moveMaxDeviation = 0.02f;   // 100 % = ±2 % Tonhöhe (ca. ±34 Cent)
    static constexpr float wowSineHz = 0.8f;           // Sine-Modus
    static constexpr float hpfHz = 120.0f;
    static constexpr float filterFraction = 0.42f;     // Pre/Post-Filter bei 0,42 × Resample-Frequenz

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Verarbeitet den Block an Ort und Stelle. Einstellungen werden pro Block übernommen und geglättet. */
    void process (juce::AudioBuffer<float>&, const Settings&);

private:
    void setTargets (const Settings&);
    void updateFilters (float rateNow, float lossNow);
    float readDelay (const std::vector<float>& line, int write, float delaySamples) const noexcept;
    float random01() noexcept;
    float nextWalk (heirloom::Walk&, float minPeriod, float maxPeriod) noexcept;

    double sampleRate = 44100.0;
    float sr = 44100.0f;

    using Lin = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    using Mul = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    Mul rate { 44100.0f };
    Lin preW, postW, hpfW, bits, satAmt, satDrive, satTape, moveAmt, moveSine, chorusAmt, chorusFast,
        noiseLevel, noisePostW, loss, mix, outGain, noiseGate, autoGainOn, autoGainSmooth;

    struct Channel
    {
        std::array<heirloom::Svf, 4> pre, post;   // Butterworth 8. Ordnung
        heirloom::Svf hpf, lossLp;
        heirloom::OnePole dc, tapeSoft;
        double phase = 1.0;
        float held = 0.0f;
        std::vector<float> moveLine, chorusLine;
    };
    std::array<Channel, 2> chans;
    int writePos = 0, lineMask = 0;

    // Modulation (für beide Kanäle gleich - ein Bandlaufwerk)
    double wowPhase = 0.0, chorusPhase = 0.0;
    heirloom::Walk wowWalk, flutterWalk;
    uint32_t seed = 0x1234567u;

    heirloom::NoiseGen noise;
    int currentNoise = 0, wantedNoise = 0;
    float inPow = 0, outPow = 0, autoGainTarget = 1.0f, powCoeff = 0.999f;
    int filterCounter = 0;
    float lastDrive = -1.0f, g = 1.0f, gNorm = 1.0f;
    bool prepared = false;
};
