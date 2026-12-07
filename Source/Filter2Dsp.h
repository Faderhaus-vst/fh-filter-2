#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "FilterUnit.h"
#include "Filter2Params.h"

/** Filterteil von PB Filter 2: bis zu 4 Filter, Routing seriell / parallel / Stereo L/R / Mitte/Seite, Mix, Ausgang.
    Latenz 0. Stufenlose Werte kommen je Teilblock als Anfangs- und Endwert (from/to) und werden dazwischen
    interpoliert (Koeffizienten alle 4 Samples). Typ/Stil/Steilheit wechseln mit 30 ms Überblendung, Filter an/aus
    mit 20 ms Rampe, Routing-Wechsel blendet kurz (8 ms) über das trockene Signal.
    L/R und M/S: Filter 1 und 3 bearbeiten Links bzw. Mitte, Filter 2 und 4 Rechts bzw. Seite (je seriell).
    Mono: L/R und M/S wirken wie seriell. Schutzbegrenzung am Ausgang ab +6 dBFS weich, höchstens +12 dBFS. */
class Filter2Dsp
{
public:
    struct FilterSettings
    {
        bool active = false;   // benutzt und an
        int type = f2::lowpass, style = f2::clean, slope = 0;
        float hz = 1000.0f, reso = 0.0f, driveDb = 0.0f, gainDb = 0.0f, pan = 0.0f, levelDb = 0.0f;

        bool sameContinuous (const FilterSettings& o) const noexcept
        {
            return hz == o.hz && reso == o.reso && driveDb == o.driveDb && gainDb == o.gainDb && pan == o.pan && levelDb == o.levelDb;
        }
    };

    struct Settings
    {
        std::array<FilterSettings, f2::maxFilters> f;
        int routing = f2::serial;
        float mix = 1.0f, outputDb = 0.0f;
    };

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** Bearbeitet [start, start + n) an Ort und Stelle (1 oder 2 Kanäle). */
    void process (juce::AudioBuffer<float>&, int start, int n, const Settings& from, const Settings& to);

    /** Kleinsignal-Frequenzgang eines Filters inkl. Pegel (ohne Pan). */
    static std::complex<double> response (const FilterSettings&, double hz, double sampleRate);

    /** Gesamtgang für Kanal A (L/Mitte bzw. Stereo) oder B (R/Seite), ohne Mix/Ausgang - Anzeige und Test. */
    static std::complex<double> totalResponse (const Settings&, double hz, double sampleRate, bool channelB = false);

    static float safetyClip (float x) noexcept
    {
        const float a = std::abs (x);
        if (a <= 2.0f)
            return x;
        return std::copysign (2.0f + 2.0f * (float) f2::softSat ((a - 2.0f) / 2.0f, 1.0), x);
    }

private:
    struct Slot
    {
        f2::Unit units[2];
        int active = 0;
        bool fading = false;
        float fade = 0.0f, enable = 0.0f;
        float level = 1.0f, panL = 1.0f, panR = 1.0f;
        FilterSettings applied;
        bool dirty = true;   // Koeffizienten neu setzen, auch wenn die Werte gleich sind

        float run (int ch, float x) noexcept
        {
            float y = units[active].process (ch, x);
            if (fading)
                y += fade * (units[1 - active].process (ch, x) - y);
            return y * level;
        }
    };

    void applyContinuous (Slot&, const FilterSettings&) noexcept;
    static FilterSettings lerp (const FilterSettings& a, const FilterSettings& b, float t) noexcept;

    double sampleRate = 48000.0;
    std::array<Slot, f2::maxFilters> slots;
    int routing = f2::serial;
    float routeGain = 1.0f, parallelDry = 1.0f;
    float fadeStep = 0.001f, enableStep = 0.001f, routeStep = 0.01f;
};
