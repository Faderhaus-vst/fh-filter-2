#pragma once

// PB-Modulation: Parameter des Modulationssystems (Quellen + Zuweisungen).
// Erste Modulation der PB-Reihe. Bewusst ohne Bezug zu PB Filter 2 gebaut (Mod*.h/.cpp + ParamSpec.h), damit sie
// später ins PB Kit wandern und von den anderen "2"-Plugins benutzt werden kann.
//
// Quellen: 2 LFOs (frei oder zum Host-Tempo, eigene Form aus 8 Stufen), 1 Hüllkurve (vom Pegel oder im Takt
// ausgelöst), 1 Envelope-Follower, 1 XY-Pad (zwei Quellen X und Y).
// Zuweisungen: 16 Slots (Quelle, Ziel, Menge). Ziel ist jeder stufenlose Regler des Plugins plus die Regler
// der Quellen selbst (z.B. LFO-Rate vom XY-Pad).
//
// WICHTIG: Reihenfolge der Ziele und Quellen ist im gespeicherten Projekt als Index abgelegt -
// nach dem ersten Release nur noch hinten anhängen, nie umsortieren.

#include "ParamSpec.h"

namespace pbmod
{
    constexpr int numLfos = 2;
    constexpr int numSteps = 8;     // Stufen der eigenen LFO-Form
    constexpr int numSlots = 16;    // Zuweisungen

    /** Quellen-Nummern wie in der Auswahl der Slots (0 = keine). */
    enum Source { noSource = 0, lfo1, lfo2, envelope, follower, xyX, xyY, numSourceChoices };
    constexpr int numSources = numSourceChoices - 1;

    enum LfoShape { sine, triangle, rampUp, rampDown, square, random, custom, numShapes };

    inline const juce::StringArray& sourceNames()
    {
        static const juce::StringArray n { juce::String::fromUTF8 ("–"), "LFO 1", "LFO 2", "source.envelope",
                                           "Follower", "XY X", "XY Y" };
        return n;
    }

    inline const juce::StringArray& shapeNames()
    {
        static const juce::StringArray n { "choice.shape.sine", "choice.shape.triangle", "choice.shape.rampUp", "choice.shape.rampDown",
                                           "choice.shape.square", "choice.shape.random", "choice.shape.custom" };
        return n;
    }

    /** Notenwerte für Tempo-Sync und ihre Länge in Vierteln (4/4-Takt). */
    struct Note { const char* name; double beats; };
    inline const std::vector<Note>& notes()
    {
        static const std::vector<Note> n {
            { "choice.note.8bars", 32.0 }, { "choice.note.4bars", 16.0 }, { "choice.note.2bars", 8.0 }, { "choice.note.1bar", 4.0 },
            { "1/2", 2.0 }, { "1/2.", 3.0 }, { "1/2 T", 4.0 / 3.0 },
            { "1/4", 1.0 }, { "1/4.", 1.5 }, { "1/4 T", 2.0 / 3.0 },
            { "1/8", 0.5 }, { "1/8.", 0.75 }, { "1/8 T", 1.0 / 3.0 },
            { "1/16", 0.25 }, { "1/16.", 0.375 }, { "1/16 T", 1.0 / 6.0 },
            { "1/32", 0.125 } };
        return n;
    }
    constexpr int defaultNote = 7;   // 1/4

    inline juce::StringArray noteNames()
    {
        juce::StringArray s;
        for (auto& n : notes())
            s.add (n.name);
        return s;
    }

    /** Auslöser der Hüllkurve: Pegel des Eingangs oder im Takt (Viertel-Längen). */
    inline const juce::StringArray& triggerNames()
    {
        static const juce::StringArray n { "choice.trig.level", "1/16", "1/8", "1/4", "1/2", "choice.note.1bar" };
        return n;
    }
    inline double triggerBeats (int t) { static const double b[] = { 0.0, 0.25, 0.5, 1.0, 2.0, 4.0 }; return b[juce::jlimit (0, 5, t)]; }

    //--- IDs ---------------------------------------------------------------------------
    inline juce::String lfoId (int lfo, const char* what) { return "lfo" + juce::String (lfo + 1) + "_" + what; }
    inline juce::String stepId (int lfo, int step)       { return "lfo" + juce::String (lfo + 1) + "_step" + juce::String (step + 1); }
    inline juce::String slotId (int slot, const char* what) { return "mod" + juce::String (slot + 1) + "_" + what; }

