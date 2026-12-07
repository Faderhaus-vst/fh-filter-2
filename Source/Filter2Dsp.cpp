#include "Filter2Dsp.h"

namespace
{
    bool sameConfig (const f2::Unit::Config& a, const f2::Unit::Config& b) noexcept
    {
        return a.type == b.type && a.style == b.style && a.slope == b.slope;
    }

    f2::Unit::Config configOf (const Filter2Dsp::FilterSettings& s) noexcept
    {
        return { juce::jlimit (0, f2::numTypes - 1, s.type), juce::jlimit (0, f2::numStyles - 1, s.style),
                 juce::jlimit (0, f2::numSlopes - 1, s.slope) };
    }
}

void Filter2Dsp::prepare (double sr, int, int)
{
    sampleRate = sr;
    fadeStep = (float) (1.0 / (0.03 * sr));
    enableStep = (float) (1.0 / (0.02 * sr));
    routeStep = (float) (1.0 / (0.008 * sr));
    for (auto& s : slots)
        for (auto& u : s.units)
            u.prepare (sr);
    reset();
}

void Filter2Dsp::reset()
{
    for (auto& s : slots)
    {
        for (auto& u : s.units)
            u.reset();
        s.fading = false;
        s.fade = 0.0f;
        s.enable = 0.0f;
    }
    routeGain = 1.0f;
    parallelDry = 1.0f;
}

Filter2Dsp::FilterSettings Filter2Dsp::lerp (const FilterSettings& a, const FilterSettings& b, float t) noexcept
{
    if (a.sameContinuous (b))
        return b;
    FilterSettings r = b;
    const auto mix = [t] (float x, float y) { return x + t * (y - x); };
    r.hz = std::exp (mix (std::log (juce::jmax (1.0f, a.hz)), std::log (juce::jmax (1.0f, b.hz))));   // in Oktaven
    r.reso = mix (a.reso, b.reso);
    r.driveDb = mix (a.driveDb, b.driveDb);
    r.gainDb = mix (a.gainDb, b.gainDb);
    r.pan = mix (a.pan, b.pan);
    r.levelDb = mix (a.levelDb, b.levelDb);
    return r;
}

void Filter2Dsp::applyContinuous (Slot& s, const FilterSettings& v) noexcept
{
    s.units[s.active].set (v.hz, v.reso, v.driveDb, v.gainDb);
    if (s.fading)
        s.units[1 - s.active].set (v.hz, v.reso, v.driveDb, v.gainDb);
    s.level = juce::Decibels::decibelsToGain (v.levelDb, -100.0f);
    const float pan = juce::jlimit (-1.0f, 1.0f, v.pan);
    s.panL = pan > 0.0f ? 1.0f - pan : 1.0f;   // Balance: Mitte = beide 0 dB
    s.panR = pan < 0.0f ? 1.0f + pan : 1.0f;
}

