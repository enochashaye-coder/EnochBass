#pragma once
// v3.16 / v2.16 ENOCH BRAIN (identical in Enoch Solo and Enoch Bass): the processor side of LISTEN, BAND LINK and TAKE COACH.
// Included once, at the end of PluginProcessor.cpp. Offline: nothing here uses the internet.

//============================================================================== LISTEN
void EnochSoloProcessor::startListening()
{
    if (lisState.load() == LS_Thinking) return;
    const juce::SpinLock::ScopedLockType lk (lisLock);
    lisState.store (LS_Idle);
    const auto s = currentSettings();
    lisBarBeats = s.tsNum * 4.0 / std::max (1, s.tsDen);
    lisMaxBars = 128;
    lisDec = juce::jmax (1, (int) std::lround (sr / 22050.0)); lisSr = sr / lisDec;
    // room for the whole capture, taken here and not on the audio thread (at most six minutes)
    const double secs = juce::jmin (360.0, (lisMaxBars + 1) * lisBarBeats * 60.0 / juce::jlimit (20.0, 400.0, hostBpm.load()));
    lisBuf.assign ((size_t) (secs * lisSr) + 16, 0.f);
    lisN.store (0); lisNoteN.store (0); lisHeld.fill (-1); lisDecPos = 0; lisAcc = 0; lisBars.store (0.0); lisDone.store (false); lisJumped.store (false);
    lisMessage = "Press play in your DAW from the bar where the song starts.";
    lisState.store (LS_Armed);
}

void EnochSoloProcessor::stopListening()
{
    if (lisState.load() == LS_Armed) { lisState.store (LS_Idle); lisMessage = juce::String(); return; }
    if (lisState.load() == LS_Hearing) lisDone.store (true);
}

void EnochSoloProcessor::runListen (const juce::MidiBuffer& midi, int n, bool playing, double ppq, double bpm)
{
    if (lisState.load() == LS_Idle) return;
    const juce::SpinLock::ScopedTryLockType lk (lisLock);          // the editor is setting the capture up: never wait for it
    if (! lk.isLocked()) return;
    const int st = lisState.load();
    if (st != LS_Armed && st != LS_Hearing) return;
    const float* x = scBuf.getReadPointer (0); const bool haveAudio = n <= scBuf.getNumSamples();
    { const float pk = haveAudio ? scBuf.getMagnitude (0, 0, n) : 0.f; lisLevel.store (juce::jmax (pk, lisLevel.load() * 0.9f)); }
    if (lisDone.load()) return;                                    // the timer takes it from here
    const double beatsPerSample = bpm / (60.0 * sr);
    int from = 0;
    if (st == LS_Armed)
    {
        if (! playing) return;
        // start exactly on a bar line, so bar 1 of the map is a bar of the project
        const double bar = std::ceil (ppq / lisBarBeats - 1.0e-6) * lisBarBeats;
        const double wait = (bar - ppq) / beatsPerSample;
        if (wait >= n) return;
        from = juce::jlimit (0, n - 1, (int) std::lround (wait));
        lisStart = bar; lisBpm = bpm; lisNext = ppq;
        lisState.store (LS_Hearing);
    }
    // stopped, jumped (loop) or another tempo: what was heard so far is one clean piece
    if (! playing || std::abs (ppq - lisNext) > juce::jmax (0.05, 1.5 * n * beatsPerSample) || std::abs (bpm - lisBpm) > 0.5) { lisJumped.store (playing); lisDone.store (true); return; }
    lisNext = ppq + n * beatsPerSample;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage(); if (! m.isNoteOnOrOff() || m.getChannel() == 10) continue;
        const double at = ppq + meta.samplePosition * beatsPerSample - lisStart; const int p = m.getNoteNumber();
        if (lisHeld[(size_t) p] >= 0) { lisNotes[(size_t) lisHeld[(size_t) p]].off = at; lisHeld[(size_t) p] = -1; }
        const int k = lisNoteN.load();
        if (m.isNoteOn() && at >= -0.01 && k < (int) lisNotes.size()) { lisNotes[(size_t) k] = { juce::jmax (0.0, at), -1.0, p, m.getFloatVelocity() }; lisHeld[(size_t) p] = k; lisNoteN.store (k + 1); }
    }
    size_t w = lisN.load();
    for (int i = from; i < n; ++i)
    {
        lisAcc += haveAudio ? x[i] : 0.f;
        if (++lisDecPos >= lisDec) { if (w < lisBuf.size()) lisBuf[w++] = lisAcc / (float) lisDec; lisAcc = 0; lisDecPos = 0; }
    }
    lisN.store (w);
    const double bars = (lisNext - lisStart) / lisBarBeats; lisBars.store (bars);
    if (w >= lisBuf.size() || bars >= lisMaxBars) lisDone.store (true);
}

