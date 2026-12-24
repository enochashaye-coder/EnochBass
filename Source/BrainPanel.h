#pragma once
// v3.16 / v2.16 ENOCH BRAIN drawer (identical in Enoch Solo and Enoch Bass): LISTEN TO THE SONG, BAND LINK, TAKE COACH.
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "EnochLook.h"
#include "FolderMemory.h"

class BrainPanel : public juce::Component, private juce::Timer
{
public:
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> paintPlate;
    std::function<void (int)> onPickBar;                       // a bar of the coach's chart was clicked
    std::function<void (const juce::String&)> onMessage;

    explicit BrainPanel (EnochSoloProcessor& p) : proc (p)
    {
        const bool bass = juce::String (JucePlugin_Name).contains ("Bass");
        const juce::String line = bass ? "bass line" : "solo", other = bass ? "Enoch Solo" : "Enoch Bass";
        button (listenBtn, "Press this, then play your song in the DAW from bar 1 (or any bar). Enoch hears it through its side-chain input, or the chords as MIDI, and learns the key, "
                           "a chord for every bar, the drum groove and the sections, then writes the " + line + " to fit. Stop the DAW (or press again) when it has heard enough.");
        listenBtn.onClick = [this] { toggleListen(); };
        button (fileBtn, "No side-chain in your DAW? Bounce the song (starting exactly on a bar line) and choose the file here, or drop it on this column. The project tempo is used.");
        fileBtn.onClick = [this] { chooseFile(); };
        toggle (tChords, "lisChords", "Learn the key and the chords"); toggle (tGroove, "lisGroove", "Learn where the drums hit: Groove Lock follows them");
        toggle (tSections, "lisSections", "Learn the sections from how loud the song is: calm intros, bigger choruses");
        toggle (tBand, "bandLink", "Follow " + other + " in this project: its key, chords, length, start bar and sections. Turn it on in one of the two, and that one follows the other. "
                + (bass ? juce::String ("The coach then also hears where the two parts clash.") : juce::String ("The solo also locks to the bass line's rhythm, and the coach hears where the two parts clash.")));
        button (bestBtn, "Writes hundreds of takes with your settings in a moment, listens to each one, and keeps the best. Your chords stay. Undo brings the old take back.");
        bestBtn.onClick = [this] { say (proc.bestTake()); };
        button (fixBtn, "Finds the two weakest bars of this take and writes them again until they are better. Locked bars and phrases are left alone. Undo brings the old bars back.");
        fixBtn.onClick = [this] { say (proc.fixWeakBars()); };
        button (tasteBtn, "Enoch learns your taste from the takes you drag out, save or star, and BEST TAKE leans toward takes like them. Click to forget it and start fresh.");
        tasteBtn.onClick = [this] { proc.forgetTaste(); say ("Your taste was forgotten: Enoch starts learning it again."); };
        for (auto* l : { &lisMsg, &bandMsg, &tipMsg })
        {
            l->setFont (EnochLookAndFeel::fnt (12.f)); l->setJustificationType (juce::Justification::topLeft); l->setMinimumHorizontalScale (0.85f);
            l->setColour (juce::Label::textColourId, EnochLookAndFeel::text().withAlpha (0.85f)); addAndMakeVisible (*l);
        }
    }

    void visibilityChanged() override { if (isVisible()) { timerCallback(); startTimerHz (12); } else stopTimer(); }

