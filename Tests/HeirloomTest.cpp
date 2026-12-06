// Messprogramm für FH Heirloom - läuft im Release-CI, Release nur wenn alles grün ist.
#include "HeirloomDsp.h"
#include "PbTest.h"
#include <cstdio>
#include <set>

using Buffer = juce::AudioBuffer<float>;
using S = HeirloomDsp::Settings;

namespace
{
    /** Wie ein Host: in Blöcken zu 512 verarbeiten. */
    void run (HeirloomDsp& dsp, Buffer& b, const S& s, int start = 0, int length = -1)
    {
        if (length < 0) length = b.getNumSamples() - start;
        for (int pos = start; pos < start + length; pos += 512)
        {
            const int n = juce::jmin (512, start + length - pos);
            Buffer view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, n);
            dsp.process (view, s);
        }
    }

    Buffer fresh (HeirloomDsp& dsp, double sr, Buffer b, const S& s)
    {
        dsp.prepare (sr, 512, b.getNumChannels());
        Buffer tmp (b);
        dsp.process (tmp, s); // erster Block übernimmt die Werte...
        dsp.reset();          // ...und reset() springt ohne Glättung dorthin
        run (dsp, b, s);
        return b;
    }

    /** Pegel (dB) bei hz im eingeschwungenen Teil, relativ zur Eingangsamplitude. */
    float gainAt (double hz, const S& s, double sr = 48000.0, float amp = 0.25f)
    {
        HeirloomDsp dsp;
        auto out = fresh (dsp, sr, pbtest::sine (hz, 1.0, sr, amp), s);
        const int st = (int) (0.4 * sr);
        return pbtest::toDb (pbtest::magnitudeAt (out, hz, sr, 0, st, (int) (0.6 * sr)) / amp);
    }

    /** Gesamtpegel (RMS, dB) im eingeschwungenen Teil relativ zum Eingang. */
    float totalRel (double hz, const S& s, double sr = 48000.0, float amp = 0.25f)
    {
        HeirloomDsp dsp;
        auto out = fresh (dsp, sr, pbtest::sine (hz, 1.0, sr, amp), s);
        const int st = (int) (0.4 * sr);
        return pbtest::rmsDb (out, st, (int) (0.6 * sr)) - pbtest::toDb (amp / std::sqrt (2.0f));
    }

    struct Wobble { float deviation, rateHz; };

    /** Tonhöhenverlauf eines 1-kHz-Sinus über Nulldurchgänge: Hub (relativ) und stärkste Modulationsfrequenz. */
    Wobble measureWobble (const S& s, double sr = 48000.0, double seconds = 7.0)
    {
        HeirloomDsp dsp;
        auto out = fresh (dsp, sr, pbtest::sine (1000.0, seconds, sr, 0.5f), s);
        const auto* x = out.getReadPointer (0);
        std::vector<double> t;
        for (int i = (int) (1.5 * sr); i < out.getNumSamples() - 1; ++i)
            if (x[i] <= 0.0f && x[i + 1] > 0.0f)
                t.push_back (i + (double) -x[i] / (double) (x[i + 1] - x[i]));

        std::vector<double> ft, fv;
        for (size_t k = 1; k < t.size(); ++k)
        {
            ft.push_back (0.5 * (t[k] + t[k - 1]) / sr);
            fv.push_back (sr / (t[k] - t[k - 1]));
        }
        double mean = 0, mn = 1e9, mx = 0;
        for (auto v : fv) { mean += v; mn = std::min (mn, v); mx = std::max (mx, v); }
        mean /= (double) fv.size();

        float bestHz = 0; double best = -1;
        for (double f = 0.2; f <= 15.0; f += 0.02)
        {
            double re = 0, im = 0;
            for (size_t k = 0; k < fv.size(); ++k)
            {
                re += (fv[k] - mean) * std::cos (juce::MathConstants<double>::twoPi * f * ft[k]);
                im += (fv[k] - mean) * std::sin (juce::MathConstants<double>::twoPi * f * ft[k]);
            }
            if (re * re + im * im > best) { best = re * re + im * im; bestHz = (float) f; }
        }
        return { (float) ((mx - mn) * 0.5 / mean), bestHz };
    }

    float correlation (const Buffer& b, int start)
    {
        double lr = 0, ll = 0, rr = 0;
        for (int i = start; i < b.getNumSamples(); ++i)
        {
            const double l = b.getSample (0, i), r = b.getSample (1, i);
            lr += l * r; ll += l * l; rr += r * r;
        }
        return (float) (lr / std::sqrt (ll * rr + 1e-30));
    }

    /** Größter Sample-Sprung, wenn mitten im Ton von a nach b umgeschaltet wird. */
    float switchStep (const S& a, const S& b, double sr = 48000.0)
    {
        HeirloomDsp dsp;
        auto x = pbtest::sine (200.0, 0.8, sr, 0.5f);
        dsp.prepare (sr, 512, 2);
        dsp.process (x, a); dsp.reset();
        x = pbtest::sine (200.0, 0.8, sr, 0.5f);
        const int half = (int) (0.4 * sr) / 512 * 512;
        run (dsp, x, a, 0, half);
        run (dsp, x, b, half);
        return pbtest::maxStep (x, 0);
    }
}

