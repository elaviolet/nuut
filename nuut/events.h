#pragma once

#include "aspects/aspects_data.h"

// 1 = the flute plays melodies (phrases of notes of different lengths).
// 0 = the flute plays the old single note / trill. Set it to 0 if the
// build runs out of flash: it saves the phrase builder.
#ifndef NUUT_FLUTE_PHRASE
#define NUUT_FLUTE_PHRASE 1
#endif

#include <cmath>
#include <cstddef>
#include <cstdint>

// ============================================================
// NUUT EVENTS - everything about the aspect events in one file
//
//   1. the five instruments (bell, gong, tribal drum, flute, strings)
//   2. the selector that plays one of them (NUUTEventVoice)
//   3. brightness modulation of the events
//   4. the aspect table: instrument, chord, volume and brightness
//      modulation of each aspect (search for "ASPECT PROFILES")
//
// The resonator of the planets (the modal resonator of the voices)
// stays in resonator.h.
// ============================================================


// Cheap sine for a phase in [0, 1) (parabolic approximation, error about 0.1%):
// much lighter than sinf() / cosf() in the per-sample code of the events.
inline float NUUTEventSin01(float phase)
{
    const float x = 2.0f * phase - 1.0f;
    float y = 4.0f * x * (1.0f - fabsf(x));
    y = 0.225f * (y * fabsf(y) - y) + y;
    return -y;
}

// Moves a frequency by octaves into [lo, hi] (hi must be >= 2 * lo).
inline float NUUTEventFoldFrequency(float f, float lo, float hi)
{
    // A value that is not a normal frequency (zero, infinite, NaN) would make
    // the loops below run for ever inside the audio interrupt.
    if(!(f > 0.0f && f < 1.0e7f))
        return lo;

    while(f < lo)
        f *= 2.0f;

    while(f > hi)
        f *= 0.5f;

    return f;
}


// ============================================================
// NUUT EVENT BELL
// A short, fluid melody played on bells. One trigger plays 5-7 notes
// that move step by step (like a little tune, not a chord): the melody
// starts and ends on notes of the chord, and in between it walks through
// a bell scale built on the chord, up and down over two octaves, with a
// gentle swell in strength. The bells overlap.
// (Without a chord set, only the single triggering note is played.)
// ============================================================

struct NUUTEventBell
{
    static constexpr std::size_t MODE_COUNT = 6;
    static constexpr std::size_t BANK_COUNT = 8;   // one bell per note

    float y1[BANK_COUNT][MODE_COUNT] = {};
    float y2[BANK_COUNT][MODE_COUNT] = {};
    float coeffA[BANK_COUNT][MODE_COUNT] = {};
    float coeffB[BANK_COUNT][MODE_COUNT] = {};
    bool modeOn[BANK_COUNT][MODE_COUNT] = {};

    // The notes of the current melody.
    std::size_t noteCount = 0;
    std::size_t noteTime[BANK_COUNT] = {};
    float noteFreq[BANK_COUNT] = {};
    float noteVel[BANK_COUNT] = {};
    bool noteDone[BANK_COUNT] = {};
    std::size_t clock = 0;

    std::uint32_t rng = 13579u;

    // Voicing of the chord: the melody starts on the root (0), the second
    // (1) or the third (2) note of the chord about half of the time.
    int inversion = 0;

    // Phrase mode (notes played one by one by the voice): each note takes
    // the next free bell, rings for decayScale times its normal time.
    bool direct = false;
    float decayScale = 1.0f;
    float singleVel = 1.0f;
    std::size_t rr = 0;

    float sampleRate = 48000.0f;
};

inline void StopNUUTEventBell(NUUTEventBell* bell)
{
    bell->noteCount = 0;
    bell->clock = 0;

    for(std::size_t n = 0; n < NUUTEventBell::BANK_COUNT; ++n)
    {
        for(std::size_t i = 0; i < NUUTEventBell::MODE_COUNT; ++i)
        {
            bell->y1[n][i] = 0.0f;
            bell->y2[n][i] = 0.0f;
        }
    }
}

inline void InitNUUTEventBell(
    NUUTEventBell* bell,
    float sampleRate)
{
    bell->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    for(std::size_t n = 0; n < NUUTEventBell::BANK_COUNT; ++n)
    {
        for(std::size_t i = 0; i < NUUTEventBell::MODE_COUNT; ++i)
        {
            bell->coeffA[n][i] = 0.0f;
            bell->coeffB[n][i] = 0.0f;
            bell->modeOn[n][i] = false;
        }
    }

    StopNUUTEventBell(bell);
}

// chord: the three notes of the chord, or nullptr for a single note.
inline float ProcessNUUTEventBell(
    NUUTEventBell* bell,
    bool trigger,
    float frequency,
    const float* chord = nullptr)
{
    static constexpr float RATIOS[6] =
    {1.0f, 2.76f, 5.40f, 8.93f, 13.34f, 18.64f};

    static constexpr float DECAY[6] =
        {0.45f, 0.35f, 0.28f, 0.22f, 0.16f, 0.12f};

    static constexpr float EXCITATION[6] =
        {0.35f, 0.40f, 0.38f, 0.32f, 0.25f, 0.18f};

    static constexpr float WEIGHT[6] =
        {0.08f, 0.30f, 0.48f, 0.62f, 0.70f, 0.65f};

    constexpr float BELL_LEVEL = 2.6f;

    // Register of the bells: the scale starts anywhere between
    // REGISTER_LOW_HZ and REGISTER_LOW_HZ * 2^REGISTER_OCTAVES, then the
    // first note is placed one octave above (so about twice that).
    // Raise REGISTER_LOW_HZ to get higher bells.
    constexpr float REGISTER_LOW_HZ = 250.0f;
    constexpr float REGISTER_OCTAVES = 1.6f;
    constexpr float TWO_PI = 6.28318530718f;
    const float sr = bell->sampleRate;

    if(trigger)
    {
        auto rand01 = [bell]() {
            bell->rng = bell->rng * 1664525u + 1013904223u;
            return static_cast<float>(bell->rng >> 8) / 16777216.0f;
        };

        std::size_t count = 1;

        std::size_t firstOpen = 0;

        if(chord == nullptr)
        {
            // One note now (the bell it rings on is chosen when it is struck).
            bell->noteFreq[0] = bell->direct
                ? frequency : fmaxf(180.0f, fminf(700.0f, frequency));
            bell->noteVel[0] = bell->direct ? bell->singleVel : 1.0f;
            bell->noteTime[0] = 0;
            count = 1;
            firstOpen = 0;
        }
        else
        {
            // Bell scale: a major-ish scale plus the notes of the chord.
            // Every phrase picks its own register: sometimes low bells,
            // sometimes high ones. The scale starts anywhere from about
            // 250 Hz (low) to about 1500 Hz (high).
            const float lowEdge =
                REGISTER_LOW_HZ * exp2f(REGISTER_OCTAVES * rand01());
            const float root =
                NUUTEventFoldFrequency(chord[0], lowEdge, 2.0f * lowEdge);

            bool inScale[12] = {};
            bool inChord[12] = {};
            static constexpr int BASE[6] = {0, 2, 4, 5, 7, 9};

            for(int b : BASE)
                inScale[b] = true;

            for(int c = 0; c < 3; ++c)
            {
                int semi = static_cast<int>(
                    roundf(12.0f * log2f(chord[c] / chord[0])));
                semi = ((semi % 12) + 12) % 12;
                inScale[semi] = true;
                inChord[semi] = true;
            }

            // Two octaves of scale steps.
            int steps[24];
            bool stepIsChord[24];
            int stepCount = 0;

            for(int oct = 0; oct < 2; ++oct)
            {
                for(int semi = 0; semi < 12; ++semi)
                {
                    if(inScale[semi] && semi + 12 * oct <= 14)
                    {
                        steps[stepCount] = semi + 12 * oct;
                        stepIsChord[stepCount] = inChord[semi];
                        ++stepCount;
                    }
                }
            }

            // Start on a chord note of the lower octave.
            int idx = 0;
            {
                int firstOct = 0;
                int candidates[12];

                for(int k = 0; k < stepCount && steps[k] < 12; ++k)
                    if(stepIsChord[k])
                        candidates[firstOct++] = k;

                const int pick = static_cast<int>(rand01() * firstOct) % firstOct;
                const bool voiced = rand01() < 0.5f;
                idx = candidates[(voiced ? bell->inversion : pick) % firstOct];
            }

            count = 5 + static_cast<std::size_t>(rand01() * 3.0f) % 3; // 5-7

            int dir = 1;
            float t = 0.0f;

            for(std::size_t k = 0; k < count; ++k)
            {
                // The last note settles on a chord note.
                if(k == count - 1)
                {
                    int best = idx;
                    int bestDist = 1000;

                    for(int j = 0; j < stepCount; ++j)
                    {
                        const int dist = abs(j - idx);

                        if(stepIsChord[j] && dist < bestDist && j != idx)
                        {
                            best = j;
                            bestDist = dist;
                        }
                    }

                    idx = best;
                }

                const float semi = static_cast<float>(steps[idx]);
                bell->noteFreq[k] = root * exp2f(semi / 12.0f);

                // Strength rises and falls over the phrase.
                const float arc = sinf(3.14159265f
                    * (static_cast<float>(k) + 0.5f)
                    / static_cast<float>(count));
                bell->noteVel[k] = 0.45f + 0.45f * arc + 0.10f * rand01();

                bell->noteTime[k] = static_cast<std::size_t>(t * sr);

                // Flowing, slightly uneven pace; the last note is let ring.
                {
                    const float g = rand01();
                    t += g < 0.45f ? 0.16f : (g < 0.75f ? 0.32f
                         : (g < 0.92f ? 0.50f : 0.80f));
                }

                // Walk: mostly by one step, sometimes two; turn around
                // now and then and at the edges.
                if(rand01() < 0.25f)
                    dir = -dir;

                const int stride = rand01() < 0.7f ? 1 : 2;
                int next = idx + dir * stride;

                if(next < 0 || next >= stepCount)
                {
                    dir = -dir;
                    next = idx + dir * stride;
                }

                if(next < 0)
                    next = 0;
                if(next >= stepCount)
                    next = stepCount - 1;

                idx = next;
            }
        }

        for(std::size_t k = 0; k < count; ++k)
            bell->noteDone[k] = k < firstOpen;

        bell->noteCount = count;
        bell->clock = 0;
    }

    // Notes that are due now: tune one bell and strike it.
    float strike[NUUTEventBell::BANK_COUNT] = {};

    if(bell->noteCount > 0)
    {
        bool allDone = true;

        for(std::size_t k = 0; k < bell->noteCount; ++k)
        {
            if(bell->noteDone[k])
                continue;

            allDone = false;

            if(bell->clock >= bell->noteTime[k])
            {
                // The note rings on the quietest bell. Re-tuning a bell that is
                // still ringing cut its sound at once: a click.
                std::size_t b = 0;
                float bestEnergy = 1.0e30f;
                for(std::size_t n = 0; n < NUUTEventBell::BANK_COUNT; ++n)
                {
                    if(strike[n] != 0.0f)
                        continue;           // already struck in this sample
                    float e = 0.0f;
                    for(std::size_t i = 0; i < NUUTEventBell::MODE_COUNT; ++i)
                        if(bell->modeOn[n][i])
                            e += bell->y1[n][i] * bell->y1[n][i] + bell->y2[n][i] * bell->y2[n][i];
                    if(e < bestEnergy)
                    {
                        bestEnergy = e;
                        b = n;
                    }
                }

                for(std::size_t i = 0; i < NUUTEventBell::MODE_COUNT; ++i)
                {
                    const float f = bell->noteFreq[k] * RATIOS[i];

                    // Partials that would be too high are left out.
                    bell->modeOn[b][i] = f < sr * 0.40f;

                    const float radius = expf(-1.0f / (DECAY[i] * sr * bell->decayScale));
                    const float omega = TWO_PI * fminf(f, sr * 0.40f) / sr;

                    bell->coeffA[b][i] = 2.0f * radius * cosf(omega);
                    bell->coeffB[b][i] = -(radius * radius);
                    bell->y1[b][i] = 0.0f;
                    bell->y2[b][i] = 0.0f;
                }

                strike[b] = bell->noteVel[k];
                bell->noteDone[k] = true;
            }
        }

        if(allDone)
            bell->noteCount = 0;
        else
            ++bell->clock;
    }

    float output = 0.0f;

    for(std::size_t n = 0; n < NUUTEventBell::BANK_COUNT; ++n)
    {
        for(std::size_t i = 0; i < NUUTEventBell::MODE_COUNT; ++i)
        {
            if(!bell->modeOn[n][i])
                continue;

            // A single excitation impulse starts the bell ringing.
            const float excitation = EXCITATION[i] * strike[n];

            const float y = excitation
                    + bell->coeffA[n][i] * bell->y1[n][i]
                    + bell->coeffB[n][i] * bell->y2[n][i];

            bell->y2[n][i] = bell->y1[n][i];
            bell->y1[n][i] = y;

            // A mode that has rung out is switched off (it would otherwise be
            // computed forever, at no audible effect, and cost a lot of CPU).
            if(fabsf(y) < 1e-5f && fabsf(bell->y2[n][i]) < 1e-5f)
            {
                bell->modeOn[n][i] = false;
                bell->y1[n][i] = 0.0f;
                bell->y2[n][i] = 0.0f;
            }

            output += y * WEIGHT[i];
        }
    }

    return output * BELL_LEVEL;
}

