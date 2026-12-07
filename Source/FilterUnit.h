#pragma once

// Ein Filter von PB Filter 2: Typ x Stil x Steilheit, ohne Latenz.
//
// Typen: Tiefpass, Hochpass, Bandpass, Notch, Peak, Low Shelf, High Shelf, Kamm.
// Stile:
//   Clean  - lineares TPT-Zustandsvariablenfilter (Trapez, nach A. Simper). Exakt berechenbar, keine Sättigung
//            außer einer Drive-Stufe vor dem Filter (bei 0 dB Drive bitgenau linear). Schwingt nie selbst.
//   Smooth - dasselbe Filter, aber weich gesättigte Zustände und Eingang. Ab ca. 95 % Resonanz negative Dämpfung:
//            es schwingt selbst, die Sättigung der Zustände begrenzt die Amplitude.
//   Ladder - 4-Pol-Leiter (ZDF, vier TPT-Tiefpässe mit Rückkopplung), Sättigung am Leiter-Eingang. Tief-/Hoch-/
//            Bandpass als Abgriffe der Leiter, ab ca. 97 % Resonanz Selbstoszillation (begrenzt, weil nur das
//            gesättigte Signal in die stabile Leiter läuft). Andere Typen wie Smooth.
//   Ram    - rau: asymmetrisch gesättigter Eingang (gerade Obertöne), hart begrenzte Zustände, DC-Filter am Ausgang.
// Alle Zustände sind begrenzt -> der Ausgang bleibt bei jeder Einstellung endlich und beschränkt.

#include <juce_audio_basics/juce_audio_basics.h>
#include <complex>
#include <vector>

namespace f2
{
    enum Type { lowpass, highpass, bandpass, notch, peak, lowShelf, highShelf, comb, numTypes };
    enum Style { clean, smooth, ladder, ram, numStyles };
    constexpr int numSlopes = 4;   // 12, 24, 36, 48 dB/Okt
    constexpr double minHz = 20.0, maxHz = 20000.0;

    inline bool hasGain (int type)  { return type == peak || type == lowShelf || type == highShelf; }
    inline bool hasSlope (int type) { return type == lowpass || type == highpass || type == bandpass || type == notch; }

    /** Weiche Sättigung (Padé-Näherung von tanh, ab |x| = 3 h flach). */
    inline double softSat (double x, double h) noexcept
    {
        const double v = juce::jlimit (-3.0, 3.0, x / h);
        return h * v * (27.0 + v * v) / (27.0 + 9.0 * v * v);
    }

    class Unit
    {
    public:
        struct Config { int type = lowpass, style = clean, slope = 0; };

        void prepare (double sr)
        {
            sampleRate = sr;
            const int len = (int) (sr / minHz * 1.1) + 8;
            for (auto& b : combBuffer)
                b.assign ((size_t) len, 0.0f);
            reset();
        }

        /** Nur für Frequenzgänge (ohne Puffer des Kammfilters). */
        void setSampleRate (double sr) noexcept { sampleRate = sr; }

        void reset() noexcept
        {
            for (auto& s : svf)
                s.s1[0] = s.s1[1] = s.s2[0] = s.s2[1] = 0.0;
            for (auto& c : ls)
                for (auto& v : c)
                    v = 0.0;
            for (auto& b : combBuffer)
                std::fill (b.begin(), b.end(), 0.0f);
            combPos[0] = combPos[1] = 0;
            for (auto& s : svf)
                s.bpPrev[0] = s.bpPrev[1] = 0.0;
            dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0;
        }

        void configure (const Config& c) noexcept
        {
            config.type = juce::jlimit (0, numTypes - 1, c.type);
            config.style = juce::jlimit (0, numStyles - 1, c.style);
            config.slope = juce::jlimit (0, numSlopes - 1, c.slope);
            useLadder = config.style == ladder && (config.type == lowpass || config.type == highpass || config.type == bandpass);
        }

        const Config& getConfig() const noexcept { return config; }