void EnochSoloProcessor::finishListening()
{
    const juce::SpinLock::ScopedLockType lk (lisLock);
    lisDone.store (false);
    const int bars = (int) std::floor (lisBars.load() + 0.12);
    const int startIdx = juce::jlimit (0, 127, (int) std::lround (lisStart / juce::jmax (0.5, lisBarBeats)));
    auto fail = [this] (const juce::String& m) { lisMessage = m; lisState.store (LS_Failed); };
    if (bars < 2) { fail ("That was too short: let at least 2 bars play."); return; }
    lisState.store (LS_Thinking); lisMessage = "Working out the key, the chords and the groove...";
    std::vector<float> mono (lisBuf.begin(), lisBuf.begin() + (long) juce::jmin (lisN.load(), lisBuf.size()));
    { const size_t want = (size_t) (bars * lisBarBeats * 60.0 / lisBpm * lisSr); if (mono.size() > want) mono.resize (want); }
    std::vector<ChordNote> notes; const double total = bars * lisBarBeats;
    for (int i = 0; i < lisNoteN.load(); ++i) { const auto& q = lisNotes[(size_t) i]; if (q.on >= total) continue; notes.push_back ({ q.on, juce::jmax (0.05, (q.off < 0 ? total : juce::jmin (q.off, total)) - q.on), q.pitch, q.vel }); }
    lisBuf = {};
    ++loadingJobs; auto token = alive;
    loader.addJob ([this, token, mono = std::move (mono), notes = std::move (notes), rate = lisSr, bpm = lisBpm, bb = lisBarBeats, bars, startIdx]
    {
        SongMap m = mapSong (mono, rate, bpm, bb, bars);
        if ((! m.ok || notes.size() >= 12) && notes.size() >= 3)                   // MIDI played into Enoch says exactly which notes: it wins for the chords
        {
            auto r = detectChordsFromNotes (notes, bb, bars);
            if (r.ok) { m.chords = r; m.ok = true; if (! m.groove || m.groove->notes.size() < 4) m.groove.reset(); }
        }
        juce::MessageManager::callAsync ([this, token, m, startIdx]
        {
            if (! token->load()) return;
            --loadingJobs;
            juce::String msg; const bool ok = m.ok && installSongMap (m, startIdx, msg);
            lisMessage = ok ? msg : (m.error.empty() ? juce::String ("I could not find the chords.") : juce::String (m.error)) + " Route the song (or its chords) into Enoch's side-chain input, or use SONG FILE.";
            lisState.store (ok ? LS_Done : LS_Failed);
        });
    });
}

void EnochSoloProcessor::learnSongFile (const juce::File& f)
{
    if (lisState.load() == LS_Thinking) return;
    lisState.store (LS_Thinking); lisMessage = "Reading " + f.getFileName() + "...";
    const auto s = currentSettings(); const double bb = s.tsNum * 4.0 / std::max (1, s.tsDen), bpm = hostBpm.load() > 20.0 ? hostBpm.load() : 120.0;
    ++loadingJobs; auto token = alive; const int startIdx = getI (apvts, "startBar");
    loader.addJob ([this, token, f, bb, bpm, startIdx]
    {
        std::vector<float> mono; double rate = 0; juce::String err; SongMap m;
        if (readAudioMono (f, 129.0 * bb * 60.0 / bpm, mono, rate, err)) m = mapSong (mono, rate, bpm, bb, 128); else m.error = err.toStdString();
        juce::MessageManager::callAsync ([this, token, m, startIdx]
        {
            if (! token->load()) return;
            --loadingJobs;
            juce::String msg; const bool ok = m.ok && installSongMap (m, startIdx, msg);
            lisMessage = ok ? msg : juce::String (m.error); lisState.store (ok ? LS_Done : LS_Failed);
        });
    });
}