    void toggleListen()
    {
        const int s = proc.listenState();
        if (s == EnochSoloProcessor::LS_Armed || s == EnochSoloProcessor::LS_Hearing) proc.stopListening();
        else if (s != EnochSoloProcessor::LS_Thinking) proc.startListening();
        timerCallback();
    }
    bool dropFile (const juce::File& f, juce::Point<int> at) { if (! isVisible() || ! col[0].contains (at)) return false; proc.learnSongFile (f); return true; }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (3.f);
        g.setColour (juce::Colour (0xff1a1d23)); g.fillRoundedRectangle (b, 7.f);          // nothing of the roll shines through
        if (paintPlate) paintPlate (g, b); else { g.setColour (juce::Colour (0xff24262b)); g.fillRoundedRectangle (b, 7.f); }
        const auto accent = EnochLookAndFeel::of (*this).accent;
        static const char* heads[] = { "1  LISTEN TO THE SONG", "2  BAND LINK", "3  TAKE COACH" };
        for (int i = 0; i < 3; ++i)
        {
            auto c = col[i].toFloat(); g.setColour (juce::Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (c, 6.f);
            g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawRoundedRectangle (c.reduced (0.5f), 6.f, 1.f);
            g.setColour (accent.interpolatedWith (juce::Colours::white, 0.2f)); g.setFont (EnochLookAndFeel::fnt (12.5f, "Bold", 0.07f));
            g.drawText (heads[i], col[i].reduced (12, 0).removeFromTop (30), juce::Justification::centredLeft);
        }
        // how loud the song comes in
        {
            auto m = meter.toFloat(); g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (m, 3.f);
            const int s = proc.listenState(); const bool on = s == EnochSoloProcessor::LS_Armed || s == EnochSoloProcessor::LS_Hearing;
            const float db = juce::Decibels::gainToDecibels (on ? proc.listenLevel() : 0.f, -60.f), u = juce::jlimit (0.f, 1.f, (db + 60.f) / 60.f);
            if (u > 0.01f) { g.setColour (juce::Colour (0xff35d08a)); g.fillRoundedRectangle (m.withWidth (juce::jmax (4.f, m.getWidth() * u)), 3.f); }
        }
        paintCoach (g, accent);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 10); const int gap = 8, w = (r.getWidth() - 2 * gap) * 30 / 100;
        col[0] = r.removeFromLeft (w); r.removeFromLeft (gap); col[1] = r.removeFromLeft ((r.getWidth() - gap) * 30 / 70); r.removeFromLeft (gap); col[2] = r;
        {
            auto c = col[0].reduced (12, 0); c.removeFromTop (30); auto row = c.removeFromTop (30);
            fileBtn.setBounds (row.removeFromRight (104).reduced (0, 1)); row.removeFromRight (6); listenBtn.setBounds (row.reduced (0, 1));
            c.removeFromTop (6); meter = c.removeFromTop (7); c.removeFromTop (5);
            auto t = c.removeFromTop (24); const int tw = t.getWidth() / 3; tChords.setBounds (t.removeFromLeft (tw)); tGroove.setBounds (t.removeFromLeft (tw)); tSections.setBounds (t);
            c.removeFromTop (4); c.removeFromBottom (6); lisMsg.setBounds (c);
        }
        { auto c = col[1].reduced (12, 0); c.removeFromTop (32); tBand.setBounds (c.removeFromTop (26)); c.removeFromTop (8); c.removeFromBottom (6); bandMsg.setBounds (c); }
        {
            auto c = col[2].reduced (12, 0); auto head = c.removeFromTop (30); tasteBtn.setBounds (head.removeFromRight (150).reduced (0, 4));
            auto btn = c.removeFromBottom (36).withTrimmedBottom (6); fixBtn.setBounds (btn.removeFromRight (btn.getWidth() / 2 - 3)); btn.removeFromRight (6); bestBtn.setBounds (btn);
            tipMsg.setBounds (c.removeFromBottom (34)); chart = c.removeFromBottom (juce::jmax (18, c.getHeight() - 74)).reduced (0, 4);
            scoreR = c.removeFromLeft (84); partsR = c.withTrimmedLeft (10);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! chart.contains (e.getPosition()) || shown.bar.empty()) return;
        const int b = juce::jlimit (0, (int) shown.bar.size() - 1, (int) ((float) (e.x - chart.getX()) / (float) chart.getWidth() * (float) shown.bar.size())); if (onPickBar) onPickBar (b);
    }

