#pragma once

// Parameter von PB Filter 2: 4 Filter + Routing/Mix/Ausgang, danach die der Modulation (ModParams.h).
// Reihenfolge der Liste = Index in pbspec::Raw. IDs nie ändern (gespeicherte Projekte).

#include "ParamSpec.h"
#include "ModParams.h"
#include "FilterUnit.h"

namespace f2
{
    constexpr int maxFilters = 4;

    enum Field { fUsed, fOn, fType, fStyle, fSlope, fFreq, fReso, fDrive, fGain, fPan, fLevel, numFields };
    enum Global { gRouting = maxFilters * numFields, gMix, gOutput, numPluginParams };
    enum Routing { serial, parallel, leftRight, midSide, numRoutings };

    inline int index (int filter, Field f) { return filter * numFields + f; }

    inline juce::String id (int filter, const char* what) { return "f" + juce::String (filter + 1) + "_" + what; }

    inline const juce::StringArray& typeNames()
    {
        static const juce::StringArray n { "choice.type.lowpass", "choice.type.highpass", "Bandpass", "Notch", "Peak", "Low Shelf", "High Shelf",
                                         "choice.type.comb" };
        return n;
    }

    inline const juce::StringArray& styleNames()
    {
        static const juce::StringArray n { "Clean", "Smooth", "Ladder", "Ram" };
        return n;
    }

    inline const juce::StringArray& slopeNames()
    {
        static const juce::StringArray n { "choice.slope.12", "choice.slope.24", "choice.slope.36", "choice.slope.48" };
        return n;
    }

    inline const juce::StringArray& routingNames()
    {
        static const juce::StringArray n { "choice.routing.serial", "Parallel", "Stereo L/R", "choice.routing.midSide" };
        return n;
    }

    inline pbspec::List pluginSpecs()
    {
        using namespace pbspec;
        List l;
        static const float defHz[maxFilters] = { 20000.0f, 120.0f, 1000.0f, 5000.0f };
        static const int defType[maxFilters] = { lowpass, highpass, peak, bandpass };
        for (int f = 0; f < maxFilters; ++f)
        {
            l.push_back (toggle (id (f, "used"), key ("param.filter.used", f + 1), f == 0));
            l.push_back (toggle (id (f, "on"), key ("param.filter.on", f + 1), true));
            l.push_back (choice (id (f, "type"), key ("param.filter.type", f + 1), typeNames(), defType[f]));
            l.push_back (choice (id (f, "style"), key ("param.filter.style", f + 1), styleNames(), clean));
            l.push_back (choice (id (f, "slope"), key ("param.filter.slope", f + 1), slopeNames(), 0));
            l.push_back (hz (id (f, "freq"), key ("param.filter.freq", f + 1), (float) minHz, (float) maxHz, defHz[f]));
            l.push_back (percent (id (f, "reso"), key ("param.filter.reso", f + 1), 0.0f));
            l.push_back (real (id (f, "drive"), key ("param.filter.drive", f + 1), 0.0f, 24.0f, 0.0f, "dB", 1));
            l.push_back (db (id (f, "gain"), key ("param.filter.gain", f + 1), -24.0f, 24.0f, 0.0f));
            l.push_back (pan (id (f, "pan"), key ("param.filter.pan", f + 1)));
            l.push_back (db (id (f, "level"), key ("param.filter.level", f + 1), -24.0f, 12.0f, 0.0f));
        }
        l.push_back (choice ("routing", key ("param.routing"), routingNames(), serial));
        l.push_back (percent ("mix", key ("param.mix"), 1.0f));
        l.push_back (db ("output", key ("param.output"), -24.0f, 24.0f, 0.0f));
        jassert ((int) l.size() == numPluginParams);
        return l;
    }

    /** Modulierbare Regler des Plugins (Index in der Liste), Reihenfolge = Ziel-Nummer. */
    inline std::vector<int> pluginTargets()
    {
        std::vector<int> t;
        for (int f = 0; f < maxFilters; ++f)
            for (auto field : { fFreq, fReso, fDrive, fGain, fPan, fLevel })
                t.push_back (index (f, field));
        t.push_back (gMix);
        t.push_back (gOutput);
        return t;
    }

    inline juce::StringArray pluginTargetNames()
    {
        const auto l = pluginSpecs();
        juce::StringArray n;
        for (int i : pluginTargets())
            n.add (l[(size_t) i].name);
        return n;
    }

    /** Alle Parameter: Plugin, dann Modulation. */
    inline pbspec::List allSpecs()
    {
        auto l = pluginSpecs();
        auto m = pbmod::specs (pbmod::allTargetNames (pluginTargetNames()));
        l.insert (l.end(), m.begin(), m.end());
        return l;
    }
}
