// Messprogramm für PB Filter 2 - prüft dieselbe Engine wie das Plugin (Filter + Modulation), ohne Host.
#include "Filter2Engine.h"
#include "PbTest.h"

using pbtest::fmt;

namespace
{
    /** Engine mit eigenem Parameterspeicher. */
    struct Rig
    {
        explicit Rig (double sampleRate = 48000.0, int channels = 2) : sr (sampleRate), store (f2::allSpecs()), engine (store.specs, store.raw)
        {
            engine.prepare (sr, 512, channels);
        }

        void set (const juce::String& id, float v) { store.set (id, v); }
        void setF (int f, const char* what, float v) { store.set (f2::id (f, what), v); }

        void process (pbtest::Buffer& b, int block = 512)
        {
            for (int pos = 0; pos < b.getNumSamples(); pos += block)
            {
                const int n = juce::jmin (block, b.getNumSamples() - pos);
                juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), b.getNumChannels(), pos, n);
                engine.process (view, host);
                host.ppq += n * host.bpm / 60.0 / sr;
            }
        }

        /** Nur Filter 1 benutzen. */
        void single (int type, int style, float hz, float reso, int slope = 0, float gainDb = 0.0f)
        {
            for (int f = 0; f < f2::maxFilters; ++f)
                setF (f, "used", f == 0 ? 1.0f : 0.0f);
            setF (0, "on", 1.0f);
            setF (0, "type", (float) type);
            setF (0, "style", (float) style);
            setF (0, "freq", hz);
            setF (0, "reso", reso);
            setF (0, "slope", (float) slope);
            setF (0, "gain", gainDb);
            setF (0, "drive", 0.0f);
            engine.reset();
        }

        /** Gemessener Gang bei hz in dB (Sinus mit Pegel amp, eingeschwungen). */
        float measureDb (double hz, float amp = 0.05f)
        {
            engine.reset();
            auto x = pbtest::sine (hz, 0.6, sr, amp);
            process (x);
            const int len = (int) (0.2 * sr);
            return pbtest::toDb (pbtest::magnitudeAt (x, hz, sr, 0, x.getNumSamples() - len, len) / amp);
        }

        double sr;
        pbspec::Store store;
        Filter2Engine engine;
        pbmod::HostInfo host;
    };

    /** Rechnerischer Gang von Filter 1 (gleiche Formeln wie die Anzeige). */
    double expectedDb (Rig& r, double hz)
    {
        const auto s = Filter2Engine::baseSettings (r.store.specs, r.store.raw);
        return 20.0 * std::log10 (std::max (1.0e-9, std::abs (Filter2Dsp::totalResponse (s, hz, r.sr))));
    }

    /** Hüllkurve (RMS in 5-ms-Fenstern) und deren stärkste Frequenz zwischen lo und hi Hz. */
    double dominantModulationHz (const pbtest::Buffer& b, double sr, int start, double lo, double hi, float* depthDb = nullptr)
    {
        const int win = (int) (0.005 * sr);
        std::vector<double> env;
        for (int i = start; i + win <= b.getNumSamples(); i += win)
            env.push_back (b.getRMSLevel (0, i, win));
        double mean = 0.0;
        for (auto v : env) mean += v;
        mean /= (double) env.size();
        const double envRate = sr / win;
        double bestHz = 0.0, best = -1.0;
        for (double f = lo; f <= hi; f += 0.005)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < env.size(); ++i)
            {
                const double w = juce::MathConstants<double>::twoPi * f * (double) i / envRate;
                re += (env[i] - mean) * std::cos (w);
                im += (env[i] - mean) * std::sin (w);
            }
            const double p = re * re + im * im;
            if (p > best) { best = p; bestHz = f; }
        }
        if (depthDb != nullptr)
        {
            auto [mn, mx] = std::minmax_element (env.begin(), env.end());
            *depthDb = pbtest::toDb ((float) (*mx / juce::jmax (1.0e-9, *mn)));
        }
        return bestHz;
    }

    /** Knackser-Maß: größter Sample-Sprung, bezogen auf den größten Sprung des Eingangssinus. */
    float clickRatio (const pbtest::Buffer& out, double hz, float amp, double sr)
    {
        const float sineStep = (float) (juce::MathConstants<double>::twoPi * hz / sr) * amp;
        float m = 0.0f;
        for (int ch = 0; ch < out.getNumChannels(); ++ch)
            m = juce::jmax (m, pbtest::maxStep (out, ch));
        return m / sineStep;
    }
}

