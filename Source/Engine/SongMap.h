#pragma once
// v3.16 / v2.16 LISTEN (identical in Enoch Solo and Enoch Bass, JUCE-free): the whole song in, a map out: key, a chord per bar, where the
// drums hit, how loud each bar is and which section it belongs to. Bar 1 = the first sample.
#include "ChordDetect.h"
#include "Generator.h"

namespace enochsolo
{
struct SongMap
{
    bool ok = false; std::string error;
    DetectResult chords;
    std::shared_ptr<RefProfile> groove;       // hits of the kick and snare, on this song's own grid
    std::vector<float> energy;                // per bar, dB
    std::vector<int> section;                 // per bar: a label where a section starts, -1 = carries on; empty = no clear sections
};

namespace songmap
{
/** onsets of the low band (kick, bass) and the high band (snare, hats), as hits with loudness */
inline std::shared_ptr<RefProfile> findHits (const std::vector<float>& x, double sr, double bpm)
{
    auto rp = std::make_shared<RefProfile>(); rp->name = "Your song"; rp->bpm = bpm; rp->phase = 0; rp->fromMidi = true; rp->lengthSec = (double) x.size() / sr;
    const int hop = std::max (16, (int) (sr * 0.005)); const size_t F = x.size() / (size_t) hop; if (F < 20) return rp;
    std::vector<float> lo (F, 0.f), hi (F, 0.f);
    const float a = (float) (1.0 - std::exp (-2.0 * 3.14159265 * 130.0 / sr)), b = (float) (1.0 - std::exp (-2.0 * 3.14159265 * 1800.0 / sr));
    float l1 = 0, l2 = 0, h1 = 0;
    for (size_t f = 0; f < F; ++f)
    {
        double el = 0, eh = 0;
        for (int i = 0; i < hop; ++i) { const float s = x[f * (size_t) hop + (size_t) i]; l1 += a * (s - l1); l2 += a * (l1 - l2); h1 += b * (s - h1); const float h = s - h1; el += l2 * l2; eh += h * h; }
        lo[f] = (float) std::sqrt (el / hop); hi[f] = (float) std::sqrt (eh / hop);
    }
    auto peaks = [&] (const std::vector<float>& e, float weight)
    {
        // rise over the last 20 ms against the local level: a hit, not a swell
        std::vector<float> d (F, 0.f); float mx = 0;
        for (size_t f = 4; f < F; ++f) { d[f] = std::max (0.f, e[f] - std::min ({ e[f - 1], e[f - 2], e[f - 3], e[f - 4] })); mx = std::max (mx, d[f]); }
        if (mx < 1.0e-4f) return;
        std::vector<float> srt (d); std::sort (srt.begin(), srt.end()); const float ref = srt[(size_t) ((double) F * 0.985)];
        size_t last = 0; const size_t minGap = (size_t) std::max (1.0, 0.09 * sr / hop);
        for (size_t f = 4; f + 2 < F; ++f)
            if (d[f] > 0.45f * ref && d[f] >= d[f - 1] && d[f] >= d[f + 1] && d[f] >= d[f + 2] && (last == 0 || f - last >= minGap))
            { RefRaw n; n.t = std::max (0.0, ((double) f - 1.0) * hop / sr); n.dur = 0.08; n.loud = std::clamp (weight * d[f] / std::max (ref, 1.0e-6f), 0.05f, 1.f); n.pitch = -1; rp->notes.push_back (n); last = f; }
    };
    peaks (lo, 1.0f); peaks (hi, 0.55f);
    std::sort (rp->notes.begin(), rp->notes.end(), [] (const RefRaw& p, const RefRaw& q) { return p.t < q.t; });
    std::vector<RefRaw> o; for (auto& n : rp->notes) { if (! o.empty() && n.t - o.back().t < 0.045) { o.back().loud = std::min (1.f, o.back().loud + 0.3f * n.loud); continue; } o.push_back (n); }
    rp->notes = std::move (o);
    return rp;
}

/** loudness per bar -> sections, in blocks of 4 bars: the loud blocks are choruses, a quiet start is the intro, a quiet end the outro,
    a block that climbs into a chorus is a pre-chorus, a quiet block between two choruses late in the song is the bridge */
inline std::vector<int> findSections (const std::vector<float>& e, const DetectResult& ch)
{
    using namespace transitions;
    const int bars = (int) e.size(); const int B = bars / 4; if (B < 3) return {};
    std::vector<double> be ((size_t) B, 0.0); double lo = 1e9, hi = -1e9;
    for (int k = 0; k < B; ++k) { const int b1 = k == B - 1 ? bars : k * 4 + 4; for (int b = k * 4; b < b1; ++b) be[(size_t) k] += e[(size_t) b] / (b1 - k * 4); lo = std::min (lo, be[(size_t) k]); hi = std::max (hi, be[(size_t) k]); }
    if (hi - lo < 2.0) return {};                       // the same level all the way: no sections to hear
    std::vector<int> lab ((size_t) B, SEC_Verse); std::vector<double> u ((size_t) B);
    for (int k = 0; k < B; ++k) { u[(size_t) k] = (be[(size_t) k] - lo) / (hi - lo); if (u[(size_t) k] > 0.66) lab[(size_t) k] = SEC_Chorus; }
    if (u[0] < 0.4) lab[0] = SEC_Intro;
    for (int k = 1; k < B && lab[0] == SEC_Intro && k < 2; ++k) if (u[(size_t) k] < 0.2 && u[(size_t) k] < u[(size_t) std::min (B - 1, k + 1)] - 0.2) lab[(size_t) k] = SEC_Intro;
    if (B > 3 && u[(size_t) B - 1] < 0.4 && u[(size_t) B - 1] < u[(size_t) B - 2] - 0.15) lab[(size_t) B - 1] = SEC_Outro;
    int choruses = 0;
    for (int k = 1; k + 1 < B; ++k)
    {
        if (lab[(size_t) k - 1] == SEC_Chorus && lab[(size_t) k] != SEC_Chorus) ++choruses;
        if (lab[(size_t) k] != SEC_Verse) continue;
        if (lab[(size_t) k + 1] == SEC_Chorus && lab[(size_t) k - 1] == SEC_Verse && u[(size_t) k] > u[(size_t) k - 1] + 0.12) lab[(size_t) k] = SEC_Pre;
        else if (choruses >= 2 && lab[(size_t) k - 1] == SEC_Chorus && lab[(size_t) k + 1] == SEC_Chorus) lab[(size_t) k] = SEC_Bridge;
    }
    (void) ch;
    std::vector<int> out ((size_t) bars, -1); for (int k = 0; k < B; ++k) if (k == 0 || lab[(size_t) k] != lab[(size_t) k - 1]) out[(size_t) (k * 4)] = lab[(size_t) k];
    return out;
}
} // namespace songmap

inline SongMap mapSong (const std::vector<float>& mono, double sr, double bpm, double barBeats, int maxBars)
{
    SongMap m; barBeats = std::max (0.5, barBeats);
    const double barS = barBeats * 60.0 / std::max (20.0, bpm) * sr;
    float pk = 0; for (float v : mono) pk = std::max (pk, std::abs (v));
    if (pk < 0.002f) { m.error = "I heard only silence."; return m; }
    m.chords = detectChordsFromAudio (mono, sr, bpm, barBeats, maxBars);
    if (! m.chords.ok) { m.error = m.chords.error; return m; }
    m.groove = songmap::findHits (mono, sr, bpm);
    for (int b = 0; b < m.chords.bars; ++b)
    {
        const size_t a = (size_t) (b * barS), z = std::min (mono.size(), (size_t) ((b + 1) * barS)); double s = 0; for (size_t i = a; i < z; ++i) s += (double) mono[i] * mono[i];
        m.energy.push_back ((float) (10.0 * std::log10 (s / std::max<double> (1.0, (double) z - (double) a) + 1.0e-9)));
    }
    m.section = songmap::findSections (m.energy, m.chords);
    m.ok = true;
    return m;
}
} // namespace enochsolo
