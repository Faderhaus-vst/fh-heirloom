#include "HeirloomDsp.h"

using namespace heirloom;

namespace
{
    constexpr float pi = juce::MathConstants<float>::pi;
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    inline uint32_t xorshift (uint32_t& s) noexcept
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }

    inline float walkValue (const Walk& w) noexcept
    {
        return w.from + (w.to - w.from) * (0.5f - 0.5f * std::cos (pi * w.pos));
    }

    bool isCrackly (Noise t) noexcept
    {
        return t == Noise::vinyl1 || t == Noise::vinyl2 || t == Noise::shellac;
    }
}

juce::StringArray heirloom::noiseNames()
{
    return { "Cassette 1", "Cassette 2", "Reel to Reel 1", "Reel to Reel 2", "Vinyl 1", "Vinyl 2", "Shellac",
             "Mains Hum 50 Hz", "Mains Hum 60 Hz", "Tube Amp", "AM Radio", "Shortwave", "Room Tone" };
}

//==============================================================================
void Svf::set (float fc, float sr, float q) noexcept
{
    fc = juce::jlimit (5.0f, 0.49f * sr, fc);
    const float g = std::tan (pi * fc / sr);
    k = 1.0f / q;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

//==============================================================================
// Rauschquellen

void NoiseGen::prepare (double sampleRate)
{
    sr = (float) sampleRate;

    // Jede Quelle einmal laufen lassen und auf ihren Ziel-Pegel normieren (Knistern leiser, sonst zu hohe Spitzen).
    const auto keep = type;
    const int warm = (int) (0.2f * sr), len = (int) (1.0f * sr);
    for (int t = 0; t < (int) Noise::count; ++t)
    {
        type = (Noise) t;
        norm[(size_t) t] = 1.0f;
        reset();
        double sum = 0.0;
        for (int i = 0; i < warm + len; ++i)
        {
            float l, r;
            next (l, r);
            if (i >= warm) sum += (double) l * l;
        }
        const float rms = (float) std::sqrt (sum / len);
        const float target = isCrackly ((Noise) t) ? 0.04f : 0.1f;   // -28 / -20 dBFS
        norm[(size_t) t] = rms > 1.0e-9f ? target / rms : 0.0f;
    }
    type = keep;
    reset();
}

void NoiseGen::reset()
{
    const uint32_t seeds[2] = { 0x2545f491u, 0x6c8e9cf5u };
    for (int c = 0; c < 2; ++c)
    {
        auto& s = ch[(size_t) c];
        s = Channel();
        s.seed = seeds[c];
        s.crackleBp.set (2600.0f, sr, 0.9f);
        s.popBp.set (700.0f, sr, 1.2f);

        switch (type)
        {
            case Noise::cassette1: s.f1.set (1200.0f, sr, 0.6f);  s.f2.set (11000.0f, sr, 0.7f); break;
            case Noise::cassette2: s.f1.set (1500.0f, sr, 0.6f);  s.f2.set (8500.0f, sr, 0.7f);  s.o1.set (60.0f, sr); break;
            case Noise::reel1:     s.f1.set (150.0f, sr, 0.6f);   s.f2.set (13000.0f, sr, 0.7f); break;
            case Noise::reel2:     s.f1.set (200.0f, sr, 0.6f);   s.f2.set (7000.0f, sr, 0.7f);  break;
            case Noise::vinyl1:    s.f1.set (300.0f, sr, 0.6f);   s.f2.set (5000.0f, sr, 0.7f);  break;
            case Noise::vinyl2:    s.f1.set (250.0f, sr, 0.6f);   s.f2.set (4500.0f, sr, 0.7f);  s.o1.set (35.0f, sr); break;
            case Noise::shellac:   s.f1.set (500.0f, sr, 0.7f);   s.f2.set (4500.0f, sr, 0.8f);  break;
            case Noise::hum50:
            case Noise::hum60:     s.f2.set (9000.0f, sr, 0.7f);  break;
            case Noise::tubeAmp:   s.f1.set (2000.0f, sr, 0.6f);  s.f2.set (12000.0f, sr, 0.7f); s.f3.set (1800.0f, sr, 0.7f); break;
            case Noise::amRadio:   s.f1.set (300.0f, sr, 0.7f);   s.f2.set (3000.0f, sr, 0.9f);  break;
            case Noise::shortwave: s.f1.set (250.0f, sr, 0.7f);   s.f2.set (2800.0f, sr, 0.9f);  break;
            case Noise::roomTone:  s.o1.set (350.0f, sr);         s.f2.set (6000.0f, sr, 0.7f);  break;
            case Noise::count:     break;
        }
    }
    humPhase = whistlePhase = 0.0;
    monoSeed = 0x9e3779b9u;
    for (auto& w : walks) w = Walk();
    for (auto& v : shared) v = 0.0f;
}

float NoiseGen::white (int c) noexcept
{
    return (float) (int32_t) xorshift (ch[(size_t) c].seed) * (1.0f / 2147483648.0f);
}

float NoiseGen::pink (int c) noexcept
{
    auto& s = ch[(size_t) c];
    const float w = white (c);
    s.p0 = 0.99765f * s.p0 + w * 0.0990460f;
    s.p1 = 0.96300f * s.p1 + w * 0.2965164f;
    s.p2 = 0.57000f * s.p2 + w * 1.0526913f;
    return (s.p0 + s.p1 + s.p2 + w * 0.1848f) * 0.25f;
}

float NoiseGen::monoRandom() noexcept
{
    return (float) (xorshift (monoSeed) >> 8) * (1.0f / 16777216.0f);
}

float NoiseGen::walk (int idx, float minPeriod, float maxPeriod) noexcept
{
    auto& w = walks[(size_t) idx];
    w.pos += w.step;
    if (w.pos >= 1.0f)
    {
        w.from = w.to;
        w.to = monoRandom() * 2.0f - 1.0f;
        w.pos = 0.0f;
        w.step = 1.0f / ((minPeriod + (maxPeriod - minPeriod) * monoRandom()) * sr);
    }
    return walkValue (w);
}

float NoiseGen::crackle (int c, float perSecond, float popsPerSecond) noexcept
{
    auto& s = ch[(size_t) c];
    float tick = 0.0f, pop = 0.0f;
    const float u = 0.5f + 0.5f * white (c);
    if (u < perSecond / sr)
    {
        const float a = 0.5f + 0.5f * white (c);
        tick = (white (c) < 0.0f ? -1.0f : 1.0f) * (0.15f + 0.85f * a * a * a) * 6.0f;
    }
    if (popsPerSecond > 0.0f && (0.5f + 0.5f * white (c)) < popsPerSecond / sr)
        pop = (white (c) < 0.0f ? -1.0f : 1.0f) * (2.5f + 2.5f * (0.5f + 0.5f * white (c)));
    return s.crackleBp.bp (tick) + s.popBp.bp (pop);
}

float NoiseGen::raw (int c) noexcept
{
    auto& s = ch[(size_t) c];
    switch (type)
    {
        case Noise::cassette1: return s.f2.lp (s.f1.hp (white (c)));
        case Noise::cassette2:
        {
            s.brown = 0.995f * s.brown + 0.05f * white (c);
            return s.f2.lp (s.f1.hp (white (c))) * (1.0f + 0.35f * shared[0]) + 2.0f * s.o1.lp (s.brown);
        }
        case Noise::reel1:     return s.f2.lp (s.f1.hp (pink (c)));
        case Noise::reel2:     return s.f2.lp (s.f1.hp (pink (c))) * (1.0f + 0.3f * shared[1]);
        case Noise::vinyl1:    return 0.12f * s.f2.lp (s.f1.hp (pink (c))) + crackle (c, 7.0f, 0.2f);
        case Noise::vinyl2:
        {
            s.brown = 0.997f * s.brown + 0.05f * white (c);
            return 0.2f * s.f2.lp (s.f1.hp (pink (c))) + crackle (c, 22.0f, 0.7f) + 1.5f * s.o1.lp (s.brown);
        }
        case Noise::shellac:   return 0.5f * s.f2.lp (s.f1.hp (white (c))) + crackle (c, 45.0f, 1.2f);
        case Noise::hum50:
        case Noise::hum60:     return shared[2] + 0.004f * s.f2.lp (white (c));
        case Noise::tubeAmp:   return s.f3.lp (shared[2]) + 0.06f * s.f2.lp (s.f1.hp (pink (c)));
        case Noise::amRadio:   return s.f2.lp (s.f1.hp (white (c))) * (0.55f + 0.45f * shared[3]) + 0.3f * crackle (c, 9.0f, 0.0f);
        case Noise::shortwave: return s.f2.lp (s.f1.hp (white (c))) * (0.5f + 0.45f * shared[1]) + 0.12f * shared[3];
        case Noise::roomTone:
        {
            s.brown = 0.998f * s.brown + 0.04f * white (c);
            return s.o1.lp (s.brown) + 0.05f * s.f2.lp (pink (c));
        }
        case Noise::count: break;
    }
    return 0.0f;
}

void NoiseGen::next (float& l, float& r) noexcept
{
    // gemeinsame (mono) Anteile: Bandmodulation, Brummen, Pfeifton
    switch (type)
    {
        case Noise::cassette2: shared[0] = walk (0, 0.3f, 1.5f); break;
        case Noise::reel2:     shared[1] = walk (1, 0.02f, 0.06f); break;
        case Noise::hum50:
        case Noise::hum60:
        {
            humPhase += (type == Noise::hum50 ? 50.0 : 60.0) / sr;
            humPhase -= std::floor (humPhase);
            const float p = twoPi * (float) humPhase;
            shared[2] = std::sin (p) + 0.45f * std::sin (2.0f * p) + 0.3f * std::sin (3.0f * p)
                      + 0.12f * std::sin (4.0f * p) + 0.15f * std::sin (5.0f * p);
            break;
        }
        case Noise::tubeAmp:
        {
            // Netzteil-Restwelligkeit: zweiweggleichgerichteter 50-Hz-Sinus (100 Hz und Obertöne)
            humPhase += 50.0 / sr;
            humPhase -= std::floor (humPhase);
            shared[2] = std::abs (std::sin (twoPi * (float) humPhase)) - 0.63662f;
            break;
        }
        case Noise::amRadio:
        {
            const float b = walk (3, 0.004f, 0.03f);
            shared[3] = b * b * b;
            break;
        }
        case Noise::shortwave:
        {
            shared[1] = walk (1, 1.5f, 5.0f);                                  // Schwund
            whistlePhase += (1100.0 + 500.0 * walk (0, 2.0f, 6.0f)) / sr;   // wandernder Überlagerungston
            whistlePhase -= std::floor (whistlePhase);
            shared[3] = std::sin (twoPi * (float) whistlePhase);
            break;
        }
        default: break;
    }

    const float n = norm[(size_t) type];
    // weiche Begrenzung bei ca. -3 dBFS: einzelne laute Knackser übersteuern nicht
    l = 0.7f * std::tanh (raw (0) * n * (1.0f / 0.7f));
    r = 0.7f * std::tanh (raw (1) * n * (1.0f / 0.7f));
}

//==============================================================================

float HeirloomDsp::random01() noexcept
{
    return (float) (xorshift (seed) >> 8) * (1.0f / 16777216.0f);
}

float HeirloomDsp::nextWalk (Walk& w, float minPeriod, float maxPeriod) noexcept
{
    w.pos += w.step;
    if (w.pos >= 1.0f)
    {
        w.from = w.to;
        w.to = random01() * 2.0f - 1.0f;
        w.pos = 0.0f;
        w.step = 1.0f / ((minPeriod + (maxPeriod - minPeriod) * random01()) * sr);
    }
    return walkValue (w);
}

void HeirloomDsp::prepare (double newSampleRate, int, int)
{
    sampleRate = newSampleRate;
    sr = (float) newSampleRate;

    rate.reset (sampleRate, 0.06);
    for (auto* v : { &preW, &postW, &hpfW, &satTape, &chorusFast, &noisePostW, &autoGainOn })
        v->reset (sampleRate, 0.03);
    for (auto* v : { &bits, &satAmt, &satDrive, &chorusAmt, &noiseLevel, &loss, &mix, &outGain })
        v->reset (sampleRate, 0.05);
    moveAmt.reset (sampleRate, 0.25);
    moveSine.reset (sampleRate, 0.3);
    noiseGate.reset (sampleRate, 0.015);
    autoGainSmooth.reset (sampleRate, 0.15);

    int size = 1;
    while (size < (int) (0.04 * sampleRate) + 8) size <<= 1;
    lineMask = size - 1;
    for (auto& c : chans)
    {
        c.moveLine.assign ((size_t) size, 0.0f);
        c.chorusLine.assign ((size_t) size, 0.0f);
    }
    powCoeff = std::exp (-1.0f / (0.3f * sr));
    noise.prepare (sampleRate);
    if (! prepared)
    {
        setTargets (Settings());
        currentNoise = wantedNoise;
        prepared = true;
    }
    reset();
}

void HeirloomDsp::reset()
{
    for (auto& c : chans)
    {
        for (auto& f : c.pre) f.reset();
        for (auto& f : c.post) f.reset();
        c.hpf.reset(); c.lossLp.reset();
        c.dc.z = 0; c.tapeSoft.z = 0;
        c.dc.set (8.0f, sr);
        c.phase = 1.0; c.held = 0.0f;
        std::fill (c.moveLine.begin(), c.moveLine.end(), 0.0f);
        std::fill (c.chorusLine.begin(), c.chorusLine.end(), 0.0f);
    }
    writePos = 0;
    wowPhase = chorusPhase = 0.0;
    seed = 0x1234567u;
    wowWalk = Walk(); flutterWalk = Walk();
    noise.setType ((Noise) currentNoise);
    noise.reset();
    inPow = outPow = 0.0f;
    autoGainTarget = 1.0f;
    filterCounter = 0;
    lastDrive = -1.0f;
    if (wantedNoise == currentNoise) noiseGate.setTargetValue (1.0f);

    for (auto* v : { &preW, &postW, &hpfW, &bits, &satAmt, &satDrive, &satTape, &moveAmt, &moveSine, &chorusAmt,
                     &chorusFast, &noiseLevel, &noisePostW, &loss, &mix, &outGain, &noiseGate, &autoGainOn, &autoGainSmooth })
        v->setCurrentAndTargetValue (v->getTargetValue());
    rate.setCurrentAndTargetValue (rate.getTargetValue());
    updateFilters (rate.getCurrentValue(), loss.getCurrentValue());
}

void HeirloomDsp::updateFilters (float rateNow, float lossNow)
{
    static constexpr float q8[4] = { 0.5098f, 0.6013f, 0.9000f, 2.5629f };   // Butterworth 8. Ordnung
    const float fc = juce::jmin (filterFraction * rateNow, 0.45f * sr);
    const float lossFc = juce::jmin (20000.0f * std::pow (0.075f, lossNow), 0.45f * sr);   // 100 % = 1,5 kHz
    for (auto& c : chans)
    {
        for (int i = 0; i < 4; ++i)
        {
            c.pre[(size_t) i].set (fc, sr, q8[i]);
            c.post[(size_t) i].set (fc, sr, q8[i]);
        }
        c.hpf.set (hpfHz, sr, 0.7071f);
        c.lossLp.set (lossFc, sr, 0.6f);
        c.tapeSoft.set (juce::jmin (18000.0f * (1.0f - 0.6f * satDrive.getCurrentValue()), 0.45f * sr), sr);
    }
}

float HeirloomDsp::readDelay (const std::vector<float>& line, int write, float d) const noexcept
{
    // Hermite zwischen den Samples n und n+1 hinter dem Schreibkopf (n = 0: aktuelles Sample)
    const int n = (int) d;
    const float f = d - (float) n;
    const float y1 = line[(size_t) ((write - n) & lineMask)];
    const float y2 = line[(size_t) ((write - n - 1) & lineMask)];
    const float y0 = n > 0 ? line[(size_t) ((write - n + 1) & lineMask)] : y1;
    const float y3 = line[(size_t) ((write - n - 2) & lineMask)];
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + c2) * f + c1) * f + y1;
}