int main()
{
    pbtest::Report r ("FH Heirloom");
    constexpr double sr = 48000.0;
    const S def;

    // --- Grundzustand --------------------------------------------------------------------
    {
        r.check (pbtest::near (gainAt (1000.0, def), 0.0f, 0.1f), "Standard: 1 kHz unverändert (" + pbtest::fmt (gainAt (1000.0, def)) + " dB)");
        r.check (pbtest::near (gainAt (10000.0, def), 0.0f, 0.5f), "Standard: 10 kHz unverändert (" + pbtest::fmt (gainAt (10000.0, def)) + " dB)");

        HeirloomDsp dsp;
        auto imp = fresh (dsp, sr, pbtest::impulse (4096, 0), def);
        r.check (pbtest::indexOfPeak (imp) <= 4, "Latenz 0: Impulsspitze bei Sample " + juce::String (pbtest::indexOfPeak (imp)));
    }

    // --- Stille ------------------------------------------------------------------------------
    {
        S s;
        s.satDepth = 1.0f; s.moveDepth = 1.0f; s.chorusDepth = 1.0f; s.bits = 6.0f; s.rateHz = 3000.0f;
        s.hpf = true; s.tapeLoss = 0.7f; s.autoGain = true;
        for (int type = 0; type < (int) heirloom::Noise::count; ++type)
            for (bool post : { false, true })
            {
                s.noiseType = type; s.noisePost = post; s.noiseLevel = 0.0f;
                HeirloomDsp dsp;
                auto x = fresh (dsp, sr, pbtest::silence (0.5, sr), s);
                if (pbtest::peak (x) != 0.0f)
                    r.check (false, "0 % Rauschen: Stille bei Quelle " + juce::String (type) + (post ? " post" : " pre"));
            }
        r.check (true, "0 % Rauschen: exakt Stille (alle 13 Quellen, vor und nach dem Resampling, alles andere voll an)");
    }

    // --- Rauschquellen -------------------------------------------------------------------------
    {
        const auto names = heirloom::noiseNames();
        r.check (names.size() == (int) heirloom::Noise::count && names.size() == 13, "13 Rauschquellen");
        for (int type = 0; type < names.size(); ++type)
        {
            S s; s.noiseType = type; s.noiseLevel = 1.0f; s.noisePost = true;
            HeirloomDsp dsp;
            auto x = fresh (dsp, sr, pbtest::silence (3.0, sr), s);
            const float rms = pbtest::rmsDb (x, (int) (0.5 * sr));
            const float pk = pbtest::peakDb (x, (int) (0.5 * sr));
            S half = s; half.noiseLevel = 0.5f;
            HeirloomDsp dsp2;
            auto y = fresh (dsp2, sr, pbtest::silence (3.0, sr), half);
            const float rmsHalf = pbtest::rmsDb (y, (int) (0.5 * sr));
            r.check (pbtest::allFinite (x) && rms > -40.0f && rms < -12.0f && pk < -1.0f && pbtest::near (rms - rmsHalf, 12.0f, 1.5f),
                     names[type] + ": " + pbtest::fmt (rms, 1) + " dBFS RMS, Spitze " + pbtest::fmt (pk, 1)
                     + " dBFS, 50 % = " + pbtest::fmt (rmsHalf - rms, 1) + " dB");
        }
    }

    // --- Resample-Frequenz begrenzt die Bandbreite ---------------------------------------------
    {
        S s; s.rateHz = 8000.0f;
        const float pass = gainAt (1000.0, s), stop = totalRel (6000.0, s), stop2 = totalRel (10000.0, s);
        r.check (pass > -1.0f, "8 kHz: 1 kHz geht durch (" + pbtest::fmt (pass) + " dB)");
        r.check (stop < -35.0f && stop2 < -35.0f, "8 kHz: über 4 kHz gesperrt, auch kein Aliasing (6 kHz: " + pbtest::fmt (stop, 1)
                                                   + " dB, 10 kHz: " + pbtest::fmt (stop2, 1) + " dB gesamt)");

        S raw = s; raw.preFilter = false; raw.postFilter = false;
        HeirloomDsp dsp;
        auto out = fresh (dsp, sr, pbtest::sine (6000.0, 1.0, sr, 0.25f), raw);
        const float alias = pbtest::toDb (pbtest::magnitudeAt (out, 2000.0, sr, 0, (int) (0.4 * sr), (int) (0.6 * sr)) / 0.25f);
        r.check (alias > -6.0f, "ohne Pre/Post-Filter: 6 kHz faltet auf 2 kHz (" + pbtest::fmt (alias, 1) + " dB)");

        S low; low.rateHz = 2756.0f;
        const float p2 = gainAt (500.0, low), st2 = totalRel (3000.0, low);
        r.check (p2 > -1.5f && st2 < -40.0f, "2,7 kHz: 500 Hz " + pbtest::fmt (p2) + " dB, 3 kHz " + pbtest::fmt (st2, 1) + " dB");

        S hi; hi.rateHz = 22050.0f;
        const float p3 = gainAt (8000.0, hi), st3 = totalRel (14000.0, hi);   // Halteglied: sinc-Abfall ca. 1,9 dB bei 8 kHz
        r.check (p3 > -3.0f && st3 < -40.0f, "22 kHz: 8 kHz " + pbtest::fmt (p3) + " dB, 14 kHz " + pbtest::fmt (st3, 1) + " dB");
    }

    // --- Bit-Tiefe ----------------------------------------------------------------------------
    {
        S s; s.bits = 8.0f; s.preFilter = false; s.postFilter = false;
        HeirloomDsp dsp;
        auto x = fresh (dsp, sr, pbtest::sine (440.0, 0.5, sr, 0.9f), s);
        std::set<float> levels;
        for (int i = (int) (0.1 * sr); i < x.getNumSamples(); ++i) levels.insert (x.getSample (0, i));
        r.check (levels.size() <= 257 && levels.size() > 100, "8 Bit: " + juce::String ((int) levels.size()) + " Stufen (höchstens 257)");
    }

    // --- Movement (Wow/Flutter) -------------------------------------------------------------
    {
        S s; s.moveMode = 1; s.moveDepth = 1.0f;
        const auto w = measureWobble (s);
        r.check (pbtest::near (w.rateHz, HeirloomDsp::wowSineHz, 0.06f), "Movement Sine: Rate " + pbtest::fmt (w.rateHz) + " Hz (soll 0,8 Hz)");
        r.check (pbtest::near (w.deviation, HeirloomDsp::moveMaxDeviation, 0.003f),
                 "Movement Sine 100 %: Hub ±" + pbtest::fmt (w.deviation * 100.0f) + " % (soll ±2 %)");

        S h = s; h.moveDepth = 0.5f;
        const auto wh = measureWobble (h);
        r.check (pbtest::near (wh.deviation, 0.01f, 0.0015f), "Movement Sine 50 %: Hub ±" + pbtest::fmt (wh.deviation * 100.0f) + " %");

        S rnd; rnd.moveMode = 0; rnd.moveDepth = 1.0f;
        const auto wr = measureWobble (rnd);
        r.check (wr.deviation > 0.004f && wr.deviation < 0.04f && wr.rateHz < 12.0f,
                 "Movement Random 100 %: Hub ±" + pbtest::fmt (wr.deviation * 100.0f) + " %, stärkste Rate " + pbtest::fmt (wr.rateHz) + " Hz");

        S off = s; off.moveOn = false;
        const auto wo = measureWobble (off, sr, 3.0);
        r.check (wo.deviation < 0.0005f, "Movement aus: Tonhöhe konstant (±" + pbtest::fmt (wo.deviation * 100.0f, 3) + " %)");
    }

    // --- Chorus, Saturation, Filter -----------------------------------------------------------
    {
        S s; s.chorusDepth = 1.0f;

        // pbtest::noise ist pro Kanal verschieden -> gleiches Signal auf beide Kanäle legen
        auto in = pbtest::noise (1.0, sr, 0.3f, 2, 1);
        in.copyFrom (1, 0, in, 0, 0, in.getNumSamples());
        HeirloomDsp d2;
        auto y = fresh (d2, sr, in, s);
        HeirloomDsp d3;
        auto z = fresh (d3, sr, in, def);
        r.check (correlation (y, (int) (0.3 * sr)) < 0.9f && correlation (z, (int) (0.3 * sr)) > 0.999f,
                 "Chorus macht Mono breit (Korrelation " + pbtest::fmt (correlation (y, (int) (0.3 * sr))) + ", aus: "
                 + pbtest::fmt (correlation (z, (int) (0.3 * sr)), 3) + ")");

        S tube; tube.satDepth = 1.0f;
        HeirloomDsp d4;
        auto t = fresh (d4, sr, pbtest::sine (1000.0, 1.0, sr, 0.5f), tube);
        const float h1 = pbtest::magnitudeAt (t, 1000.0, sr, 0, (int) (0.3 * sr));
        const float h2 = pbtest::toDb (pbtest::magnitudeAt (t, 2000.0, sr, 0, (int) (0.3 * sr)) / h1);
        const float h3 = pbtest::toDb (pbtest::magnitudeAt (t, 3000.0, sr, 0, (int) (0.3 * sr)) / h1);
        S tape = tube; tape.satMode = 1;
        HeirloomDsp d5;
        auto tp = fresh (d5, sr, pbtest::sine (1000.0, 1.0, sr, 0.5f), tape);
        const float g1 = pbtest::magnitudeAt (tp, 1000.0, sr, 0, (int) (0.3 * sr));
        const float g2 = pbtest::toDb (pbtest::magnitudeAt (tp, 2000.0, sr, 0, (int) (0.3 * sr)) / g1);
        const float g3 = pbtest::toDb (pbtest::magnitudeAt (tp, 3000.0, sr, 0, (int) (0.3 * sr)) / g1);
        r.check (h2 > -30.0f && g3 > -30.0f && g2 < -60.0f,
                 "Tube: 2. Oberton " + pbtest::fmt (h2, 1) + " dB, 3. " + pbtest::fmt (h3, 1) + " dB; Tape: 2. "
                 + pbtest::fmt (g2, 1) + " dB, 3. " + pbtest::fmt (g3, 1) + " dB");

        S hp; hp.hpf = true;
        const float lo = gainAt (40.0, hp), mid = gainAt (1000.0, hp);
        r.check (lo < -15.0f && mid > -0.2f, "HPF: 40 Hz " + pbtest::fmt (lo, 1) + " dB, 1 kHz " + pbtest::fmt (mid) + " dB");

        S tl; tl.tapeLoss = 1.0f;
        const float tlHi = gainAt (8000.0, tl), tlLo = gainAt (100.0, tl);
        r.check (tlHi < -20.0f && tlLo > -0.5f, "Tape Loss 100 %: 8 kHz " + pbtest::fmt (tlHi, 1) + " dB, 100 Hz " + pbtest::fmt (tlLo) + " dB");

        S mx; mx.mix = 0.0f; mx.satDepth = 1.0f; mx.rateHz = 2000.0f; mx.noiseLevel = 0.0f;
        r.check (pbtest::near (gainAt (5000.0, mx), 0.0f, 0.01f), "Mix 0 %: trocken");
        S og; og.outputDb = -6.0f;
        r.check (pbtest::near (gainAt (1000.0, og), -6.0f, 0.1f), "Output -6 dB");
    }

    // --- Auto-Gain ------------------------------------------------------------------------------
    {
        S s; s.satDepth = 1.0f; s.tapeLoss = 0.7f; s.rateHz = 6000.0f; s.hpf = true;
        auto in = pbtest::noise (4.0, sr, 0.3f, 2, 3);
        const float inDb = pbtest::rmsDb (in, (int) (2.0 * sr));
        HeirloomDsp a;
        auto off = fresh (a, sr, in, s);
        s.autoGain = true;
        HeirloomDsp b;
        auto on = fresh (b, sr, in, s);
        const float dOff = pbtest::rmsDb (off, (int) (2.0 * sr)) - inDb, dOn = pbtest::rmsDb (on, (int) (2.0 * sr)) - inDb;
        r.check (std::abs (dOn) < 1.5f && std::abs (dOn) < std::abs (dOff),
                 "Auto-Gain: " + pbtest::fmt (dOff, 1) + " dB -> " + pbtest::fmt (dOn, 1) + " dB zum Eingang");
    }

    // --- Glättung: Umschalten ohne Knackser ------------------------------------------------
    {
        S base; base.moveDepth = 0.5f; base.chorusDepth = 0.5f; base.satDepth = 0.5f;
        const float ref = switchStep (base, base);
        struct Case { const char* what; S to; };
        std::vector<Case> cases;
        { S t = base; t.satOn = false;      cases.push_back ({ "Saturation aus", t }); }
        { S t = base; t.satMode = 1;        cases.push_back ({ "Tube -> Tape", t }); }
        { S t = base; t.satDepth = 1.0f;    cases.push_back ({ "Saturation 50 -> 100 %", t }); }
        { S t = base; t.moveOn = false;     cases.push_back ({ "Movement aus", t }); }
        { S t = base; t.moveMode = 1;       cases.push_back ({ "Random -> Sine", t }); }
        { S t = base; t.chorusOn = false;   cases.push_back ({ "Chorus aus", t }); }
        { S t = base; t.chorusMode = 1;     cases.push_back ({ "Chorus Slow -> Fast", t }); }
        { S t = base; t.hpf = true;         cases.push_back ({ "HPF an", t }); }
        { S t = base; t.tapeLoss = 1.0f;    cases.push_back ({ "Tape Loss 0 -> 100 %", t }); }
        { S t = base; t.mix = 0.0f;         cases.push_back ({ "Mix 100 -> 0 %", t }); }
        { S t = base; t.outputDb = -24.0f;  cases.push_back ({ "Output 0 -> -24 dB", t }); }
        { S t = base; t.autoGain = true;    cases.push_back ({ "Auto-Gain an", t }); }
        bool ok = true;
        juce::String worst;
        float worstStep = 0;
        for (auto& c : cases)
        {
            const float st = switchStep (base, c.to);
            if (st > worstStep) { worstStep = st; worst = c.what; }
            if (st > ref * 1.5f + 0.005f) { ok = false; r.check (false, juce::String ("Knackser: ") + c.what + " (" + pbtest::fmt (st, 4) + ")"); }
        }
        r.check (ok, "Umschalten ohne Knackser (größter Schritt " + pbtest::fmt (worstStep, 4) + " bei " + worst
                     + ", ohne Umschalten " + pbtest::fmt (ref, 4) + ")");
    }

    // --- keine NaN ------------------------------------------------------------------------------
    {
        bool ok = true;
        for (double rate : { 44100.0, 48000.0, 96000.0 })
            for (int type = 0; type < (int) heirloom::Noise::count; ++type)
            {
                S s; s.rateHz = 44.0f; s.bits = 4.0f; s.satDepth = 1.0f; s.moveDepth = 1.0f; s.chorusDepth = 1.0f;
                s.chorusMode = type % 2; s.moveMode = type % 2; s.satMode = type % 2;
                s.noiseType = type; s.noiseLevel = 1.0f; s.hpf = true; s.tapeLoss = 1.0f; s.autoGain = true; s.outputDb = 12.0f;
                s.preFilter = (type % 3) != 0; s.postFilter = (type % 4) != 0;
                HeirloomDsp dsp;
                auto x = fresh (dsp, rate, pbtest::noise (0.5, rate, 4.0f, 2, type + 1), s);
                ok = ok && pbtest::allFinite (x) && pbtest::peak (x) < 100.0f;
                s.rateHz = 44100.0f;
                run (dsp, x, s);
                ok = ok && pbtest::allFinite (x);
            }
        HeirloomDsp mono;
        auto m = fresh (mono, sr, pbtest::noise (0.5, sr, 1.0f, 1), S { 9000.0f, true, true, true, 8.0f, true, 1, 1.0f,
                                                                         true, 0, 1.0f, true, 1, 1.0f, 4, 0.5f });
        ok = ok && pbtest::allFinite (m);
        auto tiny = pbtest::sine (100.0, 0.5, sr, 1.0e-30f);
        HeirloomDsp t;
        S ts; ts.satDepth = 1.0f; ts.moveDepth = 1.0f;
        auto tt = fresh (t, sr, tiny, ts);
        ok = ok && pbtest::allFinite (tt);
        r.check (ok, "keine NaN/Inf (+12 dBFS Rauschen, alles am Anschlag, 44,1/48/96 kHz, alle Quellen, Mono, winzige Pegel)");
    }

    return r.finish();
}