        /** Stufenlose Werte setzen - darf pro Sample passieren (kostet ein tan je Stufe). */
        void set (double hz, double reso, double driveDb, double gainDb) noexcept
        {
            hz = juce::jlimit (minHz, juce::jmin (maxHz, 0.45 * sampleRate), hz);
            reso = juce::jlimit (0.0, 1.0, reso);
            driveDb = juce::jlimit (0.0, 24.0, driveDb);
            gainDb = juce::jlimit (-24.0, 24.0, gainDb);

            const double drive = std::pow (10.0, driveDb / 20.0);
            inGain = drive;
            outGain = std::pow (drive, -0.75);
            cleanBlend = juce::jlimit (0.0, 1.0, driveDb / 3.0);   // Clean: Drive-Stufe weich einblenden (0 dB = linear)

            const double g = std::tan (juce::MathConstants<double>::pi * hz / sampleRate);
            const int type = config.type;

            if (type == comb)
            {
                const double maxDelay = combBuffer[0].empty() ? 1.0e9 : (double) combBuffer[0].size() - 4.0;
                combDelay = juce::jlimit (2.0, maxDelay, sampleRate / hz);
                combFb = 0.99 * std::sqrt (reso);
                numSvf = 0;
                return;
            }

            if (useLadder)
            {
                cutoffG = g;
                ladderG = g / (1.0 + g);
                ladderK = 4.15 * std::pow (reso, 1.4);   // ab ca. 97 % über 4 -> Selbstoszillation
                ladderStages = config.slope == 0 ? 2 : 4;
                ladderInComp = type == lowpass ? 1.0 + ladderK : 1.0;   // Tiefpass: Bassverlust der Rückkopplung ausgleichen
                // 36/48 dB: zusätzliche Butterworth-Stufen (Clean) hinter der 24-dB-Leiter
                numSvf = juce::jmax (0, config.slope - 1);
                for (int i = 0; i < numSvf; ++i)
                    svf[i].set (type == highpass ? Mode::hp : type == bandpass ? Mode::bp : Mode::lp, g, std::sqrt (2.0), 0.0);
                return;
            }

            const bool selfOsc = config.style != clean && (type == lowpass || type == highpass || type == bandpass);
            const double kUser = dampingFor (reso, selfOsc);

            switch (type)
            {
                case lowpass:
                case highpass:
                {
                    numSvf = config.slope + 1;
                    const double n = 2.0 * numSvf;
                    for (int i = 0; i < numSvf; ++i)
                    {
                        // Butterworth-Güten der Gesamtordnung, die Resonanz wirkt auf die erste Stufe
                        double k = 2.0 * std::sin ((2.0 * i + 1.0) * juce::MathConstants<double>::pi / (2.0 * n));
                        if (i == 0)
                            k *= kUser / std::sqrt (2.0);
                        svf[i].set (type == lowpass ? Mode::lp : Mode::hp, g, k, 0.0);
                    }
                    break;
                }
                case bandpass:
                    numSvf = config.slope + 1;
                    for (int i = 0; i < numSvf; ++i)
                        svf[i].set (Mode::bp, g, i == 0 ? kUser : std::sqrt (2.0), 0.0);
                    break;
                case notch:
                    numSvf = config.slope + 1;
                    for (int i = 0; i < numSvf; ++i)
                        svf[i].set (Mode::notch, g, juce::jmax (0.05, kUser), 0.0);
                    break;
                case peak:
                    numSvf = 1;
                    svf[0].set (Mode::peak, g, 1.0 / (0.4 * std::pow (40.0, reso)), gainDb);   // Q 0,4 .. 16
                    break;
                case lowShelf:
                case highShelf:
                    numSvf = 1;
                    svf[0].set (type == lowShelf ? Mode::lowShelf : Mode::highShelf, g, 1.0 / (0.5 * std::pow (4.0, reso)), gainDb);   // Q 0,5 .. 2
                    break;
                default:
                    numSvf = 0;
                    break;
            }

            if (selfOsc)
            {
                svf[0].alpha = config.style == ram ? 0.3 : 0.2;
                if (type == bandpass)
                    svf[0].m1 = juce::jmax (std::abs (svf[0].k), 0.1);   // sonst wäre die Selbstoszillation im Bandpass kaum hörbar
            }
        }

        float process (int ch, float input) noexcept
        {
            double x = input;
            const int style = config.style;

            // Eingangsstufe (Drive)
            if (style == clean)
            {
                if (cleanBlend > 0.0)
                    x += cleanBlend * (softSat (x * inGain, 1.0) * outGain - x);
            }
            else if (style == ram)
            {
                double v = x * inGain;
                v += 0.2 * v * std::abs (v);   // asymmetrisch: gerade Obertöne
                x = softSat (v, 1.2);
            }
            else if (! useLadder)
            {
                x = softSat (x * inGain, 2.0);
            }
            else
            {
                x *= inGain;
            }

            double y;
            if (config.type == comb)
                y = processComb (ch, x, style);
            else if (useLadder)
                y = processLadder (ch, x);
            else
                y = x;

            const double stateLimit = style == clean ? 0.0 : style == ram ? 2.0 : 3.0;
            for (int i = 0; i < numSvf; ++i)
                y = svf[i].process (ch, y, useLadder ? 0.0 : stateLimit, style == ram);

            if (style != clean)
                y *= outGain;

            if (style == ram)
            {
                // DC-Filter (ca. 8 Hz) gegen den Gleichanteil der asymmetrischen Sättigung
                const double r = 1.0 - 2.0 * juce::MathConstants<double>::pi * 8.0 / sampleRate;
                const double out = y - dcX[ch] + r * dcY[ch];
                dcX[ch] = y;
                dcY[ch] = std::abs (out) < 1.0e-20 ? 0.0 : out;
                y = out;
            }
            return (float) y;
        }