void HeirloomDsp::setTargets (const Settings& s)
{
    // Oberes Oktav (22,05 -> 44,1 kHz) gleitet zur Host-Rate: ganz rechts = unbearbeitet (auch bei 48/96 kHz)
    {
        const float hz = juce::jlimit (44.0f, 44100.0f, s.rateHz);
        const float t = juce::jlimit (0.0f, 1.0f, std::log2 (hz / 22050.0f));
        rate.setTargetValue (juce::jmax (hz, hz * std::pow (sr / 44100.0f, t)));
    }
    preW.setTargetValue (s.preFilter ? 1.0f : 0.0f);
    postW.setTargetValue (s.postFilter ? 1.0f : 0.0f);
    hpfW.setTargetValue (s.hpf ? 1.0f : 0.0f);
    bits.setTargetValue (juce::jlimit (4.0f, 24.0f, s.bits));
    satAmt.setTargetValue (s.satOn ? juce::jmin (1.0f, s.satDepth * 5.0f) : 0.0f);
    satDrive.setTargetValue (juce::jlimit (0.0f, 1.0f, s.satDepth));
    satTape.setTargetValue (s.satMode == 1 ? 1.0f : 0.0f);
    moveAmt.setTargetValue (s.moveOn ? juce::jlimit (0.0f, 1.0f, s.moveDepth) : 0.0f);
    moveSine.setTargetValue (s.moveMode == 1 ? 1.0f : 0.0f);
    chorusAmt.setTargetValue (s.chorusOn ? juce::jlimit (0.0f, 1.0f, s.chorusDepth) : 0.0f);
    chorusFast.setTargetValue (s.chorusMode == 1 ? 1.0f : 0.0f);
    noiseLevel.setTargetValue (juce::jlimit (0.0f, 1.0f, s.noiseLevel));
    noisePostW.setTargetValue (s.noisePost ? 1.0f : 0.0f);
    loss.setTargetValue (juce::jlimit (0.0f, 1.0f, s.tapeLoss));
    mix.setTargetValue (juce::jlimit (0.0f, 1.0f, s.mix));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (s.outputDb, -100.0f));
    autoGainOn.setTargetValue (s.autoGain ? 1.0f : 0.0f);

    wantedNoise = juce::jlimit (0, (int) Noise::count - 1, s.noiseType);
    if (wantedNoise != currentNoise)
        noiseGate.setTargetValue (0.0f);   // erst ausblenden, dann umschalten
}