// ============================================================
// NUUT EVENT GONG
// A large gong (tam-tam). The note is folded into the low register and the
// first two partials are slightly detuned, which gives a slow beating. The
// middle and high partials swell in after the strike. All partials are
// pure tones: there is no noise in the gong. It rings for several seconds.
// One trigger plays two or three strokes, each with its own swell.
// ============================================================

struct NUUTEventGong
{
    static constexpr std::size_t MODE_COUNT = 8;

    float y1[MODE_COUNT] = {};
    float y2[MODE_COUNT] = {};

    float coeffA[MODE_COUNT] = {};
    float coeffB[MODE_COUNT] = {};

    // Each partial has a swell envelope (two one-pole smoothers): slow ones
    // make the upper partials swell after the strike.
    float smooth1[MODE_COUNT] = {};
    float smooth2[MODE_COUNT] = {};
    float smoothK[MODE_COUNT] = {};

    // sin(omega) of each partial: keeps the strike level independent of
    // the (very low) pitch.
    float coeffIn[MODE_COUNT] = {};

    // Each partial is also pushed by a pure tone at its own frequency,
    // which swells in after the strike (no noise: a clean bloom).
    float phC[MODE_COUNT] = {};
    float phS[MODE_COUNT] = {};
    float rotC[MODE_COUNT] = {};
    float rotS[MODE_COUNT] = {};

    // Deep sine body under the strike (a rotating phasor, no sinf per sample).
    float bodyPhase = 0.0f;
    float bodyFreq = 80.0f;
    float bodyEnv = 0.0f;
    float bodyDecay = 0.9999f;
    float bodyC = 1.0f;
    float bodyS = 0.0f;
    float bodyRotC = 1.0f;
    float bodyRotS = 0.0f;

    // CPU: the swell (smoothers and tones) only runs for the first 2.5 s,
    // and a partial that has rung out is switched off.
    float swellScale[MODE_COUNT] = {};
    bool modeOn[MODE_COUNT] = {};
    int bloomLeft = 0;

    // Noise burst at the strike (not used: the gong has no noise).
    float crashEnv = 0.0f;
    float crashDecay = 0.999f;
    float crashLp = 0.0f;

    std::uint32_t rng = 31415u;

    // Strength of the next strike (a repeated hit is softer, so the low
    // partials do not pile up on the ringing tail).
    float strikeGain = 1.0f;

    // 1 = one stroke only (melody at its lowest), otherwise 2 or 3.
    int maxStrokes = 3;

    // A gong gesture is two or three strokes: the first one at the trigger,
    // the others from this small sequencer.
    int seqLeft = 0;
    int seqIndex = 0;
    int seqTimer = 0;

    float sampleRate = 48000.0f;
};


inline void StopNUUTEventGong(NUUTEventGong* gong)
{
    gong->bodyEnv = 0.0f;
    gong->crashEnv = 0.0f;
    gong->bloomLeft = 0;
    gong->seqLeft = 0;

    for(std::size_t i = 0;
        i < NUUTEventGong::MODE_COUNT;
        ++i)
    {
        gong->y1[i] = 0.0f;
        gong->y2[i] = 0.0f;
        gong->smooth1[i] = 0.0f;
        gong->smooth2[i] = 0.0f;
        gong->modeOn[i] = false;
    }
}


inline void InitNUUTEventGong(
    NUUTEventGong* gong,
    float sampleRate)
{
    gong->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    for(std::size_t i = 0;
        i < NUUTEventGong::MODE_COUNT;
        ++i)
    {
        gong->coeffA[i] = 0.0f;
        gong->coeffB[i] = 0.0f;
        gong->smoothK[i] = 1.0f;
    }

    StopNUUTEventGong(gong);
}


inline float ProcessNUUTEventGong(
    NUUTEventGong* gong,
    bool trigger,
    float frequency)
{
    // Inharmonic, like a metal plate. The first two are a detuned pair.
    static constexpr float RATIOS[8] =
        {1.000f, 1.006f, 1.52f, 2.07f, 2.76f, 3.62f, 4.74f, 6.10f};

    // Seconds: the lowest partials ring longest, the highest fade sooner.
    static constexpr float DECAY[8] =
        {8.0f, 7.0f, 6.0f, 5.5f, 4.5f, 3.8f, 3.0f, 2.2f};

    // Seconds for each partial to swell in (small = at the strike).
    static constexpr float BLOOM[8] =
        {0.004f, 0.006f, 0.012f, 0.03f, 0.06f, 0.10f, 0.16f, 0.24f};

    static constexpr float EXCITATION[8] =
        {0.26f, 0.24f, 0.26f, 0.26f, 0.26f, 0.24f, 0.22f, 0.20f};

    // Share of each partial that is struck at once (the rest blooms in).
    static constexpr float IMPACT[8] =
        {1.00f, 1.00f, 1.00f, 0.90f, 0.80f, 0.70f, 0.60f, 0.50f};

    constexpr float BLOOM_DRIVE = 8.0e-6f;

    // Level of each partial. The middle partials carry the gong on small
    // speakers and headphones.
    static constexpr float WEIGHT[8] =
        {0.70f, 0.62f, 0.85f, 0.90f, 0.85f, 0.72f, 0.55f, 0.40f};

    // Overall level.
    constexpr float GONG_LEVEL = 13.0f;
    constexpr float TWO_PI = 6.28318530718f;
    const float sr = gong->sampleRate;

    float strike = 0.0f;
    bool hit = false;
    float hitGain = gong->strikeGain;

    // Strokes 2 and 3 of the gesture.
    static constexpr float SEQ_GAP[2]  = {2.0f, 2.2f};   // seconds: slow, each stroke rings
    static constexpr float SEQ_GAIN[2] = {0.85f, 0.95f};
    if(!trigger && gong->seqLeft > 0 && --gong->seqTimer <= 0)
    {
        hit = true;
        hitGain = gong->strikeGain * SEQ_GAIN[gong->seqIndex];
        ++gong->seqIndex;
        --gong->seqLeft;
        if(gong->seqLeft > 0)
            gong->seqTimer = static_cast<int>(SEQ_GAP[1] * sr);
        // Each stroke starts its own swell.
        for(std::size_t i = 0; i < NUUTEventGong::MODE_COUNT; ++i)
        {
            gong->smooth1[i] = 0.0f;
            gong->smooth2[i] = 0.0f;
            gong->phC[i] = 1.0f;
            gong->phS[i] = 0.0f;
            gong->modeOn[i] = true;
        }
    }

    if(trigger)
    {
        // The note is folded into 260 - 520 Hz.
        const float f0 = NUUTEventFoldFrequency(frequency, 260.0f, 520.0f);

        for(std::size_t i = 0;
            i < NUUTEventGong::MODE_COUNT;
            ++i)
        {
            const float f = fminf(f0 * RATIOS[i], sr * 0.40f);
            const float radius = expf(-1.0f / (DECAY[i] * sr));
            const float omega = TWO_PI * f / sr;

            gong->coeffA[i] = 2.0f * radius * cosf(omega);
            gong->coeffB[i] = -(radius * radius);
            gong->coeffIn[i] = sinf(omega);

            gong->phC[i] = 1.0f;
            gong->phS[i] = 0.0f;
            gong->rotC[i] = cosf(omega);
            gong->rotS[i] = sinf(omega);

            gong->smoothK[i] = 1.0f - expf(-1.0f / (BLOOM[i] * sr));
            gong->swellScale[i] = 1.0f / (0.368f * gong->smoothK[i]);
            gong->modeOn[i] = true;
        }

        // Three strokes, sometimes two.
        gong->rng = gong->rng * 1664525u + 1013904223u;
        gong->seqLeft = gong->maxStrokes <= 1 ? 0 : ((gong->rng >> 24) < 64 ? 1 : 2);
        gong->seqIndex = 0;
        gong->seqTimer = static_cast<int>(SEQ_GAP[0] * sr);
        hit = true;
        hitGain = gong->strikeGain;
        gong->bodyFreq = f0;
        gong->bodyRotC = cosf(TWO_PI * f0 / sr);
        gong->bodyRotS = sinf(TWO_PI * f0 / sr);
    }

    if(hit)
    {
        const float f0 = gong->bodyFreq;
        gong->bloomLeft = static_cast<int>(2.5f * sr);
        gong->bodyEnv = hitGain;
        gong->bodyDecay = expf(-1.0f / (1.6f * sr));
        gong->bodyC = 1.0f;
        gong->bodyS = 0.0f;
        (void)f0;

        strike = hitGain;
        gong->crashEnv = hitGain;
        gong->crashDecay = expf(-1.0f / (0.07f * sr));
    }

    float output = 0.0f;
    const bool blooming = gong->bloomLeft > 0;

    for(std::size_t i = 0;
        i < NUUTEventGong::MODE_COUNT;
        ++i)
    {
        if(!gong->modeOn[i])
            continue;

        float y = gong->coeffA[i] * gong->y1[i]
                  + gong->coeffB[i] * gong->y2[i];

        if(blooming)
        {
            // The strike goes through the smoothers: fast for the low
            // partials, slow (a swell) for the high ones.
            gong->smooth1[i] += gong->smoothK[i] * (strike - gong->smooth1[i]);
            gong->smooth2[i] += gong->smoothK[i] * (gong->smooth1[i] - gong->smooth2[i]);
            const float swell = gong->smooth2[i] * gong->swellScale[i];

            // The pure tone of this partial (a rotating phasor, cheap).
            const float tone = gong->phS[i];
            const float nextC = gong->phC[i] * gong->rotC[i] - tone * gong->rotS[i];
            const float nextS = tone * gong->rotC[i] + gong->phC[i] * gong->rotS[i];
            gong->phC[i] = nextC;
            gong->phS[i] = nextS;

            y += tone * swell * BLOOM_DRIVE;
        }

        // A hit right at the strike.
        if(strike != 0.0f)
            y += strike * EXCITATION[i] * IMPACT[i] * gong->coeffIn[i];

        // A partial that has rung out (far below hearing) is switched off.
        if(!blooming && fabsf(y) < 3.0e-6f && fabsf(gong->y1[i]) < 3.0e-6f)
        {
            gong->modeOn[i] = false;
            gong->y1[i] = 0.0f;
            gong->y2[i] = 0.0f;
            continue;
        }

        gong->y2[i] = gong->y1[i];
        gong->y1[i] = y;

        output += y * WEIGHT[i];
    }

    if(blooming)
        --gong->bloomLeft;

    // Low sine body.
    float body = 0.0f;
    if(gong->bodyEnv > 1.0e-4f)
    {
        body = gong->bodyS * gong->bodyEnv;
        const float nS = gong->bodyS * gong->bodyRotC + gong->bodyC * gong->bodyRotS;
        const float nC = gong->bodyC * gong->bodyRotC - gong->bodyS * gong->bodyRotS;
        gong->bodyS = nS;
        gong->bodyC = nC;
        gong->bodyEnv *= gong->bodyDecay;
    }

    // The gong has no noise: the strike is purely tonal.
    float crack = 0.0f;
    if(gong->crashEnv > 1.0e-3f)
    {
        gong->rng = gong->rng * 1664525u + 1013904223u;
        const float noise =
            static_cast<float>(static_cast<std::int32_t>(gong->rng)) * (1.0f / 2147483648.0f);
        gong->crashLp += 0.35f * (noise - gong->crashLp);
        crack = (noise - gong->crashLp) * gong->crashEnv;
        gong->crashEnv *= gong->crashDecay;
    }

    return (output * 1.5f + body * 0.8f + crack * 0.0f) * GONG_LEVEL;
}


