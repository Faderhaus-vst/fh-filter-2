#pragma once

// Parameter-Beschreibung ohne JUCE-Processor: dieselbe Liste baut im Plugin die Host-Parameter und im Messtest
// einfache atomare Werte. So prüft der Test genau das, was das Plugin rechnet (inkl. Modulation).

#include <juce_core/juce_core.h>
#include <atomic>
#include <deque>
#include <functional>
#include <vector>

namespace pbspec
{
    struct Spec
    {
        enum class Kind { real, choice, toggle };

        juce::String id, name;
        Kind kind = Kind::real;
        juce::NormalisableRange<float> range { 0.0f, 1.0f };
        float def = 0.0f;
        juce::StringArray choices;                 // nur bei choice
        juce::String unit;
        std::function<juce::String (float)> text;  // Anzeige des Werts (roh)
    };

    using List = std::vector<Spec>;

    /** Anzeigename als Schlüssel des Wörterbuchs (Source/Strings.cpp, PbI18n.h), mit Nummern für die Platzhalter
        {0} und {1}: key ("param.filter.freq", 2) = "param.filter.freq#2" -> pb::tr ("param.filter.freq", 2).
        Name, Auswahl-Einträge und Text von Schaltern sind Schlüssel; aufgelöst wird erst in Plugin und Oberfläche
        (pbmod::ui::text), damit die Liste ohne Wörterbuch auskommt (Messtest). */
    inline juce::String key (const char* k, int a = 0, int b = 0)
    {
        juce::String s (k);
        if (a > 0) s << "#" << a;
        if (b > 0) s << "#" << b;
        return s;
    }

    inline juce::String hzText (float v)
    {
        return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    }

    /** Frequenz, exakt logarithmisch (Modulation wirkt in Oktaven gleichmäßig). */
    inline Spec hz (const juce::String& id, const juce::String& name, float lo, float hi, float def)
    {
        Spec s { id, name };
        const float ratio = std::log (hi / lo);
        s.range = juce::NormalisableRange<float> (lo, hi,
            [lo, ratio] (float, float, float n) { return lo * std::exp (ratio * n); },
            [lo, ratio] (float, float, float v) { return std::log (juce::jmax (lo, v) / lo) / ratio; },
            [lo, hi] (float, float, float v) { return juce::jlimit (lo, hi, v); });
        s.def = def;
        s.unit = "Hz";
        s.text = hzText;
        return s;
    }

    /** Zeit in ms, logarithmisch. */
    inline Spec ms (const juce::String& id, const juce::String& name, float lo, float hi, float def)
    {
        auto s = hz (id, name, lo, hi, def);
        s.unit = "ms";
        s.text = [] (float v) { return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " s" : juce::String (v, v < 10.0f ? 1 : 0) + " ms"; };
        return s;
    }

    inline Spec real (const juce::String& id, const juce::String& name, float lo, float hi, float def,
                      const juce::String& unit = {}, int decimals = 1)
    {
        Spec s { id, name };
        s.range = juce::NormalisableRange<float> (lo, hi);
        s.def = def;
        s.unit = unit;
        s.text = [decimals, unit] (float v) { return juce::String (v, decimals) + (unit.isNotEmpty() ? " " + unit : juce::String()); };
        return s;
    }

    inline Spec db (const juce::String& id, const juce::String& name, float lo, float hi, float def)
    {
        auto s = real (id, name, lo, hi, def, "dB", 1);
        s.text = [] (float v) { return (v > 0.04f ? "+" : "") + juce::String (v, 1) + " dB"; };
        return s;
    }

    /** 0..1, angezeigt als 0..100 %. */
    inline Spec percent (const juce::String& id, const juce::String& name, float def)
    {
        auto s = real (id, name, 0.0f, 1.0f, def);
        s.unit = "%";
        s.text = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; };
        return s;
    }

    /** -1..1, angezeigt als -100..+100 %. */
    inline Spec bipolar (const juce::String& id, const juce::String& name, float def)
    {
        auto s = real (id, name, -1.0f, 1.0f, def);
        s.unit = "%";
        s.text = [] (float v) { const int p = juce::roundToInt (v * 100.0f); return (p > 0 ? "+" : "") + juce::String (p) + " %"; };
        return s;
    }

    /** Panorama -1..1, angezeigt als L50 / C / R50. */
    inline Spec pan (const juce::String& id, const juce::String& name)
    {
        auto s = real (id, name, -1.0f, 1.0f, 0.0f);
        s.text = [] (float v)
        {
            const int p = juce::roundToInt (v * 100.0f);
            return p == 0 ? juce::String ("C") : (p < 0 ? "L" : "R") + juce::String (std::abs (p));
        };
        return s;
    }

    inline Spec choice (const juce::String& id, const juce::String& name, const juce::StringArray& choices, int def)
    {
        Spec s { id, name };
        s.kind = Spec::Kind::choice;
        s.choices = choices;
        s.range = juce::NormalisableRange<float> (0.0f, (float) juce::jmax (1, choices.size() - 1), 1.0f);
        s.def = (float) def;
        s.text = [choices] (float v) { return choices[juce::jlimit (0, choices.size() - 1, juce::roundToInt (v))]; };
        return s;
    }

    inline Spec toggle (const juce::String& id, const juce::String& name, bool def)
    {
        Spec s { id, name };
        s.kind = Spec::Kind::toggle;
        s.range = juce::NormalisableRange<float> (0.0f, 1.0f, 1.0f);
        s.def = def ? 1.0f : 0.0f;
        s.text = [] (float v) { return juce::String (v > 0.5f ? "kit.on" : "kit.off"); };   // Schlüssel (PB Kit)
        return s;
    }

    /** Rohwerte aller Parameter in Listen-Reihenfolge. Im Plugin zeigen sie auf die APVTS-Werte,
        im Test auf eigene Speicher (Store). */
    using Raw = std::vector<std::atomic<float>*>;

    /** Eigener Speicher für Tests: hält Werte mit Standard-Belegung. */
    struct Store
    {
        explicit Store (const List& list) : specs (list)
        {
            for (auto& s : list)
            {
                values.emplace_back (s.def);
                raw.push_back (&values.back());
            }
        }

        int indexOf (const juce::String& id) const
        {
            for (size_t i = 0; i < specs.size(); ++i)
                if (specs[i].id == id)
                    return (int) i;
            jassertfalse;
            return -1;
        }

        void set (const juce::String& id, float v) { values[(size_t) indexOf (id)].store (v); }
        float get (const juce::String& id) const   { return values[(size_t) indexOf (id)].load(); }

        List specs;
        std::deque<std::atomic<float>> values;
        Raw raw;
    };
}
