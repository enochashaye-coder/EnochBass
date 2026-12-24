// Song sections (identical in Enoch Solo and Enoch Bass). Included by Generator.h, inside namespace enochsolo, after Settings.
// kAutoSections (set by each plugin's Generator.h): without any label, songs over 8 bars take turns verse / chorus (Enoch Bass);
// Enoch Solo only follows sections once you (or LISTEN, or Band Link) set them.
namespace transitions {
enum Section { SEC_Auto = -1, SEC_Intro = 0, SEC_Verse, SEC_Pre, SEC_Chorus, SEC_Bridge, SEC_Solo, SEC_Outro, SEC_Count };
inline const char* sectionName (int s)
{
    static const char* n[] = { "Intro", "Verse", "Pre-chorus", "Chorus", "Bridge", "Solo", "Outro" };
    return (s >= 0 && s < SEC_Count) ? n[s] : "Auto";
}
/** the section of a bar: your label, or Auto (one section per 8 bars, verse and chorus taking turns; a song of 8 bars or less is one verse) */
inline int sectionOf (const Settings& S, int bar)
{
    for (int b = std::min (bar, (int) S.barSection.size() - 1); b >= 0; --b)
        if (S.barSection[(size_t) b] >= 0) return S.barSection[(size_t) b];      // a label holds until the next one
    if (S.bars <= 8 || ! kAutoSections) return SEC_Verse;
    return (bar / 8) % 2 == 0 ? SEC_Verse : SEC_Chorus;
}
inline bool hasSectionLabels (const Settings& S) { for (int v : S.barSection) if (v >= 0) return true; return false; }
/** a song with sections: you labelled some bars, or it is long enough for the automatic verse / chorus (over 8 bars); a short loop
    without labels is one section and keeps your Note Density exactly */
inline bool songHasSections (const Settings& S) { return hasSectionLabels (S) || (kAutoSections && S.bars > 8); }
inline bool sectionStartsAt (const Settings& S, int bar) { return bar > 0 && bar < S.bars && sectionOf (S, bar) != sectionOf (S, bar - 1); }
/** how a section shapes the line when the bar's density is not set by hand */
inline double sectionBusy (int sec)
{
    switch (sec) { case SEC_Intro: return -0.2; case SEC_Verse: return -0.05; case SEC_Pre: return 0.05; case SEC_Chorus: return 0.12;
                   case SEC_Bridge: return 0.0; case SEC_Solo: return 0.1; case SEC_Outro: return -0.2; default: return 0.0; }
}
inline int sectionVel (int sec)
{
    switch (sec) { case SEC_Intro: return -8; case SEC_Verse: return -3; case SEC_Pre: return 2; case SEC_Chorus: return 7; case SEC_Outro: return -8; default: return 0; }
}
/** v3.16 (Enoch Solo): how far a section lifts the intensity of its phrases (range and drive) */
inline double sectionLift (int sec)
{
    switch (sec) { case SEC_Intro: return -0.25; case SEC_Verse: return -0.08; case SEC_Pre: return 0.06; case SEC_Chorus: return 0.18;
                   case SEC_Bridge: return -0.04; case SEC_Solo: return 0.25; case SEC_Outro: return -0.22; default: return 0.0; }
}
} // namespace transitions
