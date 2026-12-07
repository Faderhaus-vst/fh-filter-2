#include "ModEngine.h"

namespace pbmod
{
    namespace
    {
        int find (const pbspec::List& all, const juce::String& id)
        {
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].id == id)
                    return (int) i;
            jassertfalse;   // Modulations-Parameter fehlen in der Liste
            return -1;
        }

        double frac (double x) noexcept { return x - std::floor (x); }
    }

    void Engine::setup (const pbspec::List& all, const pbspec::Raw& raw, const std::vector<int>& pluginTargets)
    {
        rawValues = &raw;
        targets.clear();

        auto addTarget = [&] (int index)
        {
            Target t;
            t.param = index;
            t.range = all[(size_t) index].range;
            targets.push_back (t);
            return (int) targets.size() - 1;
        };

        for (int index : pluginTargets)
            addTarget (index);

        std::vector<int> own;
        for (auto& id : ownTargetIds())
            own.push_back (addTarget (find (all, id)));
        jassert ((int) targets.size() <= maxTargets);

        int o = 0;
        for (int k = 0; k < numLfos; ++k)
        {
            auto& l = lfos[(size_t) k];
            l.pShape = find (all, lfoId (k, "shape"));
            l.pSync = find (all, lfoId (k, "sync"));
            l.pNote = find (all, lfoId (k, "note"));
            l.pSteps = find (all, stepId (k, 0));
            l.tRate = own[(size_t) o++];
            l.tPhase = own[(size_t) o++];
            l.tSmooth = own[(size_t) o++];
        }
        tEnvThresh = own[(size_t) o++];
        tEnvAtt = own[(size_t) o++];
        tEnvHold = own[(size_t) o++];
        tEnvRel = own[(size_t) o++];
        tFolAtt = own[(size_t) o++];
        tFolRel = own[(size_t) o++];
        tFolGain = own[(size_t) o++];
        tX = own[(size_t) o++];
        tY = own[(size_t) o++];
        pEnvTrig = find (all, "env_trig");

        for (int s = 0; s < numSlots; ++s)
            slots[(size_t) s] = { find (all, slotId (s, "src")), find (all, slotId (s, "dst")), find (all, slotId (s, "amt")) };

        fresh = true;
    }

    void Engine::prepare (double sr)
    {
        sampleRate = sr;
        reset();
    }

    void Engine::reset()
    {
        for (auto& l : lfos)
        {
            l.phase = 0.0;
            l.out = 0.0f;
            l.randomNow = 0.0f;
        }
        sources.fill (0.0f);
        envStage = 0;
        envPos = 0.0;
        envOut = envStart = envDetect = 0.0f;
        envArmed = true;
        freeBeats = 0.0;
        lastBeatIndex = -1.0;
        followerEnv = 0.0f;
        fresh = true;
    }

    int Engine::targetOfParam (int paramIndex) const noexcept
    {
        for (size_t t = 0; t < targets.size(); ++t)
            if (targets[t].param == paramIndex)
                return (int) t;
        return -1;
    }

    float Engine::shapeValue (int shape, double p, const float* steps, float randomValue) noexcept
    {
        p = frac (p);
        switch (shape)
        {
            case sine:     return (float) std::sin (juce::MathConstants<double>::twoPi * p);
            case triangle: return (float) (p < 0.25 ? 4.0 * p : p < 0.75 ? 2.0 - 4.0 * p : 4.0 * p - 4.0);
            case rampUp:   return (float) (2.0 * p - 1.0);
            case rampDown: return (float) (1.0 - 2.0 * p);
            case square:   return p < 0.5 ? 1.0f : -1.0f;
            case random:   return randomValue;
            case custom:   return steps != nullptr ? steps[juce::jlimit (0, numSteps - 1, (int) (p * numSteps))] : 0.0f;
            default:       return 0.0f;
        }
    }

    void Engine::runLfo (int k, int n, const HostInfo& host)
    {
        auto& l = lfos[(size_t) k];
        const int shape = juce::jlimit (0, numShapes - 1, choiceOf (l.pShape));
        const bool sync = raw (l.pSync) > 0.5f;
        const double offset = targetValue (l.tPhase) / 360.0;

        double hz = targetValue (l.tRate);
        double cycleBeats = 0.0;
        if (sync)
        {
            cycleBeats = notes()[(size_t) juce::jlimit (0, (int) notes().size() - 1, choiceOf (l.pNote))].beats;
            hz = juce::jmax (1.0, host.bpm) / 60.0 / cycleBeats;
        }

        const double before = l.phase;
        if (sync && host.playing && host.hasPpq)
        {
            // im Takt: Phase folgt der Song-Position (bleibt beim Springen/Loopen synchron)
            const double ppqEnd = host.ppq + n * host.bpm / 60.0 / sampleRate;
            l.phase = ppqEnd / cycleBeats;
        }
        else
        {
            l.phase += hz * n / sampleRate;
        }

        if (std::floor (l.phase) != std::floor (before))
            l.randomNow = rng.nextFloat() * 2.0f - 1.0f;   // neuer Zufallswert je Durchlauf
        if (l.phase > 1.0e6)
            l.phase = frac (l.phase);

        float steps[numSteps];
        for (int s = 0; s < numSteps; ++s)
            steps[s] = raw (l.pSteps + s);

        const float target = shapeValue (shape, l.phase + offset, steps, l.randomNow);

        // Glätten: Zeitkonstante bis zu einem Viertel des Durchlaufs (macht aus Treppen und Rechteck weiche Formen)
        // mindestens 2 ms, damit Rechteck und Stufen nicht knacken
        const double tau = juce::jmax (0.002, targetValue (l.tSmooth) * 0.25 / juce::jmax (0.01, hz));
        if (fresh)
            l.out = target;
        else
            l.out += (target - l.out) * (float) (1.0 - std::exp (-n / (tau * sampleRate)));

        sources[(size_t) (k == 0 ? lfo1 : lfo2) - 1] = l.out;
        uiLfoPhase[(size_t) k].store ((float) frac (l.phase + offset), std::memory_order_relaxed);
    }

    void Engine::runEnvelopeAndFollower (int n, const float* const* input, int numChannels, const HostInfo& host)
    {
        const int trigger = juce::jlimit (0, triggerNames().size() - 1, choiceOf (pEnvTrig));
        const float threshold = juce::Decibels::decibelsToGain (targetValue (tEnvThresh));
        const float rearm = threshold * 0.5f;   // 6 dB darunter wieder scharf
        const double att = juce::jmax (1.0, targetValue (tEnvAtt) * 0.001 * sampleRate);
        const double hold = juce::jmax (1.0, targetValue (tEnvHold) * 0.001 * sampleRate);
        const double rel = juce::jmax (1.0, targetValue (tEnvRel) * 0.001 * sampleRate);
        const float detectRelease = (float) std::exp (-1.0 / (0.03 * sampleRate));

        const float folAtt = (float) (1.0 - std::exp (-1.0 / juce::jmax (1.0, targetValue (tFolAtt) * 0.001 * sampleRate)));
        const float folRel = (float) (1.0 - std::exp (-1.0 / juce::jmax (1.0, targetValue (tFolRel) * 0.001 * sampleRate)));

        const double beatsPerSample = juce::jmax (1.0, host.bpm) / 60.0 / sampleRate;
        const double beats = triggerBeats (trigger);

        for (int i = 0; i < n; ++i)
        {
            float x = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
                x = juce::jmax (x, std::abs (input[ch][i]));

            // Follower
            followerEnv += (x - followerEnv) * (x > followerEnv ? folAtt : folRel);

            // Auslöser
            bool fire = false;
            if (trigger == 0)
            {
                envDetect = juce::jmax (x, envDetect * detectRelease);
                if (envArmed && envDetect >= threshold)
                {
                    fire = true;
                    envArmed = false;
                }
                else if (! envArmed && envDetect < rearm)
                {
                    envArmed = true;
                }
            }
            else
            {
                double pos;
                if (host.playing && host.hasPpq)
                    pos = host.ppq + i * beatsPerSample;
                else
                    pos = (freeBeats += beatsPerSample);
                const double index = std::floor (pos / beats + 1.0e-9);
                if (index != lastBeatIndex)
                {
                    fire = lastBeatIndex >= 0.0 || pos / beats - index < 0.01;   // nicht mitten im Schlag starten
                    lastBeatIndex = index;
                }
            }

            if (fire)
            {
                envStage = 1;
                envPos = 0.0;
                envStart = envOut;
                uiEnvTriggered.store (true, std::memory_order_relaxed);
            }

            switch (envStage)
            {
                case 1:
                    envOut = envStart + (1.0f - envStart) * (float) (envPos / att);
                    if (++envPos >= att) { envStage = 2; envPos = 0.0; envOut = 1.0f; }
                    break;
                case 2:
                    envOut = 1.0f;
                    if (++envPos >= hold) { envStage = 3; envPos = 0.0; envStart = 1.0f; }
                    break;
                case 3:
                {
                    const float t = 1.0f - (float) (envPos / rel);
                    envOut = envStart * t * t;
                    if (++envPos >= rel) { envStage = 0; envOut = 0.0f; }
                    break;
                }
                default:
                    envOut = 0.0f;
                    break;
            }
        }

        sources[envelope - 1] = envOut;
        const float folDb = juce::Decibels::gainToDecibels (followerEnv, -100.0f) + targetValue (tFolGain);
        sources[follower - 1] = juce::jlimit (0.0f, 1.0f, (folDb + 60.0f) / 60.0f);
    }

    void Engine::advance (int n, const float* const* input, int numChannels, const HostInfo& host)
    {
        jassert (rawValues != nullptr);
        if (n <= 0)
            return;

        if (fresh)
        {
            for (auto& t : targets)
            {
                t.base = t.valueOf (raw (t.param));
                t.mod = 0.0f;
                t.value = t.prevValue = t.range.convertFrom0to1 (t.base);
            }
        }

        for (auto& t : targets)
            t.prevValue = t.value;

        // Quellen (lesen die Ziele des letzten Teilblocks - Modulation der Quellen wirkt einen Teilblock später)
        for (int k = 0; k < numLfos; ++k)
            runLfo (k, n, host);
        runEnvelopeAndFollower (n, input, numChannels, host);
        sources[xyX - 1] = targetValue (tX);
        sources[xyY - 1] = targetValue (tY);

        // Zuweisungen
        for (auto& t : targets)
            t.mod = 0.0f;
        for (auto& s : slots)
        {
            const int src = choiceOf (s.src), dst = choiceOf (s.dst);
            if (src <= 0 || src > numSources || dst <= 0 || dst > (int) targets.size())
                continue;
            targets[(size_t) dst - 1].mod += raw (s.amt) * sources[(size_t) src - 1];
        }

        // Basis glätten (20 ms), Modulation addieren, begrenzen
        const float coef = fresh ? 1.0f : (float) (1.0 - std::exp (-n / (0.02 * sampleRate)));
        for (size_t i = 0; i < targets.size(); ++i)
        {
            auto& t = targets[i];
            t.base += (t.valueOf (raw (t.param)) - t.base) * coef;
            const float norm = juce::jlimit (0.0f, 1.0f, t.base + t.mod);
            t.value = t.range.convertFrom0to1 (norm);
            if (fresh)
                t.prevValue = t.value;
            uiNorm[i].store (norm, std::memory_order_relaxed);
        }

        for (int s = 0; s < numSources; ++s)
            uiSource[(size_t) s].store (sources[(size_t) s], std::memory_order_relaxed);

        fresh = false;
    }
}