void Filter2Dsp::process (juce::AudioBuffer<float>& buffer, int start, int n, const Settings& from, const Settings& to)
{
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numChannels == 0 || n <= 0)
        return;

    float* L = buffer.getWritePointer (0, start);
    float* R = numChannels > 1 ? buffer.getWritePointer (1, start) : nullptr;

    bool anyTarget = false;
    for (auto& f : to.f)
        anyTarget = anyTarget || f.active;

    float outFrom = juce::Decibels::decibelsToGain (from.outputDb), outTo = juce::Decibels::decibelsToGain (to.outputDb);

    for (int i = 0; i < n; ++i)
    {
        // Steuerwerte alle 4 Samples (Mitte des Abschnitts) neu
        if ((i & 3) == 0)
        {
            const float t = juce::jmin (1.0f, (float) (i + 2) / (float) n);
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                auto& s = slots[(size_t) f];
                const auto& target = to.f[(size_t) f];
                if (s.enable <= 0.0f && ! target.active)
                    continue;

                const auto cfg = configOf (target);
                if (s.enable <= 0.0f)
                {
                    // frisch eingeschaltet: ohne Überblendung mit leeren Zuständen anfangen
                    s.fading = false;
                    s.fade = 0.0f;
                    s.units[s.active].reset();
                    s.units[s.active].configure (cfg);
                    s.dirty = true;
                }
                else if (! s.fading && ! sameConfig (cfg, s.units[s.active].getConfig()))
                {
                    auto& next = s.units[1 - s.active];
                    next.configure (cfg);
                    next.reset();
                    s.fading = true;
                    s.fade = 0.0f;
                    s.dirty = true;
                }

                const auto v = lerp (from.f[(size_t) f], target, t);
                if (s.dirty || ! v.sameContinuous (s.applied))
                {
                    applyContinuous (s, v);
                    s.applied = v;
                    s.dirty = false;
                }
            }
        }

        const float dryL = L[i], dryR = R != nullptr ? R[i] : 0.0f;
        float a = dryL, b = dryR;

        const int mode = R == nullptr && routing >= f2::leftRight ? f2::serial : routing;

        if (mode == f2::serial)
        {
            for (auto& s : slots)
            {
                if (s.enable <= 0.0f)
                    continue;
                a += s.enable * (s.run (0, a) * (R != nullptr ? s.panL : 1.0f) - a);
                if (R != nullptr)
                    b += s.enable * (s.run (1, b) * s.panR - b);
            }
        }
        else if (mode == f2::parallel)
        {
            float accA = parallelDry * dryL, accB = parallelDry * dryR;
            for (auto& s : slots)
            {
                if (s.enable <= 0.0f)
                    continue;
                accA += s.enable * s.run (0, dryL) * (R != nullptr ? s.panL : 1.0f);
                if (R != nullptr)
                    accB += s.enable * s.run (1, dryR) * s.panR;
            }
            a = accA;
            b = accB;
        }
        else
        {
            if (mode == f2::midSide)
            {
                a = 0.5f * (dryL + dryR);
                b = 0.5f * (dryL - dryR);
            }
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                auto& s = slots[(size_t) f];
                if (s.enable <= 0.0f)
                    continue;
                if ((f & 1) == 0)
                    a += s.enable * (s.run (0, a) - a);
                else
                    b += s.enable * (s.run (1, b) - b);
            }
            if (mode == f2::midSide)
            {
                const float m = a, sd = b;
                a = m + sd;
                b = m - sd;
            }
        }

        // Mix (inkl. kurzer Blende beim Routing-Wechsel) und Ausgang
        const float tt = (float) (i + 1) / (float) n;
        const float wet = (from.mix + tt * (to.mix - from.mix)) * routeGain;
        const float out = outFrom + tt * (outTo - outFrom);
        L[i] = safetyClip ((dryL + wet * (a - dryL)) * out);
        if (R != nullptr)
            R[i] = safetyClip ((dryR + wet * (b - dryR)) * out);

        // Rampen
        for (int f = 0; f < f2::maxFilters; ++f)
        {
            auto& s = slots[(size_t) f];
            const bool on = to.f[(size_t) f].active;
            if (on)
                s.enable = juce::jmin (1.0f, s.enable + enableStep);
            else if (s.enable > 0.0f)
            {
                s.enable = juce::jmax (0.0f, s.enable - enableStep);
                if (s.enable <= 0.0f)
                    for (auto& u : s.units)
                        u.reset();
            }

            if (s.fading)
            {
                s.fade += fadeStep;
                if (s.fade >= 1.0f)
                {
                    s.units[s.active].reset();
                    s.active = 1 - s.active;
                    s.fading = false;
                    s.fade = 0.0f;
                }
            }
        }

        parallelDry = anyTarget ? juce::jmax (0.0f, parallelDry - enableStep) : juce::jmin (1.0f, parallelDry + enableStep);

        if (to.routing != routing)
        {
            routeGain -= routeStep;
            if (routeGain <= 0.0f)
            {
                routeGain = 0.0f;
                routing = juce::jlimit (0, f2::numRoutings - 1, to.routing);
            }
        }
        else
        {
            routeGain = juce::jmin (1.0f, routeGain + routeStep);
        }
    }
}

std::complex<double> Filter2Dsp::response (const FilterSettings& s, double hz, double sr)
{
    f2::Unit u;
    u.setSampleRate (sr);
    u.configure (configOf (s));
    u.set (s.hz, s.reso, s.driveDb, s.gainDb);
    return u.response (hz) * (double) juce::Decibels::decibelsToGain (s.levelDb, -100.0f);
}

std::complex<double> Filter2Dsp::totalResponse (const Settings& s, double hz, double sr, bool channelB)
{
    std::complex<double> h (1.0, 0.0);
    if (s.routing == f2::parallel)
    {
        std::complex<double> sum (0.0, 0.0);
        bool any = false;
        for (auto& f : s.f)
            if (f.active)
            {
                sum += response (f, hz, sr);
                any = true;
            }
        return any ? sum : h;
    }

    for (int f = 0; f < f2::maxFilters; ++f)
    {
        const auto& fs = s.f[(size_t) f];
        if (! fs.active)
            continue;
        if (s.routing >= f2::leftRight && ((f & 1) == 1) != channelB)
            continue;
        h *= response (fs, hz, sr);
    }
    return h;
}
