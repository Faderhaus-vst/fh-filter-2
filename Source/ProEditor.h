#pragma once

// FH Filter 2 im Look der FH Profi-Linie (kit/FhPro.h). Vorlage: profi-linie-handoff, Abschnitt "FH Filter 2",
// mockups/quelle/Filter2.dc.html (Maße in Design-Pixeln des Inhalts 960 x 520).
//
//   oben (0..200)     Gesamtantwort der bis zu 4 Filter; nummerierte Griffe ziehen Frequenz (waagrecht) und
//                     Resonanz bzw. Gain (senkrecht), Mausrad = Resonanz/Drive, Doppelklick leer = Filter anlegen,
//                     Doppelklick Griff = an/aus, Rechtsklick = Typ/Stil/Steilheit/entfernen. Gestrichelt: die
//                     modulierte Kurve live; Linie unter der Kurve: Bewegungsbereich der Frequenz-Modulation.
//                     Kopfzeile "Serial · 1 > 2 > 3".
//   Mitte (200..350)  Filter 1–4 als Kacheln, An/Aus, Entfernen, Typ als Symbolraster, Slope und Style als Kapseln mit
//                     Pfeilen, Frequency als Ring, Resonance, Drive, Gain, Pan, Level
//   unten (350..520)  Modulation: Reiter LFO 1, LFO 2, Envelope, Follower, XY Pad (Griff ⠿ auf einen Regler ziehen),
//                     Form als Mini-Anzeige mit laufendem Punkt, Regler der Quelle, rechts die Ziele mit Mini-Schieber
//   Fuß               Routing, Mix, Output
//
// Alle Regler mit Modulationsziel nehmen Quellen per Drag & Drop an und zeigen den Bewegungsbereich als Bogen;
// Rechtsklick auf einen Regler = Modulieren mit ... / Zuweisung entfernen.

#include "FhPro.h"
#include "Filter2Engine.h"
#include "ModParams.h"
#include <functional>
#include <memory>

namespace f2pro
{
    namespace pro = pb::pro;
    using namespace pbmod;

    constexpr float curveTop = 0.0f, sec1Top = 200.0f, sec2Top = 350.0f;

    inline float xFor (double hz)    { return 18.0f + (float) (std::log (hz / 20.0) / std::log (1000.0)) * 924.0f; }
    inline double hzFor (float x)    { return 20.0 * std::pow (1000.0, (double) ((x - 18.0f) / 924.0f)); }
    inline float yFor (float db)     { return 78.0f - db * 2.9f; }

    /** Anzeigetext eines Schlüssels aus der Parameterliste ("param.lfo.step#1#3" -> pb::tr ("param.lfo.step", 1, 3)). */
    inline juce::String text (const juce::String& ref)
    {
        const auto parts = juce::StringArray::fromTokens (ref, "#", {});
        if (parts.size() == 3) return pb::tr (parts[0], parts[1].getIntValue(), parts[2].getIntValue());
        if (parts.size() == 2) return pb::tr (parts[0], parts[1].getIntValue());
        return pb::tr (ref);
    }

    inline float getRaw (juce::AudioProcessorValueTreeState& p, const juce::String& id)
    {
        auto* v = p.getRawParameterValue (id);
        return v != nullptr ? v->load() : 0.0f;
    }

    inline void setOnce (juce::AudioProcessorValueTreeState& p, const juce::String& id, float plain)
    {
        if (auto* q = p.getParameter (id))
        {
            q->beginChangeGesture();
            q->setValueNotifyingHost (q->convertTo0to1 (plain));
            q->endChangeGesture();
        }
    }

    /** Reiter der Modulation: 0 LFO 1, 1 LFO 2, 2 Hüllkurve, 3 Follower, 4 XY (Quellen X und Y). */
    constexpr int numTabs = 5;
    inline int tabOfSource (int src)  { return src <= 0 ? -1 : src >= xyX ? 4 : src - 1; }
    inline int sourceOfTab (int tab)  { return tab >= 4 ? xyX : tab + 1; }

    /** Farben der Quellen (Mockup): LFO 1 = Plugin-Farbe, LFO 2 Gold, Hüllkurve Rosa, Follower Koralle, XY Blau. */
    inline juce::Colour tabColour (int tab, bool dark)
    {
        static const juce::uint32 d[] = { 0xff31dac2, 0xfff4b66a, 0xfff59bdd, 0xffff9a8a, 0xff6ab8ff };
        static const juce::uint32 l[] = { 0xff138375, 0xff955a10, 0xffaa4c93, 0xffb23a2a, 0xff1f6fb8 };
        const int t = juce::jlimit (0, numTabs - 1, tab);
        return juce::Colour (dark ? d[t] : l[t]);
    }

    inline juce::String tabName (int tab)
    {
        static const char* keys[] = { "tab.lfo1", "tab.lfo2", "tab.envelope", "tab.follower", "tab.xy" };
        return pb::tr (keys[juce::jlimit (0, numTabs - 1, tab)]);
    }

    inline juce::String sourceName (int src)   { return text (sourceNames()[juce::jlimit (0, numSourceChoices - 1, src)]); }

    //==============================================================================
    /** Gemeinsamer Zustand. */
    struct Model
    {
        Model (juce::AudioProcessorValueTreeState& p, const pbspec::List& s, const pbspec::Raw& r, Engine& e, std::function<double()> sr)
            : params (p), specs (s), raw (r), engine (e), sampleRate (std::move (sr))
        {
            const auto names = allTargetNames (f2::pluginTargetNames());
            for (auto& n : names)
                targetNames.add (n);
        }

        juce::AudioProcessorValueTreeState& params;
        const pbspec::List& specs;
        const pbspec::Raw& raw;
        Engine& engine;
        std::function<double()> sampleRate;
        juce::StringArray targetNames;   // Schlüssel, Ziel-Nummer = Index
        int filter = 0, tab = 0;
        std::function<void()> filterChanged, tabChanged;

        double rate() const    { const auto r = sampleRate(); return r > 0.0 ? r : 48000.0; }
        bool used (int f) const   { return getRaw (params, f2::id (f, "used")) > 0.5f; }
        bool on (int f) const     { return getRaw (params, f2::id (f, "on")) > 0.5f; }
        int type (int f) const    { return juce::roundToInt (getRaw (params, f2::id (f, "type"))); }

        void selectFilter (int f)  { if (f != filter) { filter = f; if (filterChanged) filterChanged(); } }
        void selectTab (int newTab)   { if (newTab != tab) { tab = newTab; if (tabChanged) tabChanged(); } }

        int indexOf (const juce::String& id) const
        {
            for (size_t i = 0; i < specs.size(); ++i)
                if (specs[i].id == id)
                    return (int) i;
            return -1;
        }

        int targetOfId (const juce::String& id) const   { return engine.targetOfParam (indexOf (id)); }

        int slotSource (int s) const   { return juce::roundToInt (getRaw (params, slotId (s, "src"))); }
        int slotTarget (int s) const   { return juce::roundToInt (getRaw (params, slotId (s, "dst"))) - 1; }
        float slotAmount (int s) const { return getRaw (params, slotId (s, "amt")); }
        bool tabHas (int t, int src) const   { return t == 4 ? (src == xyX || src == xyY) : src == sourceOfTab (t); }

        bool assign (int source, int target, float amount = 0.25f)
        {
            for (int s = 0; s < numSlots; ++s)
                if (slotSource (s) == source && slotTarget (s) == target)
                    return true;
            for (int s = 0; s < numSlots; ++s)
                if (slotSource (s) == 0)
                {
                    setOnce (params, slotId (s, "dst"), (float) (target + 1));
                    setOnce (params, slotId (s, "amt"), amount);
                    setOnce (params, slotId (s, "src"), (float) source);
                    return true;
                }
            return false;
        }

        void clearSlot (int s)
        {
            setOnce (params, slotId (s, "src"), 0.0f);
            setOnce (params, slotId (s, "dst"), 0.0f);
            setOnce (params, slotId (s, "amt"), 0.25f);
        }

        /** Bewegungsbereich (normiert) eines Ziels: Reglerwert + Summe der Mengen (bipolare Quellen in beide Richtungen).
            Gibt die Quelle der ersten Zuweisung zurück (0 = keine). */
        int modRange (int target, float base01, float& lo, float& hi) const
        {
            lo = hi = base01;
            int first = 0;
            float down = 0.0f, up = 0.0f;
            for (int s = 0; s < numSlots; ++s)
            {
                const int src = slotSource (s);
                if (src <= 0 || slotTarget (s) != target)
                    continue;
                first = first == 0 ? src : first;
                const float a = slotAmount (s);
                if (isBipolar (src)) { up += std::abs (a); down += std::abs (a); }
                else if (a > 0.0f)   up += a;
                else                 down -= a;
            }
            lo = juce::jlimit (0.0f, 1.0f, base01 - down);
            hi = juce::jlimit (0.0f, 1.0f, base01 + up);
            return first;
        }

        void showModMenu (juce::Component& target, int t)
        {
            juce::PopupMenu menu, with;
            for (int src = 1; src < numSourceChoices; ++src)
                with.addItem (sourceName (src), [this, src, t] { assign (src, t); selectTab (tabOfSource (src)); });
            menu.addSubMenu (pb::tr ("menu.modulateWith"), with);
            bool any = false;
            for (int s = 0; s < numSlots; ++s)
                if (slotSource (s) > 0 && slotTarget (s) == t)
                {
                    if (! any) menu.addSeparator();
                    any = true;
                    menu.addItem (pb::tr ("menu.removeFrom", sourceName (slotSource (s))), [this, s] { clearSlot (s); });
                }
            if (! any)
                menu.addItem (pb::tr ("menu.noModulation"), false, false, [] {});
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
        }
    };