void HeirloomDsp::process (juce::AudioBuffer<float>& buffer, const Settings& s)
{
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    const int n = buffer.getNumSamples();
    if (numCh == 0 || n == 0) return;

    setTargets (s);

    // Auto-Gain: Verhältnis der Leistungen Eingang / Effekt (vom letzten Block), nur wenn Signal da ist
    if (inPow > 1.0e-8f && outPow > 1.0e-10f)
        autoGainTarget = juce::jlimit (0.125f, 8.0f, std::sqrt (inPow / outPow));
    autoGainSmooth.setTargetValue (autoGainTarget);

    constexpr float flutterAmount = 0.15f, wowAmount = 0.8f;
    const float moveScale = moveMaxDeviation / (twoPi * wowSineHz) * sr;   // Verzögerungs-Hub in Samples bei 100 %
    auto* left = buffer.getWritePointer (0);
    auto* right = numCh > 1 ? buffer.getWritePointer (1) : nullptr;

    for (int i = 0; i < n; ++i)
    {
        const float rateNow = rate.getNextValue();
        const float lossNow = loss.getNextValue();
        const float drive = satDrive.getNextValue();
        if (filterCounter-- <= 0)
        {
            updateFilters (rateNow, lossNow);
            filterCounter = 15;
        }

        const float wPre = preW.getNextValue(), wPost = postW.getNextValue(), wHpf = hpfW.getNextValue();
        const float step = std::exp2 (1.0f - bits.getNextValue());
        const float wSat = satAmt.getNextValue(), wTape = satTape.getNextValue();
        if (drive != lastDrive)
        {
            lastDrive = drive;
            g = std::exp (drive * 2.7631f);              // 0..24 dB Drive
            gNorm = std::pow (g, -0.7f);
        }
        const float mAmt = moveAmt.getNextValue(), mSine = moveSine.getNextValue();
        const float cAmt = chorusAmt.getNextValue(), cFast = chorusFast.getNextValue();
        const float nLevel = noiseLevel.getNextValue(), nPost = noisePostW.getNextValue();
        const float wLoss = juce::jmin (1.0f, lossNow * 8.0f);
        const float m = mix.getNextValue(), og = outGain.getNextValue();
        const float agOn = autoGainOn.getNextValue();
        const float ag = 1.0f + agOn * (autoGainSmooth.getNextValue() - 1.0f);

        // Gerät: Rauschtyp wechseln, wenn ausgeblendet
        float gate = noiseGate.getNextValue();
        if (wantedNoise != currentNoise && gate <= 0.0f)
        {
            currentNoise = wantedNoise;
            noise.setType ((Noise) currentNoise);
            noise.reset();
            noiseGate.setTargetValue (1.0f);
        }

        // Rauschen
        float nl = 0.0f, nr = 0.0f;
        const float nGain = nLevel * nLevel * gate;
        if (nGain > 0.0f)
        {
            noise.next (nl, nr);
            nl *= nGain; nr *= nGain;
        }

        // Bandlauf (Wow/Flutter): gemeinsame Verzögerung für beide Kanäle
        float moveDelay = 0.0f;
        if (mAmt > 0.0f)
        {
            wowPhase += wowSineHz / sampleRate;
            wowPhase -= std::floor (wowPhase);
            const float sine = std::sin (twoPi * (float) wowPhase);
            const float rnd = wowAmount * nextWalk (wowWalk, 0.5f, 1.4f) + flutterAmount * nextWalk (flutterWalk, 0.08f, 0.16f);
            moveDelay = mAmt * moveScale * (1.0f + mSine * sine + (1.0f - mSine) * rnd);
        }

        // Chorus: zwei Stimmen (L/R um 90° versetzt)
        float chorusDelay[2] = { 0.0f, 0.0f };
        if (cAmt > 0.0f)
        {
            const float rateHz = 0.35f + cFast * (2.2f - 0.35f);
            const float baseMs = 14.0f + cFast * (8.0f - 14.0f);
            const float depthMs = 3.0f + cFast * (1.0f - 3.0f);
            chorusPhase += rateHz / sampleRate;
            chorusPhase -= std::floor (chorusPhase);
            const float p = twoPi * (float) chorusPhase;
            chorusDelay[0] = (baseMs + depthMs * std::sin (p)) * 0.001f * sr;
            chorusDelay[1] = (baseMs + depthMs * std::cos (p)) * 0.001f * sr;
        }

        float powIn = 0.0f, powOut = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            auto& st = chans[(size_t) c];
            float* data = c == 0 ? left : right;
            const float dry = data[i];
            float x = dry;
            powIn += dry * dry;

            // HPF
            x += wHpf * (st.hpf.hp (x) - x);

            // Saturation (Tube: asymmetrisch, gerade Obertöne; Tape: symmetrisch, weicher in den Höhen)
            {
                constexpr float b = 0.4f;
                static const float tb = std::tanh (b);
                const float tube = (std::tanh (g * x + b) - tb) * gNorm;
                const float tape = st.tapeSoft.lp (std::tanh (g * x) * gNorm);
                const float sat = tube + wTape * (tape - tube);
                x += st.dc.hp (wSat * (sat - x));
            }

            // Movement
            st.moveLine[(size_t) writePos] = x;
            if (mAmt > 0.0f)
                x = readDelay (st.moveLine, writePos, moveDelay);

            // Chorus
            st.chorusLine[(size_t) writePos] = x;
            if (cAmt > 0.0f)
            {
                const float voice = readDelay (st.chorusLine, writePos, chorusDelay[c]);
                x = x * (1.0f - 0.3f * cAmt) + 0.55f * cAmt * voice;
            }

            const float nz = c == 0 ? nl : nr;
            x += nz * (1.0f - nPost);

            // Pre-Filter
            {
                float y = x;
                for (auto& f : st.pre) y = f.lp (y);
                x += wPre * (y - x);
            }

            // Resample (Halteglied) + Bit-Tiefe
            st.phase += (double) rateNow / sampleRate;
            if (st.phase >= 1.0)
            {
                st.phase -= std::floor (st.phase);
                st.held = std::floor (x / step + 0.5f) * step;
            }
            x = st.held;

            // Post-Filter
            {
                float y = x;
                for (auto& f : st.post) y = f.lp (y);
                x += wPost * (y - x);
            }

            // Tape-Höhenverlust
            x += wLoss * (st.lossLp.lp (x) - x);

            powOut += x * x;
            x = x * ag + nz * nPost;

            data[i] = (dry + m * (x - dry)) * og;
        }

        inPow = powIn + powCoeff * (inPow - powIn);
        outPow = powOut + powCoeff * (outPow - powOut);
        writePos = (writePos + 1) & lineMask;
    }

    // Rauschtyp gewechselt, während der Pegel 0 war: sofort umschalten
    if (wantedNoise != currentNoise && noiseLevel.getCurrentValue() <= 0.0f)
    {
        currentNoise = wantedNoise;
        noise.setType ((Noise) currentNoise);
        noise.reset();
        noiseGate.setCurrentAndTargetValue (1.0f);
    }

    // Unterlauf-Reste in den Filtern vermeiden
    for (auto& c : chans)
        if (std::abs (c.held) < 1.0e-20f) c.held = 0.0f;
}
