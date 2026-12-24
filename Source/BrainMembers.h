// v3.16 / v2.16 ENOCH BRAIN: LISTEN, BAND LINK and TAKE COACH (identical in Enoch Solo and Enoch Bass).
// Included inside class EnochSoloProcessor (PluginProcessor.h); the code is in Brain.h, included at the end of PluginProcessor.cpp.
public:
    // ---- LISTEN: play the song once with its audio on the side-chain (or MIDI into the plugin) and Enoch learns key, chords, groove, sections
    enum ListenState { LS_Idle = 0, LS_Armed, LS_Hearing, LS_Thinking, LS_Done, LS_Failed };
    void startListening();
    void stopListening();                                  // done hearing: work out the map (does nothing when nothing was heard)
    int  listenState() const { return lisState.load(); }
    float listenLevel() const { return lisLevel.load(); }
    double listenBars() const { return lisBars.load(); }
    juce::String listenMessage() const { return lisMessage; }
    /** the same from a bounce of the song (WAV / AIFF / FLAC / MP3; bar 1 = the start of the file, at the project's tempo) */
    void learnSongFile (const juce::File& f);
    bool installSongMap (const enochsolo::SongMap& m, int startBarIdx, juce::String& message);     // what LISTEN learned becomes the take's settings

    // ---- BAND LINK: follow the other Enoch plugin's key, chords, length, start bar and sections, and play with it
    juce::String bandStatus() const;
    bool bandConnected() const { return bandSame && ! bandSet.notes.empty(); }
    void pollBand (bool now = false);                      // about once a second, on the timer
    const std::vector<enochsolo::critic::BandNote>& bandNotes() const { return bandNotesV; }

    // ---- TAKE COACH
    const enochsolo::critic::Critique& coach();            // of the take on screen (worked out once per take)
    juce::String bestTake (int tries = 400);                // writes many takes and keeps the best one; one undo step
    juce::String fixWeakBars (int howMany = 2);            // writes the weakest unlocked bars again until they are better; one undo step
    void learnTaste (double weight);                       // the take on screen is one you keep (dragged, saved, starred)
    int tasteCount() const { return tasteN; }
    void forgetTaste();
private:
    std::vector<float> lisBuf; std::atomic<size_t> lisN { 0 }; int lisDec = 2, lisDecPos = 0; float lisAcc = 0;
    struct LisNote { double on = 0, off = -1; int pitch = 60; float vel = 0.7f; };
    std::array<LisNote, 8192> lisNotes; std::atomic<int> lisNoteN { 0 }; std::array<int, 128> lisHeld {};
    std::atomic<int> lisState { 0 }; std::atomic<float> lisLevel { 0.f }; std::atomic<double> lisBars { 0.0 };
    std::atomic<bool> lisDone { false }, lisJumped { false };
    double lisStart = 0, lisNext = 0, lisBpm = 120, lisBarBeats = 4, lisSr = 22050; int lisMaxBars = 32;
    juce::String lisMessage; juce::SpinLock lisLock;
    std::map<uint64_t, uint64_t> chordSeedOf;             // takes whose chords come from another seed (BEST TAKE keeps the chords while it looks for a line)
    void fillShareHarmony (enochx::GhostSet& g) const;
    void runListen (const juce::MidiBuffer& midi, int n, bool playing, double ppq, double bpm);    // audio thread
    void finishListening();
    enochx::GhostSet bandSet; juce::Time bandStamp; bool bandSame = false; juce::uint32 bandPollAt = 0; juce::String bandDone;
    std::vector<enochsolo::critic::BandNote> bandNotesV; std::shared_ptr<const enochsolo::RefProfile> bandGroove;
    void followBand(); void mapBand (double len, int startBar); juce::String bandPlace;
    enochsolo::critic::Critique coachNow; int coachNumber = -1; bool coachBand = false;
    enochsolo::critic::Features taste {}; int tasteN = 0, tasteInst = -1; bool tasteLoaded = false;
    void loadTaste(); int tasteShown = -1;