private:
    void button (juce::TextButton& b, const juce::String& tip) { b.setTooltip (tip); addAndMakeVisible (b); }
    void toggle (juce::ToggleButton& t, const char* id, const juce::String& tip)
    { t.setTooltip (tip); addAndMakeVisible (t); if (auto* pr = proc.apvts.getParameter (id)) atts.push_back (std::make_unique<juce::ButtonParameterAttachment> (*pr, t)); }
    void say (const juce::String& m) { note = m; noteUntil = juce::Time::getMillisecondCounter() + 9000; if (onMessage) onMessage (m); timerCallback(); }

    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose a bounce of your song (it has to start on a bar line)", enochsolo::lastFolder ("song", juce::File::getSpecialLocation (juce::File::userMusicDirectory)), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
        juce::Component::SafePointer<BrainPanel> self (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [self] (const juce::FileChooser& fc)
        { const auto f = fc.getResult(); if (self == nullptr || ! f.existsAsFile()) return; enochsolo::rememberFolder ("song", f); self->proc.learnSongFile (f); });
    }

    static juce::Colour gradeColour (double v) { return v < 55 ? juce::Colour (0xffe0523f) : v < 72 ? juce::Colour (0xffe8a33a) : juce::Colour (0xff35d08a); }

    void paintCoach (juce::Graphics& g, juce::Colour accent)
    {
        juce::ignoreUnused (accent);
        if (! shown.valid) { g.setColour (EnochLookAndFeel::dim()); g.setFont (EnochLookAndFeel::fnt (13.f)); g.drawText ("No notes to listen to yet", scoreR.getUnion (partsR), juce::Justification::centredLeft); return; }
        g.setColour (gradeColour (shown.total)); g.setFont (EnochLookAndFeel::fnt (44.f, "ExtraBold")); g.drawText (juce::String (juce::roundToInt (shown.total)), scoreR.withTrimmedBottom (14), juce::Justification::centredLeft);
        g.setColour (EnochLookAndFeel::dim()); g.setFont (EnochLookAndFeel::fnt (10.f, "SemiBold", 0.06f)); g.drawText ("OUT OF 100", scoreR.withTrimmedTop (scoreR.getHeight() - 14), juce::Justification::centredLeft);
        auto r = partsR; const int n = enochsolo::critic::C_Count, h = r.getHeight() / n;
        for (int i = 0; i < n; ++i)
        {
            auto row = r.removeFromTop (h); const double v = shown.part[(size_t) i];
            g.setColour (EnochLookAndFeel::dim()); g.setFont (EnochLookAndFeel::fnt (10.f, "SemiBold", 0.05f)); g.drawText (enochsolo::critic::partName (i), row.removeFromLeft (70), juce::Justification::centredLeft);
            g.setColour (EnochLookAndFeel::text()); g.setFont (EnochLookAndFeel::fnt (11.f, "SemiBold")); g.drawText (juce::String (juce::roundToInt (v)), row.removeFromRight (26), juce::Justification::centredRight);
            auto bar = row.toFloat().withSizeKeepingCentre ((float) row.getWidth() - 8.f, 6.f);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (bar, 3.f); g.setColour (gradeColour (v)); g.fillRoundedRectangle (bar.withWidth (juce::jmax (3.f, bar.getWidth() * (float) (v / 100.0))), 3.f);
        }
        const int N = (int) shown.bar.size(); if (N < 1) return;
        auto ch = chart.toFloat(); g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (ch, 3.f);
        const float w = ch.getWidth() / (float) N;
        for (int b = 0; b < N; ++b)
        {
            const double v = shown.bar[(size_t) b]; if (v < 0) continue; const float hh = juce::jmax (3.f, (ch.getHeight() - 4.f) * (float) (v / 100.0));
            g.setColour (gradeColour (v).withAlpha (0.85f)); g.fillRect (ch.getX() + (float) b * w + juce::jmin (1.5f, w * 0.15f), ch.getBottom() - 2.f - hh, juce::jmax (1.f, w - juce::jmin (3.f, w * 0.3f)), hh);
            if (w >= 16.f) { g.setColour (juce::Colours::black.withAlpha (0.75f)); g.setFont (EnochLookAndFeel::fnt (9.f, "Bold")); g.drawText (juce::String (b + 1), juce::Rectangle<float> (ch.getX() + (float) b * w, ch.getBottom() - 14.f, w, 11.f), juce::Justification::centred); }
        }
    }

    void timerCallback() override
    {
        const int s = proc.listenState(); using P = EnochSoloProcessor;
        listenBtn.setButtonText (s == P::LS_Armed ? "WAITING FOR PLAY..." : s == P::LS_Hearing ? "HEARING BAR " + juce::String ((int) proc.listenBars() + 1) + "  (STOP)" : s == P::LS_Thinking ? "THINKING..." : "LISTEN");
        listenBtn.setToggleState (s == P::LS_Armed || s == P::LS_Hearing, juce::dontSendNotification); fileBtn.setEnabled (s != P::LS_Thinking);
        juce::String m = proc.listenMessage();
        if (s == P::LS_Hearing) m = proc.listenLevel() < 0.0005f ? "I hear nothing yet: send your song (or its chord track) to Enoch's side-chain input, or play its chords in as MIDI." : "Listening. Let it play through, then stop the DAW.";
        if (m.isEmpty()) m = "Route your song into Enoch's side-chain input, press LISTEN and play it once. Enoch learns its key, chords, drum groove and sections.";
        set (lisMsg, m); set (bandMsg, proc.bandStatus());
        shown = proc.coach();
        const bool own = note.isNotEmpty() && juce::Time::getMillisecondCounter() < noteUntil; set (tipMsg, own ? note : shown.tips.empty() ? juce::String() : juce::String (shown.tips[0]));
        const int t = proc.tasteCount(); tasteBtn.setButtonText (t > 0 ? "TASTE: " + juce::String (t) + (t == 1 ? " take" : " takes") : "TASTE: learning"); tasteBtn.setEnabled (t > 0);
        repaint();
    }
    static void set (juce::Label& l, const juce::String& t) { if (l.getText() != t) { l.setText (t, juce::dontSendNotification); l.setTooltip (t); } }

    EnochSoloProcessor& proc;
    juce::TextButton listenBtn { "LISTEN" }, fileBtn { "SONG FILE..." }, bestBtn { "BEST TAKE" }, fixBtn { "FIX WEAK BARS" }, tasteBtn { "TASTE" };
    juce::ToggleButton tChords { "Chords" }, tGroove { "Groove" }, tSections { "Sections" }, tBand { "Play as one band" };
    juce::Label lisMsg, bandMsg, tipMsg;
    juce::Rectangle<int> col[3], meter, chart, scoreR, partsR;
    enochsolo::critic::Critique shown; juce::String note; juce::uint32 noteUntil = 0;
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> atts;
    std::unique_ptr<juce::FileChooser> chooser;
};