// ============================================================
// NUUT EVENT TRIBAL DRUM
// A hand-drum phrase (djembe / frame-drum style). One trigger plays two or
// three strokes, a little different each time. Three stroke types:
//   low    : deep, with a large pitch drop
//   middle : middle tone, softer
//   high   : short and bright
// Each stroke is a pitch-dropping skin body, a noise burst and a modal
// skin with circular-membrane overtones. The drum is tuned low (the
// triggering note is folded down into 70-150 Hz).
// ============================================================

struct NUUTEventTribalDrum
{
    // 6 skin modes + 3 short metallic partials.
    static constexpr std::size_t MODE_COUNT = 9;
    static constexpr std::size_t PHRASE_STEPS = 3; // max strokes per trigger

    float y1[MODE_COUNT] = {};
    float y2[MODE_COUNT] = {};

    float coeffA[MODE_COUNT] = {};
    float coeffB[MODE_COUNT] = {};
    float coeffIn[MODE_COUNT] = {};

    // Skin body: sine whose pitch drops right after the hit.
    float bodyPhase = 0.0f;
    float bodyBase = 100.0f;
    float bodyEnv = 0.0f;
    float bodyDecay = 0.999f;
    float pitchEnv = 0.0f;
    float pitchDrop = 1.0f;
    float pitchDecay = 0.99f;

    // Slap: bright noise burst.
    float slapEnv = 0.0f;
    float slapAmt = 0.5f;
    float slapDecay = 0.99f;
    float slapLp = 0.0f;

    // The modal skin is excited by one impulse per stroke.
    float impulse = 0.0f;

    std::uint32_t rng = 22222u;

    // 1 = one stroke only (melody at its lowest), 2 or 3 = up to that many.
    int maxStrokes = 3;

    // Stroke sequencer: phraseStep >= phraseCount means idle.
    std::size_t phraseStep = 0;
    std::size_t phraseCount = 0;
    std::size_t samplesToNext = 0;
    std::size_t gapSamples[PHRASE_STEPS] = {};
    int strokeType[PHRASE_STEPS] = {};
    float strokeVel[PHRASE_STEPS] = {};
    float phraseBase = 100.0f;
    float rootBase = 100.0f;
    float strokePitch[PHRASE_STEPS] = {};

    float sampleRate = 48000.0f;
};


inline void StopNUUTEventTribalDrum(NUUTEventTribalDrum* drum)
{
    drum->phraseStep = 0;
    drum->phraseCount = 0;
    drum->samplesToNext = 0;
    drum->bodyEnv = 0.0f;
    drum->slapEnv = 0.0f;
    drum->impulse = 0.0f;

    for(std::size_t i = 0;
        i < NUUTEventTribalDrum::MODE_COUNT;
        ++i)
    {
        drum->y1[i] = 0.0f;
        drum->y2[i] = 0.0f;
    }
}


inline void InitNUUTEventTribalDrum(
    NUUTEventTribalDrum* drum,
    float sampleRate)
{
    drum->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    for(std::size_t i = 0;
        i < NUUTEventTribalDrum::MODE_COUNT;
        ++i)
    {
        drum->coeffA[i] = 0.0f;
        drum->coeffB[i] = 0.0f;
        drum->coeffIn[i] = 0.0f;
    }

    drum->bodyPhase = 0.0f;
    drum->pitchEnv = 0.0f;
    drum->slapLp = 0.0f;
    drum->pitchDecay = expf(-1.0f / (0.045f * drum->sampleRate));

    StopNUUTEventTribalDrum(drum);
}


// One stroke: type 0 = low, 1 = middle, 2 = high.
inline void NUUTEventTribalDrumStroke(
    NUUTEventTribalDrum* d,
    int type,
    float velocity)
{
    // The first six are the skin; the last three are a little metallic
    // ring (inharmonic, quick to fade).
    static constexpr float RATIOS[9] =
        {1.59f, 2.14f, 2.30f, 2.65f, 2.92f, 3.16f, 3.90f, 5.60f, 7.70f};

    static constexpr float WEIGHT[9] =
        {0.45f, 0.30f, 0.25f, 0.20f, 0.14f, 0.10f, 0.26f, 0.18f, 0.10f};

    static constexpr float SKIN_TAU[9] =
        {1.00f, 0.75f, 0.70f, 0.55f, 0.45f, 0.40f, 1.30f, 1.00f, 0.80f};

    //                                    low    mid    high
    static constexpr float PITCH_MUL[3] = {1.00f, 1.50f, 2.00f};
    static constexpr float BODY_TAU[3]  = {0.15f, 0.18f, 0.10f};
    static constexpr float SKIN_BASE[3] = {0.10f, 0.15f, 0.09f};
    static constexpr float DROP[3]      = {1.30f, 0.80f, 0.40f};
    static constexpr float SLAP[3]      = {0.08f, 0.60f, 1.00f};
    static constexpr float SLAP_TAU[3]  = {0.010f, 0.008f, 0.006f};
    static constexpr float LEVEL[3]     = {1.20f, 0.90f, 0.90f};

    constexpr float TWO_PI = 6.28318530718f;

    if(type < 0)
        type = 0;
    if(type > 2)
        type = 2;

    const float sr = d->sampleRate;
    const float f0 = d->phraseBase * PITCH_MUL[type];

    for(std::size_t i = 0;
        i < NUUTEventTribalDrum::MODE_COUNT;
        ++i)
    {
        const float f = fminf(f0 * RATIOS[i], sr * 0.40f);
        const float radius = expf(-1.0f / (SKIN_BASE[type] * SKIN_TAU[i] * sr));
        const float omega = TWO_PI * f / sr;

        d->coeffA[i] = 2.0f * radius * cosf(omega);
        d->coeffB[i] = -(radius * radius);

        // sin(omega) keeps the stroke level independent of the pitch.
        d->coeffIn[i] = WEIGHT[i] * sinf(omega) * velocity * LEVEL[type];
    }

    d->bodyBase = f0;
    d->bodyEnv = velocity * LEVEL[type];
    d->bodyDecay = expf(-1.0f / (BODY_TAU[type] * sr));
    d->pitchEnv = 1.0f;
    d->pitchDrop = DROP[type];

    d->slapEnv = velocity;
    d->slapAmt = SLAP[type];
    d->slapDecay = expf(-1.0f / (SLAP_TAU[type] * sr));

    d->impulse = 1.0f;
}