bool EnochSoloProcessor::installSongMap (const SongMap& m, int startBarIdx, juce::String& message)
{
    const auto& r = m.chords; if (! r.ok || r.bars < 1) return false;
    const bool useChords = getB (apvts, "lisChords"), useGroove = getB (apvts, "lisGroove"), useSections = getB (apvts, "lisSections");
    pushUndo(); undoStack.back().startBar = getI (apvts, "startBar");
    int lenIdx = kNumBarValues - 1; for (int i = 0; i < kNumBarValues; ++i) if (kBarValues[i] >= r.bars) { lenIdx = i; break; }
    const int bars = kBarValues[lenIdx];
    loadingState = true;
    setParam ("bars", (float) lenIdx); setParam ("startBar", (float) startBarIdx);
    if (useChords) { setParam ("key", (float) r.keyRoot); setParam ("scale", (float) (r.minor ? SC_Minor : SC_Major)); setParam ("harmony", 2.f); }
    loadingState = false;
    if (useChords) { barChords.assign ((size_t) bars, BarChord()); for (int b = 0; b < bars; ++b) barChords[(size_t) b] = r.chords[(size_t) (b % r.bars)]; }
    if (useGroove && m.groove && m.groove->valid()) { grooveProfile = m.groove; }
    barSection.clear(); int nSec = 0;
    if (useSections && ! m.section.empty()) { barSection.assign ((size_t) bars, -1); for (int b = 0; b < (int) m.section.size() && b < bars; ++b) { barSection[(size_t) b] = m.section[(size_t) b]; if (m.section[(size_t) b] >= 0) ++nSec; } }
    phraseLocks.clear(); phraseCuts.clear(); barBusy.clear(); barSpeed.clear(); chordStatus = juce::String();
    needRegen = false; needFinalize = false; clearBarChordsPending = false;
    regenerate (true, true);
    message = juce::String (r.bars) + " bars heard";
    if (useChords) message << ": " << kNoteNames[r.keyRoot] << (r.minor ? " minor" : " major") << ", " << juce::String (r.text).substring (0, 90) << (r.text.size() > 90 ? " ..." : "");
    if (useGroove && m.groove && m.groove->valid()) message << ". Groove: " << (int) m.groove->notes.size() << " drum hits";
    if (nSec > 0) message << ". " << nSec << " sections";
    message << ".";
    return true;
}

//============================================================================== BAND LINK
void EnochSoloProcessor::pollBand (bool now)
{
    const auto t = juce::Time::getMillisecondCounter();
    if (! now && t - bandPollAt < 1000) return;
    bandPollAt = t;
    if (! getB (apvts, "bandLink")) { if (! bandNotesV.empty()) { bandNotesV.clear(); bandGroove.reset(); coachNumber = -1; } bandSame = false; bandDone = juce::String(); return; }
    const auto before = bandStamp;
    if (! enochx::readOtherShare (JucePlugin_Name, bandSet, bandStamp) || ! bandSet.sameProcess)
    {
        if (bandSame || ! bandNotesV.empty()) { bandNotesV.clear(); bandGroove.reset(); coachNumber = -1; }
        bandSame = false; return;                                  // only a plugin in this DAW leads: never one of another session
    }
    const bool first = ! bandSame; bandSame = true;
    const auto place = juce::String (master.lengthBeats, 3) + "/" + juce::String (getI (apvts, "startBar"));      // where this take sits: a new length or start bar moves the band under it
    if (! first && bandStamp == before && place == bandPlace && ! now) return;
    followBand();
    mapBand (master.lengthBeats, getI (apvts, "startBar"));
    bandPlace = juce::String (master.lengthBeats, 3) + "/" + juce::String (getI (apvts, "startBar"));
}

