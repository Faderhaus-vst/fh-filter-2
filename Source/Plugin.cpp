#include "PbPlugin.h"
#include "Filter2Engine.h"
#include "ProEditor.h"

using namespace juce;

namespace
{
    /** Host-Parameter mit Namen aus dem Wörterbuch (Name ist ein pbspec::key mit Nummern, siehe ParamSpec.h). */
    template <typename Base>
    struct Named : Base
    {
        using Base::Base;
        String getName (int maximumStringLength) const override { return f2pro::text (this->name).substring (0, maximumStringLength); }
    };

    /** Parameter-Beschreibung -> Host-Parameter. */
    std::unique_ptr<RangedAudioParameter> makeParameter (const pbspec::Spec& s)
    {
        using K = pbspec::Spec::Kind;
        if (s.kind == K::choice)
            return std::make_unique<Named<AudioParameterChoice>> (
                ParameterID { s.id, 1 }, s.name, s.choices, roundToInt (s.def),
                AudioParameterChoiceAttributes()
                    .withStringFromValueFunction ([choices = s.choices] (int index, int maximumLength)
                    {
                        const auto t = f2pro::text (choices[index]);
                        return maximumLength > 0 ? t.substring (0, maximumLength) : t;
                    })
                    .withValueFromStringFunction ([choices = s.choices] (const String& text)
                    {
                        const auto t = text.trim();
                        for (int i = 0; i < choices.size(); ++i)
                            if (t.equalsIgnoreCase (choices[i]) || t.equalsIgnoreCase (f2pro::text (choices[i])))
                                return i;
                        return jlimit (0, choices.size() - 1, t.getIntValue());
                    }));
        if (s.kind == K::toggle)
            return std::make_unique<Named<AudioParameterBool>> (
                ParameterID { s.id, 1 }, s.name, s.def > 0.5f,
                AudioParameterBoolAttributes()
                    .withStringFromValueFunction ([] (bool v, int) { return pb::tr (v ? "kit.on" : "kit.off"); })
                    .withValueFromStringFunction ([] (const String& text)
                    {
                        const auto t = text.trim();
                        return t.equalsIgnoreCase (pb::tr ("kit.on")) || t.equalsIgnoreCase ("true") || t.getIntValue() != 0;
                    }));

        const bool percent = s.unit == "%";
        return std::make_unique<Named<AudioParameterFloat>> (
            ParameterID { s.id, 1 }, s.name, s.range, s.def,
            AudioParameterFloatAttributes()
                .withLabel (s.unit)
                .withStringFromValueFunction ([text = s.text] (float v, int) { return text (v); })
                .withValueFromStringFunction ([percent] (const String& t)
                {
                    auto v = t.retainCharacters ("-+0123456789.,").replaceCharacter (',', '.').getFloatValue();
                    const bool pan = t.startsWithIgnoreCase ("L") || t.startsWithIgnoreCase ("R");
                    if (t.containsIgnoreCase ("k")) v *= 1000.0f;
                    if (t.startsWithIgnoreCase ("L")) v = -v;
                    return percent || pan ? v / 100.0f : v;
                }));
    }

    pb::Layout createLayout (const pbspec::List& specs)
    {
        pb::Layout layout;
        for (auto& s : specs)
            layout.add (makeParameter (s));
        return layout;
    }

    pbspec::Raw rawOf (AudioProcessorValueTreeState& params, const pbspec::List& specs)
    {
        pbspec::Raw raw;
        for (auto& s : specs)
        {
            raw.push_back (params.getRawParameterValue (s.id));
            jassert (raw.back() != nullptr);
        }
        return raw;
    }
}

/** FH Filter 2: bis zu 4 Filter mit Stil, Routing und Modulation (2 LFOs, Hüllkurve, Follower, XY). Latenz 0. */
class Filter2Processor : public pb::Processor
{
public:
    Filter2Processor()
        : pb::Processor (createLayout (f2::allSpecs())),
          specs (f2::allSpecs()),
          raw (rawOf (params, specs)),
          engine (specs, raw)
    {
    }

    StringArray getEditorParameters() const override { return {}; }   // eigener Editor (createEditor)

    // Akzent der Profi-Linie (palette.json): FH Filter 2
    Colour getPluginColour() const override { return pb::pro::accentFor ("Filter 2").dark; }

