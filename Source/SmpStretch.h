#pragma once
#include <memory>

//==============================================================================
// Thin PIMPL wrapper around Signalsmith Stretch (MIT) used as the "MODERN"
// time-preserving pitch shifter for the SMP / break slicer. Kept behind a PIMPL
// so the heavy spectral headers compile in ONE translation unit (SmpStretch.cpp)
// instead of everywhere PluginProcessor.h reaches.
//==============================================================================
class SmpStretch
{
public:
    SmpStretch();
    ~SmpStretch();

    void  prepare (double sampleRate);           // configure for a low-latency pitch shift (~11 ms)
    void  reset();                               // clear the internal buffers
    float process (float x, float ratio);        // one mono sample; ratio 1 = dry passthrough

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