/** the other plugin's notes on this take's timeline (both can start at another bar, and the shorter one repeats) */
void EnochSoloProcessor::mapBand (double len, int startBar)
{
    bandNotesV.clear(); bandGroove.reset(); coachNumber = -1;
    const double shift = (bandSet.startBar - startBar) * juce::jmax (0.5, bandSet.barBeats);
    if (bandSet.lengthBeats > 0.01)
        for (double off = shift - std::ceil (juce::jmax (0.0, shift) / bandSet.lengthBeats) * bandSet.lengthBeats; off < len && bandNotesV.size() < 20000; off += bandSet.lengthBeats)
            for (auto& g : bandSet.notes) { if (g.track == 2) continue; const double a = g.start + off; if (a >= -1.0e-6 && a < len - 1.0e-6) bandNotesV.push_back ({ a, g.length, g.pitch }); }
    std::sort (bandNotesV.begin(), bandNotesV.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    // the solo locks to the bass line's rhythm when no groove loop is loaded (the bass never chases the solo)
    if (! juce::String (JucePlugin_Name).contains ("Bass") && bandNotesV.size() >= 4)
    {
        auto rp = std::make_shared<RefProfile>(); rp->name = "Enoch Bass"; rp->fromMidi = true; rp->bpm = 120.0; rp->phase = 0.0; rp->lengthSec = len * 0.5;
        for (auto& b : bandNotesV) rp->notes.push_back ({ b.start * 0.5, juce::jmax (0.03, b.length * 0.5), 0.8f, b.pitch });
        bandGroove = rp;
    }
}

void EnochSoloProcessor::followBand()
{
    if (bandSet.chords.empty() || bandSet.harmonyKey() == bandDone) return;
    // already in agreement (this also ends the exchange when both plugins follow each other)
    enochx::GhostSet mine; fillShareHarmony (mine);
    if (mine.harmonyKey() == bandSet.harmonyKey()) { bandDone = bandSet.harmonyKey(); return; }
    bandDone = bandSet.harmonyKey();
    int lenIdx = -1; for (int i = 0; i < kNumBarValues; ++i) if (kBarValues[i] == bandSet.bars) lenIdx = i;
    if (lenIdx < 0) return;
    pushUndo(); undoStack.back().startBar = getI (apvts, "startBar");
    const bool keepNotes = handEdited && bandSet.bars == master.bars && std::abs (bandSet.barBeats - master.barBeats) < 1.0e-6;
    loadingState = true;
    setParam ("key", (float) bandSet.keyRoot); setParam ("scale", (float) juce::jlimit (0, (int) SC_Count - 1, bandSet.scale)); setParam ("bars", (float) lenIdx);
    setParam ("startBar", (float) juce::jlimit (0, 127, bandSet.startBar)); setParam ("harmony", 2.f);
    loadingState = false;
    barChords.assign ((size_t) bandSet.bars, BarChord());
    for (size_t b = 0; b < barChords.size() && b < bandSet.chords.size(); ++b)
    { const auto& c = bandSet.chords[b]; barChords[b] = { true, ((c.root - bandSet.keyRoot) % 12 + 12) % 12, (Quality) juce::jlimit (0, (int) Quality::Count - 1, c.quality), juce::jlimit (-1, (int) M_Count - 1, c.mode) }; }
    barSection = bandSet.sections; barSection.resize ((size_t) bandSet.bars, -1);
    needRegen = false; needFinalize = false; clearBarChordsPending = false; chordStatus = juce::String();
    if (keepNotes)
    {
        // notes you edited stay: only their pitches move onto the new chords
        Settings s = currentSettings(); s.seed = master.s.seed; std::string pn; const auto nc = Generator::chordsFor (s, pn);
        Generator::reharmonize (master, master.chords, nc, s); master.progName = pn; master.s = s;
        shownParams = genParams(); Generator::finalize (master, s); publishMaster();
    }
    else { mapBand (bandSet.lengthBeats, bandSet.startBar); regenerate (false, false); }        // written with the band already in place
}

juce::String EnochSoloProcessor::bandStatus() const
{
    const juce::String other = juce::String (JucePlugin_Name).contains ("Bass") ? "Enoch Solo" : "Enoch Bass";
    if (! getB (apvts, "bandLink")) return "Off. Turn it on to play as one band with " + other + " in this project.";
    if (! bandSame) return "Waiting for " + other + ": put it on another track of this project.";
    return "Playing with " + bandSet.plugin + ": " + kNoteNames[juce::jlimit (0, 11, bandSet.keyRoot)] + " " + juce::String (scaleName (juce::jlimit (0, (int) SC_Count - 1, bandSet.scale))) + ", "
           + juce::String (bandSet.bars) + " bars, " + juce::String ((int) bandSet.notes.size()) + " notes.";
}

void EnochSoloProcessor::fillShareHarmony (enochx::GhostSet& g) const
{
    const auto& p = master; g.keyRoot = p.s.keyRoot; g.scale = p.s.scale; g.bars = p.bars; g.barBeats = p.barBeats; g.lengthBeats = p.lengthBeats; g.startBar = getI (apvts, "startBar");
    g.chords.clear(); g.sections.clear();
    for (int b = 0; b < p.bars && ! p.chords.empty(); ++b)
    {
        const auto& c = p.chordAt (b * p.barBeats + 0.01);
        g.chords.push_back ({ c.rootPc, (int) c.q, b < (int) barChords.size() && barChords[(size_t) b].set ? barChords[(size_t) b].mode : -1 });
    }
    Settings s; s.bars = p.bars; s.barSection = barSection;
    if (transitions::hasSectionLabels (s)) for (int b = 0; b < p.bars; ++b) g.sections.push_back (b == 0 || transitions::sectionOf (s, b) != transitions::sectionOf (s, b - 1) ? transitions::sectionOf (s, b) : -1);
}

//============================================================================== TAKE COACH
const critic::Critique& EnochSoloProcessor::coach()
{
    auto sn = getSnapshot(); const int num = sn ? sn->number : -1;
    if (num != coachNumber) { coachNumber = num; coachNow = sn ? critic::judge (sn->pattern, bandNotesV) : critic::Critique(); }
    return coachNow;
}

juce::String EnochSoloProcessor::bestTake (int tries)
{
    loadTaste();
    const double before = coach().total;
    pushUndo();
    needRegen = false; needFinalize = false;
    Settings s = currentSettings(); s.humanize = false; s.chordTrack = false; s.chordSeed = master.s.chordSeed ? master.s.chordSeed : master.s.seed;     // the same chords: only the line changes
    const auto until = juce::Time::getMillisecondCounter() + 1500;       // never longer than a moment
    double best = -1.0e9; uint64_t bestSeed = seed; int n = 0;
    auto& rnd = juce::Random::getSystemRandom();
    for (; n < tries && (n < 4 || juce::Time::getMillisecondCounter() < until); ++n)
    {
        s.seed = (uint64_t) rnd.nextInt64(); if (s.seed == 0) s.seed = 1;
        const Pattern p = Generator::generate (s);
        const auto c = critic::judge (p, bandNotesV); if (! c.valid) continue;
        double v = c.total;
        if (tasteN > 0) v += 14.0 * juce::jmin (1.0, tasteN / 6.0) * critic::tasteMatch (critic::featuresOf (p), taste);      // TASTE: closer to the takes you keep
        if (v > best) { best = v; bestSeed = s.seed; }
    }
    const Pattern old = master;
    seed = bestSeed; hSeed = (uint64_t) rnd.nextInt64();
    chordSeedOf[seed] = s.chordSeed;
    regenerate (false, true);
    const bool kr = getB (apvts, "keepRhythm"), kn = getB (apvts, "keepNotes"), ka = getB (apvts, "keepArts");
    if ((kr || kn || ka) && ! old.raw.empty()) applyKeeps (old, kr, kn, ka);
    return "Wrote " + juce::String (n) + " takes, kept the best: score " + juce::String (juce::roundToInt (coach().total)) + " (was " + juce::String (juce::roundToInt (before)) + ").";
}

juce::String EnochSoloProcessor::fixWeakBars (int howMany)
{
    const auto first = coach(); if (! first.valid) return "There is nothing to fix yet.";
    const double bb = juce::jmax (0.5, master.barBeats);
    auto locked = [&] (int b) { if (lockedBars.count (b)) return true; for (auto& r : phraseLocks) if (r.first < (b + 1) * bb - 1.0e-6 && r.second > b * bb + 1.0e-6) return true; return false; };
    std::vector<std::pair<double, int>> order; for (int b = 0; b < (int) first.bar.size(); ++b) if (first.bar[(size_t) b] >= 0 && ! locked (b)) order.push_back ({ first.bar[(size_t) b], b });
    if (order.empty()) return "Every bar is locked.";
    std::sort (order.begin(), order.end());
    pushUndo();
    Settings s = editSettings(); s.barChords = barChords;
    Pattern best = master; double score = first.total; juce::StringArray done; const auto until = juce::Time::getMillisecondCounter() + 1500;
    auto& rnd = juce::Random::getSystemRandom();
    for (int k = 0; k < (int) order.size() && done.size() < howMany && juce::Time::getMillisecondCounter() < until; ++k)
    {
        const int b = order[(size_t) k].second; Pattern win = best; double ws = score; bool any = false;
        for (int t = 0; t < 14 && juce::Time::getMillisecondCounter() < until; ++t)
        {
            Pattern q = best; Generator::rerollRegion (q, s, b, b + 1, (uint64_t) rnd.nextInt64());
            const auto c = critic::judge (q, bandNotesV);
            // the bar itself has to be better, and the whole take must not suffer for it
            if (c.valid && c.total > ws + 0.15 && (c.bar[(size_t) b] < 0 || c.bar[(size_t) b] >= order[(size_t) k].first)) { ws = c.total; win = std::move (q); any = true; }
        }
        if (any) { best = std::move (win); score = ws; done.add (juce::String (b + 1)); }
    }
    if (done.isEmpty()) { undoStack.pop_back(); return "I tried, and found nothing better: these bars are fine as they are."; }
    master = std::move (best); handEdited = true;
    Generator::finalize (master, s); publishMaster();
    return "Bar" + juce::String (done.size() > 1 ? "s " : " ") + done.joinIntoString (" and ") + " written again: score " + juce::String (juce::roundToInt (first.total)) + " -> " + juce::String (juce::roundToInt (coach().total)) + ". Undo brings the old bars back.";
}

//---- TASTE: a running average of what the takes you keep are like, per instrument, in one small text file
static juce::File tasteFile (int inst) { return enochx::enochDir().getChildFile ("taste-" + juce::String (JucePlugin_Name).removeCharacters (" ") + "-" + juce::String (inst) + ".txt"); }

void EnochSoloProcessor::loadTaste()
{
    const int inst = getI (apvts, "inst"); if (tasteLoaded && inst == tasteInst) return;
    tasteLoaded = true; tasteInst = inst; taste = {}; tasteN = 0;
    const auto t = juce::StringArray::fromTokens (tasteFile (inst).loadFileAsString(), " \n\r", ""); if (t.size() < critic::kFeatures + 1) return;
    for (int i = 0; i < critic::kFeatures; ++i) { const double v = t[i + 1].getDoubleValue(); if (! std::isfinite (v)) return; taste[(size_t) i] = juce::jlimit (0.0, 1.0, v); }
    tasteN = juce::jlimit (0, 1000000, t[0].getIntValue());
}

void EnochSoloProcessor::learnTaste (double weight)
{
    auto sn = getSnapshot(); if (! sn || sn->pattern.raw.empty() || sn->number == tasteShown) return;      // dragging the same take twice counts once
    tasteShown = sn->number; loadTaste();
    const auto f = critic::featuresOf (sn->pattern);
    const double a = juce::jlimit (0.05, 1.0, weight / (juce::jmin (tasteN, 12) + weight));        // the last dozen takes count most: taste moves with you
    for (int i = 0; i < critic::kFeatures; ++i) taste[(size_t) i] += a * (f[(size_t) i] - taste[(size_t) i]);
    ++tasteN;
    juce::String t; t << tasteN; for (double v : taste) t << ' ' << juce::String (v, 5); tasteFile (tasteInst).replaceWithText (t);
}

void EnochSoloProcessor::forgetTaste() { loadTaste(); tasteFile (tasteInst).deleteFile(); taste = {}; tasteN = 0; }
