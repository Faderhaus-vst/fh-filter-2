#include "Filter2Engine.h"

Filter2Engine::Filter2Engine (const pbspec::List& s, const pbspec::Raw& r) : specs (s), raw_ (r)
{
    mod.setup (specs, raw_, f2::pluginTargets());
}

int Filter2Engine::targetOf (int filter, f2::Field field)
{
    if ((int) field == -1) return f2::maxFilters * 6;
    if ((int) field == -2) return f2::maxFilters * 6 + 1;
    int k = 0;
    switch (field)
    {
        case f2::fFreq:  k = 0; break;
        case f2::fReso:  k = 1; break;
        case f2::fDrive: k = 2; break;
        case f2::fGain:  k = 3; break;
        case f2::fPan:   k = 4; break;
        case f2::fLevel: k = 5; break;
        default: jassertfalse; return -1;
    }
    return filter * 6 + k;
}

void Filter2Engine::prepare (double sr, int maxBlock, int numChannels)
{
    sampleRate = sr;
    mod.prepare (sr);
    dsp.prepare (sr, maxBlock, numChannels);
}

void Filter2Engine::reset()
{
    mod.reset();
    dsp.reset();
}

Filter2Dsp::Settings Filter2Engine::settings (bool previous) const
{
    Filter2Dsp::Settings s;
    const auto v = [&] (int target) { return previous ? mod.previous (target) : mod.value (target); };
    for (int f = 0; f < f2::maxFilters; ++f)
    {
        auto& fs = s.f[(size_t) f];
        fs.active = raw (f2::index (f, f2::fUsed)) > 0.5f && raw (f2::index (f, f2::fOn)) > 0.5f;
        fs.type = juce::roundToInt (raw (f2::index (f, f2::fType)));
        fs.style = juce::roundToInt (raw (f2::index (f, f2::fStyle)));
        fs.slope = juce::roundToInt (raw (f2::index (f, f2::fSlope)));
        fs.hz = v (targetOf (f, f2::fFreq));
        fs.reso = v (targetOf (f, f2::fReso));
        fs.driveDb = v (targetOf (f, f2::fDrive));
        fs.gainDb = v (targetOf (f, f2::fGain));
        fs.pan = v (targetOf (f, f2::fPan));
        fs.levelDb = v (targetOf (f, f2::fLevel));
    }
    s.routing = juce::roundToInt (raw (f2::gRouting));
    s.mix = v (targetOf (0, (f2::Field) -1));
    s.outputDb = v (targetOf (0, (f2::Field) -2));
    return s;
}

Filter2Dsp::Settings Filter2Engine::baseSettings (const pbspec::List&, const pbspec::Raw& r)
{
    const auto get = [&] (int i) { return r[(size_t) i]->load(); };
    Filter2Dsp::Settings s;
    for (int f = 0; f < f2::maxFilters; ++f)
    {
        auto& fs = s.f[(size_t) f];
        fs.active = get (f2::index (f, f2::fUsed)) > 0.5f && get (f2::index (f, f2::fOn)) > 0.5f;
        fs.type = juce::roundToInt (get (f2::index (f, f2::fType)));
        fs.style = juce::roundToInt (get (f2::index (f, f2::fStyle)));
        fs.slope = juce::roundToInt (get (f2::index (f, f2::fSlope)));
        fs.hz = get (f2::index (f, f2::fFreq));
        fs.reso = get (f2::index (f, f2::fReso));
        fs.driveDb = get (f2::index (f, f2::fDrive));
        fs.gainDb = get (f2::index (f, f2::fGain));
        fs.pan = get (f2::index (f, f2::fPan));
        fs.levelDb = get (f2::index (f, f2::fLevel));
    }
    s.routing = juce::roundToInt (get (f2::gRouting));
    s.mix = get (f2::gMix);
    s.outputDb = get (f2::gOutput);
    return s;
}

void Filter2Engine::process (juce::AudioBuffer<float>& buffer, const pbmod::HostInfo& host)
{
    const int n = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numChannels == 0)
        return;

    for (int pos = 0; pos < n; pos += subBlock)
    {
        const int len = juce::jmin (subBlock, n - pos);
        pbmod::HostInfo h = host;
        h.ppq = host.ppq + pos * host.bpm / 60.0 / sampleRate;

        const float* in[2] = { buffer.getReadPointer (0, pos), buffer.getReadPointer (numChannels - 1, pos) };
        mod.advance (len, in, numChannels, h);

        const auto from = settings (true), to = settings (false);
        dsp.process (buffer, pos, len, from, to);
    }
}
