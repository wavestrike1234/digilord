#include "SmpStretch.h"
#include "vendor/signalsmith-stretch.h"
#include <cmath>
#include <algorithm>

struct SmpStretch::Impl
{
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    double sr        = 48000.0;
    float  lastRatio = 1.0f;
    bool   ready     = false;
};

SmpStretch::SmpStretch() : impl (std::make_unique<Impl>()) {}
SmpStretch::~SmpStretch() = default;

void SmpStretch::prepare (double sampleRate)
{
    impl->sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    // small block -> ~11 ms latency (block/2), far lower than the default preset's ~60 ms,
    // while keeping clean spectral pitch shifting.
    const int block = std::clamp ((int) std::lround (impl->sr * 0.0232), 512, 2048);
    impl->stretch.configure (1, block, block / 4);
    impl->stretch.setTransposeFactor (1.0f);
    impl->lastRatio = 1.0f;
    impl->ready = true;
}

void SmpStretch::reset()
{
    if (impl->ready) impl->stretch.reset();
    impl->lastRatio = 1.0f;
}

float SmpStretch::process (float x, float ratio)
{
    if (! impl->ready) return x;
    if (std::fabs (ratio - impl->lastRatio) > 1.0e-4f)
    { impl->stretch.setTransposeFactor (ratio); impl->lastRatio = ratio; }

    // always feed the shifter (keeps its buffer primed so engaging the pitch has no warm-up gap)
    float in = x, out = 0.0f;
    float* ip = &in;
    float* op = &out;
    impl->stretch.process (&ip, 1, &op, 1);

    const bool unity = (ratio > 0.999f && ratio < 1.001f);
    return unity ? x : out;     // dry (zero-latency) at unity, spectral-shifted otherwise
}