int main()
{
    pbtest::Report r ("PB Filter 2");
    constexpr double sr = 48000.0;

    //==========================================================================
    std::printf ("Frequenzgang je Typ (Clean, 1 kHz, Messung gegen Rechnung):\n");
    {
        Rig rig;
        struct Case { int type; float reso, gain; int slope; double probe; float expectProbe; const char* what; };
        const Case cases[] = {
            { f2::lowpass,   0.0f, 0.0f, 1, 100.0,  0.0f,   "Tiefpass 24 dB: 100 Hz ~0 dB" },
            { f2::highpass,  0.0f, 0.0f, 1, 10000.0, 0.0f,  "Hochpass 24 dB: 10 kHz ~0 dB" },
            { f2::bandpass,  0.5f, 0.0f, 0, 1000.0, 0.0f,   "Bandpass: Spitze 0 dB bei 1 kHz" },
            { f2::notch,     0.3f, 0.0f, 0, 1000.0, -60.0f, "Notch: tief bei 1 kHz" },
            { f2::peak,      0.3f, 9.0f, 0, 1000.0, 9.0f,   "Peak +9 dB bei 1 kHz" },
            { f2::lowShelf,  0.0f, 9.0f, 0, 50.0,   9.0f,   "Low Shelf +9 dB bei 50 Hz" },
            { f2::highShelf, 0.0f, -9.0f, 0, 15000.0, -9.0f, "High Shelf -9 dB bei 15 kHz" },
            { f2::comb,      0.4f, 0.0f, 0, 1000.0, 0.0f,   "Kamm: Spitze 0 dB bei 1 kHz" },
        };
        const double probes[] = { 63.0, 250.0, 707.0, 1000.0, 1414.0, 3000.0, 8000.0 };
        for (auto& c : cases)
        {
            rig.single (c.type, f2::clean, 1000.0f, c.reso, c.slope, c.gain);
            float worst = 0.0f;
            for (double hz : probes)
            {
                const double e = expectedDb (rig, hz);
                if (e < -45.0)
                    continue;   // Rauschen der Messung
                worst = juce::jmax (worst, std::abs (rig.measureDb (hz) - (float) e));
            }
            const float probe = rig.measureDb (c.probe);
            const bool deep = c.expectProbe <= -60.0f;
            r.check ((deep ? probe < -30.0f : pbtest::near (probe, c.expectProbe, 0.5f)) && worst < 0.3f,
                     juce::String (c.what) + " (gemessen " + fmt (probe) + " dB, größte Abweichung zur Rechnung " + fmt (worst) + " dB)");
        }

        // Kamm: Lücke zwischen den Zähnen
        rig.single (f2::comb, f2::clean, 1000.0f, 0.4f);
        const float dip = rig.measureDb (1500.0);
        const float tooth2 = rig.measureDb (2000.0);
        r.check (dip < -6.0f && pbtest::near (tooth2, 0.0f, 0.6f), "Kamm: 2. Zahn bei 2 kHz " + fmt (tooth2) + " dB, Lücke bei 1,5 kHz " + fmt (dip) + " dB");

        // Steilheit
        float last = 0.0f;
        bool steeper = true;
        juce::String text;
        for (int slope = 0; slope < f2::numSlopes; ++slope)
        {
            rig.single (f2::lowpass, f2::clean, 1000.0f, 0.0f, slope);
            const float at4k = rig.measureDb (4000.0, 0.3f);
            steeper = steeper && (slope == 0 || at4k < last - 10.0f);
            last = at4k;
            text << fmt (at4k, 1) << " ";
        }
        r.check (steeper, "Steilheit 12/24/36/48 dB: bei 4 kHz " + text + "dB");

        // -3 dB an der Grenzfrequenz (Butterworth)
        rig.single (f2::lowpass, f2::clean, 1000.0f, 0.0f, 0);
        const float fc = rig.measureDb (1000.0);
        r.check (pbtest::near (fc, -3.01f, 0.1f), "Tiefpass 12 dB, Resonanz 0: " + fmt (fc) + " dB bei der Grenzfrequenz");
    }

    std::printf ("\nStile im Kleinsignal (Tiefpass 1 kHz, 24 dB, -40 dBFS):\n");
    {
        Rig rig;
        for (int style = 0; style < f2::numStyles; ++style)
        {
            rig.single (f2::lowpass, style, 1000.0f, 0.3f, 1);
            const float pass = rig.measureDb (100.0, 0.01f);
            const float stop = rig.measureDb (8000.0, 0.01f);
            const float e100 = (float) expectedDb (rig, 100.0), e1k = (float) expectedDb (rig, 1000.0);
            const float at1k = rig.measureDb (1000.0, 0.01f);
            r.check (pbtest::near (pass, 0.0f, 0.5f) && stop < -25.0f && pbtest::near (at1k, e1k, 1.0f) && pbtest::near (pass, e100, 0.5f),
                     f2::styleNames()[style] + ": 100 Hz " + fmt (pass) + " dB, 1 kHz " + fmt (at1k) + " dB (Rechnung " + fmt (e1k)
                     + "), 8 kHz " + fmt (stop) + " dB");
        }
        rig.single (f2::highpass, f2::ladder, 1000.0f, 0.3f, 1);
        const float hp = rig.measureDb (10000.0, 0.01f), hpStop = rig.measureDb (125.0, 0.01f);
        r.check (pbtest::near (hp, 0.0f, 1.0f) && hpStop < -25.0f, "Ladder Hochpass: 10 kHz " + fmt (hp) + " dB, 125 Hz " + fmt (hpStop) + " dB");
    }

    //==========================================================================
    std::printf ("\nResonanz: stabil und begrenzt (Resonanz 100 %%):\n");
    {
        for (int style = 0; style < f2::numStyles; ++style)
            for (int type : { f2::lowpass, f2::highpass, f2::bandpass, f2::comb })
                for (float drive : { 0.0f, 24.0f })
                {
                    Rig rig;
                    rig.single (type, style, 800.0f, 1.0f, 1);
                    rig.setF (0, "drive", drive);
                    // Anstoß: Impuls, lautes Rauschen, Sinus auf der Resonanz (0 dBFS), dann Stille
                    auto x = pbtest::silence (3.0, sr);
                    x.setSample (0, 10, 1.0f); x.setSample (1, 10, 1.0f);
                    juce::Random rng (style * 10 + type);
                    for (int i = (int) (0.2 * sr); i < (int) (1.0 * sr); ++i)
                        for (int ch = 0; ch < 2; ++ch)
                            x.setSample (ch, i, rng.nextFloat() * 2.0f - 1.0f);
                    for (int i = (int) (1.0 * sr); i < (int) (1.8 * sr); ++i)
                        for (int ch = 0; ch < 2; ++ch)
                            x.setSample (ch, i, (float) std::sin (juce::MathConstants<double>::twoPi * 800.0 * i / sr));
                    rig.process (x);
                    const float pk = pbtest::peak (x);
                    const float tail = pbtest::rmsDb (x, (int) (2.5 * sr), (int) (0.5 * sr));
                    const bool selfOsc = style != f2::clean && type != f2::comb;
                    juce::String what = f2::styleNames()[style] + " " + f2::typeNames()[type] + " Drive " + fmt (drive, 0)
                                      + ": Spitze " + fmt (pbtest::toDb (pk), 1) + " dBFS, Ausklang " + fmt (tail, 1) + " dB";
                    bool ok = pbtest::allFinite (x) && pk <= 4.0f;
                    if (selfOsc)
                    {
                        ok = ok && tail > -50.0f && tail < 10.0f;   // schwingt selbst, aber begrenzt (Drive gleicht den Pegel aus: -18 dB bei 24 dB)
                        what << " (Selbstoszillation)";
                    }
                    else
                    {
                        ok = ok && tail < (type == f2::comb ? -35.0f : -60.0f);   // klingt aus
                    }
                    r.check (ok, what);
                }

        // Selbstoszillation unter schneller Frequenzmodulation (LFO 1/16 auf die Frequenz, volle Menge)
        Rig rig;
        rig.single (f2::lowpass, f2::ram, 800.0f, 1.0f, 1);
        rig.setF (0, "drive", 24.0f);
        rig.set ("lfo1_note", 13.0f);   // 1/16
        rig.set ("mod1_src", (float) pbmod::lfo1);
        rig.set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1));
        rig.set ("mod1_amt", 1.0f);
        auto x = pbtest::noise (3.0, sr, 1.0f);
        rig.process (x);
        r.check (pbtest::allFinite (x) && pbtest::peak (x) <= 4.0f,
                 "Ram, Selbstoszillation + LFO volle Menge auf die Frequenz: Spitze " + fmt (pbtest::peakDb (x), 1) + " dBFS");
    }

    //==========================================================================
    std::printf ("\nModulation (Host 120 BPM):\n");
    {
        const auto lfoRun = [&] (bool sync, float note, float rateHz, bool playing, float* depth)
        {
            Rig rig;
            rig.single (f2::lowpass, f2::clean, 1000.0f, 0.0f, 1);
            rig.host.bpm = 120.0;
            rig.host.playing = playing;
            rig.host.hasPpq = playing;
            rig.set ("lfo1_shape", (float) pbmod::sine);
            rig.set ("lfo1_sync", sync ? 1.0f : 0.0f);
            rig.set ("lfo1_note", note);
            rig.set ("lfo1_rate", rateHz);
            rig.set ("mod1_src", (float) pbmod::lfo1);
            rig.set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1));
            rig.set ("mod1_amt", 0.25f);
            auto x = pbtest::noise (6.0, sr, 0.5f);
            rig.process (x);
            return dominantModulationHz (x, sr, (int) (1.0 * sr), 0.3, 10.0, depth);
        };

        float depth = 0.0f;
        double hz = lfoRun (true, 7.0f, 1.0f, false, &depth);
        r.check (pbtest::near ((float) hz, 2.0f, 0.03f) && depth > 6.0f, "LFO Sync 1/4 bei 120 BPM: " + fmt ((float) hz, 3) + " Hz (soll 2,000), Hub " + fmt (depth, 1) + " dB");
        hz = lfoRun (true, 10.0f, 1.0f, true, &depth);
        r.check (pbtest::near ((float) hz, 4.0f, 0.04f) && depth > 6.0f, "LFO Sync 1/8, Host spielt: " + fmt ((float) hz, 3) + " Hz (soll 4,000), Hub " + fmt (depth, 1) + " dB");
        hz = lfoRun (true, 3.0f, 1.0f, true, &depth);
        r.check (pbtest::near ((float) hz, 0.5f, 0.02f), "LFO Sync 1 Takt: " + fmt ((float) hz, 3) + " Hz (soll 0,500)");
        hz = lfoRun (false, 7.0f, 3.0f, false, &depth);
        r.check (pbtest::near ((float) hz, 3.0f, 0.03f), "LFO frei 3 Hz: " + fmt ((float) hz, 3) + " Hz");

        // Phase folgt der Song-Position: bei Viertel 0,25 und 1/4-Sinus steht der LFO oben
        {
            Rig rig;
            rig.host = { 120.0, true, true, 10.25 - 16.0 / 48000.0 * 2.0 };
            rig.set ("lfo1_sync", 1.0f);
            rig.set ("lfo1_note", 7.0f);
            auto x = pbtest::silence (16.0 / sr, sr);
            rig.process (x);
            const float v = rig.engine.mod.sourceValue (pbmod::lfo1);
            r.check (v > 0.99f, "LFO im Takt: Song-Position 10,25 Viertel -> Sinus oben (" + fmt (v, 3) + ")");
        }

        // XY-Pad verschiebt die Frequenz um die Menge (in Oktaven: 10 Okt. Bereich * 0,5 * 0,2 = 1 Okt.)
        {
            Rig rig;
            rig.single (f2::lowpass, f2::clean, 1000.0f, 0.0f);
            rig.set ("xy_x", 0.5f);
            rig.set ("mod1_src", (float) pbmod::xyX);
            rig.set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1));
            rig.set ("mod1_amt", 0.2f);
            auto x = pbtest::silence (0.2, sr);
            rig.process (x);
            const float f = rig.engine.mod.value (Filter2Engine::targetOf (0, f2::fFreq));
            const float expect = 1000.0f * std::pow (2.0f, 0.1f * (float) std::log2 (1000.0));
            r.check (pbtest::near (f, expect, expect * 0.01f), "XY X +50 %, Menge 20 %: Frequenz " + fmt (f, 0) + " Hz (soll " + fmt (expect, 0) + ")");
        }

        // Follower und Hüllkurve reagieren auf den Pegel
        {
            Rig rig;
            rig.set ("env_thresh", -20.0f);
            auto quiet = pbtest::sine (200.0, 0.3, sr, 0.01f);
            rig.process (quiet);
            const float folQuiet = rig.engine.mod.sourceValue (pbmod::follower), envQuiet = rig.engine.mod.sourceValue (pbmod::envelope);
            auto loud = pbtest::sine (200.0, 0.02, sr, 0.8f);
            rig.process (loud);
            const float envLoud = rig.engine.mod.sourceValue (pbmod::envelope);
            auto more = pbtest::sine (200.0, 0.2, sr, 0.8f);
            rig.process (more);
            const float folLoud = rig.engine.mod.sourceValue (pbmod::follower);
            auto after = pbtest::silence (1.0, sr);
            rig.process (after);
            const float envAfter = rig.engine.mod.sourceValue (pbmod::envelope);
            r.check (folLoud > folQuiet + 0.3f, "Follower: leise " + fmt (folQuiet) + ", laut " + fmt (folLoud));
            r.check (envQuiet < 0.01f && envLoud > 0.9f && envAfter < 0.01f,
                     juce::String::fromUTF8 ("Hüllkurve: unter Schwelle ") + fmt (envQuiet) + ", ausgelöst " + fmt (envLoud) + ", ausgeklungen " + fmt (envAfter));
        }

        // Hüllkurve im Takt: 1/4 bei 120 BPM -> alle 0,5 s
        {
            Rig rig;
            rig.single (f2::lowpass, f2::clean, 300.0f, 0.0f, 1);
            rig.host = { 120.0, true, true, 0.0 };
            rig.set ("env_trig", 3.0f);
            rig.set ("env_rel", 150.0f);
            rig.set ("mod1_src", (float) pbmod::envelope);
            rig.set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1));
            rig.set ("mod1_amt", 0.4f);
            auto x = pbtest::noise (5.0, sr, 0.5f);
            rig.process (x);
            const double envHz = dominantModulationHz (x, sr, (int) (0.5 * sr), 0.5, 6.0);
            r.check (pbtest::near ((float) envHz, 2.0f, 0.03f), juce::String::fromUTF8 ("Hüllkurve im Takt 1/4: ") + fmt ((float) envHz, 3) + " Hz (soll 2,000)");
        }
    }

    //==========================================================================
    std::printf ("\nRouting:\n");
    {
        Rig rig;
        rig.single (f2::lowpass, f2::clean, 300.0f, 0.0f, 3);
        rig.setF (1, "used", 1.0f);
        rig.setF (1, "type", (float) f2::highpass);
        rig.setF (1, "slope", 3.0f);
        rig.setF (1, "freq", 3000.0f);
        rig.set ("routing", (float) f2::leftRight);
        auto x = pbtest::sine (1000.0, 0.5, sr, 0.5f);
        rig.process (x);
        const int len = (int) (0.2 * sr), st = x.getNumSamples() - len;
        const float l = pbtest::toDb (pbtest::magnitudeAt (x, 1000.0, sr, 0, st, len) / 0.5f);
        const float rr = pbtest::toDb (pbtest::magnitudeAt (x, 1000.0, sr, 1, st, len) / 0.5f);
        r.check (l < -30.0f && rr < -30.0f && l < rr - 5.0f,
                 "L/R: links Tiefpass 300 Hz (" + fmt (l, 1) + " dB), rechts Hochpass 3 kHz (" + fmt (rr, 1) + " dB) bei 1 kHz");

        // nur Seite filtern: Mono-Signal bleibt unverändert
        rig.single (f2::lowpass, f2::clean, 1000.0f, 0.0f);
        rig.setF (0, "used", 0.0f);
        rig.setF (1, "used", 1.0f);
        rig.setF (1, "type", (float) f2::highpass);
        rig.setF (1, "freq", 5000.0f);
        rig.set ("routing", (float) f2::midSide);
        auto mono = pbtest::noise (0.5, sr, 0.5f, 1);
        pbtest::Buffer st2 (2, mono.getNumSamples());
        st2.copyFrom (0, 0, mono, 0, 0, mono.getNumSamples());
        st2.copyFrom (1, 0, mono, 0, 0, mono.getNumSamples());
        auto ref = st2;
        rig.process (st2);
        float diff = 0.0f;
        for (int i = (int) (0.1 * sr); i < st2.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (st2.getSample (0, i) - ref.getSample (0, i)), std::abs (st2.getSample (1, i) - ref.getSample (1, i)));
        r.check (diff < 1.0e-5f, juce::String::fromUTF8 ("M/S: Filter nur auf der Seite lässt Mono unverändert (Abweichung ") + juce::String (diff, 7) + ")");

        // Parallel mit einem Filter = seriell mit einem Filter
        Rig a, b;
        a.single (f2::bandpass, f2::smooth, 700.0f, 0.5f);
        b.single (f2::bandpass, f2::smooth, 700.0f, 0.5f);
        b.set ("routing", (float) f2::parallel);
        auto na = pbtest::noise (0.5, sr, 0.3f), nb = na;
        a.process (na);
        b.process (nb);
        float d2 = 0.0f;
        for (int i = (int) (0.1 * sr); i < na.getNumSamples(); ++i)
            d2 = juce::jmax (d2, std::abs (na.getSample (0, i) - nb.getSample (0, i)));
        r.check (d2 < 1.0e-5f, "Parallel mit einem Filter = seriell (Abweichung " + juce::String (d2, 7) + ")");

        // Pan des Filters (Balance)
        Rig p;
        p.single (f2::lowpass, f2::clean, 20000.0f, 0.0f);
        p.setF (0, "pan", -1.0f);
        auto s = pbtest::sine (200.0, 0.5, sr, 0.5f);
        p.process (s);
        const float pl = pbtest::rmsDb (s, (int) (0.3 * sr), (int) (0.2 * sr), 0), pr = pbtest::rmsDb (s, (int) (0.3 * sr), (int) (0.2 * sr), 1);
        r.check (pbtest::near (pl, pbtest::toDb (0.5f / std::sqrt (2.0f)), 0.2f) && pr < -60.0f, "Pan ganz links: L " + fmt (pl, 1) + " dB, R " + fmt (pr, 1) + " dB");
    }

    //==========================================================================
    std::printf ("\nKeine Knackser bei Änderungen (Sinus 100 Hz, Tiefpass 5 kHz):\n");
    {
        struct Change { const char* what; std::function<void (Rig&)> apply; };
        const std::vector<Change> changes {
            { "Frequenz 5 kHz -> 300 Hz",       [] (Rig& g) { g.setF (0, "freq", 300.0f); } },
            { "Resonanz 0 -> 90 %",             [] (Rig& g) { g.setF (0, "reso", 0.9f); } },
            { "Typ Tiefpass -> Peak",           [] (Rig& g) { g.setF (0, "type", (float) f2::peak); g.setF (0, "gain", 12.0f); } },
            { "Typ Tiefpass -> Kamm",           [] (Rig& g) { g.setF (0, "type", (float) f2::comb); } },
            { "Stil Clean -> Ram",              [] (Rig& g) { g.setF (0, "style", (float) f2::ram); } },
            { "Stil Clean -> Ladder",           [] (Rig& g) { g.setF (0, "style", (float) f2::ladder); } },
            { "Steilheit 12 -> 48 dB",          [] (Rig& g) { g.setF (0, "slope", 3.0f); } },
            { "Filter aus",                     [] (Rig& g) { g.setF (0, "on", 0.0f); } },
            { "Filter 2 (Hochpass 1 kHz) dazu", [] (Rig& g) { g.setF (1, "used", 1.0f); g.setF (1, "freq", 1000.0f); } },
            { "Routing seriell -> parallel",    [] (Rig& g) { g.set ("routing", (float) f2::parallel); } },
            { "Routing seriell -> Mitte/Seite", [] (Rig& g) { g.set ("routing", (float) f2::midSide); } },
            { "Drive 0 -> 24 dB",               [] (Rig& g) { g.setF (0, "drive", 24.0f); } },
            { "Mix 100 -> 0 %",                 [] (Rig& g) { g.set ("mix", 0.0f); } },
            { "Ausgang 0 -> -24 dB",            [] (Rig& g) { g.set ("output", -24.0f); } },
            { "LFO (Rechteck, volle Menge) an", [] (Rig& g) { g.set ("lfo1_shape", (float) pbmod::square); g.set ("mod1_src", 1.0f);
                                                               g.set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1)); g.set ("mod1_amt", -0.6f); } },
        };
        for (auto& c : changes)
        {
            Rig rig;
            rig.single (f2::lowpass, f2::clean, 5000.0f, 0.0f);
            rig.setF (1, "type", (float) f2::highpass);
            auto x = pbtest::sine (100.0, 1.0, sr, 0.5f);
            pbtest::Buffer first (x.getArrayOfWritePointers(), 2, 0, 24000), second (x.getArrayOfWritePointers(), 2, 24000, 24000);
            rig.process (first);
            c.apply (rig);
            rig.process (second);
            const float ratio = clickRatio (x, 100.0, 0.5f, sr);
            // Rechteck-LFO mit voller Menge ist eine gewollt harte Kante (6 Oktaven in 2 ms) - dafür eigene Grenze
            const float limit = juce::String (c.what).startsWith ("LFO") ? 5.0f : 2.0f;
            r.check (ratio < limit && pbtest::allFinite (x), juce::String (c.what) + ": größter Sprung " + fmt (ratio, 2) + "x Sinus-Schritt");
        }
    }

    //==========================================================================
    std::printf ("\nAllgemein:\n");
    {
        Rig rig;
        auto x = pbtest::silence (1.0, sr);
        rig.set ("mod1_src", 1.0f);
        rig.set ("mod1_dst", 1.0f);
        rig.set ("mod1_amt", 1.0f);
        rig.setF (0, "style", (float) f2::ram);
        rig.setF (0, "reso", 1.0f);
        rig.process (x);
        r.check (pbtest::peak (x) == 0.0f, "Stille bleibt still (auch Ram, Resonanz 100 %, LFO)");

        Rig id;
        id.setF (0, "used", 0.0f);
        auto imp = pbtest::impulse (1024, 100);
        id.process (imp);
        r.check (pbtest::indexOfPeak (imp) == 100 && pbtest::near (imp.getSample (0, 100), 1.0f, 1.0e-6f), "Ohne Filter: bitgenau durch, Latenz 0");

        Rig lp;
        lp.single (f2::lowpass, f2::clean, 2000.0f, 0.0f, 1);
        auto imp2 = pbtest::impulse (1024, 100);
        lp.process (imp2);
        r.check (pbtest::indexOfPeak (imp2) >= 100 && pbtest::indexOfPeak (imp2) < 112, "Tiefpass: Impuls bei " + juce::String (pbtest::indexOfPeak (imp2) - 100) + " Samples (minimalphasig, Latenz 0)");

        // Mono
        Rig mono (sr, 1);
        mono.single (f2::highpass, f2::smooth, 1000.0f, 0.3f, 1);
        mono.set ("routing", (float) f2::leftRight);
        auto m = pbtest::sine (100.0, 0.5, sr, 0.5f, 1);
        mono.process (m);
        r.check (pbtest::allFinite (m) && pbtest::rmsDb (m, (int) (0.3 * sr), (int) (0.2 * sr)) < -30.0f, juce::String::fromUTF8 ("Mono (L/R wirkt seriell): Hochpass dämpft 100 Hz"));

        // Abtastraten
        for (double rate : { 44100.0, 96000.0 })
        {
            Rig g (rate);
            g.single (f2::peak, f2::clean, 3000.0f, 0.4f, 0, 6.0f);
            const float at = g.measureDb (3000.0);
            g.single (f2::lowpass, f2::clean, 15000.0f, 0.0f, 0);
            const float edge = g.measureDb (15000.0);
            r.check (pbtest::near (at, 6.0f, 0.3f) && pbtest::near (edge, -3.01f, 0.2f),
                     juce::String (rate / 1000.0, 1) + " kHz: Peak " + fmt (at) + " dB, Tiefpass 15 kHz " + fmt (edge) + " dB");
        }

        // Zufällige Einstellungen: nie NaN, nie über +12 dBFS
        Rig fuzz;
        juce::Random rng (42);
        bool finite = true;
        float worst = 0.0f;
        for (int round = 0; round < 1500; ++round)
        {
            for (size_t i = 0; i < fuzz.store.specs.size(); ++i)
            {
                if (rng.nextInt (6) != 0)
                    continue;
                const auto& s = fuzz.store.specs[i];
                fuzz.store.values[i].store (s.range.convertFrom0to1 (rng.nextFloat()));
            }
            fuzz.host.bpm = 40.0 + rng.nextFloat() * 200.0;
            auto b = pbtest::noise (0.01 + rng.nextFloat() * 0.03, sr, rng.nextFloat() * 1.5f, 2, round);
            fuzz.process (b, 1 + rng.nextInt (700));
            finite = finite && pbtest::allFinite (b);
            worst = juce::jmax (worst, pbtest::peak (b));
        }
        r.check (finite && worst <= 4.0f, juce::String::fromUTF8 ("1500 Blöcke mit zufälligen Einstellungen: keine NaN, Spitze ") + fmt (pbtest::toDb (worst), 1) + " dBFS");
    }

    return r.finish();
}
