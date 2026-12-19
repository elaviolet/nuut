#pragma once

#include "voice.h"

#include <cmath>

// ============================================================
// CONSTELLATION VOICE STATE
// Shared state for the seven extra constellation voices.
//
// These variables are accessed by nuut.cpp to process extra
// voices and detect when a voice becomes active.
// ============================================================

PlanetConstellationVoice constellationVoices[7];

bool constellationVoiceWasActive[7] = {false};

// ============================================================
// CONSTELLATION
// Manages the relationship between selected planetary pads,
// the three main voices, and the additional constellation voices.
//
// Main voices use indices 0–2.
// Extra constellation voices use indices 3–9.
// ============================================================

class Constellation
{
public:

    // Kosmos zone (0 = Planets, 1..9 = the chords): the second companion of one
    // pad, and the companion of two pads, sit on the chord degree of this zone,
    // as on the web page and in the manual.
    void SetKosmosZone(int zone)
    {
        if(zone != kosmosZone)
        {
            kosmosZone = zone;
            RebuildConstellation();
        }
    }

    // Place of a main voice in the chord: 0 = root (the planet pressed first),
    // 1 and 2 = the other notes, in the order the web page uses. -1 = empty.
    int GetRole(int voiceIndex) const
    {
        if(voiceIndex < 0 || voiceIndex >= 3)
            return -1;
        return voiceRole[voiceIndex];
    }

    // --------------------------------------------------------
    // INITIALIZATION
    // Stores references to the main voice array and the
    // planetary frequency table.
    // --------------------------------------------------------

    void Init(Voice* voiceArray)
    {
        voices = voiceArray;
        

        // Clear the initial assignments for the three main slots.
        for(int i = 0; i < 3; i++)
        {
            voicePad[i] = -1;
            mainPads[i] = -1;
            voiceIsExtra[i] = false;
        }
    }

    // --------------------------------------------------------
    // ASSIGN PLANET
    // Assigns a touched pad to the first available main slot.
    //
    // Returns false if the pad is invalid, already assigned,
    // or all three main slots are occupied.
    // --------------------------------------------------------

    bool AssignPlanet(int pad)
    {
        if(pad < 0 || pad >= 10)
            return false;

        // Do not assign the same main pad twice.
        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] == pad)
                return false;
        }

        // Find the first available main slot.
        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] == -1)
            {
                mainPads[i] = pad;
                pressOrder[pad] = ++pressCounter;
                RebuildConstellation();
                return true;
            }
        }

        return false;
    }

    // --------------------------------------------------------
    // RELEASE PLANET
    // Removes a pad from the main selection and updates
    // the main voice assignments.
    // --------------------------------------------------------

    void ReleasePlanet(int pad)
    {
        // Remove the pad from the selected main pads.
        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] == pad)
                mainPads[i] = -1;
        }

        // Check whether any main pads remain selected.
        bool hasMainPad = false;

        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] != -1)
            {
                hasMainPad = true;
                break;
            }
        }

        // If no main pads remain, clear the main assignments.
        if(!hasMainPad)
        {
            for(int i = 0; i < 3; i++)
            {
                voicePad[i] = -1;
                voiceIsExtra[i] = false;
                voiceRole[i] = -1;
            }

            return;
        }

        // Remove the released pad from any main voice slot.
        for(int i = 0; i < 3; i++)
        {
            if(voicePad[i] == pad)
            {
                voicePad[i] = -1;
                voiceIsExtra[i] = false;
            }
        }

        // Reclassify the remaining assigned voices.
        for(int i = 0; i < 3; i++)
        {
            if(voicePad[i] != -1)
                voiceIsExtra[i] = !IsMainPad(voicePad[i]);
        }

        // The pads left get their companions again (as on the web page).
        RebuildConstellation();
    }

    // --------------------------------------------------------
    // GET PLANET
    // Returns the pad assigned to a voice index.
    // Returns -1 if the index is invalid or no pad is assigned.
    // --------------------------------------------------------

    int GetPlanet(int voiceIndex)
    {
        if(voiceIndex < 0 || voiceIndex >= 14)
            return -1;

        return voicePad[voiceIndex];
    }

    // --------------------------------------------------------
    // CHECK EXTRA VOICE
    // Returns true if the specified voice is assigned to
    // an additional constellation pad rather than a main pad.
    // --------------------------------------------------------

    bool IsExtraVoice(int voiceIndex)
    {
        if(voiceIndex < 0 || voiceIndex >= 14)
            return false;

        return voiceIsExtra[voiceIndex];
    }

    // --------------------------------------------------------
    // SET CONSTELLATION AMOUNT
    // Controls how many additional voices are assigned.
    // Rebuilds the constellation only when the control changes
    // by more than the existing threshold.
    // --------------------------------------------------------

    void SetConstellation(float value)
    {
        constellationAmount = value;

        if(fabsf(value - lastConstellationAmount) > 0.01f)
        {
            lastConstellationAmount = value;
            RebuildConstellation();
        }
    }

