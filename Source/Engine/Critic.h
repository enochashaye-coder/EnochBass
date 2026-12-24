#pragma once
// v3.16 / v2.16 TAKE COACH (identical in Enoch Solo and Enoch Bass, JUCE-free): listens to a take the way a producer does and scores it.
//   HARMONY  strong and long notes sit on the chord, passing notes resolve, nothing rubs against the other Enoch plugin's notes
//   SHAPE    the line moves mostly by step with a few leaps that are answered, ideas come back, phrases land
//   GROOVE   the rhythm holds a pattern, accents fall where the beat is, and it locks to the groove / the band when there is one
//   SPACE    as much air as the Space and Note Density knobs ask for; winds can breathe
//   PLAY     a person could play it at this tempo
// Used by BEST TAKE (writes many takes, keeps the best), FIX WEAK BARS and the score in the ENOCH BRAIN drawer. It never changes a note.
#include "Generator.h"
#include "Phrases.h"
#include <array>
#include <cstdio>

namespace enochsolo { namespace critic {

struct BandNote { double start = 0, length = 0; int pitch = 60; };
enum { C_Harmony = 0, C_Shape, C_Groove, C_Space, C_Play, C_Count };
inline const char* partName (int i) { static const char* n[] = { "HARMONY", "SHAPE", "GROOVE", "SPACE", "PLAYABLE" }; return n[std::clamp (i, 0, C_Count - 1)]; }

struct Critique
{
    double total = 0; std::array<double, C_Count> part {};
    std::vector<double> bar;            // per bar 0..100 (-1 = nothing plays there)
    std::vector<std::string> tips;      // what holds the score back, most important first
    bool valid = false;
};

/** what a take is like, as numbers: used to learn which takes you keep (TASTE) */
constexpr int kFeatures = 8;
using Features = std::array<double, kFeatures>;     // each about 0..1

inline std::vector<const Note*> mainLine (const Pattern& p)
{
    std::vector<const Note*> v;
    for (auto& n : p.raw) if (n.track == 0 && n.voice == 0 && ! n.mute) v.push_back (&n);
    std::stable_sort (v.begin(), v.end(), [] (const Note* a, const Note* b) { return a->start < b->start; });
    // a chord or double stop counts as its top note (its lowest for a bass)
    std::vector<const Note*> o; const bool bass = instIsBass (p.s.instrument);
    for (auto* n : v)
    {
        if (! o.empty() && n->start - o.back()->start < 0.02) { if (bass ? n->pitch < o.back()->pitch : n->pitch > o.back()->pitch) o.back() = n; continue; }
        o.push_back (n);
    }
    return o;
}

inline double soundedBeats (const std::vector<const Note*>& m)
{
    double t = 0; for (size_t i = 0; i < m.size(); ++i) t += std::min (m[i]->length, i + 1 < m.size() ? m[i + 1]->start - m[i]->start : m[i]->length); return t;
}

inline Features featuresOf (const Pattern& p)
{
    Features f {}; const auto m = mainLine (p); if (m.size() < 2 || p.lengthBeats <= 0) return f;
    double off = 0, iv = 0, leap = 0, len = 0, ct = 0; int lo = 127, hi = 0;
    for (size_t i = 0; i < m.size(); ++i)
    {
        const double fr = m[i]->start - std::floor (m[i]->start + 1e-6); if (std::abs (fr) > 0.05 && std::abs (fr - 0.5) > 0.05) off += 1;
        if (i) { const int d = std::abs (m[i]->pitch - m[i - 1]->pitch); iv += d; if (d > 5) leap += 1; }
        len += std::min (2.0, m[i]->length); lo = std::min (lo, m[i]->pitch); hi = std::max (hi, m[i]->pitch);
        if (! p.chords.empty() && inMask (p.chordAt (m[i]->start).toneMask, m[i]->pitch)) ct += 1;
    }
    const double n = (double) m.size();
    f = { std::min (1.0, n / p.lengthBeats / 4.0), off / n, std::min (1.0, iv / n / 8.0), leap / n, 1.0 - std::min (1.0, soundedBeats (m) / p.lengthBeats), ct / n, std::min (1.0, len / n / 2.0), std::min (1.0, (hi - lo) / 30.0) };
    return f;
}
/** 0..1: how close a take is to the kind of take you keep */
inline double tasteMatch (const Features& a, const Features& taste)
{
    static const double tol[kFeatures] = { 0.12, 0.18, 0.12, 0.15, 0.15, 0.15, 0.15, 0.2 };
    double s = 0; for (int i = 0; i < kFeatures; ++i) { const double d = (a[(size_t) i] - taste[(size_t) i]) / tol[i]; s += d * d; }
    return std::exp (-s / (2.0 * kFeatures));
}

inline Critique judge (const Pattern& p, const std::vector<BandNote>& band = {})
{
    Critique c; c.bar.assign ((size_t) std::max (0, p.bars), -1.0);
    const auto m = mainLine (p);
    if (m.empty() || p.chords.empty() || p.bars < 1) return c;
    c.valid = true;
    const bool bass = instIsBass (p.s.instrument);
    const double bb = std::max (0.5, p.barBeats), msPerBeat = 60000.0 / std::clamp (p.s.bpm, 20.0, 400.0);
    const size_t N = m.size();
    std::vector<double> hs (N, 0.0), ss (N, 0.8), wt (N, 1.0);
    int clashes = 0, clashBar = -1, sour = 0, sourBar = -1;

    // ---------------- harmony
    for (size_t i = 0; i < N; ++i)
    {
        const Note& n = *m[i]; const ChordSpan& ch = p.chordAt (n.start);
        const double inBar = std::fmod (n.start + 1e-6, bb); const bool down = inBar < 0.06, beat = std::abs (n.start - std::round (n.start)) < 0.06;
        const bool dead = n.art == A_Ghost || n.length < 0.12;                       // a ghost note has no real pitch
        const double w = (dead ? 0.15 : 1.0) * (0.35 + std::min (2.0, n.length)) * (down ? 1.7 : beat ? 1.2 : 0.8);
        const bool tone = inMask (ch.toneMask, n.pitch), scale = inMask (ch.scaleMask, n.pitch);
        const bool stepOut = i + 1 < N && std::abs (m[i + 1]->pitch - n.pitch) <= 2 && m[i + 1]->pitch != n.pitch && m[i + 1]->start - (n.start + n.length) < 0.3;
        double s;
        if (tone) s = 1.0;
        else if (scale) s = (n.length >= 0.9 && (down || beat)) ? 0.6 : (stepOut || n.length < 0.55) ? 0.9 : 0.72;
        else s = (stepOut && n.length < 0.8 && ! down) ? 0.8 : 0.08;
        if (bass && ! dead)
        {
            const int rel = ((n.pitch - ch.rootPc) % 12 + 12) % 12;
            const bool change = std::abs (n.start - ch.start) < 0.1;
            if (down || change) s = std::min (s, rel == 0 ? 1.0 : rel == 7 ? 0.85 : (rel == 3 || rel == 4) ? 0.75 : 0.45);
        }
        if (s < 0.3 && ! dead) { ++sour; if (sourBar < 0) sourBar = p.barOf (n.start); }
        for (auto& b : band)
        {
            const double ov = std::min (n.start + n.length, b.start + b.length) - std::max (n.start, b.start);
            if (ov < 0.3 || dead) continue;
            const int d = std::abs (n.pitch - b.pitch) % 12;
            if ((d == 1 || d == 11) && ! (d == 11 && tone)) { s = std::min (s, 0.25); ++clashes; if (clashBar < 0) clashBar = p.barOf (n.start); break; }
        }
        hs[i] = s; wt[i] = w;
    }
    double hSum = 0, wSum = 0; for (size_t i = 0; i < N; ++i) { hSum += hs[i] * wt[i]; wSum += wt[i]; }
    double harm = hSum / std::max (1e-9, wSum);
    // the last note comes home
    { const Note& l = *m[N - 1]; const ChordSpan& ch = p.chordAt (l.start); if (! inMask (ch.toneMask, l.pitch) && ! p.s.realizeOrnaments) harm -= 0.03; }

    // ---------------- shape
    int bigLeaps = 0, rep = 1, longRep = 0; int leapBar = -1;
    for (size_t i = 1; i < N; ++i)
    {
        const int iv = m[i]->pitch - m[i - 1]->pitch, a = std::abs (iv);
        const double gap = m[i]->start - (m[i - 1]->start + m[i - 1]->length);
        double s = a == 0 ? (bass ? 0.92 : 0.72) : a <= 4 ? 1.0 : a <= 7 ? (bass ? 1.0 : 0.88) : a <= 12 ? (a == 12 && bass ? 0.95 : 0.68) : (gap > 0.45 ? 0.6 : 0.2);
        if (! bass && a >= 7 && i + 1 < N) { const int nx = m[i + 1]->pitch - m[i]->pitch; if (nx * iv < 0 && std::abs (nx) <= 4) s = std::min (1.0, s + 0.15); }     // a leap answered by a step back
        if (a > 12 && gap < 0.45) { ++bigLeaps; if (leapBar < 0) leapBar = p.barOf (m[i]->start); }
        rep = a == 0 ? rep + 1 : 1; if (rep == (bass ? 9 : 5)) ++longRep;
        ss[i] = s;
    }
    double shape = 0; for (size_t i = 0; i < N; ++i) shape += ss[i]; shape /= (double) N;
    // ideas that come back: bars that share their rhythm with a bar 1, 2 or 4 bars before
    std::vector<std::vector<int>> on ((size_t) p.bars);
    for (auto* n : m) on[(size_t) p.barOf (n->start)].push_back ((int) std::lround ((n->start - p.barOf (n->start) * bb) * 4.0));
    auto jac = [&] (int a, int b) { const auto& A = on[(size_t) a]; const auto& B = on[(size_t) b]; if (A.empty() || B.empty()) return 0.0; int c2 = 0; for (int x : A) if (std::find (B.begin(), B.end(), x) != B.end()) ++c2;
                                    return (double) c2 / (double) std::max<size_t> (1, A.size() + B.size() - (size_t) c2); };
    double motif = 0.7;
    if (p.bars >= 3)
    {
        double sum = 0; int cnt = 0;
        for (int b = 1; b < p.bars; ++b) { if (on[(size_t) b].empty()) continue; double best = 0; for (int d : { 1, 2, 4 }) if (b - d >= 0) best = std::max (best, jac (b, b - d)); sum += best; ++cnt; }
        const double r = cnt ? sum / cnt : 0.0, lo = bass ? 0.45 : 0.22, hi = bass ? 0.97 : 0.8;
        motif = r < lo ? std::max (0.2, r / lo) : r > hi ? std::max (0.6, 1.0 - (r - hi) * 2.0) : 1.0;
    }
    // phrases that land: the last note of a phrase is a chord tone that rings
    double land = 0; int nPh = 0;
    for (auto& ph : findPhrases (p))
    {
        const Note* last = nullptr; for (auto* n : m) if (n->start >= ph.t0 - 1e-6 && n->start < ph.t1 - 1e-6) last = n;
        if (! last) continue; ++nPh;
        land += (inMask (p.chordAt (last->start).toneMask, last->pitch) ? 0.6 : 0.2) + (last->length >= (bass ? 0.4 : 0.6) ? 0.4 : 0.15);
    }
    const double landing = nPh ? land / nPh : 0.7;
    shape = 0.5 * shape + 0.28 * motif + 0.22 * landing - 0.04 * std::min (4, longRep);

    // ---------------- groove
    double groove = 0.75; double lock = -1;
    {
        double acc = 0, an = 0, mv = 0, mw = 0; for (auto* n : m) { mv += n->vel; mw += n->weight; } mv /= N; mw /= N;
        double sv = 0, sw = 0; for (auto* n : m) { acc += (n->vel - mv) * (n->weight - mw); sv += (n->vel - mv) * (n->vel - mv); sw += (n->weight - mw) * (n->weight - mw); an += 1; }
        const double corr = sv > 1 && sw > 1e-6 ? acc / std::sqrt (sv * sw) : 0.2;
        double steady = 0; int sn = 0; for (int b = 1; b < p.bars; ++b) if (! on[(size_t) b].empty() && ! on[(size_t) b - 1].empty()) { steady += jac (b, b - 1); ++sn; }
        steady = sn ? steady / sn : 0.5;
        const double st = bass ? std::clamp (steady / 0.6, 0.0, 1.0) : std::clamp (0.55 + steady, 0.0, 1.0);
        double grid = 0; for (auto* n : m) { const double q = n->start * 12.0; double d = std::abs (q - std::round (q)) / 12.0; d = std::min (d, std::abs (n->start * 8.0 - std::round (n->start * 8.0)) / 8.0); grid += d < 0.03 ? 1.0 : 0.4; }
        groove = 0.45 * st + 0.25 * std::clamp (0.6 + corr, 0.0, 1.0) + 0.30 * grid / (double) N;
        // locked to the groove loop, or to the band
        std::vector<double> occ;
        if (p.s.grooveProfile && p.s.grooveAmount > 0.05f)
        { const auto gv = makeGrooveView (*p.s.grooveProfile, bb, p.s.grooveTempo, p.s.grooveShift); if (gv.valid) occ.assign (gv.occ.begin(), gv.occ.end()); }
        else if (! band.empty())
        {
            occ.assign ((size_t) std::max (4, (int) std::lround (bb * 4.0)), 0.0); double top = 0;
            for (auto& b : band) { auto& o = occ[(size_t) ((int) std::lround (std::fmod (b.start, bb) * 4.0) % (int) occ.size())]; o += 1.0; top = std::max (top, o); }
            if (top > 0) for (auto& o : occ) o /= top;
        }
        if (! occ.empty())
        {
            double own = 0, base = 0; for (double o : occ) base += o; base /= (double) occ.size();
            for (auto* n : m) { const int s = (int) std::lround (std::fmod (n->start, bb) * 4.0) % (int) occ.size(); own += occ[(size_t) s]; } own /= (double) N;
            lock = std::clamp (0.5 + (own - base) / std::max (0.15, 1.0 - base) * 0.75, 0.0, 1.0);
            groove = 0.55 * groove + 0.45 * lock;
        }
    }

    // ---------------- space
    double space;
    {
        const double rest = 1.0 - std::min (1.0, soundedBeats (m) / std::max (1.0, p.lengthBeats));
        const double wantRest = (bass ? 0.06 : 0.10) + (bass ? 0.38 : 0.42) * p.s.space, npb = (double) N / std::max (1.0, p.lengthBeats);
        const double wantN = (bass ? 0.7 : 0.8) + (bass ? 1.9 : 2.4) * p.s.busy;
        space = 0.5 * std::exp (-std::pow ((rest - wantRest) / 0.26, 2.0)) + 0.5 * std::exp (-std::pow (std::log (std::max (0.05, npb) / wantN) / 0.75, 2.0));
    }
    bool noBreath = false;
    if (detail::isWind (p.s.instrument))
    {
        double run0 = m[0]->start, worst = 0;
        for (size_t i = 1; i < N; ++i) if (m[i]->start - (m[i - 1]->start + m[i - 1]->length) >= 0.22) { worst = std::max (worst, m[i - 1]->start + m[i - 1]->length - run0); run0 = m[i]->start; }
        worst = std::max (worst, m[N - 1]->start + m[N - 1]->length - run0);
        if (worst * msPerBeat > 9000.0) { noBreath = true; space *= 0.75; }
    }

    // ---------------- playable
    int hard = 0, hardBar = -1;
    for (size_t i = 1; i < N; ++i)
    {
        const double g = (m[i]->start - m[i - 1]->start) * msPerBeat; const int a = std::abs (m[i]->pitch - m[i - 1]->pitch);
        if (g < 62.0 || (a > 12 && g < 130.0) || (a > 19 && g < 260.0)) { ++hard; if (hardBar < 0) hardBar = p.barOf (m[i]->start); }
    }
    const double play = std::clamp (1.0 - 3.0 * hard / (double) N, 0.0, 1.0);

    c.part = { harm, shape, groove, space, play };
    static const double W[C_Count] = { 0.30, 0.25, 0.20, 0.10, 0.15 };
    double raw = 0; for (int i = 0; i < C_Count; ++i) { c.part[(size_t) i] = 100.0 * std::clamp (c.part[(size_t) i], 0.0, 1.0); raw += W[i] * c.part[(size_t) i]; }
    // an ordinary good take lands near 75-80, so there is room to see a better one
    c.total = std::clamp (100.0 - (100.0 - raw) * 2.4, 0.0, 100.0);

    // ---------------- bar by bar
    std::vector<double> bs ((size_t) p.bars, 0.0), bw ((size_t) p.bars, 0.0);
    for (size_t i = 0; i < N; ++i) { const size_t b = (size_t) p.barOf (m[i]->start); bs[b] += (0.62 * hs[i] + 0.38 * ss[i]) * wt[i]; bw[b] += wt[i]; }
    for (int b = 0; b < p.bars; ++b) if (bw[(size_t) b] > 0) c.bar[(size_t) b] = std::clamp (100.0 - 160.0 * (1.0 - bs[(size_t) b] / bw[(size_t) b]), 0.0, 100.0);

    // ---------------- what to do about it
    auto tip = [&] (const char* f, int bar) { char t[220]; std::snprintf (t, sizeof (t), f, bar + 1); c.tips.push_back (t); };
    if (clashes > 0) tip (bass ? "Bar %d rubs a semitone against Enoch Solo: re-roll it or move the note" : "Bar %d rubs a semitone against Enoch Bass: re-roll it or move the note", clashBar);
    if (sour > 0) tip ("Bar %d holds a note outside the chord and scale (Lock scale fits it)", sourBar);
    if (hard > 0) tip ("Bar %d is faster than a player's hands at this tempo", hardBar);
    if (noBreath) c.tips.push_back ("The player never gets to breathe: raise Space");
    if (bigLeaps > 0 && ! bass) tip ("A big jump in bar %d breaks the line", leapBar);
    if (lock >= 0 && lock < 0.45) c.tips.push_back ("It fights the groove: turn Groove Lock up");
    if (c.part[C_Shape] < 72 && motif < 0.6) c.tips.push_back ("The ideas do not come back: raise Repeat");
    if (c.part[C_Space] < 55) c.tips.push_back ((double) N / std::max (1.0, p.lengthBeats) > (bass ? 0.7 : 0.8) + (bass ? 1.9 : 2.4) * p.s.busy ? "Busier than your knobs ask for: lower Note Density or raise Space" : "Emptier than your knobs ask for: raise Note Density");
    for (auto& v : c.part) v = std::clamp (100.0 - (100.0 - v) * 1.6, 0.0, 100.0);
    if (c.tips.empty()) c.tips.push_back (c.total >= 88 ? "Nothing to fix: this one is a keeper" : "Solid take: BEST TAKE looks for a stronger one");
    return c;
}
}} // namespace enochsolo::critic