inline float ProcessNUUTEventTribalDrum(
    NUUTEventTribalDrum* drum,
    bool trigger,
    float frequency)
{
    // Overall level, chosen to sit where the old drum did.
    constexpr float DRUM_LEVEL = 10.0f;
    constexpr float TWO_PI = 6.28318530718f;

    const float sr = drum->sampleRate;

    if(trigger)
    {
        // A new phrase cuts what is still ringing: strokes never pile up.
        StopNUUTEventTribalDrum(drum);

        drum->phraseBase =
            NUUTEventFoldFrequency(frequency, 110.0f, 220.0f);

        drum->rootBase = drum->phraseBase;

        auto rand01 = [drum]() {
            drum->rng = drum->rng * 1664525u + 1013904223u;
            return static_cast<float>(drum->rng >> 8) / 16777216.0f;
        };

        // Two or three short low strokes of the same drum, close together,
        // each a little different.
        drum->phraseCount = drum->maxStrokes <= 1 ? 1
                            : (drum->maxStrokes == 2 || rand01() < 0.80f ? 2 : 3);
        drum->phraseStep = 0;
        drum->samplesToNext = 0;

        for(std::size_t s = 0; s < drum->phraseCount; ++s)
        {
            float gap = 0.0f;
            float vel = 1.0f;

            if(s > 0)
            {
                gap = 0.30f + 0.25f * rand01();
                vel = 0.55f + 0.30f * rand01();
            }

            drum->strokeType[s] = 0;
            drum->strokeVel[s] = vel;
            drum->strokePitch[s] = s == 0 ? 1.0f : 0.90f + 0.20f * rand01();
            drum->gapSamples[s] = static_cast<std::size_t>(gap * sr);
        }
    }

    // Stroke sequencer
    if(drum->phraseStep < drum->phraseCount)
    {
        if(drum->samplesToNext == 0)
        {
            const std::size_t s = drum->phraseStep;

            drum->phraseBase = drum->rootBase * drum->strokePitch[s];

            NUUTEventTribalDrumStroke(
                drum, drum->strokeType[s], drum->strokeVel[s]);

            ++drum->phraseStep;

            if(drum->phraseStep < drum->phraseCount)
                drum->samplesToNext = drum->gapSamples[drum->phraseStep];
        }
        else
        {
            --drum->samplesToNext;
        }
    }

    // Body: sine with a fast pitch drop.
    const float f =
        drum->bodyBase * (1.0f + drum->pitchDrop * drum->pitchEnv);
    drum->pitchEnv *= drum->pitchDecay;

    drum->bodyPhase += f / sr;
    if(drum->bodyPhase >= 1.0f)
        drum->bodyPhase -= 1.0f;

    const float body = NUUTEventSin01(drum->bodyPhase) * drum->bodyEnv;
    drum->bodyEnv *= drum->bodyDecay;

    // Slap: bright noise (noise minus its own low-pass).
    drum->rng = drum->rng * 1664525u + 1013904223u;
    const float noise =
        static_cast<float>(static_cast<std::int32_t>(drum->rng))
        * 4.6566129e-10f;

    drum->slapLp += 0.12f * (noise - drum->slapLp);
    const float slap =
        (noise - drum->slapLp) * drum->slapEnv * drum->slapAmt;
    drum->slapEnv *= drum->slapDecay;

    // Skin overtones
    const float x = drum->impulse;
    drum->impulse = 0.0f;

    float skin = 0.0f;

    for(std::size_t i = 0;
        i < NUUTEventTribalDrum::MODE_COUNT;
        ++i)
    {
        const float y =
            drum->coeffIn[i] * x
            + drum->coeffA[i] * drum->y1[i]
            + drum->coeffB[i] * drum->y2[i];

        drum->y2[i] = drum->y1[i];
        drum->y1[i] = y;

        skin += y;
    }

    return (body * 0.55f + slap * 2.0f + skin * 2.0f) * DRUM_LEVEL;
}

// ============================================================
// NUUT EVENT FLUTE
// A breathy, blown flute. One trigger starts a short "blow": breath
// noise drives the resonant modes, so the tone swells in like air
// across a tube, holds, and then rings out. It sounds an octave up,
// so it stands out from the chord pad that doubles the same notes, and
// it has a slow tremolo and a little direct air.
// ============================================================

struct NUUTEventFlute
{
    static constexpr std::size_t MODE_COUNT = 6;

    float y1[MODE_COUNT] = {};
    float y2[MODE_COUNT] = {};

    float coeffA[MODE_COUNT] = {};
    float coeffB[MODE_COUNT] = {};
    float coeffIn[MODE_COUNT] = {};

    // Blow: number of samples of breath still to come, and its length.
    std::size_t blowTotal = 0;
    std::size_t blowLeft = 0;

    float tremPhase = 0.0f;
    // The chiff (the "tongue" at the start of a blow) decays by a fixed factor
    // per sample: same curve as exp(-t / 60 ms), without an expf per sample.
    float chiffEnv = 0.0f;
    float chiffK = 0.99965f;
    float airLp = 0.0f;
    int lastNote = -1;

    // Second note, for the trill: a second bank of modes, cross-faded.
    float y1b[MODE_COUNT] = {};
    float y2b[MODE_COUNT] = {};
    float coeffA2[MODE_COUNT] = {};
    float coeffB2[MODE_COUNT] = {};
    float coeffIn2[MODE_COUNT] = {};

    bool trill = false;
    float trillRate = 6.5f;
    float trillPhase = 0.0f;

    // Entry of the blow (a longer attack makes a softer entry).
    float blowAttack = 0.30f;
    float chiffAmt = 1.2f;

    // Phrase mode: the voice plays the notes of a melody one by one. Each
    // note has its own length, is not folded, and may end with a trill.
    bool direct = false;
    bool directTrill = false;
    float blowSeconds = 1.8f;
    float blowRelease = 0.9f;

    std::uint32_t rng = 54321u;

    float sampleRate = 48000.0f;
};


inline void StopNUUTEventFlute(NUUTEventFlute* flute)
{
    flute->blowLeft = 0;
    flute->tremPhase = 0.0f;
    flute->airLp = 0.0f;
    flute->trill = false;
    flute->trillPhase = 0.0f;

    for(std::size_t i = 0;
        i < NUUTEventFlute::MODE_COUNT;
        ++i)
    {
        flute->y1[i] = 0.0f;
        flute->y2[i] = 0.0f;
        flute->y1b[i] = 0.0f;
        flute->y2b[i] = 0.0f;
    }
}


// ------------------------------------------------------------
// INITIALIZE
// ------------------------------------------------------------

inline void InitNUUTEventFlute(
    NUUTEventFlute* flute,
    float sampleRate)
{
    flute->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    for(std::size_t i = 0;
        i < NUUTEventFlute::MODE_COUNT;
        ++i)
    {
        flute->coeffA[i] = 0.0f;
        flute->coeffB[i] = 0.0f;
        flute->coeffIn[i] = 0.0f;
        flute->coeffA2[i] = 0.0f;
        flute->coeffB2[i] = 0.0f;
        flute->coeffIn2[i] = 0.0f;
    }

    flute->blowTotal = 0;

    StopNUUTEventFlute(flute);
}


// ------------------------------------------------------------
// PROCESS
// ------------------------------------------------------------

inline float ProcessNUUTEventFlute(
    NUUTEventFlute* flute,
    bool trigger,
    float frequency,
    const float* chord = nullptr,
    float originRatio = 1.0f)
{
    static constexpr float RATIOS[6] =
    {
        1.0f,
        2.0f,
        3.0f,
        4.0f,
        5.0f,
        6.0f
    };

    // How long each mode keeps ringing after the blow stops.
    static constexpr float DECAY[6] =
    {
        0.60f,
        0.45f,
        0.38f,
        0.30f,
        0.24f,
        0.20f
    };

    // Hollow tone: strong fundamental, odd harmonics ahead of even ones.
    static constexpr float WEIGHT[6] =
    {
        0.90f,
        0.40f,
        0.42f,
        0.14f,
        0.16f,
        0.06f
    };

    constexpr float TWO_PI = 6.28318530718f;

    // Blow shape (seconds) and levels.
    constexpr float BLOW_ATTACK = 0.50f;
    constexpr float BLOW_RELEASE = 0.90f;
    constexpr float CHIFF_SECONDS = 0.06f;
    constexpr float BLOW_GAIN = 0.05f;
    constexpr float AIR_GAIN = 0.5f;
    constexpr float FLUTE_LEVEL = 2.2f;

    const float sr = flute->sampleRate;

    if(trigger)
    {
        auto rand01 = [flute]() {
            flute->rng = flute->rng * 1664525u + 1013904223u;
            return static_cast<float>(flute->rng >> 8) / 16777216.0f;
        };

        // With a chord set, the flute picks one of its three notes at
        // random (never the same one twice in a row).
        if(chord != nullptr)
        {
            int n = 0;

            do
            {
                n = static_cast<int>(rand01() * 3.0f) % 3;
            } while(n == flute->lastNote);

            flute->lastNote = n;
            frequency = chord[n];
        }

        // An octave up: the pad plays the same notes lower down.
        // Folded by octaves, so each note keeps its own pitch class.
        if(!flute->direct)
            frequency = NUUTEventFoldFrequency(frequency * 2.0f, 330.0f, 825.0f);

        // Origin knob: the notes move down or up (up to an octave), after
        // the folding, so the octave shift is kept.
        frequency *= fmaxf(0.5f, fminf(2.0f, originRatio));

        // Each blow is either a single note with a soft entry (half of
        // the time) or a little trill between two close notes.
        flute->trill = flute->direct ? flute->directTrill : (rand01() < 0.5f);

        float partner = frequency;

        if(flute->trill)
        {
            // A tone (or sometimes a semitone) above, like a flute trill.
            const float step = rand01() < 0.7f ? 1.122462f : 1.059463f;
            partner = frequency * step;
            flute->trillRate = 5.5f + 3.0f * rand01();
            flute->blowAttack = BLOW_ATTACK;
            flute->chiffAmt = 0.6f;
        }
        else
        {
            flute->blowAttack = 0.90f; // slower, softer entry
            flute->chiffAmt = 0.25f;   // less "tongue" at the start
        }

        // A note of a melody: a short note enters faster than a long one.
        if(flute->direct)
        {
            flute->blowAttack = fminf(0.5f, 0.35f * flute->blowSeconds);
            flute->blowRelease = fminf(0.9f, 0.5f * flute->blowSeconds);
            flute->chiffAmt = 0.45f;
        }
        else
        {
            flute->blowRelease = BLOW_RELEASE;
        }

        for(std::size_t i = 0;
            i < NUUTEventFlute::MODE_COUNT;
            ++i)
        {
            const float radius =
                expf(-1.0f / (DECAY[i] * sr));

            const float fa = fminf(frequency * RATIOS[i], sr * 0.40f);
            const float fb = fminf(partner * RATIOS[i], sr * 0.40f);
            const float oa = TWO_PI * fa / sr;
            const float ob = TWO_PI * fb / sr;

            flute->coeffA[i] = 2.0f * radius * cosf(oa);
            flute->coeffB[i] = -(radius * radius);

            // sin(omega) keeps the level independent of the pitch.
            flute->coeffIn[i] = WEIGHT[i] * sinf(oa);

            flute->coeffA2[i] = 2.0f * radius * cosf(ob);
            flute->coeffB2[i] = -(radius * radius);
            flute->coeffIn2[i] = WEIGHT[i] * sinf(ob);
        }

        flute->blowTotal =
            static_cast<std::size_t>(flute->blowSeconds * sr);
        flute->blowLeft = flute->blowTotal;
        flute->chiffEnv = 1.0f;
        flute->chiffK = expf(-1.0f / (CHIFF_SECONDS * sr));
        flute->tremPhase = 0.0f;
        flute->trillPhase = 0.0f;
    }

    // Breath noise
    flute->rng = flute->rng * 1664525u + 1013904223u;
    const float noise =
        static_cast<float>(static_cast<std::int32_t>(flute->rng))
        * 4.6566129e-10f;

    // Blow envelope: swell in, hold, fade out, plus a short chiff.
    float blow = 0.0f;
    float chiff = 0.0f;

    if(flute->blowLeft > 0)
    {
        const float t =
            static_cast<float>(flute->blowTotal - flute->blowLeft) / sr;
        const float tLeft =
            static_cast<float>(flute->blowLeft) / sr;

        blow = fminf(1.0f, t / flute->blowAttack);
        blow = fminf(blow, tLeft / flute->blowRelease);

        chiff = flute->chiffEnv;
        flute->chiffEnv *= flute->chiffK;

        --flute->blowLeft;
    }

    const float drive = noise * (blow + flute->chiffAmt * chiff) * BLOW_GAIN;

    float modalOutput = 0.0f;

    for(std::size_t i = 0;
        i < NUUTEventFlute::MODE_COUNT;
        ++i)
    {
        const float y =
            flute->coeffIn[i] * drive
            + flute->coeffA[i] * flute->y1[i]
            + flute->coeffB[i] * flute->y2[i];

        flute->y2[i] = flute->y1[i];
        flute->y1[i] = y;

        modalOutput += y;
    }

    // Trill: second note, cross-faded in and out of the first one.
    if(flute->trill)
    {
        float modalB = 0.0f;

        for(std::size_t i = 0;
            i < NUUTEventFlute::MODE_COUNT;
            ++i)
        {
            const float y =
                flute->coeffIn2[i] * drive
                + flute->coeffA2[i] * flute->y1b[i]
                + flute->coeffB2[i] * flute->y2b[i];

            flute->y2b[i] = flute->y1b[i];
            flute->y1b[i] = y;

            modalB += y;
        }

        flute->trillPhase += flute->trillRate / sr;
        if(flute->trillPhase >= 1.0f)
            flute->trillPhase -= 1.0f;

        // The trill starts a little after the note, then goes on.
        const float tPlayed =
            static_cast<float>(flute->blowTotal - flute->blowLeft) / sr;
        const float fade = fmaxf(0.0f, fminf(1.0f, (tPlayed - 0.45f) / 0.35f));

        const float wB =
            fade * (0.5f - 0.5f * NUUTEventSin01(flute->trillPhase < 0.75f
                                                   ? flute->trillPhase + 0.25f
                                                   : flute->trillPhase - 0.75f));

        modalOutput = modalOutput * (1.0f - wB) + modalB * wB;
    }

    // A little direct air (noise minus its own low-pass).
    flute->airLp += 0.12f * (noise - flute->airLp);
    const float air = (noise - flute->airLp) * blow * AIR_GAIN;

    // Slow tremolo that grows after the first half second.
    flute->tremPhase += 5.0f / sr;
    if(flute->tremPhase >= 1.0f)
        flute->tremPhase -= 1.0f;

    const float tremFade =
        fminf(1.0f,
              static_cast<float>(flute->blowTotal - flute->blowLeft)
                  / (0.8f * sr));

    const float trem =
        1.0f + 0.15f * tremFade * NUUTEventSin01(flute->tremPhase);

    return (modalOutput * trem + air) * FLUTE_LEVEL;
}