private:

    // Reference to the main planetary voice array.
    Voice* voices = nullptr;

   

    // Pad assigned to each of the fourteen voice slots.
    // -1 means that the slot has no assigned pad.
    int voicePad[14] =
    {
        -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1
    };

    // The three pads explicitly selected by the user.
    int mainPads[3] = {-1, -1, -1};

    // Identifies voice slots assigned to constellation extras.
    bool voiceIsExtra[14] =
    {
        false, false, false, false, false, false, false,
        false, false, false, false, false, false, false
    };

    // Current and previous constellation control values.
    float constellationAmount = 0.0f;
    float lastConstellationAmount = -1.0f;
    int kosmosZone = 0;

    // Order in which the pads were pressed: the first one is the root.
    uint32_t pressOrder[10] = {};
    uint32_t pressCounter = 0;
    int voiceRole[3] = {-1, -1, -1};

    // Chord degree (semitones) of the second companion for each Kosmos zone;
    // zone 0 (Planets) uses a major third. Same table as the web page.
    int ZoneDegree() const
    {
        static constexpr int kDeg[10] = {4, 7, 5, 2, 3, 3, 4, 4, 4, 4};
        return kDeg[kosmosZone < 0 ? 0 : (kosmosZone > 9 ? 9 : kosmosZone)];
    }

    // The planet (not in `used`) whose note is closest to targetFrequency,
    // comparing notes within half an octave around the root (as the web page).
    int FindCompanion(float targetFrequency, float root, const int* used, int usedCount)
    {
        auto fold = [root](float f) {
            const float lo = root * 0.70710678f, hi = root * 1.41421356f;
            while(f < lo) f *= 2.0f;
            while(f > hi) f *= 0.5f;
            return f;
        };
        const float t = fold(targetFrequency);
        int best = -1;
        float bestDistance = 1.0e9f;
        for(int pad = 0; pad < 10; pad++)
        {
            bool skip = false;
            for(int u = 0; u < usedCount; u++)
                if(used[u] == pad) skip = true;
            if(skip) continue;
            const float d = fabsf(log2f(fold(planets[pad].frequency) / t));
            if(d < bestDistance)
            {
                bestDistance = d;
                best = pad;
            }
        }
        return best;
    }

    // --------------------------------------------------------
    // CHECK MAIN PAD
    // Returns true if the pad is one of the three selected
    // main pads.
    // --------------------------------------------------------

    bool IsMainPad(int pad)
    {
        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] == pad)
                return true;
        }

        return false;
    }

    // --------------------------------------------------------
    // CHECK PAD USAGE
    // Returns true if a pad is already assigned to any
    // voice slot.
    // --------------------------------------------------------

    bool IsUsed(int pad)
    {
        for(int i = 0; i < 14; i++)
        {
            if(voicePad[i] == pad)
                return true;
        }

        return false;
    }

    // --------------------------------------------------------
    // REBUILD CONSTELLATION
    // Recalculates the three main voice assignments and
    // assigns additional voices according to the control value.
    //
    // One or two main pads get silent companions (see FindCompanion).
    //
    // Additional voices are then assigned from unused pads.
    // --------------------------------------------------------

    void RebuildConstellation()
    {
        int desiredPads[3] = {-1, -1, -1};
        int desiredCount = 0;

        // Collect the pads explicitly selected by the user, the first pressed first.
        for(int i = 0; i < 3; i++)
        {
            if(mainPads[i] != -1)
            {
                desiredPads[desiredCount] = mainPads[i];
                desiredCount++;
            }
        }
        for(int a = 0; a < desiredCount; a++)
            for(int b = a + 1; b < desiredCount; b++)
                if(pressOrder[desiredPads[b]] < pressOrder[desiredPads[a]])
                {
                    const int t = desiredPads[a];
                    desiredPads[a] = desiredPads[b];
                    desiredPads[b] = t;
                }

        // ----------------------------------------------------
        // COMPANIONS (silent, they count in the aspects), as on the web page:
        //   one pad: a fifth, then the chord degree of Kosmos;
        //   two pads: the chord degree of Kosmos.
        // ----------------------------------------------------
        if(desiredCount >= 1 && desiredCount < 3)
        {
            const float root = planets[desiredPads[0]].frequency;
            if(desiredCount == 1)
            {
                const int c = FindCompanion(root * 1.4983071f, root, desiredPads, desiredCount);
                if(c != -1)
                    desiredPads[desiredCount++] = c;
            }
            if(desiredCount == 2)
            {
                const float ratio = exp2f(static_cast<float>(ZoneDegree()) / 12.0f);
                const int c = FindCompanion(root * ratio, root, desiredPads, desiredCount);
                if(c != -1)
                    desiredPads[desiredCount++] = c;
            }
        }

        // ----------------------------------------------------
        // PRESERVE EXISTING VOICE ASSIGNMENTS
        // Keep pads in their current voice slots whenever
        // possible, reducing unnecessary reassignment.
        // ----------------------------------------------------

        int newVoicePad[3] = {-1, -1, -1};
        bool assigned[3] = {false, false, false};

        // Preserve assignments that are still required.
        for(int i = 0; i < 3; i++)
        {
            for(int j = 0; j < desiredCount; j++)
            {
                if(!assigned[j] && voicePad[i] == desiredPads[j])
                {
                    newVoicePad[i] = desiredPads[j];
                    assigned[j] = true;
                    break;
                }
            }
        }

        // Fill empty voice slots with remaining desired pads.
        for(int i = 0; i < 3; i++)
        {
            if(newVoicePad[i] != -1)
                continue;

            for(int j = 0; j < desiredCount; j++)
            {
                if(!assigned[j])
                {
                    newVoicePad[i] = desiredPads[j];
                    assigned[j] = true;
                    break;
                }
            }
        }

        // Apply the updated main voice assignments.
        for(int i = 0; i < 3; i++)
        {
            bool changed = voicePad[i] != newVoicePad[i];

            voicePad[i] = newVoicePad[i];

            voiceIsExtra[i] =
                voicePad[i] != -1 && !IsMainPad(voicePad[i]);

            voiceRole[i] = -1;
            for(int j = 0; j < desiredCount; j++)
                if(desiredPads[j] == voicePad[i] && voicePad[i] != -1)
                    voiceRole[i] = j;

            // Update the voice frequency only when its pad changes.
            if(changed && voicePad[i] != -1)
                ConfigureVoice(i, voicePad[i]);
        }

        // ----------------------------------------------------
        // CLEAR PREVIOUS EXTRA ASSIGNMENTS
        // Extra slots are rebuilt from the current constellation
        // amount on every rebuild.
        // ----------------------------------------------------

        for(int i = 3; i < 14; i++)
        {
            voicePad[i] = -1;
            voiceIsExtra[i] = false;
        }

        if(constellationAmount <= 0.0f)
            return;

        // Map the control value to a maximum of seven extra voices.
        int extraVoiceCount =
            static_cast<int>(constellationAmount * 7.0f);

        int extraVoiceIndex = 3;
        int addedVoices = 0;

        // Assign unused pads to extra voice slots 3–9.
        for(int pad = 0; pad < 10 && extraVoiceIndex < 10; pad++)
        {
            if(IsUsed(pad))
                continue;

            if(addedVoices >= extraVoiceCount)
                break;

            voicePad[extraVoiceIndex] = pad;
            voiceIsExtra[extraVoiceIndex] = true;

            ConfigureVoice(extraVoiceIndex, pad);

            extraVoiceIndex++;
            addedVoices++;
        }
    }

    // --------------------------------------------------------
    // CONFIGURE VOICE
    // Updates the stored frequency for a voice using the
    // frequency associated with its assigned pad.
    // --------------------------------------------------------

    void ConfigureVoice(int voiceIndex, int pad)
    {
        if(voiceIndex < 0 || voiceIndex >= 14 ||
           pad < 0 || pad >= 10)
        {
            return;
        }

        // Only the three main voices exist: the Celestia voices take their
        // note straight from the planet table.
        if(voiceIndex < 3)
            voices[voiceIndex].frequency = planets[pad].frequency;
    }
};