        /** Kleinsignal-Frequenzgang (komplex) der aktuellen Einstellung - für Anzeige und Messtest. */
        std::complex<double> response (double hz) const noexcept
        {
            using cd = std::complex<double>;
            hz = juce::jlimit (1.0, 0.4999 * sampleRate, hz);
            const double wT = juce::MathConstants<double>::twoPi * hz / sampleRate;
            const double small = config.style == clean ? 1.0 - cleanBlend + cleanBlend * inGain * outGain : inGain * outGain;
            cd h (small, 0.0);

            if (config.type == comb)
            {
                const cd z = std::exp (cd (0.0, -wT * combDelay));
                return h * (1.0 - combFb) / (1.0 - combFb * z);
            }

            const double t = std::tan (wT * 0.5);
            if (useLadder)
            {
                const cd s (0.0, t / cutoffG);   // normiert auf die Grenzfrequenz
                const cd G = 1.0 / (1.0 + s);
                const cd G2 = G * G, G4 = G2 * G2;
                const cd u = ladderInComp / (1.0 + ladderK * G4);
                cd tap;
                if (config.type == lowpass)       tap = ladderStages == 2 ? G2 : G4;
                else if (config.type == highpass) tap = ladderStages == 2 ? (1.0 - G) * (1.0 - G) : std::pow (1.0 - G, 4);
                else                              tap = ladderStages == 2 ? 2.0 * G * (1.0 - G) : 4.0 * G2 * (1.0 - G) * (1.0 - G);
                h *= u * tap;
            }

            for (int i = 0; i < numSvf; ++i)
                h *= svf[i].response (t);
            return h;
        }