    /** Regler der Quellen, die selbst Modulationsziel sein können (Reihenfolge = Ziel-Nummern nach denen des Plugins). */
    inline juce::StringArray ownTargetIds()
    {
        return { lfoId (0, "rate"), lfoId (0, "phase"), lfoId (0, "smooth"),
                 lfoId (1, "rate"), lfoId (1, "phase"), lfoId (1, "smooth"),
                 "env_thresh", "env_att", "env_hold", "env_rel",
                 "fol_att", "fol_rel", "fol_gain",
                 "xy_x", "xy_y" };
    }

    /** Alle Parameter des Modulationssystems. targetNames = Namen aller Ziele (Plugin + ownTargetIds), in Ziel-Reihenfolge. */
    inline pbspec::List specs (const juce::StringArray& targetNames)
    {
        using namespace pbspec;
        List l;
        for (int k = 0; k < numLfos; ++k)
        {
            l.push_back (choice (lfoId (k, "shape"), key ("param.lfo.shape", k + 1), shapeNames(), k == 0 ? sine : triangle));
            l.push_back (toggle (lfoId (k, "sync"), key ("param.lfo.sync", k + 1), true));
            l.push_back (hz (lfoId (k, "rate"), key ("param.lfo.rate", k + 1), 0.02f, 40.0f, 1.0f));
            l.push_back (choice (lfoId (k, "note"), key ("param.lfo.note", k + 1), noteNames(), k == 0 ? defaultNote : 3));
            auto phase = real (lfoId (k, "phase"), key ("param.lfo.phase", k + 1), 0.0f, 360.0f, 0.0f, juce::String::fromUTF8 ("°"), 0);
            l.push_back (phase);
            l.push_back (percent (lfoId (k, "smooth"), key ("param.lfo.smooth", k + 1), 0.0f));
            for (int s = 0; s < numSteps; ++s)
            {
                // Standardform: eine Treppe auf und ab
                static const float def[numSteps] = { -1.0f, -0.4f, 0.2f, 0.8f, 1.0f, 0.4f, -0.2f, -0.7f };
                l.push_back (bipolar (stepId (k, s), key ("param.lfo.step", k + 1, s + 1), def[s]));
            }
        }

        l.push_back (choice ("env_trig", key ("param.env.trig"), triggerNames(), 0));
        l.push_back (db ("env_thresh", key ("param.env.thresh"), -60.0f, 0.0f, -24.0f));
        l.push_back (ms ("env_att", key ("param.env.att"), 0.5f, 2000.0f, 5.0f));
        l.push_back (ms ("env_hold", key ("param.env.hold"), 0.5f, 2000.0f, 20.0f));
        l.push_back (ms ("env_rel", key ("param.env.rel"), 5.0f, 5000.0f, 250.0f));

        l.push_back (ms ("fol_att", key ("param.fol.att"), 0.5f, 500.0f, 10.0f));
        l.push_back (ms ("fol_rel", key ("param.fol.rel"), 5.0f, 2000.0f, 150.0f));
        l.push_back (db ("fol_gain", key ("param.fol.gain"), -24.0f, 24.0f, 0.0f));

        l.push_back (bipolar ("xy_x", key ("param.xy.x"), 0.0f));
        l.push_back (bipolar ("xy_y", key ("param.xy.y"), 0.0f));

        juce::StringArray targets { juce::String::fromUTF8 ("–") };
        targets.addArray (targetNames);
        for (int s = 0; s < numSlots; ++s)
        {
            l.push_back (choice (slotId (s, "src"), key ("param.mod.src", s + 1), sourceNames(), 0));
            l.push_back (choice (slotId (s, "dst"), key ("param.mod.dst", s + 1), targets, 0));
            l.push_back (bipolar (slotId (s, "amt"), key ("param.mod.amt", s + 1), 0.25f));
        }
        return l;
    }

    /** Anzeigenamen der eigenen Ziele (ownTargetIds). */
    inline juce::StringArray ownTargetNames()
    {
        const auto l = specs ({});
        juce::StringArray names;
        for (auto& id : ownTargetIds())
            for (auto& s : l)
                if (s.id == id)
                    names.add (s.name);
        return names;
    }

    /** Ziel-Namen in Ziel-Reihenfolge: erst die des Plugins, dann die der Quellen. */
    inline juce::StringArray allTargetNames (const juce::StringArray& pluginTargetNames)
    {
        auto n = pluginTargetNames;
        n.addArray (ownTargetNames());
        return n;
    }

    /** Bipolare Quellen schwingen um 0 (-1..1), unipolare (Hüllkurve, Follower) gehen 0..1. */
    inline bool isBipolar (int source) { return source != envelope && source != follower; }
}