// ============================================================
// STRING
// Plucked strings in the style of an Indian string instrument
// (sitar / sarod / veena): a bright pluck, a long ringing sustain and a
// soft "buzz" in the upper partials, like a string touching its bridge.
// Each chord note is plucked on its own, one after the other, and the
// notes keep ringing together, so the chord flows like a strum.
// ============================================================

struct NUUTEventString
{
    // 7 partials: the three highest ones (weights 0.10, 0.07, 0.05) were
    // almost inaudible and cost a third of the string's CPU.
    static constexpr std::size_t MODE_COUNT = 7;
    static constexpr std::size_t NOTE_COUNT = 6; // strings that can ring together

    struct Resonator
    {
        float y1[MODE_COUNT] = {};
        float y2[MODE_COUNT] = {};
        float coeffA[MODE_COUNT] = {};
        float coeffB[MODE_COUNT] = {};
    };

    Resonator notes[NOTE_COUNT];

    // Strum: the three strings are plucked one right after the other.
    float strumFreq[NOTE_COUNT] = {};
    float strumVel[NOTE_COUNT] = {};
    std::size_t strumDelay[NOTE_COUNT] = {};
    bool strumPending[NOTE_COUNT] = {};
    // A string is only computed while it still rings.
    bool noteActive[NOTE_COUNT] = {};

    std::uint32_t rng = 97531u;

    // Voicing of the chord (0 = root position, 1 and 2 = inversions): the
    // strum and the spread start higher up the chord.
    int inversion = 0;

    // Phrase mode (notes played one by one by the voice).
    bool direct = false;
    float decayScale = 1.0f;
    float pluckVel = 1.0f;

    float sampleRate = 48000.0f;
};

inline void StopNUUTEventString(NUUTEventString* s)
{
    for(std::size_t n = 0; n < NUUTEventString::NOTE_COUNT; ++n)
    {
        s->strumPending[n] = false;
        s->noteActive[n] = false;

        for(std::size_t i = 0; i < NUUTEventString::MODE_COUNT; ++i)
        {
            s->notes[n].y1[i] = 0.0f;
            s->notes[n].y2[i] = 0.0f;
        }
    }
}

inline void InitNUUTEventString(
    NUUTEventString* s,
    float sampleRate)
{
    s->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    for(std::size_t n = 0;
        n < NUUTEventString::NOTE_COUNT;
        ++n)
    {
        for(std::size_t i = 0;
            i < NUUTEventString::MODE_COUNT;
            ++i)
        {
            s->notes[n].coeffA[i] = 0.0f;
            s->notes[n].coeffB[i] = 0.0f;
        }
    }

    StopNUUTEventString(s);
}

// chord: the three notes of the chord, or nullptr (then the single
// frequency is used for whichever note is triggered).
inline float ProcessNUUTEventString(
    NUUTEventString* s,
    bool trigger,
    float frequency,
    int noteIndex,
    const float* chord = nullptr)
{
    // Slightly stretched, like a real string.
    static constexpr float RATIOS[10] =
    {
        1.000f, 2.001f, 3.003f, 4.006f, 5.010f,
        6.015f, 7.021f, 8.028f, 9.036f, 10.045f
    };

    // Long sustain; the upper partials ring on (the buzz).
    static constexpr float DECAY[10] =
    {
        2.60f, 2.20f, 1.90f, 1.70f, 1.50f,
        1.30f, 1.10f, 0.95f, 0.80f, 0.70f
    };

    // Pluck brightness (before the pluck position is applied).
    static constexpr float EXCITATION[10] =
    {
        0.26f, 0.24f, 0.20f, 0.17f, 0.14f,
        0.12f, 0.10f, 0.08f, 0.07f, 0.06f
    };

    // Softer highs than before: a warmer string.
    static constexpr float WEIGHT[10] =
    {
        0.85f, 0.70f, 0.52f, 0.40f, 0.30f,
        0.22f, 0.15f, 0.10f, 0.07f, 0.05f
    };

    // Partials from this one up go through the soft "buzz".
    constexpr std::size_t BUZZ_FROM = 3;
    constexpr float BUZZ_DRIVE = 1.8f;
    constexpr float STRING_LEVEL = 1.25f;
    constexpr float PI = 3.14159265359f;
    constexpr float TWO_PI = 6.28318530718f;

    const float sr = s->sampleRate;

    auto rand01 = [s]() {
        s->rng = s->rng * 1664525u + 1013904223u;
        std::uint32_t x = s->rng;
        x ^= x >> 16;
        x *= 0x45d9f3bu;
        x ^= x >> 16;
        return static_cast<float>(x >> 8) / 16777216.0f;
    };

    // What each string is plucked with in this sample (zero = nothing).
    float excite[NUUTEventString::NOTE_COUNT][NUUTEventString::MODE_COUNT];
    bool plucked[NUUTEventString::NOTE_COUNT] = {};

    // Tunes string n to f0 and fills its pluck.
    auto pluck = [&](std::size_t n, float f0, float vel) {
        // Each pluck is a little different: the pluck position moves.
        const float pos = 0.12f + 0.14f * rand01();

        auto& r = s->notes[n];
        s->noteActive[n] = true;
        plucked[n] = true;

        for(std::size_t i = 0; i < NUUTEventString::MODE_COUNT; ++i)
        {
            const float f = fminf(f0 * RATIOS[i], sr * 0.40f);
            const float radius = expf(-1.0f / (DECAY[i] * sr * s->decayScale));
            const float omega = TWO_PI * f / sr;

            r.coeffA[i] = 2.0f * radius * cosf(omega);
            r.coeffB[i] = -(radius * radius);

            const float k = static_cast<float>(i + 1);
            excite[n][i] =
                EXCITATION[i] * (0.35f + fabsf(sinf(PI * k * pos))) * vel;
        }
    };

    if(trigger)
    {
        if(chord != nullptr)
        {
            // One trigger plays one gesture on the chord. The gesture is
            // different every time, so the strings never sound the same:
            //   - a quick strum of the three notes (about a third of the time)
            //   - a slow, harp-like spread of the notes
            //   - a short phrase of plucks
            // (The later notes that the main asks for are not needed.)
            if(noteIndex == 0)
            {
                // The chord notes on a ladder of two octaves, lowest first.
                float ladder[6];
                for(std::size_t n = 0; n < 3; ++n)
                {
                    ladder[n] = NUUTEventFoldFrequency(chord[n], 200.0f, 400.0f);
                    ladder[n + 3] = ladder[n] * 2.0f;
                }
                for(int a = 0; a < 5; ++a)
                    for(int b = 0; b < 5 - a; ++b)
                        if(ladder[b] > ladder[b + 1])
                        {
                            const float t = ladder[b];
                            ladder[b] = ladder[b + 1];
                            ladder[b + 1] = t;
                        }

                const float kind = rand01();
                std::size_t count = 0;
                float t = 0.0f;

                if(kind < 0.35f)
                {
                    // Quick strum: the three notes, 50 - 120 ms apart, in a
                    // random voicing (some notes an octave higher).
                    count = 3;
                    const bool down = rand01() < 0.6f;

                    for(std::size_t k = 0; k < 3; ++k)
                    {
                        const std::size_t n = down ? k : 2 - k;
                        float f = ladder[n + s->inversion]; // the three lowest
                        if(rand01() < 0.30f)
                            f *= 2.0f;                  // some an octave up

                        s->strumFreq[k] = f;
                        s->strumVel[k] = k == 0 ? 1.0f : 0.75f + 0.20f * rand01();
                        s->strumDelay[k] = static_cast<std::size_t>(t * sr);
                        t += 0.05f + 0.07f * rand01();
                    }
                }
                else if(kind < 0.65f)
                {
                    // Harp-like spread: slow, one note after the other, up
                    // or down, 0.16 - 0.32 s apart.
                    count = 4;
                    const bool up = rand01() < 0.6f;

                    for(std::size_t k = 0; k < 4; ++k)
                    {
                        s->strumFreq[k] = ladder[(up ? k : 3 - k) + s->inversion];
                        s->strumVel[k] = 0.80f + 0.20f * rand01();
                        s->strumDelay[k] = static_cast<std::size_t>(t * sr);
                        t += 0.16f + 0.16f * rand01();
                    }
                }
                else
                {
                    // Short phrase: 5 - 6 plucks walking along the ladder.
                    count = 5 + static_cast<std::size_t>(rand01() * 2.0f) % 2;
                    int idx = static_cast<int>(rand01() * 3.0f) % 3 + s->inversion;
                    int dir = 1;

                    for(std::size_t k = 0; k < count; ++k)
                    {
                        s->strumFreq[k] = ladder[idx];

                        const float arc = sinf(3.14159265f
                            * (static_cast<float>(k) + 0.5f)
                            / static_cast<float>(count));
                        s->strumVel[k] = 0.55f + 0.40f * arc + 0.05f * rand01();
                        s->strumDelay[k] = static_cast<std::size_t>(t * sr);
                        {
                            const float g = rand01();
                            t += g < 0.45f ? 0.15f : (g < 0.75f ? 0.30f
                                 : (g < 0.92f ? 0.48f : 0.75f));
                        }

                        if(rand01() < 0.25f)
                            dir = -dir;

                        int next = idx + dir * (rand01() < 0.7f ? 1 : 2);
                        if(next < 0 || next > 5)
                        {
                            dir = -dir;
                            next = idx + dir;
                        }
                        idx = next < 0 ? 0 : (next > 5 ? 5 : next);
                    }
                }

                for(std::size_t k = 0; k < NUUTEventString::NOTE_COUNT; ++k)
                    s->strumPending[k] = k < count;
            }
        }
        else if(noteIndex >= 0
                && noteIndex < static_cast<int>(NUUTEventString::NOTE_COUNT))
        {
            // Without a chord: one string per trigger, as before.
            pluck(static_cast<std::size_t>(noteIndex),
                  s->direct ? frequency
                            : fmaxf(180.0f, fminf(700.0f, frequency)),
                  s->direct ? s->pluckVel : 1.0f);
        }
    }

    // Strum plucks that are due now.
    for(std::size_t n = 0; n < NUUTEventString::NOTE_COUNT; ++n)
    {
        if(!s->strumPending[n])
            continue;

        if(s->strumDelay[n] == 0)
        {
            pluck(n, s->strumFreq[n], s->strumVel[n]);
            s->strumPending[n] = false;
        }
        else
        {
            --s->strumDelay[n];
        }
    }

    float output = 0.0f;

    for(std::size_t n = 0; n < NUUTEventString::NOTE_COUNT; ++n)
    {
        // A string that has rung out costs nothing.
        if(!s->noteActive[n])
            continue;

        auto& r = s->notes[n];

        float low = 0.0f;
        float high = 0.0f;
        float peak = 0.0f;

        for(std::size_t i = 0; i < NUUTEventString::MODE_COUNT; ++i)
        {
            const float y =
                (plucked[n] ? excite[n][i] : 0.0f)
                + r.coeffA[i] * r.y1[i]
                + r.coeffB[i] * r.y2[i];

            r.y2[i] = r.y1[i];
            r.y1[i] = y;
            peak = fmaxf(peak, fabsf(y));

            if(i < BUZZ_FROM)
                low += y * WEIGHT[i];
            else
                high += y * WEIGHT[i];
        }

        // Soft saturation of the upper partials: the jawari buzz.
        const float h = high * BUZZ_DRIVE;
        const float h2 = h * h;
        const float buzz = (fabsf(h) > 3.0f)
            ? (h > 0.0f ? 1.0f : -1.0f)
            : h * (27.0f + h2) / (27.0f + 9.0f * h2);

        output += low + buzz / BUZZ_DRIVE;

        // Rung out (well below hearing): switch the string off.
        if(peak < 1e-5f)
        {
            s->noteActive[n] = false;
            for(std::size_t i = 0; i < NUUTEventString::MODE_COUNT; ++i)
            {
                r.y1[i] = 0.0f;
                r.y2[i] = 0.0f;
            }
        }
    }

    return output * STRING_LEVEL;
}


