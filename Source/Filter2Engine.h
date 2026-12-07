#pragma once

// PB Filter 2 ohne JUCE-Processor: Modulation + Filterteil, gesteuert über die Rohwerte aller Parameter.
// Das Plugin und der Messtest benutzen genau diese Klasse.

#include "Filter2Dsp.h"
#include "ModEngine.h"

class Filter2Engine
{
public:
    static constexpr int subBlock = 16;   // Steuerrate der Modulation (Samples)

    /** specs = f2::allSpecs(), raw in derselben Reihenfolge. Beide müssen länger leben als die Engine. */
    Filter2Engine (const pbspec::List& specs, const pbspec::Raw& raw);

    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    /** host: Stand am Anfang des Blocks. */
    void process (juce::AudioBuffer<float>&, const pbmod::HostInfo& host);

    /** Einstellungen aus den aktuellen (modulierten) Werten - auch für die Anzeige. */
    Filter2Dsp::Settings currentSettings() const { return settings (false); }

    /** Einstellungen nur aus den Reglern (ohne Modulation). */
    static Filter2Dsp::Settings baseSettings (const pbspec::List& specs, const pbspec::Raw& raw);

    pbmod::Engine mod;

    /** Ziel-Nummer des Feldes eines Filters bzw. von Mix (field = -1) / Ausgang (field = -2). */
    static int targetOf (int filter, f2::Field field);

private:
    Filter2Dsp::Settings settings (bool previous) const;
    float raw (int i) const noexcept { return raw_[(size_t) i]->load (std::memory_order_relaxed); }

    const pbspec::List& specs;
    const pbspec::Raw& raw_;
    Filter2Dsp dsp;
    double sampleRate = 48000.0;
};