    // Werks-Presets: je Kategorie von zurückhaltend bis extrem. Nur Abweichungen vom Standard (nur Filter 1, Tiefpass offen).
    // Typ: 0 Tiefpass, 1 Hochpass, 2 Bandpass, 3 Notch, 4 Peak, 5 Low Shelf, 6 High Shelf, 7 Kamm. Stil: 0 Clean, 1 Smooth,
    // 2 Ladder, 3 Ram. Steilheit: 0 = 12 ... 3 = 48 dB/Okt. Routing: 0 seriell, 1 parallel, 2 L/R, 3 M/S. Resonanz in %.
    // Modulation: Quelle 1 LFO 1, 2 LFO 2, 3 Hüllkurve, 4 Follower; Ziel = 1 + Filter * 6 + (0 Freq, 1 Reso, 2 Drive, ...);
    // Menge und Pan -1..1. Notenwert 1 = 4 Takte, 3 = 1 Takt, 7 = 1/4, 10 = 1/8, 13 = 1/16.
    std::vector<pb::Preset> getFactoryPresets() const override
    {
        return {
            { "Basis", "Hochpass sauber",        { { "f1_type", 1 }, { "f1_slope", 1 }, { "f1_freq", 120 } } },
            { "Basis", "Tiefpass weich",         { { "f1_style", 1 }, { "f1_slope", 1 }, { "f1_freq", 2000 }, { "f1_reso", 20 } } },
            { "Basis", "Ladder mit Biss",        { { "f1_style", 2 }, { "f1_slope", 1 }, { "f1_freq", 1200 }, { "f1_reso", 60 }, { "f1_drive", 6 } } },
            { "Basis", "Telefon-Bandpass",       { { "f1_type", 2 }, { "f1_slope", 1 }, { "f1_freq", 1500 }, { "f1_reso", 30 }, { "f1_level", 6 } } },

            { "Bewegung", "Langsamer Sweep",     { { "f1_style", 1 }, { "f1_slope", 1 }, { "f1_freq", 800 }, { "f1_reso", 40 },
                                                   { "lfo1_note", 1 }, { "mod1_src", 1 }, { "mod1_dst", 1 }, { "mod1_amt", 0.35f } } },
            { "Bewegung", "Auto-Wah",            { { "f1_type", 2 }, { "f1_style", 2 }, { "f1_freq", 500 }, { "f1_reso", 60 }, { "f1_level", 3 },
                                                   { "fol_att", 5 }, { "fol_rel", 120 }, { "mod1_src", 4 }, { "mod1_dst", 1 }, { "mod1_amt", 0.4f } } },
            { "Bewegung", "Wah im Takt",         { { "f1_type", 2 }, { "f1_style", 2 }, { "f1_freq", 900 }, { "f1_reso", 60 }, { "f1_level", 6 },
                                                   { "lfo1_note", 10 }, { "mod1_src", 1 }, { "mod1_dst", 1 }, { "mod1_amt", 0.3f } } },
            { "Bewegung", "Filter-Pumpe",        { { "f1_style", 1 }, { "f1_slope", 1 }, { "f1_freq", 500 }, { "f1_reso", 30 },
                                                   { "env_trig", 3 }, { "env_att", 5 }, { "env_rel", 200 }, { "mod1_src", 3 }, { "mod1_dst", 1 }, { "mod1_amt", 0.4f } } },
            { "Bewegung", "Stereo-Wobble",       { { "routing", 2 }, { "f1_style", 1 }, { "f1_freq", 1200 }, { "f1_reso", 30 },
                                                   { "f2_used", 1 }, { "f2_type", 0 }, { "f2_style", 1 }, { "f2_freq", 1200 }, { "f2_reso", 30 },
                                                   { "lfo1_note", 3 }, { "mod1_src", 1 }, { "mod1_dst", 1 }, { "mod1_amt", 0.3f },
                                                   { "mod2_src", 1 }, { "mod2_dst", 7 }, { "mod2_amt", -0.3f } } },

            { "Stereo", "Seiten ohne Bass", { { "routing", 3 }, { "f2_used", 1 }, { "f2_slope", 1 }, { "f2_freq", 250 } } },
            { "Kreativ", "Vokal A",              { { "routing", 1 }, { "output", 10 }, { "f1_type", 2 }, { "f1_freq", 750 }, { "f1_reso", 70 },
                                                   { "f2_used", 1 }, { "f2_type", 2 }, { "f2_freq", 1200 }, { "f2_reso", 70 },
                                                   { "f3_used", 1 }, { "f3_type", 2 }, { "f3_freq", 2600 }, { "f3_reso", 60 }, { "f3_level", -6 } } },

            { "Kreativ", "Kamm metallisch", { { "f1_type", 7 }, { "f1_freq", 300 }, { "f1_reso", 70 } } },
            { "Kreativ", "Ram-Zerre",            { { "f1_style", 3 }, { "f1_slope", 1 }, { "f1_freq", 3000 }, { "f1_reso", 50 }, { "f1_drive", 12 } } },
            { "Kreativ", "Zerhacker 1/16",       { { "f1_slope", 3 }, { "lfo1_shape", 4 }, { "lfo1_note", 13 },
                                                   { "mod1_src", 1 }, { "mod1_dst", 1 }, { "mod1_amt", -0.6f } } },
        };
    }

