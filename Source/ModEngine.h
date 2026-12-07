#pragma once

// PB-Modulation: rechnet die Quellen und legt die Zuweisungen auf die Parameter.
// Ohne JUCE-Processor (nur Rohwerte + Bereiche), damit der Messtest dieselbe Rechnung prüft wie das Plugin.
//
// Ablauf je Teilblock (z.B. 32 Samples):
//   engine.advance (n, input, channels, host);   // Quellen weiterrechnen, Ziele neu bestimmen
//   engine.previous (t) / engine.value (t)       // Zielwert am Anfang / Ende des Teilblocks -> im DSP interpolieren
// Basiswerte (der Regler selbst) werden im normierten Bereich geglättet (20 ms), die Modulation kommt dazu und
// wird auf den Reglerbereich begrenzt. Frequenzen sind logarithmisch normiert -> Modulation in Oktaven.

#include <juce_audio_basics/juce_audio_basics.h>
#include "ModParams.h"

namespace pbmod
{
    struct HostInfo
    {
        double bpm = 120.0;
        bool playing = false;
        bool hasPpq = false;
        double ppq = 0.0;   // Position in Vierteln am Anfang des Teilblocks
    };

    class Engine
    {
    public:
        static constexpr int maxTargets = 96;

        /** all: alle Parameter des Plugins (inkl. specs() von oben), raw: ihre Werte in derselben Reihenfolge,
            pluginTargets: Indizes (in all/raw) der Plugin-Regler, die Ziel sein dürfen - Reihenfolge = Ziel-Nummern. */
        void setup (const pbspec::List& all, const pbspec::Raw& raw, const std::vector<int>& pluginTargets);

        void prepare (double sampleRate);
        void reset();

        void advance (int numSamples, const float* const* input, int numChannels, const HostInfo&);

        int numTargets() const noexcept { return (int) targets.size(); }
        float value (int target) const noexcept    { return targets[(size_t) target].value; }
        float previous (int target) const noexcept { return targets[(size_t) target].prevValue; }

        /** Ziel-Nummer (0-basiert) eines Parameter-Index, -1 wenn er kein Ziel ist. */
        int targetOfParam (int paramIndex) const noexcept;

        float sourceValue (int source) const noexcept { return sources[(size_t) juce::jlimit (1, numSources, source) - 1]; }

        /** Wert einer LFO-Form bei Phase 0..1 (auch für die Anzeige). steps: numSteps Werte -1..1. */
        static float shapeValue (int shape, double phase, const float* steps, float randomValue) noexcept;

        //--- für die Anzeige (Message-Thread liest) ------------------------------------
        std::array<std::atomic<float>, maxTargets> uiNorm {};          // modulierter Wert, normiert
        std::array<std::atomic<float>, numSources> uiSource {};
        std::array<std::atomic<float>, numLfos> uiLfoPhase {};
        std::atomic<bool> uiEnvTriggered { false };

    private:
        struct Target
        {
            int param = -1;
            juce::NormalisableRange<float> range;
            float base = 0.0f;       // geglätteter Normwert des Reglers
            float mod = 0.0f;        // Summe der Modulation (normiert)
            float value = 0.0f, prevValue = 0.0f;
            float valueOf (float raw) const { return range.convertTo0to1 (range.snapToLegalValue (raw)); }
        };

        struct Lfo
        {
            double phase = 0.0;
            float randomNow = 0.0f, out = 0.0f;
            int pShape = -1, pSync = -1, pNote = -1, pSteps = -1, tRate = -1, tPhase = -1, tSmooth = -1;
        };

        float raw (int index) const noexcept { return (*rawValues)[(size_t) index]->load (std::memory_order_relaxed); }
        int choiceOf (int index) const noexcept { return juce::roundToInt (raw (index)); }
        float targetValue (int t) const noexcept { return t >= 0 ? targets[(size_t) t].value : 0.0f; }
        void runLfo (int k, int n, const HostInfo&);
        void runEnvelopeAndFollower (int n, const float* const* input, int numChannels, const HostInfo&);

        const pbspec::Raw* rawValues = nullptr;
        std::vector<Target> targets;
        std::array<Lfo, numLfos> lfos;
        std::array<float, numSources> sources {};
        struct Slot { int src = -1, dst = -1, amt = -1; };
        std::array<Slot, numSlots> slots;

        int pEnvTrig = -1, tEnvThresh = -1, tEnvAtt = -1, tEnvHold = -1, tEnvRel = -1;
        int tFolAtt = -1, tFolRel = -1, tFolGain = -1, tX = -1, tY = -1;

        double sampleRate = 48000.0;
        bool fresh = true;
        juce::Random rng { 0x5eed };

        // Hüllkurve: Stufe 0 = Ruhe, 1 = Attack, 2 = Halten, 3 = Release
        int envStage = 0;
        double envPos = 0.0;      // Fortschritt in der Stufe (Samples)
        float envOut = 0.0f, envStart = 0.0f, envDetect = 0.0f;
        bool envArmed = true;
        double freeBeats = 0.0;   // eigener Taktzähler, wenn der Host steht
        double lastBeatIndex = -1.0;

        float followerEnv = 0.0f;
    };
}