// ============================================================
// NUUT EVENT VOICE SELECTOR
// Selects exactly one event timbre at a time.
// ============================================================


enum class NUUTEventTimbre
{
    CrystalBell,
    Gong,
    TribalDrum,
    Flute,
    String
};


struct NUUTEventVoice
{
    NUUTEventBell bell;
    NUUTEventGong gong;
    NUUTEventTribalDrum tribalDrum;
    NUUTEventFlute flute;
    NUUTEventString string;

    NUUTEventTimbre timbre = NUUTEventTimbre::CrystalBell;

    // Voicing of the chord, 0..2 (see the bell and the string).
    int inversion = 0;

    // 1 for the first hit of an event, lower for the repeats (gong).
    float repeatGain = 1.0f;

    // Melody (flute): a phrase of notes of different lengths on the chord.
    static constexpr int PHRASE_MAX = 8;
    int phCount = 0;
    int phIdx = 0;
    std::size_t phClock = 0;
    std::size_t phTime[PHRASE_MAX] = {};
    float phFreq[PHRASE_MAX] = {};
    float phDur[PHRASE_MAX] = {};
    bool phTrill[PHRASE_MAX] = {};
    std::uint32_t phRng = 24680u;
    int phRr = 0;           // next string for a phrase note
    // How the melodic instruments (bell, strings, flute) play an event:
    //   0 = one single note (melody fader at the bottom: plays along with other
    //       instruments without a melody of its own),
    //   1 = the motif below, set by the main for every gesture.
    int melodyMode = 1;
    int singleIndex = 0;    // mode 0: which note of the chord (0 = root)

    // The motif: steps on the scale of the chord (0 = root, 1 = the next note of
    // the scale...), each with its length in seconds; the last may end in a trill.
    static constexpr int MOTIF_MAX = 8;
    int motifN = 0;
    int motifStep[MOTIF_MAX] = {};
    float motifDur[MOTIF_MAX] = {};
    bool motifTrill = false;
    bool motifHigh = false; // bells: a high or a low register

    // The instrument that played before the last change keeps ringing.
    NUUTEventTimbre prevTimbre = NUUTEventTimbre::CrystalBell;
    int prevLeft = 0;

    // A third instrument (the aspect changed again while a tail was still
    // ringing): it fades out quickly instead of being cut.
    NUUTEventTimbre prev2Timbre = NUUTEventTimbre::CrystalBell;
    int prev2Left = 0;
    int prev2Len = 1;
    float prev2Gain = 0.0f;

    // The three notes of the current chord (see SetNUUTEventChord).
    float chord[3] = {432.0f, 432.0f, 432.0f};
    bool hasChord = false;

    // Ratio of the Origin knob (0.5 = an octave down, 2 = an octave up).
    float originRatio = 1.0f;

    // Brightness modulation: a low-pass whose cutoff breathes slowly.
    // brightDepthOct = 0 switches it off (the sound passes untouched).
    float brightRateHz     = 0.0f;
    float brightDepthOct   = 0.0f;
    float brightCeilingHz  = 9000.0f;
    float brightPhase      = 0.0f;
    float brightK          = 1.0f;
    float brightState      = 0.0f;
    unsigned brightCounter = 0;

    float sampleRate = 48000.0f;
};


inline void InitNUUTEventVoice(
    NUUTEventVoice* voice,
    float sampleRate)
{
    voice->sampleRate =
        sampleRate > 0.0f ? sampleRate : 48000.0f;

    voice->timbre = NUUTEventTimbre::CrystalBell;
    voice->brightPhase   = 0.0f;
    voice->brightState   = 0.0f;
    voice->brightK       = 1.0f;
    voice->brightCounter = 0;

    InitNUUTEventBell(
        &voice->bell,
        voice->sampleRate);

    InitNUUTEventGong(
        &voice->gong,
        voice->sampleRate);

    InitNUUTEventTribalDrum(
        &voice->tribalDrum,
        voice->sampleRate);

    InitNUUTEventFlute(
        &voice->flute,
        voice->sampleRate);

    InitNUUTEventString(
        &voice->string,
        voice->sampleRate);
}


// Tells the events the three notes of the current chord. Bell, strings and
// flute then play these notes; without it they play the single frequency.
inline void SetNUUTEventChord(
    NUUTEventVoice* voice,
    float note0,
    float note1,
    float note2)
{
    voice->chord[0] = note0;
    voice->chord[1] = note1;
    voice->chord[2] = note2;
    voice->hasChord = true;
}


// Origin knob ratio (same value the main uses for the pads); the flute
// follows it.
inline void SetNUUTEventOrigin(
    NUUTEventVoice* voice,
    float originRatio)
{
    voice->originRatio = originRatio;
}


inline void StopNUUTEventTimbre(NUUTEventVoice* voice, NUUTEventTimbre t)
{
    switch(t)
    {
        case NUUTEventTimbre::CrystalBell: StopNUUTEventBell(&voice->bell); break;
        case NUUTEventTimbre::Gong: StopNUUTEventGong(&voice->gong); break;
        case NUUTEventTimbre::TribalDrum: StopNUUTEventTribalDrum(&voice->tribalDrum); break;
        case NUUTEventTimbre::Flute: StopNUUTEventFlute(&voice->flute); break;
        case NUUTEventTimbre::String: StopNUUTEventString(&voice->string); break;
    }
}

// Level of the tail of the previous instrument: full, then it fades out over
// the last quarter of a second.
inline float NUUTEventTailGain(const NUUTEventVoice* voice)
{
    const int fadeLen = static_cast<int>(0.25f * voice->sampleRate);
    if(voice->prevLeft >= fadeLen)
        return 1.0f;
    const float g = static_cast<float>(voice->prevLeft) / static_cast<float>(fadeLen);
    return g * g;
}