    /** Griff ⠿: 2 x 3 Punkte in box. */
    inline void drawGrip (juce::Graphics& g, juce::Rectangle<float> box, juce::Colour c)
    {
        g.setColour (c);
        const auto ctr = box.getCentre();
        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (juce::Rectangle<float> (2.2f, 2.2f).withCentre ({ ctr.x + ((float) col - 0.5f) * 4.0f, ctr.y + ((float) row - 1.0f) * 4.0f }));
    }

    inline int sourceOfDrag (const juce::var& description)
    {
        const auto s = description.toString();
        return s.startsWith ("mod:") ? juce::jlimit (-1, numSources, s.substring (4).getIntValue()) : -1;
    }

    inline void startSourceDrag (juce::Component& from, int source, bool dark)
    {
        auto* c = juce::DragAndDropContainer::findParentDragContainerFor (&from);
        if (c == nullptr || c->isDragAndDropActive())
            return;
        constexpr float scale = 2.0f;
        const auto name = pro::upper (sourceName (source));
        const auto f = pro::font (11.0f, pro::Weight::bold, 0.1f);
        const int w = (int) std::ceil (pro::textWidth (f, name) + 34.0f), h = 24;
        juce::Image img (juce::Image::ARGB, (int) ((float) w * scale), (int) ((float) h * scale), true);
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto r = juce::Rectangle<float> ((float) w, (float) h).reduced (1.0f);
            const auto col = tabColour (tabOfSource (source), dark);
            g.setColour ((dark ? juce::Colour (0xff1b1d20) : juce::Colours::white).withAlpha (0.94f));
            g.fillRoundedRectangle (r, (float) h * 0.5f);
            g.setColour (col);
            g.drawRoundedRectangle (r, (float) h * 0.5f, 1.5f);
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ 13.0f, (float) h * 0.5f }));
            pro::drawText (g, name, r.withTrimmedLeft (22.0f), f, dark ? juce::Colour (0xffeceef1) : juce::Colour (0xff202327),
                           juce::Justification::centredLeft);
        }
        c->startDragging ("mod:" + juce::String (source), &from, juce::ScaledImage (img, scale));
    }

    //==============================================================================
    /** Regler (Knob oder Ring) als Modulationsziel: nimmt Quellen per Drag & Drop an, zeigt den Bewegungsbereich als
        Bogen außen und den aktuellen Wert als Punkt; Rechtsklick = Modulieren mit ... / entfernen. */
    template <class Base>
    class ModTarget : public Base, public juce::DragAndDropTarget
    {
    public:
        template <typename... Args>
        ModTarget (Model& m, const juce::String& id, Args&&... args)
            : Base (m.params, id, std::forward<Args> (args)...), model (m), target (m.targetOfId (id))
        {
            if (target >= 0)
                this->setTooltipKey ("tip.modKnob");
        }

        void paint (juce::Graphics& g) override
        {
            Base::paint (g);
            if (target < 0)
                return;
            const auto& look = pro::lookOf (*this);
            const float base = this->ref().value01();
            float lo, hi;
            const int src = model.modRange (target, base, lo, hi);
            if (src > 0 || dropSource > 0)
            {
                const auto c = geometry();
                const auto col = tabColour (tabOfSource (src > 0 ? src : dropSource), look.dark);
                const auto light = look.dark ? pro::mix (juce::Colours::white, col, 0.55f) : pro::mix (col, juce::Colours::white, 0.55f);
                const auto ang = [] (float t) { return -135.0f + 270.0f * t; };
                if (dropSource > 0)
                {
                    g.setColour (col.withAlpha (0.5f));
                    g.strokePath (pro::arc (c.first, c.second, -135.0f, 135.0f), juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                if (src > 0 && hi - lo > 0.002f)
                {
                    g.setColour (light.withAlpha (0.95f));
                    g.strokePath (pro::arc (c.first, c.second, ang (lo), ang (hi)),
                                  juce::PathStrokeType (isRing() ? 3.5f : 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    const float now = model.engine.uiNorm[(size_t) target].load();
                    const float a = juce::degreesToRadians (ang (juce::jlimit (0.0f, 1.0f, now)));
                    const auto p = c.first + juce::Point<float> (std::sin (a), -std::cos (a)) * c.second;
                    g.setColour (col);
                    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (p));
                }
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() && target >= 0)
            {
                model.showModMenu (*this, target);
                return;
            }
            Base::mouseDown (e);
        }

        bool isInterestedInDragSource (const SourceDetails& d) override   { return target >= 0 && sourceOfDrag (d.description) > 0; }
        void itemDragEnter (const SourceDetails& d) override              { dropSource = sourceOfDrag (d.description); this->repaint(); }
        void itemDragExit (const SourceDetails&) override                 { dropSource = 0; this->repaint(); }
        void itemDropped (const SourceDetails& d) override
        {
            dropSource = 0;
            const int src = sourceOfDrag (d.description);
            if (src > 0 && target >= 0)
            {
                model.assign (src, target);
                model.selectTab (tabOfSource (src));
            }
            this->repaint();
        }

    private:
        bool isRing() const   { return dynamic_cast<const pro::RingKnob*> (static_cast<const Base*> (this)) != nullptr; }

        /** Mitte und Radius des Modulationsbogens (außerhalb der Skala). */
        std::pair<juce::Point<float>, float> geometry() const
        {
            const float w = (float) this->getWidth();
            if (isRing())
                return { { w * 0.5f, 56.0f }, 58.0f * 0.875f };
            const auto* k = dynamic_cast<const pro::Knob*> (static_cast<const Base*> (this));
            const float s = (float) (k != nullptr ? k->getKnobSize() : 56);
            return { { w * 0.5f, (s + 12.0f) * 0.5f }, s * 0.46f + 11.0f };
        }

        Model& model;
        int target = -1, dropSource = 0;
    };

    using ModKnob = ModTarget<pro::Knob>;
    using ModRing = ModTarget<pro::RingKnob>;

    //==============================================================================
    /** Auswahl mit Beschriftung oben und Pfeilen ‹ › neben der Kapsel (Slope, Style, Shape, Note, Trigger). Klick auf die
        Kapsel öffnet die Liste, die Pfeile schalten eine Stufe weiter. */
    class ArrowField : public juce::Component,
                       public juce::SettableTooltipClient,
                       private juce::AudioProcessorParameter::Listener,
                       private juce::AsyncUpdater
    {
    public:
        ArrowField (juce::AudioProcessorValueTreeState& p, const juce::String& id, const juce::String& captionKey, int minW)
            : param (p, id), caption (captionKey), minWidth (minW)
        {
            if (param.get() != nullptr)
                param.get()->addListener (this);
        }

        ~ArrowField() override
        {
            cancelPendingUpdate();
            if (param.get() != nullptr)
                param.get()->removeListener (this);
        }

        static constexpr int width = 170, height = 46;

        void setTopCentre (int x, int top)   { setBounds (x - width / 2, top, width, height); }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            pro::drawText (g, pro::upper (pb::tr (caption)), { 0.0f, 0.0f, (float) width, capH() }, pro::font (10.0f, pro::Weight::bold, 0.14f), T.muted);
            const auto r = valueBox();
            g.setColour (hot == 0 ? T.ctrlHi : T.ctrl);
            g.fillRoundedRectangle (r, 12.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (r.reduced (0.5f), 11.5f, 1.0f);
            pro::drawText (g, valueText(), r.reduced (10.0f, 0.0f), valueFont(), T.text);
            const auto af = pro::font (14.0f, pro::Weight::regular);
            pro::drawText (g, juce::String::charToString ((juce::juce_wchar) 0x2039), arrowBox (false), af, hot == -1 ? T.text : T.muted);
            pro::drawText (g, juce::String::charToString ((juce::juce_wchar) 0x203a), arrowBox (true), af, hot == 1 ? T.text : T.muted);
        }

        bool hitTest (int x, int y) override
        {
            const auto p = juce::Point<float> ((float) x, (float) y);
            return valueBox().contains (p) || arrowBox (false).contains (p) || arrowBox (true).contains (p);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = arrowBox (false).contains (e.position) ? -1 : arrowBox (true).contains (e.position) ? 1 : 0;
            if (h != hot) { hot = h; repaint(); }
        }
        void mouseExit (const juce::MouseEvent&) override   { hot = 2; repaint(); }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked())
                return;
            const int n = juce::jmax (1, param.numChoices());
            const int cur = juce::roundToInt (param.plain());
            if (arrowBox (false).contains (e.position))      param.setOncePlain ((float) ((cur + n - 1) % n));
            else if (arrowBox (true).contains (e.position))  param.setOncePlain ((float) ((cur + 1) % n));
            else
            {
                juce::PopupMenu menu;
                const auto items = param.choices();
                for (int i = 0; i < items.size(); ++i)
                    menu.addItem (i + 1, choiceText (i), true, i == cur);
                juce::Component::SafePointer<ArrowField> self (this);
                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [self] (int r)
                {
                    if (self != nullptr && r > 0)
                        self->param.setOncePlain ((float) (r - 1));
                });
            }
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const int n = param.numChoices();
            const int step = (w.deltaY < 0.0f) != w.isReversed ? 1 : -1;
            param.setOncePlain ((float) juce::jlimit (0, n - 1, juce::roundToInt (param.plain()) + step));
        }

    private:
        static float capH()             { return pro::lineHeight (10.0f); }
        static juce::Font valueFont()   { return pro::font (12.0f, pro::Weight::bold, 0.0f, true); }

        juce::String choiceText (int i) const
        {
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param.get()))
                if (juce::isPositiveAndBelow (i, c->choices.size()))
                    return text (c->choices[i]);
            return param.choices()[i];
        }

        juce::String valueText() const   { return choiceText (juce::roundToInt (param.plain())); }

        juce::Rectangle<float> valueBox() const
        {
            const float w = juce::jmax ((float) minWidth, std::ceil (pro::textWidth (valueFont(), valueText()) + 22.0f));
            return { ((float) width - w) * 0.5f, capH() + 4.0f, w, 24.0f };
        }

        juce::Rectangle<float> arrowBox (bool right) const
        {
            const auto v = valueBox();
            return right ? juce::Rectangle<float> (v.getRight() + 2.0f, v.getY(), 16.0f, 24.0f)
                         : juce::Rectangle<float> (v.getX() - 18.0f, v.getY(), 16.0f, 24.0f);
        }

        void parameterValueChanged (int, float) override   { triggerAsyncUpdate(); }
        void parameterGestureChanged (int, bool) override  {}
        void handleAsyncUpdate() override                   { repaint(); }

        pro::ParamRef param;
        juce::String caption;
        int minWidth, hot = 2;
    };

    //==============================================================================
    /** Kurve oben (0..200): Raster, Kopfzeile, Gesamtantwort, modulierte Kurve, Bewegungsbereich, Griffe. */
    class CurveView : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget
    {
    public:
        explicit CurveView (Model& m) : model (m) {}

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            const auto lineC = look.dark ? pro::mix (juce::Colours::white, acc, 0.45f) : acc;
            const double sr = model.rate();
            const auto base = Filter2Engine::baseSettings (model.specs, model.raw);
            const auto now = modded (base);

            //--- Raster
            const auto sf = pro::font (10.0f, pro::Weight::semiBold, 0.0f, true);
            static const double gridHz[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
            static const char* gridText[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
            for (int i = 0; i < 8; ++i)
            {
                const auto f = gridHz[i];
                g.setColour (f == 100 || f == 1000 || f == 10000 ? T.grid2 : T.grid);
                g.fillRect (juce::Rectangle<float> (xFor (f) - 0.5f, 4.0f, 1.0f, 164.0f));
                pro::drawText (g, gridText[i], { xFor (f) + 4.0f, 172.0f, 40.0f, pro::lineHeight (10.0f) }, sf, T.faint, juce::Justification::centredLeft);
            }
            for (int d : { 24, 12, 0, -12, -24 })
            {
                g.setColour (d != 0 ? T.grid : T.grid2);
                g.fillRect (juce::Rectangle<float> (18.0f, yFor ((float) d) - 0.5f, 924.0f, 1.0f));
                const auto t = d == 0 ? juce::String ("0") : pro::fmt::realMinus ((d > 0 ? "+" : "-") + juce::String (std::abs (d)));
                pro::drawText (g, t, { 900.0f, yFor ((float) d) - 13.0f, 40.0f, pro::lineHeight (10.0f) }, sf, T.faint, juce::Justification::centredRight);
            }
            pro::drawText (g, routingText (base.routing), { 22.0f, 8.0f, 500.0f, pro::lineHeight (11.0f) }, pro::font (11.0f, pro::Weight::bold),
                           T.muted, juce::Justification::centredLeft);

            //--- Kurven
            const auto path = [&] (const Filter2Dsp::Settings& s, bool channelB)
            {
                juce::Path p;
                for (int i = 0; i <= 230; ++i)
                {
                    const double hz = 20.0 * std::pow (1000.0, i / 230.0);
                    const auto m = std::abs (Filter2Dsp::totalResponse (s, hz, sr, channelB));
                    const float y = juce::jlimit (4.0f, 168.0f, yFor ((float) (20.0 * std::log10 (juce::jmax (1.0e-9, m)))));
                    if (i == 0) p.startNewSubPath (xFor (hz), y); else p.lineTo (xFor (hz), y);
                }
                return p;
            };
            const auto curve = path (base, false);
            const bool split = base.routing >= f2::leftRight;
            if (split)
            {
                juce::Path d;
                const float dots[] = { 2.0f, 3.0f };
                juce::PathStrokeType (1.4f).createDashedStroke (d, path (base, true), dots, 2);
                g.setColour (T.muted.withAlpha (0.8f));
                g.fillPath (d);
            }
            if (anyModulated())
            {
                juce::Path d;
                const float dash[] = { 3.0f, 4.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (d, path (now, false), dash, 2);
                g.setColour (modColour (look).withAlpha (0.55f));
                g.fillPath (d);
            }
            juce::Path fill (curve);
            fill.lineTo (xFor (20000.0), 168.0f);
            fill.lineTo (xFor (20.0), 168.0f);
            fill.closeSubPath();
            g.setGradientFill (juce::ColourGradient::vertical (acc.withAlpha (look.dark ? 0.30f : 0.20f), fill.getBounds().getY(), acc.withAlpha (0.0f), 168.0f));
            g.fillPath (fill);
            g.setColour (acc.withAlpha (0.16f));
            g.strokePath (curve, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (lineC);
            g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            //--- Bewegungsbereich der Frequenz-Modulation (unter der Kurve)
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                if (! model.used (f))
                    continue;
                const int t = Filter2Engine::targetOf (f, f2::fFreq);
                const auto& range = model.specs[(size_t) f2::index (f, f2::fFreq)].range;
                float lo, hi;
                const int src = model.modRange (t, range.convertTo0to1 (base.f[(size_t) f].hz), lo, hi);
                if (src <= 0 || hi - lo < 0.002f)
                    continue;
                const float x0 = xFor (range.convertFrom0to1 (lo)), x1 = xFor (range.convertFrom0to1 (hi));
                const float xn = xFor (now.f[(size_t) f].hz);
                g.setColour (tabColour (tabOfSource (src), look.dark));
                g.drawLine (x0, 186.0f, x1, 186.0f, 3.0f);
                g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre ({ x0, 186.0f }));
                g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre ({ x1, 186.0f }));
                g.drawLine (xn, 181.0f, xn, 191.0f, 3.0f);
            }

            //--- Griffe (bei Modulation: kleiner Ring an der aktuellen Stelle)
            for (int pass = 0; pass < 2; ++pass)
                for (int f = 0; f < f2::maxFilters; ++f)
                {
                    if (! model.used (f) || (pass == 1) != (f == model.filter))
                        continue;
                    const bool sel = f == model.filter;
                    const auto c = pointFor (base, f);
                    const auto m = pointFor (now, f);
                    if (m.getDistanceFrom (c) > 1.5f)
                    {
                        g.setColour (modColour (look).withAlpha (0.8f));
                        g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (m), 1.5f);
                    }
                    const float r = (f == hovered || f == dragging) ? 11.0f * pro::interact::hoverGrow : 11.0f;
                    const float alpha = model.on (f) ? 1.0f : 0.45f;
                    if (dropSource > 0 && f == hovered)
                    {
                        g.setColour (tabColour (tabOfSource (dropSource), look.dark));
                        g.drawEllipse (juce::Rectangle<float> (2.0f * r + 8.0f, 2.0f * r + 8.0f).withCentre (c), 2.0f);
                    }
                    const auto dot = juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (c);
                    g.setColour ((sel ? acc : (look.dark ? juce::Colour (0xff16181b) : juce::Colours::white)).withMultipliedAlpha (alpha));
                    g.fillEllipse (dot);
                    g.setColour ((sel ? lineC : acc).withMultipliedAlpha (alpha));
                    g.drawEllipse (dot.reduced (0.8f), 1.6f);
                    pro::drawText (g, juce::String (f + 1), dot, pro::font (11.0f, pro::Weight::bold, 0.0f, true),
                                   (sel ? T.ink : T.text).withMultipliedAlpha (alpha));
                }

            if (! model.used (0) && ! model.used (1) && ! model.used (2) && ! model.used (3))
                pro::drawText (g, pb::tr ("hint.addFilter"), { 0.0f, 60.0f, 960.0f, 30.0f }, pro::font (13.0f, pro::Weight::semiBold), T.muted);
        }

        //--- Maus --------------------------------------------------------------------
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int h = hit (e.position);
            if (h != hovered) { hovered = h; repaint(); }
            setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
        }

        void mouseExit (const juce::MouseEvent&) override   { hovered = -1; repaint(); }

        void mouseDown (const juce::MouseEvent& e) override
        {
            dragging = hit (e.position);
            if (dragging < 0)
                return;
            model.selectFilter (dragging);
            if (e.mods.isPopupMenu())
            {
                showMenu (dragging);
                dragging = -1;
                return;
            }
            for (auto& id : dragIds (dragging))
                if (auto* p = model.params.getParameter (id))
                    p->beginChangeGesture();
            startHz = getRaw (model.params, f2::id (dragging, "freq"));
            startY = yValue (dragging);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging < 0)
                return;
            const float fine = e.mods.isShiftDown() ? pro::interact::fineFactor : 1.0f;
            const double hz = juce::jlimit ((double) f2::minHz, (double) f2::maxHz,
                                            startHz * std::pow (1000.0, (double) e.getDistanceFromDragStartX() * fine / 924.0));
            setValue (f2::id (dragging, "freq"), (float) hz);
            const float dy = -(float) e.getDistanceFromDragStartY() * fine;
            if (f2::hasGain (model.type (dragging)))
                setValue (f2::id (dragging, "gain"), juce::jlimit (-24.0f, 24.0f, startY + dy / 2.9f));
            else
                setValue (f2::id (dragging, "reso"), juce::jlimit (0.0f, 1.0f, startY + dy / (24.0f * 2.9f)));
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (dragging >= 0)
                for (auto& id : dragIds (dragging))
                    if (auto* p = model.params.getParameter (id))
                        p->endChangeGesture();
            dragging = -1;
            repaint();
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const int h = hit (e.position); h >= 0)
            {
                setOnce (model.params, f2::id (h, "on"), model.on (h) ? 0.0f : 1.0f);
                return;
            }
            for (int f = 0; f < f2::maxFilters; ++f)
                if (! model.used (f))
                {
                    setOnce (model.params, f2::id (f, "freq"), (float) juce::jlimit (20.0, 20000.0, hzFor (e.position.x)));
                    setOnce (model.params, f2::id (f, "on"), 1.0f);
                    setOnce (model.params, f2::id (f, "used"), 1.0f);
                    model.selectFilter (f);
                    return;
                }
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            const int h = hit (e.position);
            if (h < 0)
                return;
            const auto id = f2::hasGain (model.type (h)) ? f2::id (h, "reso") : f2::id (h, "drive");
            if (auto* p = model.params.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + pro::interact::wheelDelta (w, e.mods.isShiftDown()) * 5.0f));
                p->endChangeGesture();
            }
        }

        juce::String getTooltip() override   { return hovered >= 0 ? pb::tr ("tip.curvePoint") : juce::String(); }

        //--- Quellen auf einen Griff ziehen = Frequenz modulieren
        bool isInterestedInDragSource (const SourceDetails& d) override   { return sourceOfDrag (d.description) > 0; }
        void itemDragEnter (const SourceDetails& d) override              { dropSource = sourceOfDrag (d.description); }
        void itemDragMove (const SourceDetails& d) override
        {
            const int h = hit (d.localPosition.toFloat());
            if (h != hovered) { hovered = h; repaint(); }
        }
        void itemDragExit (const SourceDetails&) override                 { dropSource = 0; hovered = -1; repaint(); }
        void itemDropped (const SourceDetails& d) override
        {
            const int src = sourceOfDrag (d.description), f = hit (d.localPosition.toFloat());
            dropSource = 0;
            hovered = -1;
            if (src > 0 && f >= 0)
            {
                model.assign (src, Filter2Engine::targetOf (f, f2::fFreq));
                model.selectFilter (f);
                model.selectTab (tabOfSource (src));
            }
            repaint();
        }

    private:
        /** Farbe der modulierten Kurve: Quelle der ersten Zuweisung. */
        juce::Colour modColour (const pro::Look& look) const
        {
            for (int s = 0; s < numSlots; ++s)
                if (model.slotSource (s) > 0 && model.slotTarget (s) >= 0)
                    return tabColour (tabOfSource (model.slotSource (s)), look.dark);
            return tabColour (model.tab, look.dark);
        }

        juce::String routingText (int routing) const
        {
            if (routing >= f2::leftRight)
                return pb::tr (routing == f2::leftRight ? "hint.routing.leftRight" : "hint.routing.midSide");
            juce::StringArray used;
            for (int f = 0; f < f2::maxFilters; ++f)
                if (model.used (f))
                    used.add (juce::String (f + 1));
            auto s = text (f2::routingNames()[routing]);
            if (! used.isEmpty())
                s << " " << juce::String::charToString ((juce::juce_wchar) 0x00b7) << " " << used.joinIntoString (routing == f2::serial ? " > " : " + ");
            return s;
        }

        Filter2Dsp::Settings modded (Filter2Dsp::Settings s) const
        {
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                auto& fs = s.f[(size_t) f];
                const auto v = [&] (f2::Field field)
                {
                    const int t = Filter2Engine::targetOf (f, field);
                    return model.specs[(size_t) f2::index (f, field)].range.convertFrom0to1 (model.engine.uiNorm[(size_t) t].load());
                };
                fs.hz = v (f2::fFreq);
                fs.reso = v (f2::fReso);
                fs.driveDb = v (f2::fDrive);
                fs.gainDb = v (f2::fGain);
                fs.levelDb = v (f2::fLevel);
            }
            return s;
        }

        bool anyModulated() const
        {
            for (int s = 0; s < numSlots; ++s)
                if (model.slotSource (s) > 0 && model.slotTarget (s) >= 0)
                    return true;
            return false;
        }

        /** Griff auf der Gesamtkurve bei der Frequenz des Filters (wie im Mockup). */
        juce::Point<float> pointFor (const Filter2Dsp::Settings& s, int f) const
        {
            const auto& fs = s.f[(size_t) f];
            const bool channelB = s.routing >= f2::leftRight && f % 2 == 1;   // L/R, M/S: Filter 2 und 4 auf Kanal B
            const auto m = std::abs (Filter2Dsp::totalResponse (s, fs.hz, model.rate(), channelB));
            const float y = yFor ((float) (20.0 * std::log10 (juce::jmax (1.0e-9, m))));
            return { xFor (fs.hz), juce::jlimit (10.0f, 160.0f, y) };
        }

        int hit (juce::Point<float> p) const
        {
            const auto base = Filter2Engine::baseSettings (model.specs, model.raw);
            int best = -1;
            float bestD = 14.0f;
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                if (! model.used (f))
                    continue;
                const float d = pointFor (base, f).getDistanceFrom (p) - (f == model.filter ? 0.5f : 0.0f);
                if (d < bestD) { bestD = d; best = f; }
            }
            return best;
        }

        juce::StringArray dragIds (int f) const
        {
            return { f2::id (f, "freq"), f2::hasGain (model.type (f)) ? f2::id (f, "gain") : f2::id (f, "reso") };
        }

        float yValue (int f) const
        {
            return f2::hasGain (model.type (f)) ? getRaw (model.params, f2::id (f, "gain")) : getRaw (model.params, f2::id (f, "reso"));
        }

        void setValue (const juce::String& id, float v)
        {
            if (auto* p = model.params.getParameter (id))
                p->setValueNotifyingHost (p->convertTo0to1 (v));
        }

        void showMenu (int f)
        {
            juce::PopupMenu types, styles, slopes, m;
            const int t = model.type (f), st = juce::roundToInt (getRaw (model.params, f2::id (f, "style"))),
                      sl = juce::roundToInt (getRaw (model.params, f2::id (f, "slope")));
            auto& p = model.params;
            for (int i = 0; i < f2::typeNames().size(); ++i)
                types.addItem (text (f2::typeNames()[i]), true, i == t, [&p, f, i] { setOnce (p, f2::id (f, "type"), (float) i); });
            for (int i = 0; i < f2::styleNames().size(); ++i)
                styles.addItem (text (f2::styleNames()[i]), true, i == st, [&p, f, i] { setOnce (p, f2::id (f, "style"), (float) i); });
            for (int i = 0; i < f2::slopeNames().size(); ++i)
                slopes.addItem (text (f2::slopeNames()[i]), f2::hasSlope (t), i == sl, [&p, f, i] { setOnce (p, f2::id (f, "slope"), (float) i); });
            m.addSectionHeader (pb::tr ("label.filterN", f + 1));
            m.addItem (pb::tr ("kit.on"), true, model.on (f), [this, f] { setOnce (model.params, f2::id (f, "on"), model.on (f) ? 0.0f : 1.0f); });
            m.addSubMenu (pb::tr ("label.type"), types);
            m.addSubMenu (pb::tr ("label.style"), styles);
            m.addSubMenu (pb::tr ("label.slope"), slopes, f2::hasSlope (t));
            m.addSeparator();
            m.addItem (pb::tr ("menu.remove"), [&p, f] { setOnce (p, f2::id (f, "used"), 0.0f); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
        }

        Model& model;
        int hovered = -1, dragging = -1, dropSource = 0;
        double startHz = 1000.0;
        float startY = 0.0f;
    };

    //==============================================================================
    /** Mittlere Leiste (200..350): Hintergrund, Filter-Kacheln, An/Aus, Entfernen, Typ-Raster. Regler liegen darüber. */
    class FilterBar : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit FilterBar (Model& m) : model (m) {}

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            const auto acc = look.acc();
            g.setColour (look.dark ? juce::Colours::white.withAlpha (0.015f) : juce::Colours::black.withAlpha (0.015f));
            g.fillRect (getLocalBounds());
            g.setColour (T.line);
            g.fillRect (0.0f, 0.0f, (float) getWidth(), 1.0f);

            // Kacheln 1..4
            for (int f = 0; f < f2::maxFilters; ++f)
            {
                const auto r = slotBox (f);
                const bool sel = f == model.filter, used = model.used (f), lit = used && model.on (f);
                g.setColour (sel ? look.A (look.dark ? 0.16f : 0.12f) : T.ctrl);
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (sel ? acc : T.line2);
                g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
                const auto f13 = pro::font (13.0f, pro::Weight::bold, 0.0f, true);
                const float cx = r.getCentreX();
                const auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ cx - 6.0f, r.getCentreY() });
                if (lit)
                {
                    g.setColour (acc.withAlpha (0.45f));
                    g.fillEllipse (led.expanded (2.5f));
                    g.setColour (acc);
                    g.fillEllipse (led);
                }
                else
                {
                    g.setColour (used ? acc : T.faint);
                    g.drawEllipse (led.reduced (0.75f), 1.5f);
                }
                pro::drawText (g, juce::String (f + 1), { cx + 1.0f, r.getY(), 12.0f, r.getHeight() }, f13, used ? T.text : T.faint,
                               juce::Justification::centredLeft);
            }

            const int f = model.filter;
            if (! model.used (f))
            {
                // Filter nicht angelegt: Kapsel zum Anlegen
                const auto r = addBox();
                g.setColour (T.ctrl);
                g.fillRoundedRectangle (r, 13.0f);
                g.setColour (acc);
                g.drawRoundedRectangle (r.reduced (0.5f), 12.5f, 1.0f);
                pro::drawText (g, pro::upper (pb::tr ("label.addFilter")), r, pro::font (10.5f, pro::Weight::bold, 0.12f), look.dark ? acc : T.text);
                return;
            }

            // An/Aus, Entfernen
            const bool on = model.on (f);
            const auto onR = iconBox (0), delR = iconBox (1);
            if (on)
            {
                g.setColour (look.A (0.14f));
                g.fillEllipse (onR);
            }
            g.setColour (on ? acc : T.line2);
            g.drawEllipse (onR.reduced (0.5f), 1.0f);
            stroke (g, "M8 2v5.5M4.4 4.6a5 5 0 1 0 7.2 0", 16.0f, 16.0f, onR.withSizeKeepingCentre (12.0f, 12.0f), 1.9f, on ? (look.dark ? acc : T.text) : T.muted);
            g.setColour (T.line2);
            g.drawEllipse (delR.reduced (0.5f), 1.0f);
            stroke (g, "M3 4.5h10M6.5 4.5V3h3v1.5M4.5 4.5l.6 8.5h5.8l.6-8.5", 16.0f, 16.0f, delR.withSizeKeepingCentre (12.0f, 12.0f), 1.6f, T.muted);

            // Typ
            const auto capF = pro::font (10.5f, pro::Weight::bold, 0.13f);
            pro::drawText (g, pro::upper (pb::tr ("label.type")), { 118.0f, 12.0f, 140.0f, pro::lineHeight (10.5f) }, capF, T.muted);
            const int t = model.type (f);
            static const char* icons[] = { "M1 3H9C13 3 15 5 19 11", "M1 11C5 5 7 3 11 3H19", "M1 11C5 3 8 2 10 2S15 3 19 11",
                                           "M1 3H7C9 3 9 11 10 11S11 3 13 3H19", "M1 9H6C8 9 8 2 10 2S12 9 14 9H19",
                                           "M1 3H5C9 3 9 9 13 9H19", "M1 9H7C11 9 11 3 15 3H19", "M1 7C3 2 5 2 7 7S11 12 13 7S17 2 19 7" };
            static const char* keys[] = { "key.lp", "key.hp", "key.bp", "key.notch", "key.peak", "key.ls", "key.hs", "key.comb" };
            for (int i = 0; i < 8; ++i)
            {
                const auto r = typeBox (i);
                const bool sel = i == t;
                g.setColour (sel ? look.A (look.dark ? 0.18f : 0.12f) : T.ctrl);
                g.fillRoundedRectangle (r, 7.0f);
                if (sel)
                {
                    g.setColour (acc);
                    g.drawRoundedRectangle (r.reduced (0.5f), 6.5f, 1.0f);
                }
                const auto c = sel ? (look.dark ? acc : T.text) : (hoverType == i ? T.text : T.muted);
                stroke (g, icons[i], 20.0f, 12.0f, { r.getCentreX() - 9.0f, r.getY() + 5.0f, 18.0f, 10.0f }, 1.8f, c);
                pro::drawText (g, pb::tr (keys[i]), { r.getX(), r.getY() + 17.0f, r.getWidth(), 10.0f }, pro::font (8.5f, pro::Weight::bold, 0.06f), c);
            }
            pro::drawText (g, text (f2::typeNames()[t]), { 108.0f, typeBox (4).getBottom() + 6.0f, 160.0f, pro::lineHeight (12.5f) },
                           pro::font (12.5f, pro::Weight::bold), T.text);
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            int t = -1;
            for (int i = 0; i < 8; ++i)
                if (typeBox (i).contains (e.position))
                    t = i;
            if (t != hoverType) { hoverType = t; repaint(); }
        }

        void mouseExit (const juce::MouseEvent&) override   { hoverType = -1; repaint(); }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mouseWasClicked())
                return;
            const auto p = e.position;
            auto& params = model.params;
            for (int f = 0; f < f2::maxFilters; ++f)
                if (slotBox (f).contains (p))
                {
                    model.selectFilter (f);
                    repaint();
                    return;
                }
            const int f = model.filter;
            if (! model.used (f))
            {
                if (addBox().contains (p))
                {
                    setOnce (params, f2::id (f, "on"), 1.0f);
                    setOnce (params, f2::id (f, "used"), 1.0f);
                }
                return;
            }
            if (iconBox (0).contains (p))   { setOnce (params, f2::id (f, "on"), model.on (f) ? 0.0f : 1.0f); return; }
            if (iconBox (1).contains (p))   { setOnce (params, f2::id (f, "used"), 0.0f); return; }
            for (int i = 0; i < 8; ++i)
                if (typeBox (i).contains (p))
                {
                    setOnce (params, f2::id (f, "type"), (float) i);
                    return;
                }
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            for (int f = 0; f < f2::maxFilters; ++f)
                if (slotBox (f).contains (p))
                    return pb::tr ("tip.selectFilter", f + 1);
            if (iconBox (0).contains (p))   return pb::tr ("tip.filterOnOff");
            if (iconBox (1).contains (p))   return pb::tr ("tip.removeFilter");
            for (int i = 0; i < 8; ++i)
                if (typeBox (i).contains (p))
                    return text (f2::typeNames()[i]);
            return {};
        }

        /** Regler und Felder dürfen nicht in den Kachel- und Typbereich ragen. */
        bool hitTest (int x, int y) override
        {
            const auto p = juce::Point<float> ((float) x, (float) y);
            for (int f = 0; f < f2::maxFilters; ++f)
                if (slotBox (f).contains (p))
                    return true;
            if (! model.used (model.filter))
                return addBox().contains (p);
            if (iconBox (0).contains (p) || iconBox (1).contains (p))
                return true;
            for (int i = 0; i < 8; ++i)
                if (typeBox (i).contains (p))
                    return true;
            return false;
        }

    private:
        static void stroke (juce::Graphics& g, const char* svg, float vw, float vh, juce::Rectangle<float> box, float sw, juce::Colour c)
        {
            auto p = juce::Drawable::parseSVGPath (svg);
            p.applyTransform (juce::AffineTransform::scale (box.getWidth() / vw, box.getHeight() / vh).translated (box.getX(), box.getY()));
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (sw * box.getWidth() / vw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        static juce::Rectangle<float> slotBox (int f)   { return { 18.0f + (float) (f % 2) * 44.0f, 14.0f + (float) (f / 2) * 38.0f, 38.0f, 32.0f }; }
        static juce::Rectangle<float> iconBox (int i)   { return { 24.0f + (float) i * 34.0f, 94.0f, 26.0f, 26.0f }; }
        static juce::Rectangle<float> addBox()          { return { 120.0f, 60.0f, 200.0f, 26.0f }; }
        static juce::Rectangle<float> typeBox (int i)
        {
            const float top = 12.0f + pro::lineHeight (10.5f) + 6.0f;
            return { 118.0f + (float) (i % 4) * 36.0f, top + (float) (i / 4) * 34.0f, 32.0f, 30.0f };
        }

        Model& model;
        int hoverType = -1;
    };

    //==============================================================================
    /** Untere Leiste (350..520): Reiter der Quellen (mit Griff ⠿), Mini-Anzeige, Ziele. Regler der Quelle liegen darüber. */
    class ModPanel : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit ModPanel (Model& m) : model (m) {}

        void pushFollower (float v)
        {
            history[(size_t) histWrite] = v;
            histWrite = (histWrite + 1) % (int) history.size();
        }

        void paint (juce::Graphics& g) override
        {
            const auto& look = pro::lookOf (*this);
            const auto& T = look.tokens();
            g.setColour (look.dark ? juce::Colours::black.withAlpha (0.18f) : juce::Colours::white.withAlpha (0.4f));
            g.fillRect (getLocalBounds());
            g.setColour (T.line);
            g.fillRect (0.0f, 0.0f, (float) getWidth(), 1.0f);

            //--- Reiter
            for (int t = 0; t < numTabs; ++t)
            {
                const auto r = tabBox (t);
                const auto cc = tabColour (t, look.dark);
                const bool on = t == model.tab;
                if (on)
                {
                    g.setColour (look.dark ? juce::Colours::white.withAlpha (0.04f) : juce::Colours::white);
                    g.fillRoundedRectangle (r, 13.0f);
                }
                g.setColour (on ? cc : T.line2);
                g.drawRoundedRectangle (r.reduced (0.5f), 12.5f, 1.0f);
                drawGrip (g, { r.getX() + 10.0f, r.getY(), 10.0f, r.getHeight() }, cc);
                pro::drawText (g, pro::upper (tabName (t)), { r.getX() + 28.0f, r.getY(), r.getWidth() - 40.0f, r.getHeight() }, tabFont(),
                               on ? T.text : T.muted, juce::Justification::centredLeft);
                if (on)
                {
                    g.setColour (cc);
                    g.fillRoundedRectangle ({ r.getX() + 10.0f, r.getBottom() - 1.0f, r.getWidth() - 20.0f, 2.0f }, 1.0f);
                }
            }

            //--- Mini-Anzeige
            const auto box = visBox();
            g.setColour (look.dark ? juce::Colour (10, 12, 14).withAlpha (0.6f) : juce::Colours::white);
            g.fillRoundedRectangle (box, 10.0f);
            g.setColour (T.line2);
            g.drawRoundedRectangle (box.reduced (0.5f), 10.0f, 1.0f);
            {
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (box.toNearestInt());
                g.addTransform (juce::AffineTransform::translation (box.getX(), box.getY()));
                paintVis (g, look);
            }

            //--- XY: Griffe für X und Y
            if (model.tab == 4)
                for (int k = 0; k < 2; ++k)
                {
                    const auto r = xyGripBox (k);
                    const auto cc = tabColour (4, look.dark);
                    g.setColour (T.ctrl);
                    g.fillRoundedRectangle (r, 12.0f);
                    g.setColour (cc);
                    g.drawRoundedRectangle (r.reduced (0.5f), 11.5f, 1.0f);
                    drawGrip (g, { r.getX() + 10.0f, r.getY(), 10.0f, r.getHeight() }, cc);
                    pro::drawText (g, k == 0 ? "X" : "Y", r.withTrimmedLeft (22.0f).withTrimmedRight (8.0f), pro::font (11.0f, pro::Weight::bold, 0.1f),
                                   look.dark ? cc : T.text);
                }

            //--- Trennlinie und Ziele
            g.setColour (T.line);
            g.fillRect (juce::Rectangle<float> (646.0f, 12.0f, 1.0f, (float) getHeight() - 24.0f));
            const auto cc = tabColour (model.tab, look.dark);
            const auto capF = pro::font (10.5f, pro::Weight::bold, 0.13f);
            pro::drawText (g, pro::upper (pb::tr ("label.targetsOf", tabName (model.tab))), { 664.0f, 12.0f, 180.0f, 24.0f }, capF, T.muted,
                           juce::Justification::centredLeft);
            const auto add = addBox();
            g.setColour (cc);
            g.drawRoundedRectangle (add.reduced (0.5f), 11.5f, 1.0f);
            pro::drawText (g, pro::upper (pb::tr ("label.addTarget")), add, pro::font (10.5f, pro::Weight::bold, 0.12f), look.dark ? cc : T.text);

            const auto rows = targetRows();
            const int shown = juce::jmin ((int) rows.size() - scroll, maxRows);
            for (int i = 0; i < shown; ++i)
            {
                const int s = rows[(size_t) (i + scroll)];
                const auto r = rowBox (i);
                g.setColour (look.dark ? juce::Colours::white.withAlpha (0.03f) : juce::Colours::black.withAlpha (0.025f));
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (T.line);
                g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
                const auto rowC = tabColour (tabOfSource (model.slotSource (s)), look.dark);
                g.setColour (rowC);
                g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ r.getX() + 14.0f, r.getCentreY() }));
                auto name = shortTargetName (model.slotTarget (s));
                if (model.tab == 4)
                    name = (model.slotSource (s) == xyX ? "X " : "Y ") + juce::String::charToString ((juce::juce_wchar) 0x2192) + " " + name;
                pro::drawText (g, name, { r.getX() + 28.0f, r.getY(), sliderBox (i).getX() - r.getX() - 34.0f, r.getHeight() },
                               pro::font (12.0f, pro::Weight::bold), T.text, juce::Justification::centredLeft);
                const auto sl = sliderBox (i);
                const float a = model.slotAmount (s), t0 = (a + 1.0f) * 0.5f;
                g.setColour (T.track);
                g.fillRoundedRectangle ({ sl.getX(), sl.getY() + 7.0f, sl.getWidth(), 2.0f }, 1.0f);
                g.setColour (rowC);
                const float l = juce::jmin (t0, 0.5f) * sl.getWidth(), w = std::abs (t0 - 0.5f) * sl.getWidth();
                g.fillRoundedRectangle ({ sl.getX() + l, sl.getY() + 6.0f, juce::jmax (1.0f, w), 4.0f }, 2.0f);
                g.setColour (T.faint);
                g.fillRect (juce::Rectangle<float> (sl.getCentreX() - 1.0f, sl.getY() + 3.0f, 2.0f, 10.0f));
                const int pct = juce::roundToInt (a * 100.0f);
                const auto v = pct == 0 ? juce::String ("0 %") : pro::fmt::realMinus ((pct > 0 ? "+" : "-") + juce::String (std::abs (pct)) + " %");
                pro::drawText (g, v, { sl.getRight() + 6.0f, r.getY(), 52.0f, r.getHeight() }, pro::font (11.5f, pro::Weight::bold, 0.0f, true),
                               amountDrag == s ? cc : T.text, juce::Justification::centredRight);
                pro::drawText (g, juce::String::charToString ((juce::juce_wchar) 0x00d7), removeBox (i), pro::font (14.0f), T.faint);
            }
            if ((int) rows.size() > maxRows)
                pro::drawText (g, juce::String (scroll + 1) + juce::String::charToString ((juce::juce_wchar) 0x2013) + juce::String (scroll + shown)
                                      + " / " + juce::String ((int) rows.size()),
                               { 664.0f, rowBox (maxRows).getY(), 280.0f, 16.0f }, pro::font (11.0f, pro::Weight::semiBold, 0.0f, true), T.faint,
                               juce::Justification::centredRight);
            else if ((int) rows.size() < maxRows)
                pro::drawText (g, pb::tr (rows.empty() ? "hint.noTarget" : "hint.footer"), { 666.0f, rowBox ((int) rows.size()).getY() + 4.0f, 276.0f, 16.0f },
                               pro::font (11.5f), T.faint, juce::Justification::centredLeft);
        }

        //--- Maus --------------------------------------------------------------------
        void mouseDown (const juce::MouseEvent& e) override
        {
            pressTab = -1;
            const auto p = e.position;
            for (int t = 0; t < numTabs; ++t)
                if (tabBox (t).contains (p))
                {
                    pressTab = t;
                    return;
                }
            if (model.tab == 4)
                for (int k = 0; k < 2; ++k)
                    if (xyGripBox (k).contains (p))
                    {
                        pressGrip = k;
                        return;
                    }
            const auto rows = targetRows();
            for (int i = 0; i < juce::jmin ((int) rows.size() - scroll, maxRows); ++i)
                if (sliderBox (i).expanded (0.0f, 6.0f).contains (p))
                {
                    amountDrag = rows[(size_t) (i + scroll)];
                    amountStart = model.slotAmount (amountDrag);
                    model.params.getParameter (slotId (amountDrag, "amt"))->beginChangeGesture();
                    return;
                }
            if (visBox().contains (p))
                visMouse (p - visBox().getPosition(), true);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            const bool dark = pro::lookOf (*this).dark;
            if (pressTab >= 0 && e.getDistanceFromDragStart() > 4)
            {
                startSourceDrag (*this, sourceOfTab (pressTab), dark);
                pressTab = -1;
                return;
            }
            if (pressGrip >= 0 && e.getDistanceFromDragStart() > 3)
            {
                startSourceDrag (*this, pressGrip == 0 ? xyX : xyY, dark);
                pressGrip = -1;
                return;
            }
            if (amountDrag >= 0)
            {
                const float fine = e.mods.isShiftDown() ? pro::interact::fineFactor : 1.0f;
                const float a = juce::jlimit (-1.0f, 1.0f, amountStart + (float) e.getDistanceFromDragStartX() * 2.0f / sliderW * fine);
                if (auto* q = model.params.getParameter (slotId (amountDrag, "amt")))
                    q->setValueNotifyingHost (q->convertTo0to1 (std::round (a * 100.0f) / 100.0f));
                repaint();
                return;
            }
            if (visBox().contains (e.mouseDownPosition))
                visMouse (e.position - visBox().getPosition(), false);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (amountDrag >= 0)
            {
                model.params.getParameter (slotId (amountDrag, "amt"))->endChangeGesture();
                amountDrag = -1;
                repaint();
                return;
            }
            if (xyDragging)
            {
                for (auto* id : { "xy_x", "xy_y" })
                    model.params.getParameter (id)->endChangeGesture();
                xyDragging = false;
            }
            pressGrip = -1;
            if (pressTab >= 0 && e.mouseWasClicked())
                model.selectTab (pressTab);
            pressTab = -1;
            if (! e.mouseWasClicked())
                return;
            const auto p = e.position;
            if (addBox().contains (p))
            {
                showAddMenu();
                return;
            }
            const auto rows = targetRows();
            for (int i = 0; i < juce::jmin ((int) rows.size() - scroll, maxRows); ++i)
                if (removeBox (i).contains (p))
                {
                    model.clearSlot (rows[(size_t) (i + scroll)]);
                    scroll = juce::jmax (0, juce::jmin (scroll, (int) targetRows().size() - maxRows));
                    repaint();
                    return;
                }
        }

        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            const auto rows = targetRows();
            for (int i = 0; i < juce::jmin ((int) rows.size() - scroll, maxRows); ++i)
                if (sliderBox (i).expanded (0.0f, 6.0f).contains (e.position))
                    setOnce (model.params, slotId (rows[(size_t) (i + scroll)], "amt"), 0.0f);
            if (model.tab == 4 && visBox().contains (e.position))
            {
                setOnce (model.params, "xy_x", 0.0f);
                setOnce (model.params, "xy_y", 0.0f);
            }
        }

        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.position.x < 650.0f)
                return;
            const int n = (int) targetRows().size();
            scroll = juce::jlimit (0, juce::jmax (0, n - maxRows), scroll + (w.deltaY < 0.0f ? 1 : -1));
            repaint();
        }

        juce::String getTooltip() override
        {
            const auto p = getMouseXYRelative().toFloat();
            for (int t = 0; t < numTabs; ++t)
                if (tabBox (t).contains (p))
                    return pb::tr ("tip.grip", tabName (t));
            if (model.tab == 4)
                for (int k = 0; k < 2; ++k)
                    if (xyGripBox (k).contains (p))
                        return pb::tr ("tip.grip", sourceName (k == 0 ? xyX : xyY));
            for (int i = 0; i < maxRows; ++i)
                if (removeBox (i).contains (p))
                    return pb::tr ("tip.removeAssignment");
            return {};
        }

        /** Klicks nur auf Reiter, Anzeige, Griffe und Ziele (die Regler der Quelle liegen eigenständig darüber). */
        bool hitTest (int x, int y) override
        {
            const auto p = juce::Point<float> ((float) x, (float) y);
            if (p.x >= 650.0f || visBox().contains (p))
                return true;
            for (int t = 0; t < numTabs; ++t)
                if (tabBox (t).contains (p))
                    return true;
            return model.tab == 4 && (xyGripBox (0).contains (p) || xyGripBox (1).contains (p));
        }

    private:
        static constexpr int maxRows = 3;
        static juce::Font tabFont()   { return pro::font (10.5f, pro::Weight::bold, 0.14f); }

        juce::Rectangle<float> tabBox (int t) const
        {
            float x = 16.0f;
            for (int i = 0; i < numTabs; ++i)
            {
                const float w = std::ceil (28.0f + pro::textWidth (tabFont(), pro::upper (tabName (i))) + 12.0f);
                if (i == t)
                    return { x, 8.0f, w, 26.0f };
                x += w + 4.0f;
            }
            return {};
        }

        static juce::Rectangle<float> visBox()           { return { 16.0f, 44.0f, 212.0f, 116.0f }; }
        static juce::Rectangle<float> xyGripBox (int k)  { return { 244.0f, 62.0f + (float) k * 34.0f, 56.0f, 24.0f }; }
        juce::Rectangle<float> addBox() const
        {
            const float w = std::ceil (pro::textWidth (pro::font (10.5f, pro::Weight::bold, 0.12f), pro::upper (pb::tr ("label.addTarget"))) + 24.0f);
            return { 944.0f - w, 12.0f, w, 24.0f };
        }
        static juce::Rectangle<float> rowBox (int i)     { return { 664.0f, 46.0f + (float) i * 34.0f, 280.0f, 28.0f }; }
        static juce::Rectangle<float> removeBox (int i)  { const auto r = rowBox (i); return { r.getRight() - 28.0f, r.getY() + 4.0f, 20.0f, 20.0f }; }
        static constexpr float sliderW = 76.0f;
        static juce::Rectangle<float> sliderBox (int i)  { const auto r = rowBox (i); return { r.getRight() - 28.0f - 4.0f - 52.0f - 6.0f - sliderW, r.getY() + 6.0f, sliderW, 16.0f }; }

        /** Kurzname eines Ziels: Filter-Regler als "F1 Frequenz", sonst der Parametername. */
        juce::String shortTargetName (int t) const
        {
            static const char* fieldKeys[] = { "label.freq", "label.resonance", "label.drive", "label.gain", "label.pan", "label.level" };
            if (t >= 0 && t < f2::maxFilters * 6)
                return "F" + juce::String (t / 6 + 1) + " " + pb::tr (fieldKeys[t % 6]);
            return text (model.targetNames[juce::jlimit (0, model.targetNames.size() - 1, t)]);
        }

        std::vector<int> targetRows() const
        {
            std::vector<int> rows;
            for (int s = 0; s < numSlots; ++s)
                if (model.tabHas (model.tab, model.slotSource (s)) && model.slotTarget (s) >= 0)
                    rows.push_back (s);
            return rows;
        }

        void showAddMenu()
        {
            juce::PopupMenu menu;
            const int src = model.tab == 4 ? xyX : sourceOfTab (model.tab);
            // Ziele des gewählten Filters zuerst, dann alle
            juce::PopupMenu all;
            for (int t = 0; t < model.targetNames.size(); ++t)
            {
                const auto name = text (model.targetNames[t]);
                all.addItem (name, [this, src, t] { model.assign (src, t); repaint(); });
            }
            for (auto field : { f2::fFreq, f2::fReso, f2::fDrive, f2::fGain, f2::fPan, f2::fLevel })
            {
                const int t = Filter2Engine::targetOf (model.filter, field);
                menu.addItem (text (model.targetNames[t]), [this, src, t] { model.assign (src, t); repaint(); });
            }
            menu.addSeparator();
            menu.addSubMenu (pb::tr ("menu.allTargets"), all);
            if (model.tab == 4)
            {
                juce::PopupMenu ys;
                for (int t = 0; t < model.targetNames.size(); ++t)
                    ys.addItem (text (model.targetNames[t]), [this, t] { model.assign (xyY, t); repaint(); });
                menu.addSubMenu (pb::tr ("menu.withY"), ys);
            }
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (addBox().toNearestInt())));
        }

        //--- Mini-Anzeige (Koordinaten der Box 212 x 116) --------------------------------
        void paintVis (juce::Graphics& g, const pro::Look& look)
        {
            const auto& T = look.tokens();
            const auto cc = tabColour (model.tab, look.dark);
            const auto ring = look.dark ? juce::Colour (0xff16181b) : juce::Colours::white;
            g.setColour (T.grid2);
            g.fillRect (juce::Rectangle<float> (0.0f, 57.5f, 212.0f, 1.0f));
            juce::Path path;
            juce::Point<float> dot { 6.0f, 58.0f };
            const auto& eng = model.engine;
            if (model.tab <= 1)
            {
                const int k = model.tab;
                const int shape = juce::roundToInt (getRaw (model.params, lfoId (k, "shape")));
                float steps[numSteps];
                for (int s = 0; s < numSteps; ++s)
                    steps[s] = getRaw (model.params, stepId (k, s));
                const double offset = getRaw (model.params, lfoId (k, "phase")) / 360.0;
                const float phase = eng.uiLfoPhase[(size_t) k].load();
                const float nowPh = (float) std::fmod (phase - offset + 1.0, 1.0);
                if (shape == custom)
                {
                    const int cur = juce::jlimit (0, numSteps - 1, (int) (std::fmod (nowPh + offset, 1.0) * numSteps));
                    for (int s = 0; s < numSteps; ++s)
                    {
                        const float v = steps[s];
                        g.setColour (cc.withAlpha (s == cur ? 0.95f : 0.5f));
                        g.fillRoundedRectangle ({ 6.0f + (float) s * 25.5f, v > 0.0f ? 58.0f - v * 50.0f : 58.0f, 21.0f, juce::jmax (2.0f, std::abs (v) * 50.0f) }, 3.0f);
                    }
                    dot = { 6.0f + nowPh * 204.0f, 58.0f - eng.uiSource[(size_t) (k == 0 ? lfo1 : lfo2) - 1].load() * 50.0f };
                }
                else
                {
                    juce::Random rnd (7);
                    float held = 0.0f;
                    int lastCycle = -1;
                    for (int i = 0; i <= 100; ++i)
                    {
                        const double ph = i / 100.0;
                        const int cycle = (int) std::floor ((ph + offset) * 4.0);
                        if (shape == LfoShape::random && cycle != lastCycle) { held = rnd.nextFloat() * 2.0f - 1.0f; lastCycle = cycle; }
                        const float v = Engine::shapeValue (shape, ph + offset, steps, held);
                        const juce::Point<float> pt (6.0f + (float) ph * 200.0f, 58.0f - v * 48.0f);
                        if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
                    }
                    dot = { 6.0f + nowPh * 200.0f, 58.0f - eng.uiSource[(size_t) (k == 0 ? lfo1 : lfo2) - 1].load() * 48.0f };
                }
            }
            else if (model.tab == 2)
            {
                const float at = getRaw (model.params, "env_att"), ho = getRaw (model.params, "env_hold"), re = getRaw (model.params, "env_rel");
                const float xa = 6.0f + std::log10 (at + 1.0f) * 18.0f, xh = 40.0f + std::log10 (ho + 1.0f) * 14.0f;
                path.startNewSubPath (6.0f, 104.0f);
                path.lineTo (xa, 14.0f);
                path.lineTo (juce::jmax (xa, xh), 14.0f);
                path.cubicTo (80.0f + std::log10 (re + 1.0f) * 10.0f, 14.0f, 110.0f + std::log10 (re + 1.0f) * 16.0f, 96.0f, 206.0f, 104.0f);
                const float v = eng.uiSource[(size_t) envelope - 1].load();
                dot = { v > 0.01f ? xa : 6.0f, 104.0f - juce::jlimit (0.0f, 1.0f, v) * 90.0f };
            }
            else if (model.tab == 3)
            {
                const int n = (int) history.size();
                for (int i = 0; i < n; ++i)
                {
                    const float v = history[(size_t) ((histWrite + i) % n)];
                    const juce::Point<float> pt (6.0f + 200.0f * (float) i / (float) (n - 1), 104.0f - juce::jlimit (0.0f, 1.0f, v) * 90.0f);
                    if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
                }
                dot = { 206.0f, 104.0f - juce::jlimit (0.0f, 1.0f, eng.uiSource[(size_t) follower - 1].load()) * 90.0f };
            }
            else
            {
                g.setColour (cc.withAlpha (0.10f));
                g.fillRoundedRectangle ({ 50.0f, 4.0f, 108.0f, 108.0f }, 3.0f);
                path.startNewSubPath (104.0f, 4.0f);
                path.lineTo (104.0f, 112.0f);
                path.startNewSubPath (50.0f, 58.0f);
                path.lineTo (158.0f, 58.0f);
                dot = { 104.0f + getRaw (model.params, "xy_x") * 54.0f, 58.0f - getRaw (model.params, "xy_y") * 54.0f };
            }
            g.setColour (cc);
            g.strokePath (path, juce::PathStrokeType (model.tab == 4 ? 1.0f : 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (cc);
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (dot));
            g.setColour (ring);
            g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre (dot).expanded (1.0f), 2.0f);
            if (model.tab <= 1 && juce::roundToInt (getRaw (model.params, lfoId (model.tab, "shape"))) == custom)
                pro::drawText (g, pro::upper (pb::tr ("label.drawSteps")), { 0.0f, 2.0f, 206.0f, 12.0f }, pro::font (9.0f, pro::Weight::bold, 0.1f), T.faint,
                               juce::Justification::centredRight);
        }

        /** Maus in der Mini-Anzeige: eigene LFO-Form zeichnen bzw. XY-Pad ziehen. */
        void visMouse (juce::Point<float> p, bool down)
        {
            if (model.tab <= 1)
            {
                const int k = model.tab;
                if (juce::roundToInt (getRaw (model.params, lfoId (k, "shape"))) != custom)
                    return;
                const double offset = getRaw (model.params, lfoId (k, "phase")) / 360.0;
                double ph = (p.x - 6.0f) / 204.0f + offset;
                ph -= std::floor (ph);
                const int s = juce::jlimit (0, numSteps - 1, (int) (ph * numSteps));
                setOnce (model.params, stepId (k, s), juce::jlimit (-1.0f, 1.0f, (58.0f - p.y) / 50.0f));
            }
            else if (model.tab == 4)
            {
                if (down)
                {
                    for (auto* id : { "xy_x", "xy_y" })
                        model.params.getParameter (id)->beginChangeGesture();
                    xyDragging = true;
                }
                if (! xyDragging)
                    return;
                for (int k = 0; k < 2; ++k)
                {
                    auto* q = model.params.getParameter (k == 0 ? "xy_x" : "xy_y");
                    const float v = k == 0 ? (p.x - 104.0f) / 54.0f : (58.0f - p.y) / 54.0f;
                    q->setValueNotifyingHost (q->convertTo0to1 (juce::jlimit (-1.0f, 1.0f, v)));
                }
            }
            repaint();
        }

        Model& model;
        std::array<float, 120> history {};
        int histWrite = 0, pressTab = -1, pressGrip = -1, amountDrag = -1, scroll = 0;
        float amountStart = 0.0f;
        bool xyDragging = false;
    };

    //==============================================================================
    /** Schild "Sync" des LFO an einem Bool-Parameter (Kit-GlowTag). */
    using Tag = pro::GlowTag;

    //==============================================================================
    class Editor : public pro::Editor, public juce::DragAndDropContainer
    {
    public:
        Editor (pb::Processor& p, const pbspec::List& specs, const pbspec::Raw& raw, Engine& engine, std::function<double()> sampleRate,
                int initialTab)
            : pro::Editor (p, pro::accentFor ("Filter 2")), model (p.params, specs, raw, engine, std::move (sampleRate)),
              curve (model), bar (model), mod (model)
        {
            model.tab = juce::jlimit (0, numTabs - 1, initialTab);
            auto& c = content();
            c.addAndMakeVisible (curve);
            c.addAndMakeVisible (bar);
            c.addAndMakeVisible (mod);
            model.filterChanged = [this] { rebuildFilter(); };
            model.tabChanged = [this] { rebuildSource(); };
            setFooterItems ({ { "routing" }, { "mix" }, { "output" } });
            setHintKey ("hint.footer");
            rebuildFilter();
            rebuildSource();
            layoutContent();
            tick();
        }

    protected:
        void layoutContent() override
        {
            curve.setBounds (0, 0, designW, (int) sec1Top);
            bar.setBounds (0, (int) sec1Top, designW, (int) (sec2Top - sec1Top));
            mod.setBounds (0, (int) sec2Top, designW, contentH - (int) sec2Top);
            const int s1 = (int) sec1Top, s2 = (int) sec2Top;
            if (slope != nullptr)   slope->setTopCentre (340, s1 + 16);
            if (style != nullptr)   style->setTopCentre (340, s1 + 78);
            if (freq != nullptr)    freq->setTopCentre (498, s1 - 4);
            if (reso != nullptr)    reso->setTopCentre (610, s1 + 16);
            if (drive != nullptr)   drive->setTopCentre (694, s1 + 16);
            if (gain != nullptr)    gain->setTopCentre (778, s1 + 16);
            if (pan != nullptr)     pan->setTopCentre (856, s1 + 22);
            if (level != nullptr)   level->setTopCentre (922, s1 + 22);

            for (auto& f : srcFields)
                if (f.first != nullptr)
                    f.first->setTopCentre (f.second.x, s2 + f.second.y);
            for (auto& k : srcKnobs)
                if (k.first != nullptr)
                    k.first->setTopCentre (k.second.x, s2 + k.second.y);
            if (sync != nullptr)
                sync->setTopCentre (300, s2 + 112);
        }

        void tick() override
        {
            if (model.tab <= 1)
            {
                const bool s = getRaw (model.params, lfoId (model.tab, "sync")) > 0.5f;
                if (s != builtSync)
                    rebuildSource();
            }
            mod.pushFollower (model.engine.uiSource[(size_t) follower - 1].load());
            if (gain != nullptr)
                gain->setActive (f2::hasGain (model.type (model.filter)));
            const bool slopeOn = f2::hasSlope (model.type (model.filter));
            if (slope != nullptr)
            {
                slope->setAlpha (slopeOn ? 1.0f : 0.4f);
                slope->setEnabled (slopeOn);
            }
            const bool used = model.used (model.filter);
            if (used != builtUsed)
                rebuildFilter();
            curve.repaint();
            bar.repaint();
            mod.repaint();
            for (auto* comp : filterControls())
                comp->repaint();
            for (auto& k : srcKnobs)
                if (k.first != nullptr)
                    k.first->repaint();
        }

    private:
        std::vector<juce::Component*> filterControls()
        {
            std::vector<juce::Component*> v;
            for (juce::Component* comp : std::initializer_list<juce::Component*> { slope.get(), style.get(), freq.get(), reso.get(), drive.get(),
                                                                                   gain.get(), pan.get(), level.get() })
                if (comp != nullptr)
                    v.push_back (comp);
            return v;
        }

        void rebuildFilter()
        {
            for (auto* comp : filterControls())
                content().removeChildComponent (comp);
            slope.reset(); style.reset(); freq.reset(); reso.reset(); drive.reset(); gain.reset(); pan.reset(); level.reset();
            const int f = model.filter;
            builtUsed = model.used (f);
            if (builtUsed)
            {
                auto& params = model.params;
                slope = std::make_unique<ArrowField> (params, f2::id (f, "slope"), "label.slope", 92);
                style = std::make_unique<ArrowField> (params, f2::id (f, "style"), "label.style", 92);
                freq = std::make_unique<ModRing> (model, f2::id (f, "freq"));
                reso = std::make_unique<ModKnob> (model, f2::id (f, "reso"), 58);
                drive = std::make_unique<ModKnob> (model, f2::id (f, "drive"), 58);
                gain = std::make_unique<ModKnob> (model, f2::id (f, "gain"), 58);
                pan = std::make_unique<ModKnob> (model, f2::id (f, "pan"), 50);
                level = std::make_unique<ModKnob> (model, f2::id (f, "level"), 50);
                freq->setCaptionKey ("label.freq");
                reso->setCaptionKey ("label.resonance");
                drive->setCaptionKey ("label.drive");
                gain->setCaptionKey ("label.gain");
                pan->setCaptionKey ("label.pan");
                level->setCaptionKey ("label.level");
                for (auto* comp : filterControls())
                    content().addAndMakeVisible (comp);
            }
            layoutContent();
        }

        void rebuildSource()
        {
            for (auto& fl : srcFields)
                if (fl.first != nullptr) content().removeChildComponent (fl.first.get());
            for (auto& k : srcKnobs)
                if (k.first != nullptr) content().removeChildComponent (k.first.get());
            if (sync != nullptr)
                content().removeChildComponent (sync.get());
            srcFields.clear();
            srcKnobs.clear();
            sync.reset();

            auto& params = model.params;
            const auto field = [&] (const juce::String& id, const char* cap, int minWidth, int x, int y)
            {
                srcFields.emplace_back (std::make_unique<ArrowField> (params, id, cap, minWidth), juce::Point<int> (x, y));
            };
            const auto knob = [&] (const juce::String& id, const char* cap, int size, int x, int y)
            {
                auto k = std::make_unique<ModKnob> (model, id, size);
                k->setCaptionKey (cap);
                srcKnobs.emplace_back (std::move (k), juce::Point<int> (x, y));
            };
            switch (model.tab)
            {
                case 0:
                case 1:
                {
                    const int k = model.tab;
                    builtSync = getRaw (params, lfoId (k, "sync")) > 0.5f;
                    field (lfoId (k, "shape"), "label.shape", 72, 300, 50);
                    if (builtSync)
                        field (lfoId (k, "note"), "label.note", 52, 410, 50);
                    else
                        knob (lfoId (k, "rate"), "label.rate", 52, 410, 52);
                    knob (lfoId (k, "phase"), "label.phase", 52, 500, 52);
                    knob (lfoId (k, "smooth"), "label.smooth", 52, 584, 52);
                    sync = std::make_unique<Tag> (params, lfoId (k, "sync"), "label.sync");
                    break;
                }
                case 2:
                    field ("env_trig", "label.trigger", 72, 300, 50);
                    knob ("env_thresh", "label.threshold", 48, 400, 52);
                    knob ("env_att", "label.attack", 48, 466, 52);
                    knob ("env_hold", "label.hold", 48, 532, 52);
                    knob ("env_rel", "label.release", 48, 598, 52);
                    break;
                case 3:
                    knob ("fol_att", "label.attack", 52, 330, 52);
                    knob ("fol_rel", "label.release", 52, 440, 52);
                    knob ("fol_gain", "label.gain", 52, 550, 52);
                    break;
                default:
                    knob ("xy_x", "label.x", 56, 380, 52);
                    knob ("xy_y", "label.y", 56, 490, 52);
                    break;
            }
            for (auto& fl : srcFields)
                content().addAndMakeVisible (fl.first.get());
            for (auto& k : srcKnobs)
                content().addAndMakeVisible (k.first.get());
            if (sync != nullptr)
                content().addAndMakeVisible (sync.get());
            layoutContent();
            mod.repaint();
            curve.repaint();
        }

        Model model;
        CurveView curve;
        FilterBar bar;
        ModPanel mod;
        std::unique_ptr<ArrowField> slope, style;
        std::unique_ptr<ModRing> freq;
        std::unique_ptr<ModKnob> reso, drive, gain, pan, level;
        std::vector<std::pair<std::unique_ptr<ArrowField>, juce::Point<int>>> srcFields;
        std::vector<std::pair<std::unique_ptr<ModKnob>, juce::Point<int>>> srcKnobs;
        std::unique_ptr<Tag> sync;
        bool builtSync = true, builtUsed = true;
    };
}