    // Editor der FH Profi-Linie (Source/ProEditor.h). Editor-Bild ohne Host: PB_DEMO=1 (alt PB_FILTER2_DEMO=1) legt
    // Beispiel-Filter und Modulation an; PB_DEMO_VIEW=env|follower|xy|lfo2 zeigt den Reiter dieser Quelle.
    AudioProcessorEditor* createEditor() override
    {
        const bool demo = SystemStats::getEnvironmentVariable ("PB_DEMO", {}).isNotEmpty()
                       || SystemStats::getEnvironmentVariable ("PB_FILTER2_DEMO", {}) == "1";
        if (demo)
            loadDemo();
        const auto view = SystemStats::getEnvironmentVariable ("PB_DEMO_VIEW", {});
        const int tab = view == "lfo2" ? 1 : view == "env" ? 2 : view == "follower" ? 3 : view == "xy" ? 4 : 0;
        return new f2pro::Editor (*this, specs, raw, engine.mod, [this] { return getProcessingSampleRate(); }, demo ? tab : 0);
    }

    void prepareDsp (double sr, int maxBlockSize, int numChannels) override
    {
        engine.prepare (sr, maxBlockSize, numChannels);
    }

    void resetDsp() override { engine.reset(); }

    void processDsp (AudioBuffer<float>& buffer) override
    {
        pbmod::HostInfo host;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto bpm = pos->getBpm())
                    host.bpm = *bpm;
                host.playing = pos->getIsPlaying();
                if (auto ppq = pos->getPpqPosition())
                {
                    host.hasPpq = true;
                    host.ppq = *ppq;
                }
            }
        engine.process (buffer, host);
    }

private:
    void loadDemo()
    {
        const auto set = [this] (const String& id, float v)
        {
            if (auto* p = params.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        set ("f1_used", 1); set ("f1_type", f2::lowpass); set ("f1_style", f2::ladder); set ("f1_slope", 1);
        set ("f1_freq", 2400); set ("f1_reso", 0.55f); set ("f1_drive", 6);
        set ("f2_used", 1); set ("f2_type", f2::highpass); set ("f2_freq", 70); set ("f2_reso", 0.2f);
        set ("f3_used", 1); set ("f3_type", f2::peak); set ("f3_freq", 650); set ("f3_gain", -5); set ("f3_reso", 0.4f);
        set ("lfo1_note", 10);
        set ("mod1_src", pbmod::lfo1); set ("mod1_dst", (float) (Filter2Engine::targetOf (0, f2::fFreq) + 1)); set ("mod1_amt", 0.18f);
        set ("mod2_src", pbmod::follower); set ("mod2_dst", (float) (Filter2Engine::targetOf (0, f2::fReso) + 1)); set ("mod2_amt", 0.2f);

        // ein paar Blöcke Rauschen, damit Modulation und Anzeige laufen
        engine.prepare (48000.0, 512, 2);
        AudioBuffer<float> b (2, 512);
        Random rng (3);
        for (int round = 0; round < 30; ++round)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    b.setSample (ch, i, (rng.nextFloat() * 2.0f - 1.0f) * 0.3f);
            engine.process (b, {});
        }
    }

    pbspec::List specs;
    pbspec::Raw raw;
    Filter2Engine engine;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Filter2Processor(); }