inline void SetNUUTEventTimbre(
    NUUTEventVoice* voice,
    NUUTEventTimbre timbre)
{
    if(timbre != voice->timbre)
    {
        voice->phCount = 0;
        voice->bell.direct = false;
        voice->string.direct = false;

        const NUUTEventTimbre old = voice->timbre;

        // The tail still ringing from the change before (a third instrument):
        // it fades out in 80 ms from where it is, it is not cut.
        if(voice->prevLeft > 0 && voice->prevTimbre != old && voice->prevTimbre != timbre)
        {
            if(voice->prev2Left > 0)
                StopNUUTEventTimbre(voice, voice->prev2Timbre);   // a fourth change in a row
            voice->prev2Timbre = voice->prevTimbre;
            voice->prev2Gain = NUUTEventTailGain(voice);
            voice->prev2Len = static_cast<int>(0.08f * voice->sampleRate);
            voice->prev2Left = voice->prev2Len;
        }

        // The new instrument may still be ringing as a tail: if it is still at
        // full level it simply goes on, otherwise it starts from silence.
        const bool newIsLoudTail = voice->prevLeft > 0 && voice->prevTimbre == timbre
                                   && NUUTEventTailGain(voice) >= 1.0f;

        // Everything that is not ringing any more is reset. The instrument that
        // was playing is not cut: it rings out (a gong for 4 s, the others for
        // 1 s) while the new one starts.
        const NUUTEventTimbre all[5] = {NUUTEventTimbre::CrystalBell, NUUTEventTimbre::Gong,
                                        NUUTEventTimbre::TribalDrum, NUUTEventTimbre::Flute,
                                        NUUTEventTimbre::String};
        for(const NUUTEventTimbre t : all)
        {
            if(t == old)
                continue;
            if(t == timbre)
            {
                if(newIsLoudTail)
                    continue;
                if(voice->prev2Left > 0 && voice->prev2Timbre == timbre)
                    voice->prev2Left = 0;
                StopNUUTEventTimbre(voice, t);
                continue;
            }
            if(voice->prev2Left > 0 && t == voice->prev2Timbre)
                continue;
            StopNUUTEventTimbre(voice, t);
        }
        voice->prevTimbre = old;
        voice->prevLeft = static_cast<int>(
            (old == NUUTEventTimbre::Gong ? 4.0f : 1.0f) * voice->sampleRate);
    }

    voice->timbre = timbre;
}


#if NUUT_FLUTE_PHRASE
// Builds a melody on the current chord: 3 to 6 notes that walk along the
// chord and its scale, with long and short notes, ending on a chord note
// (the last one is the longest, sometimes with a trill). Every call makes a
// different phrase.
inline void BuildNUUTEventPhrase(NUUTEventVoice* voice, float rootLow)
{
    auto rand01 = [voice]() {
        voice->phRng = voice->phRng * 1664525u + 1013904223u;
        return static_cast<float>(voice->phRng >> 8) / 16777216.0f;
    };

    const float sr = voice->sampleRate;
    const float root = NUUTEventFoldFrequency(voice->chord[0], rootLow, 2.0f * rootLow);

    bool inScale[12] = {};
    bool inChord[12] = {};
    static constexpr int BASE[6] = {0, 2, 4, 5, 7, 9};
    for(int b : BASE)
        inScale[b] = true;
    for(int c = 0; c < 3; ++c)
    {
        int semi = static_cast<int>(
            roundf(12.0f * log2f(voice->chord[c] / voice->chord[0])));
        semi = ((semi % 12) + 12) % 12;
        inScale[semi] = true;
        inChord[semi] = true;
    }

    // One octave and a bit of scale steps (up to 11 semitones above the root).
    int steps[16];
    bool stepIsChord[16];
    int stepCount = 0;
    for(int semi = 0; semi < 12; ++semi)
    {
        if(inScale[semi])
        {
            steps[stepCount] = semi;
            stepIsChord[stepCount] = inChord[semi];
            ++stepCount;
        }
    }

    // Start on a chord note: the root, or the 2nd / 3rd one (inversion).
    int chordIdx[4];
    int chordN = 0;
    for(int k = 0; k < stepCount; ++k)
        if(stepIsChord[k])
            chordIdx[chordN++] = k;
    int idx = chordIdx[(rand01() < 0.5f ? voice->inversion
                                        : static_cast<int>(rand01() * chordN))
                       % chordN];

    int count = 3 + static_cast<int>(rand01() * 4.0f) % 4;   // 3..6
    int dir = rand01() < 0.5f ? 1 : -1;
    float t = 0.0f;
    int prevIdx = -1;

    static constexpr float LENGTHS[6] = {0.30f, 0.30f, 0.45f, 0.60f, 0.90f, 1.20f};

    for(int k = 0; k < count; ++k)
    {
        const bool last = (k == count - 1);

        if(last)
        {
            int best = idx;
            int bestDist = 1000;
            for(int j = 0; j < stepCount; ++j)
            {
                const int d = j > idx ? j - idx : idx - j;
                if(stepIsChord[j] && d < bestDist && j != idx && j != prevIdx)
                {
                    best = j;
                    bestDist = d;
                }
            }
            idx = best;
        }
        prevIdx = idx;

        float dur = last ? 1.4f + 0.6f * rand01()
                         : LENGTHS[static_cast<int>(rand01() * 6.0f) % 6];
        // A phrase never runs longer than about 4.5 s.
        if(t + dur > 4.5f)
            dur = fmaxf(0.3f, 4.5f - t);

        voice->phFreq[k] = root * exp2f(static_cast<float>(steps[idx]) / 12.0f);
        voice->phDur[k] = dur;
        voice->phTime[k] = static_cast<std::size_t>(t * sr);
        voice->phTrill[k] = last && dur >= 1.2f && rand01() < 0.4f;

        // The next note starts a little before this one ends (legato).
        t += dur * 0.85f;

        if(rand01() < 0.30f)
            dir = -dir;
        const float s = rand01();
        const int stride = s < 0.6f ? 1 : (s < 0.9f ? 2 : 3);
        int next = idx + dir * stride;
        if(next < 0 || next >= stepCount)
        {
            dir = -dir;
            next = idx + dir * stride;
        }
        next = next < 0 ? 0 : (next >= stepCount ? stepCount - 1 : next);
        // Never the same note twice in a row.
        if(next == idx)
            next = idx > 0 ? idx - 1 : idx + 1;
        idx = next;

        if(t > 4.4f)
        {
            count = k + 1;
            break;
        }
    }

    voice->phCount = count;
    voice->phIdx = 0;
    voice->phClock = 0;
}

// Builds the phrase of the current motif on the chord: the motif steps walk on
// the scale of the chord (the same scale BuildNUUTEventPhrase uses).
inline void BuildNUUTEventMotifPhrase(NUUTEventVoice* voice, float rootLow)
{
    const float sr = voice->sampleRate;
    const float root = NUUTEventFoldFrequency(voice->chord[0], rootLow, 2.0f * rootLow);
    bool inScale[12] = {};
    static constexpr int BASE[6] = {0, 2, 4, 5, 7, 9};
    for(int b : BASE)
        inScale[b] = true;
    for(int c = 0; c < 3; ++c)
    {
        int semi = static_cast<int>(roundf(12.0f * log2f(voice->chord[c] / voice->chord[0])));
        semi = ((semi % 12) + 12) % 12;
        inScale[semi] = true;
    }
    int steps[12];
    int n = 0;
    for(int semi = 0; semi < 12; ++semi)
        if(inScale[semi])
            steps[n++] = semi;

    float t = 0.0f;
    int count = 0;
    for(int k = 0; k < voice->motifN && k < NUUTEventVoice::PHRASE_MAX; ++k)
    {
        const int st = voice->motifStep[k];
        const int oct = st >= 0 ? st / n : -((-st + n - 1) / n);
        const int semi = steps[st - oct * n] + 12 * oct;
        float dur = voice->motifDur[k];
        if(t + dur > 4.5f)
            dur = fmaxf(0.3f, 4.5f - t);
        voice->phFreq[k] = root * exp2f(static_cast<float>(semi) / 12.0f);
        voice->phDur[k] = dur;
        voice->phTime[k] = static_cast<std::size_t>(t * sr);
        voice->phTrill[k] = voice->motifTrill && k == voice->motifN - 1 && dur >= 1.0f;
        ++count;
        t += dur * 0.85f;            // the next note starts a little early (legato)
        if(t > 4.4f)
            break;
    }
    voice->phCount = count;
    voice->phIdx = 0;
    voice->phClock = 0;
}

// Called once per sample while a phrase plays: true when the next note of
// the phrase starts now (then freq, dur and trill describe it).
inline bool NUUTEventPhraseTick(
    NUUTEventVoice* voice, float& freq, float& dur, bool& trill)
{
    if(voice->phCount <= 0)
        return false;

    bool fire = false;
    if(voice->phClock >= voice->phTime[voice->phIdx])
    {
        const int k = voice->phIdx++;
        freq = voice->phFreq[k];
        dur = voice->phDur[k];
        trill = voice->phTrill[k];
        fire = true;
        if(voice->phIdx >= voice->phCount)
            voice->phCount = 0;
    }
    ++voice->phClock;
    return fire;
}


#endif

