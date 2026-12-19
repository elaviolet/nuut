#pragma once

#include "daisysp.h"

#include <cmath>
#include <cstddef>

// ============================================================
// NUUT ETHEREAL STAGE
//
// Global stage driven by the Alchemy knob. It replaces the
// per-voice comb + filter, so it costs one comb instead of
// three and only hears what is actually being played.
//
//   ProcessColor : slow-sweeping low-pass blended with a comb
//                  filter whose delay is modulated by a very
//                  slow LFO (fractional delay, no zipper noise).
//   ProcessEcho  : two-tap stereo echo with darkened feedback
//                  and a slow wobble, added to the stereo bus.
//
// All tuning constants are in the namespace below.
// ============================================================

namespace nuut_ethereal
{
// Comb filter
constexpr float kCombCenterHz = 600.0f;
constexpr float kCombDepth    = 0.40f;  // +-40%: sweeps widely, never one fixed pitch
constexpr float kCombLfoHz    = 0.14f;
constexpr float kCombFeedbackMin = 0.35f;  // feedback at Alchemy = 0
constexpr float kCombFeedbackMax = 0.60f;  // feedback at Alchemy = 1 (was 0.80: a buzz)
constexpr float kCombDamp     = 0.45f;  // one-pole low-pass in the loop
constexpr float kCombMaxMix   = 0.45f;  // comb amount at Alchemy = 1

// Sweeping low-pass
constexpr float kFilterCenterHz = 2400.0f;
constexpr float kFilterSweepHz  = 900.0f;
constexpr float kFilterLfoHz    = 0.057f;
constexpr float kFilterRes      = 0.45f;
constexpr float kFilterMaxMix   = 0.55f;
// Brightness: a gentle high shelf (no resonance) that comes in when the fader
// goes DOWN, together with the FM.
constexpr float kBrightMaxGain  = 0.45f;  // high-shelf amount (air) at the bottom of the fader

// Stereo echo
constexpr float kEchoTimeL            = 0.31f;  // seconds
constexpr float kEchoTimeR            = 0.47f;
constexpr float kEchoModSeconds       = 0.006f;
constexpr float kEchoLfoHz            = 0.11f;
constexpr float kEchoDamp             = 0.30f;
constexpr float kEchoBaseSend         = 0.10f;  // always a little present
constexpr float kEchoAlchemySend      = 0.45f;  // added at Alchemy = 1
constexpr float kEchoBaseFeedback     = 0.42f;
constexpr float kEchoAlchemyFeedback  = 0.18f;

constexpr std::size_t kCombLineSize = 2048;
constexpr std::size_t kEchoLineSize = 24000;
} // namespace nuut_ethereal

// Cheap sine for a phase in [0, 1) (parabolic approximation + refinement).
inline float EtherealSin01(float phase)
{
    const float x = 2.0f * phase - 1.0f;
    float y = 4.0f * x * (1.0f - fabsf(x));
    y = 0.225f * (y * fabsf(y) - y) + y;
    return -y;
}

class EtherealStage
{
public:
    void Init(float sampleRate)
    {
        using namespace nuut_ethereal;

        sampleRate_    = sampleRate;
        invSampleRate_ = 1.0f / sampleRate;

        combLine_.Init();
        echoLine_.Init();

        filter_.Init(sampleRate);
        filter_.SetFreq(kFilterCenterHz);
        filter_.SetRes(kFilterRes);

        combBaseDelay_  = sampleRate / kCombCenterHz;
        echoBaseL_      = kEchoTimeL * sampleRate;
        echoBaseR_      = kEchoTimeR * sampleRate;
        echoModSamples_ = kEchoModSeconds * sampleRate;

        // Keep every read position inside the delay lines.
        echoMaxDelay_ = static_cast<float>(kEchoLineSize - 2);

        combPhase_   = 0.0f;
        filterPhase_ = 0.25f;
        echoPhase_   = 0.60f;

        combDamp_ = 0.0f;
        echoDamp_ = 0.0f;
        combLow_  = 0.0f;
        echoLow_  = 0.0f;
        counter_  = 0;

        SetAlchemy(0.0f);
    }

    // Call once per audio block with the Alchemy knob (0..1).
    void SetAlchemy(float alchemy)
    {
        using namespace nuut_ethereal;

        const float a = fmaxf(0.0f, fminf(1.0f, alchemy));

        combMix_      = a * kCombMaxMix;
        combFeedback_ = kCombFeedbackMin + a * (kCombFeedbackMax - kCombFeedbackMin);
        // The resonant sweeping low-pass is switched off: its peak sweeping
        // over the harmonics of low notes gave a harsh, bright burst.
        filterMix_    = 0.0f * a * kFilterMaxMix;
        echoSend_     = kEchoBaseSend + a * kEchoAlchemySend;
        echoFeedback_ = kEchoBaseFeedback + a * kEchoAlchemyFeedback;
    }

    // Extra echo for a moment (0..1): more send and a longer tail. Used by the
    // sign ingresses of the air signs.
    void SetEchoBoost(float b)
    {
        echoBoost_ = fmaxf(0.0f, fminf(1.0f, b));
    }

    // Brightness 0..1 (0 = Alchemy fader up, 1 = fully down).
    void SetBrightness(float b)
    {
        b = fmaxf(0.0f, fminf(1.0f, b));
        brightGain_ = b * b * nuut_ethereal::kBrightMaxGain;
    }