        double responseDb (double hz) const noexcept
        {
            return 20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (response (hz))));
        }

        /** Dämpfung k = 1/Q aus der Resonanz 0..1: Q 0,707 .. ca. 29 (Clean), mit Selbstoszillation ab ca. 92 %. */
        static double dampingFor (double reso, bool selfOscillation) noexcept
        {
            double k = std::sqrt (2.0) * std::pow (0.035 / std::sqrt (2.0), reso);
            if (selfOscillation)
            {
                const double t = juce::jlimit (0.0, 1.0, (reso - 0.85) / 0.15);
                k -= 0.135 * t * t * (3.0 - 2.0 * t);   // bei 100 % k = -0,1
            }
            return k;
        }

    private:
        enum class Mode { lp, hp, bp, notch, peak, lowShelf, highShelf };

        struct Svf
        {
            double g = 0.0, k = 1.0, a1 = 1.0, a2 = 0.0, a3 = 0.0, m0 = 0.0, m1 = 0.0, m2 = 1.0;
            double s1[2] {}, s2[2] {};
            double alpha = 0.0;    // nichtlineare Dämpfung k + alpha * bp^2 (van der Pol): begrenzt die Selbstoszillation
            bool hpMode = false;
            double bpPrev[2] {};

            void set (Mode mode, double gIn, double kIn, double gainDb) noexcept
            {
                g = gIn;
                k = kIn;
                alpha = 0.0;
                hpMode = mode == Mode::hp;
                const double A = std::pow (10.0, gainDb / 40.0);
                m0 = m1 = m2 = 0.0;
                switch (mode)
                {
                    case Mode::lp:        m2 = 1.0; break;
                    case Mode::hp:        m0 = 1.0; m1 = -k; m2 = -1.0; break;
                    case Mode::bp:        m1 = std::abs (k); break;   // Spitze 0 dB (bei negativer Dämpfung Betrag)
                    case Mode::notch:     m0 = 1.0; m1 = -k; break;
                    case Mode::peak:      k = k / A; m0 = 1.0; m1 = k * (A * A - 1.0); break;
                    case Mode::lowShelf:  g /= std::sqrt (A); m0 = 1.0; m1 = k * (A - 1.0); m2 = A * A - 1.0; break;
                    case Mode::highShelf: g *= std::sqrt (A); m0 = A * A; m1 = k * (1.0 - A) * A; m2 = 1.0 - A * A; break;
                }
                a1 = 1.0 / (1.0 + g * (g + k));
                a2 = g * a1;
                a3 = g * a2;
            }

            double process (int ch, double v0, double limit, bool hard) noexcept
            {
                double& ic1 = s1[ch];
                double& ic2 = s2[ch];
                double b1 = a1, b2 = a2, b3 = a3, mm1 = m1;
                if (alpha > 0.0)
                {
                    // Dämpfung wächst mit der Amplitude (Wert des letzten Samples) -> Selbstoszillation pendelt sich ein
                    const double kEff = k + alpha * bpPrev[ch] * bpPrev[ch];
                    b1 = 1.0 / (1.0 + g * (g + kEff));
                    b2 = g * b1;
                    b3 = g * b2;
                    if (hpMode)
                        mm1 = -kEff;
                }
                const double v3 = v0 - ic2;
                const double v1 = b1 * ic1 + b2 * v3;
                const double v2 = ic2 + b2 * ic1 + b3 * v3;
                bpPrev[ch] = juce::jlimit (-10.0, 10.0, v1);
                ic1 = 2.0 * v1 - ic1;
                ic2 = 2.0 * v2 - ic2;
                if (limit > 0.0)
                {
                    ic1 = hard ? juce::jlimit (-limit, limit, ic1) : softSat (ic1, limit);
                    ic2 = hard ? juce::jlimit (-limit, limit, ic2) : softSat (ic2, limit);
                }
                if (std::abs (ic1) < 1.0e-20) ic1 = 0.0;
                if (std::abs (ic2) < 1.0e-20) ic2 = 0.0;
                return m0 * v0 + mm1 * v1 + m2 * v2;
            }

            /** t = tan (w T / 2) */
            std::complex<double> response (double t) const noexcept
            {
                const std::complex<double> s (0.0, t / g);
                const auto d = s * s + k * s + 1.0;
                return m0 + m1 * (s / d) + m2 * (1.0 / d);
            }
        };

        double processLadder (int ch, double x) noexcept
        {
            auto& st = ls[ch];
            const double G = ladderG;
            // Zustandsanteil am Ausgang der Leiter: y4 = G^4 u + S
            double S = 0.0;
            {
                double gpow = 1.0;
                for (int i = 3; i >= 0; --i)
                {
                    S += gpow * (1.0 - G) * st[i];
                    gpow *= G;
                }
            }
            const double G4 = G * G * G * G;
            const double uLinear = (ladderInComp * x - ladderK * S) / (1.0 + ladderK * G4);
            const double u = softSat (uLinear, 2.0);

            double y[5];
            y[0] = u;
            for (int i = 0; i < 4; ++i)
            {
                const double v = (y[i] - st[i]) * G;
                y[i + 1] = v + st[i];
                st[i] = y[i + 1] + v;
                if (std::abs (st[i]) < 1.0e-20)
                    st[i] = 0.0;
            }

            switch (config.type)
            {
                case lowpass:  return ladderStages == 2 ? y[2] : y[4];
                case highpass: return ladderStages == 2 ? y[0] - 2.0 * y[1] + y[2]
                                                        : y[0] - 4.0 * y[1] + 6.0 * y[2] - 4.0 * y[3] + y[4];
                default:       return ladderStages == 2 ? 2.0 * (y[1] - y[2])
                                                        : 4.0 * (y[2] - 2.0 * y[3] + y[4]);
            }
        }

        double processComb (int ch, double x, int style) noexcept
        {
            auto& buf = combBuffer[ch];
            const int len = (int) buf.size();
            // gelesen wird D Samples zurück (kubisch interpoliert, D >= 2)
            int& pos = combPos[ch];
            const double readPos = pos - combDelay;
            const double fl = std::floor (readPos);
            const double f = readPos - fl;
            int i1 = (int) fl;
            i1 = ((i1 % len) + len) % len;
            const int i0 = (i1 - 1 + len) % len, i2 = (i1 + 1) % len, i3 = (i1 + 2) % len;
            const double y0 = buf[(size_t) i0], y1 = buf[(size_t) i1], y2 = buf[(size_t) i2], y3 = buf[(size_t) i3];
            const double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            double delayed = ((c3 * f + c2) * f + c1) * f + y1;

            if (style != clean)
                delayed = style == ram ? juce::jlimit (-2.0, 2.0, delayed) : softSat (delayed, 3.0);

            double y = x + combFb * delayed;
            if (std::abs (y) < 1.0e-20)
                y = 0.0;
            buf[(size_t) pos] = (float) y;
            pos = (pos + 1) % len;
            return y * (1.0 - combFb);   // Spitzen auf 0 dB
        }

        Config config;
        double sampleRate = 48000.0;
        double inGain = 1.0, outGain = 1.0, cleanBlend = 0.0;

        Svf svf[numSlopes];
        int numSvf = 1;

        bool useLadder = false;
        double cutoffG = 1.0, ladderG = 0.0, ladderK = 0.0, ladderInComp = 1.0;
        int ladderStages = 4;
        double ls[2][4] {};

        std::vector<float> combBuffer[2];
        int combPos[2] {};
        double combDelay = 100.0, combFb = 0.0;

        double dcX[2] {}, dcY[2] {};
    };
}