inline float ProcessNUUTEventVoiceCurrent(
    NUUTEventVoice* voice,
    bool trigger,
    float frequency,
    int stringNoteIndex = -1)
{
    switch(voice->timbre)
    {
        case NUUTEventTimbre::CrystalBell:
        {
            voice->bell.inversion = voice->inversion;
#if NUUT_FLUTE_PHRASE
            if(trigger && voice->hasChord)
            {
                if(voice->melodyMode == 0)
                {
                    // One bell, one note of the chord, rung long.
                    voice->phCount = 0;
                    voice->bell.direct = true;
                    voice->bell.decayScale = 1.6f;
                    voice->bell.singleVel = 0.9f;
                    return ProcessNUUTEventBell(&voice->bell, true,
                        NUUTEventFoldFrequency(voice->chord[voice->singleIndex % 3], 330.0f, 660.0f), nullptr);
                }
                BuildNUUTEventMotifPhrase(voice, voice->motifHigh ? 660.0f : 330.0f);
                voice->bell.direct = true;
                trigger = false;
            }

            float nf = frequency, nd = 0.0f;
            bool nt = false;
            if(NUUTEventPhraseTick(voice, nf, nd, nt))
            {
                voice->bell.decayScale = fminf(2.2f, 0.5f + 0.8f * nd);
                voice->bell.singleVel = 0.6f + 0.35f * fminf(1.0f, nd / 1.2f);
                return ProcessNUUTEventBell(&voice->bell, true, nf, nullptr);
            }
            if(voice->phCount > 0 || voice->bell.direct)
                return ProcessNUUTEventBell(&voice->bell, false, nf, nullptr);
            voice->bell.decayScale = 1.0f;
#endif
            return ProcessNUUTEventBell(
                &voice->bell,
                trigger,
                frequency,
                voice->hasChord ? voice->chord : nullptr);
        }

        case NUUTEventTimbre::Gong:
            voice->gong.strikeGain = voice->repeatGain;
            voice->gong.maxStrokes = voice->melodyMode == 0 ? 1 : 3;
            return ProcessNUUTEventGong(
                &voice->gong,
                trigger,
                voice->hasChord ? voice->chord[0] : frequency);

        case NUUTEventTimbre::TribalDrum:
            voice->tribalDrum.maxStrokes = voice->melodyMode == 0 ? 1 : (voice->motifN >= 5 ? 3 : 2);
            return ProcessNUUTEventTribalDrum(
                &voice->tribalDrum,
                trigger,
                voice->hasChord ? voice->chord[0] : frequency);

        case NUUTEventTimbre::Flute:
        {
#if !NUUT_FLUTE_PHRASE
            return ProcessNUUTEventFlute(
                &voice->flute, trigger, frequency,
                voice->hasChord ? voice->chord : nullptr, voice->originRatio);
#else
            if(trigger && (!voice->hasChord || voice->melodyMode == 0))
            {
                // One long, soft note (no trill): the flute just sings along.
                voice->phCount = 0;
                voice->flute.direct = true;
                voice->flute.directTrill = false;
                voice->flute.blowSeconds = 2.4f;
                const float f = voice->hasChord
                    ? NUUTEventFoldFrequency(voice->chord[voice->singleIndex % 3], 330.0f, 660.0f)
                    : frequency;
                return ProcessNUUTEventFlute(&voice->flute, true, f, nullptr, voice->originRatio);
            }

            if(trigger)
                BuildNUUTEventMotifPhrase(voice, 220.0f);

            bool fire = false;
            float fireFreq = frequency;

            if(voice->phCount > 0)
            {
                if(voice->phClock >= voice->phTime[voice->phIdx])
                {
                    const int k = voice->phIdx++;
                    fire = true;
                    fireFreq = voice->phFreq[k];
                    voice->flute.direct = true;
                    voice->flute.directTrill = voice->phTrill[k];
                    voice->flute.blowSeconds = voice->phDur[k];
                    if(voice->phIdx >= voice->phCount)
                        voice->phCount = 0;
                }
                ++voice->phClock;
            }

            return ProcessNUUTEventFlute(
                &voice->flute, fire, fireFreq, nullptr, voice->originRatio);
#endif
        }

        case NUUTEventTimbre::String:
        {
            voice->string.inversion = voice->inversion;
#if NUUT_FLUTE_PHRASE
            if(trigger && voice->hasChord)
            {
                if(voice->melodyMode == 0)
                {
                    // One plucked string, one note of the chord.
                    voice->phCount = 0;
                    voice->string.direct = true;
                    voice->string.decayScale = 1.3f;
                    voice->string.pluckVel = 0.9f;
                    const int n = voice->phRr++ % static_cast<int>(NUUTEventString::NOTE_COUNT);
                    return ProcessNUUTEventString(&voice->string, true,
                        NUUTEventFoldFrequency(voice->chord[voice->singleIndex % 3], 196.0f, 392.0f), n, nullptr);
                }
                BuildNUUTEventMotifPhrase(voice, 196.0f);
                voice->string.direct = true;
                trigger = false;
            }

            float nf = frequency, nd = 0.0f;
            bool nt = false;
            if(NUUTEventPhraseTick(voice, nf, nd, nt))
            {
                voice->string.decayScale = fminf(1.4f, 0.5f + 0.6f * nd);
                voice->string.pluckVel = 0.6f + 0.4f * fminf(1.0f, nd / 1.2f);
                const int n = voice->phRr++ % static_cast<int>(NUUTEventString::NOTE_COUNT);
                return ProcessNUUTEventString(&voice->string, true, nf, n, nullptr);
            }
            if(voice->phCount > 0)
                return ProcessNUUTEventString(&voice->string, false, nf, -1, nullptr);
            voice->string.decayScale = 1.0f;
            voice->string.direct = false;
#endif
            return ProcessNUUTEventString(
                &voice->string,
                trigger,
                frequency,
                stringNoteIndex,
                voice->hasChord ? voice->chord : nullptr);
        }

        default:
            return 0.0f;
    }
}


// One instrument, without a new trigger (a ringing tail).
inline float ProcessNUUTEventTail(NUUTEventVoice* voice, NUUTEventTimbre t, float frequency)
{
    switch(t)
    {
        case NUUTEventTimbre::CrystalBell:
            return ProcessNUUTEventBell(&voice->bell, false, frequency, nullptr);
        case NUUTEventTimbre::Gong:
            return ProcessNUUTEventGong(&voice->gong, false, frequency);
        case NUUTEventTimbre::TribalDrum:
            return ProcessNUUTEventTribalDrum(&voice->tribalDrum, false, frequency);
        case NUUTEventTimbre::Flute:
            return ProcessNUUTEventFlute(&voice->flute, false, frequency, nullptr, voice->originRatio);
        case NUUTEventTimbre::String:
            return ProcessNUUTEventString(&voice->string, false, frequency, -1, nullptr);
    }
    return 0.0f;
}

// The current instrument, plus the tails of the previous ones while they ring.
inline float ProcessNUUTEventVoiceRaw(
    NUUTEventVoice* voice,
    bool trigger,
    float frequency,
    int stringNoteIndex = -1)
{
    float out = ProcessNUUTEventVoiceCurrent(
        voice, trigger, frequency, stringNoteIndex);

    if(voice->prevLeft > 0 && voice->prevTimbre != voice->timbre)
    {
        --voice->prevLeft;
        // The tail of the old instrument is still ringing when its time is up
        // (a string after 1 s, a gong after 4 s): stopping it at once was a
        // click. So it fades out over its last quarter of a second.
        out += ProcessNUUTEventTail(voice, voice->prevTimbre, frequency)
               * NUUTEventTailGain(voice);
        if(voice->prevLeft == 0)
            StopNUUTEventTimbre(voice, voice->prevTimbre);   // silent now: clean
    }

    if(voice->prev2Left > 0 && voice->prev2Timbre != voice->timbre)
    {
        --voice->prev2Left;
        const float g = voice->prev2Gain * static_cast<float>(voice->prev2Left)
                        / static_cast<float>(voice->prev2Len);
        out += ProcessNUUTEventTail(voice, voice->prev2Timbre, frequency) * g;
        if(voice->prev2Left == 0)
            StopNUUTEventTimbre(voice, voice->prev2Timbre);
    }
    else
    {
        voice->prev2Left = 0;
    }
    return out;
}

// Sets the brightness modulation of the events: how fast the cutoff
// breathes (Hz), how far it falls from the ceiling (in octaves) and the
// ceiling itself (Hz). Depth 0 = off. Call it once per block.
inline void SetNUUTEventBrightness(
    NUUTEventVoice* voice,
    float rateHz,
    float depthOctaves,
    float ceilingHz)
{
    voice->brightRateHz    = rateHz;
    voice->brightDepthOct  = depthOctaves;
    voice->brightCeilingHz = ceilingHz;
}


// Plays the selected event, then applies the brightness modulation.
inline float ProcessNUUTEventVoice(
    NUUTEventVoice* voice,
    bool trigger,
    float frequency,
    int stringNoteIndex = -1)
{
    const float x = ProcessNUUTEventVoiceRaw(
        voice, trigger, frequency, stringNoteIndex);

    if(voice->brightDepthOct <= 0.0f)
        return x;

    voice->brightPhase += voice->brightRateHz / voice->sampleRate;
    if(voice->brightPhase >= 1.0f)
        voice->brightPhase -= 1.0f;

    // The cutoff is updated every 32 samples (exp and pow are not free).
    if((++voice->brightCounter & 31u) == 0u)
    {
        // 0 at the bright end, 1 at the dark end of the breathing.
        const float u =
            0.5f + 0.5f * sinf(6.2831853f * voice->brightPhase);
        const float cutoff =
            voice->brightCeilingHz
            * exp2f(-voice->brightDepthOct * u);
        voice->brightK =
            1.0f - expf(-6.2831853f * cutoff / voice->sampleRate);
    }

    voice->brightState += voice->brightK * (x - voice->brightState);
    return voice->brightState;
}


// ============================================================
// ASPECT PROFILES
// Everything that makes one aspect sound different from another lives
// in this one table: which instrument plays, which chord it builds, how
// its volume breathes, how its brightness breathes, and whether the
// chord pad joins in.
//
// To tune an aspect, change its row. Nothing else needs to move.
// The rows are in the same order as AspectType:
//   0 Conjunction, 1 Sextile, 2 Square, 3 Trine, 4 Opposition
// ============================================================

// Semitone ratios used by the chords (equal temperament).
constexpr float kSemi3  = 1.189207f;
constexpr float kSemi4  = 1.259921f;
constexpr float kSemi5  = 1.334840f;
constexpr float kSemi7  = 1.498307f;
constexpr float kSemi9  = 1.681793f;
constexpr float kSemi10 = 1.781797f;

// Chord notes above the root (the root itself is the planet's note).
struct ChordRatios
{
    float second;
    float third;
};

struct AspectProfile
{
    const char*     name;
    NUUTEventTimbre timbre;        // instrument of the event
    ChordRatios     chord;         // second and third note of the chord
    float           modRateHz;     // speed of the slow volume breathing
    float           modDepth;      // how much it breathes (0.10 = +-10%)
    float           brightRateHz;  // speed of the brightness breathing
    float           brightDepthOct;// how far the cutoff falls, in octaves (0 = off)
    float           brightCeilingHz; // cutoff at the bright end
    bool            usesChordPad;  // extra voices 4-6 play the chord notes
    bool            singleNote;    // the event plays only the root note
};

constexpr AspectProfile kAspectProfiles[5] =
{
    //  name          instrument                    chord              vol rate/depth   bright rate/oct/ceiling   pad    single
    {"Conjunction", NUUTEventTimbre::CrystalBell, {kSemi5, kSemi9},  0.18f, 0.07f,   0.07f, 2.0f, 9000.0f,  false, false}, // 0, +5, +9
    {"Sextile",     NUUTEventTimbre::String,      {kSemi5, kSemi10}, 0.45f, 0.04f,   0.11f, 2.5f, 9000.0f,  false, false}, // 0, +5, +10
    {"Square",      NUUTEventTimbre::TribalDrum,  {kSemi4, kSemi9},  2.00f, 0.10f,   0.50f, 2.0f, 9000.0f,  false, false}, // 0, +4, +9
    {"Trine",       NUUTEventTimbre::Flute,       {kSemi4, kSemi7},  0.12f, 0.05f,   0.09f, 2.0f, 9000.0f,  false, false}, // 0, +4, +7
    {"Opposition",  NUUTEventTimbre::Gong,        {kSemi3, kSemi7},  0.65f, 0.08f,   0.05f, 2.5f, 9000.0f,  false, true }  // 0, +3, +7 (dark: minor)
};

// Returns the profile of an aspect, or nullptr when there is none.
inline const AspectProfile* GetAspectProfile(int aspect)
{
    if(aspect < 0 || aspect >= 5)
        return nullptr;
    return &kAspectProfiles[aspect];
}

inline const ChordRatios* ChordForAspect(int aspect)
{
    const AspectProfile* profile = GetAspectProfile(aspect);
    return profile != nullptr ? &profile->chord : nullptr;
}

// Aspects whose event also plays the chord pad. Set usesChordPad to true
// in the table above to turn it on for an aspect.
inline bool AspectUsesChordPad(int aspect)
{
    const AspectProfile* profile = GetAspectProfile(aspect);
    return profile != nullptr && profile->usesChordPad;
}