    // Mono in, mono out: low-pass + modulated comb.
    __attribute__((optimize("O2"))) float ProcessColor(float in)
    {
        using namespace nuut_ethereal;

        // The slow LFOs (well under 1 Hz) are refreshed every 8 samples: the
        // difference cannot be heard, and it saves the sine and the phase
        // updates on seven samples out of eight.
        if((counter_ & 7u) == 7u)
        {
            combPhase_ += kCombLfoHz * invSampleRate_ * 8.0f;
            if(combPhase_ >= 1.0f)
                combPhase_ -= 1.0f;

            // The next value is reached in 8 steps (no sudden jumps in the
            // delay time, which would sound like a faint buzz).
            combLfoStep_ = (EtherealSin01(combPhase_) - combLfo_) * 0.125f;
        }
        combLfo_ += combLfoStep_;

        ++counter_;

        // Brightness (comes in with the fader going down, together with the FM):
        // a gentle high shelf. A one-pole low-pass (about 2.7 kHz) is
        // subtracted from the signal and the difference is added back: no
        // resonance, so it cannot ring or crackle, it only adds air.
        // The air is added AFTER the comb, not inside it: inside the loop it
        // was fed round and round (and boosted the sidebands of three notes
        // at once), which is what crackled with two or three pads. With the
        // fader up (no air) nothing changes.
        float airOut = 0.0f;
        if(brightGain_ > 0.003f)
        {
            air_ += 0.30f * (in - air_);
            // The air band stops at about 6 kHz: above that the shelf only
            // lifted hiss (aliasing, FM sidebands) and made the top rough.
            airBand_ += 0.55f * ((in - air_) - airBand_);
            airOut = airBand_ * brightGain_;
        }
        const float x = in;

        // Comb with a slowly modulated, fractionally interpolated delay.
        const float lfo   = combLfo_;
        const float delay = combBaseDelay_ * (1.0f - kCombDepth * lfo);

        const float d = combLine_.Read(delay);
        combDamp_ += kCombDamp * (d - combDamp_);
        // Low rumble is taken out of the loop (it would pile up as a hum).
        combLow_ += 0.03f * (combDamp_ - combLow_);
        combLine_.Write(x * 0.5f + (combDamp_ - combLow_) * combFeedback_);

        // With the fader down the comb steps back a little: the air and the FM
        // are the colour there.
        const float combNow = combMix_ * (1.0f - 0.8f * (brightGain_ * (1.0f / nuut_ethereal::kBrightMaxGain)));
        return x + (d - x) * combNow + airOut;
    }

    // Mono in, stereo echo out (already scaled by the send amount).
    __attribute__((optimize("O2"))) void ProcessEcho(float in, float& left, float& right)
    {
        using namespace nuut_ethereal;

        // Same here: the echo wobble is refreshed every 8 samples.
        if((counter_ & 7u) == 3u)
        {
            echoPhase_ += kEchoLfoHz * invSampleRate_ * 8.0f;
            if(echoPhase_ >= 1.0f)
                echoPhase_ -= 1.0f;
            // Reached in 8 steps: a stepped delay time would buzz.
            echoModStep_
                = (EtherealSin01(echoPhase_) * echoModSamples_ - echoMod_) * 0.125f;
        }
        echoMod_ += echoModStep_;
        const float mod = echoMod_;

        float delayL = echoBaseL_ + mod;
        float delayR = echoBaseR_ - mod;
        if(delayL > echoMaxDelay_)
            delayL = echoMaxDelay_;
        if(delayR > echoMaxDelay_)
            delayR = echoMaxDelay_;

        const float tapL = echoLine_.Read(delayL);
        const float tapR = echoLine_.Read(delayR);

        // Each repeat gets a little darker.
        echoDamp_ += kEchoDamp * ((tapL + tapR) * 0.5f - echoDamp_);
        // Same here: the echo loop must not build up low rumble.
        echoLow_ += 0.02f * (echoDamp_ - echoLow_);
        const float fb = fminf(0.75f, echoFeedback_ + 0.12f * echoBoost_);
        echoLine_.Write(in + (echoDamp_ - echoLow_) * fb);

        const float send = echoSend_ * (1.0f + 1.5f * echoBoost_);
        left  = tapL * send;
        right = tapR * send;
    }

private:
    daisysp::DelayLine<float, nuut_ethereal::kCombLineSize> combLine_;
    daisysp::DelayLine<float, nuut_ethereal::kEchoLineSize> echoLine_;
    daisysp::Svf filter_;

    float sampleRate_    = 48000.0f;
    float invSampleRate_ = 1.0f / 48000.0f;

    float combBaseDelay_  = 80.0f;
    float echoBaseL_      = 14880.0f;
    float echoBaseR_      = 22560.0f;
    float echoModSamples_ = 288.0f;
    float echoMaxDelay_   = 23998.0f;

    float combPhase_   = 0.0f;
    float filterPhase_ = 0.25f;
    float echoPhase_   = 0.60f;

    float combDamp_ = 0.0f;
    float echoDamp_ = 0.0f;
    float combLow_  = 0.0f;
    float echoLow_  = 0.0f;

    float combMix_      = 0.0f;
    float combFeedback_ = 0.35f;
    float filterMix_    = 0.0f;
    float brightGain_   = 0.0f;
    float echoSend_     = 0.10f;
    float echoFeedback_ = 0.42f;
    float echoBoost_    = 0.0f;

    float combLfo_ = 0.0f;
    float combLfoStep_ = 0.0f;
    float echoMod_ = 0.0f;
    float echoModStep_ = 0.0f;
    float air_ = 0.0f;
    float airBand_ = 0.0f;
    unsigned counter_ = 0;
};