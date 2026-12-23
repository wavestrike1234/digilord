#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Lantern Well: transport-only golden fireflies and a stationary CRT raster.
namespace lantern
{
    inline unsigned mixBits (unsigned x)
    {
        x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
        x *= 0x846ca68bu; x ^= x >> 16;
        return x;
    }

    inline float random01 (unsigned seed)
    {
        return (float) (mixBits (seed) & 0xffffu) / 65535.0f;
    }

    // The fixed design height is the same at all editor zooms.
    constexpr float fireflyScreenHeight = 1236.0f;
    constexpr int playFireflies = 12, stopFireflies = 6;
    constexpr float fireflyPixel = 3.0f;
    constexpr float playSpawnSeconds = 6.0f, stopSpawnSeconds = 4.0f;
    constexpr float stopTailSeconds = 4.0f;
    constexpr float fireflyExitMargin = 24.0f;

    struct FireflyMotion
    {
        unsigned key;
        float born, speed;

        float timeToExit (float height) const
        {
            // Includes the full sprite and halo, not just its centre point.
            return born + (height + fireflyExitMargin + 18.0f) / speed;
        }

        juce::Point<float> position (float age, int index, int count, float width) const
        {
            // Each firefly occupies a slightly jittered column, avoiding clumps.
            const float u = ((float) index + 0.16f + 0.68f * random01 (key + 2u)) / (float) count;
            const float x0 = 24.0f + u * (width - 48.0f);
            // A held, discrete path rather than a smooth diagonal streak. Each
            // flutter changes direction on the same 3px grid as the phosphor.
            const float tick = std::floor (age * (6.0f + 3.0f * random01 (key + 4u)));
            const float phase = random01 (key + 5u) * 6.2831853f;
            const float sway = std::sin (tick * 0.72f + phase) * (11.0f + 13.0f * random01 (key + 6u));
            const float jitter = (random01 (key + (unsigned) juce::jmax (0.0f, tick) * 313u + 17u) - 0.5f) * 8.0f;
            const float x = juce::jlimit (9.0f, width - 9.0f, std::round ((x0 + sway + jitter) / fireflyPixel) * fireflyPixel);
            const float y = std::round ((-18.0f + speed * age) / fireflyPixel) * fireflyPixel;
            return { x, y };
        }
    };

    inline FireflyMotion makeFirefly (unsigned seed, int index, bool play)
    {
        const unsigned key = (unsigned) index * 1013u + seed * 7001u;
        // Stagger the same sparse number of births over a much longer tap.
        // Stratified times avoid turning a longer emission into a dense shower.
        const int count = play ? playFireflies : stopFireflies;
        const float span = play ? playSpawnSeconds : stopSpawnSeconds;
        // Keep spatial lanes random in time, so the shower fills the whole width.
        const int slot = (index * 5 + (int) (seed % (unsigned) count)) % count;
        return { key, (slot + 0.15f + 0.70f * random01 (key + 1u)) * span / (float) count,
                 70.0f + 35.0f * random01 (key + 3u) };
    }

    inline float playDescentDuration (unsigned seed)
    {
        float end = 0.0f;
        for (int i = 0; i < playFireflies; ++i)
            end = juce::jmax (end, makeFirefly (seed, i, true).timeToExit (fireflyScreenHeight));
        return end;
    }

    struct RainBurst
    {
        double started = -1.0;
        float age = 0.0f, duration = 0.0f;
        unsigned seed = 0;
        bool play = false;

        bool active() const { return started >= 0.0 && age < duration; }
        void refresh (double now)
        {
            if (started >= 0.0)
                age = (float) juce::jlimit (0.0, (double) duration, (now - started) / 1000.0);
        }
        void launch (unsigned s, bool p, double now)
        {
            seed = s; play = p; started = now; age = 0.0f;
            duration = p ? playDescentDuration (s) : stopSpawnSeconds + stopTailSeconds;
        }
        float fade() const
        {
            // A Play firefly is never time-faded halfway down the screen.
            // STOP has a four-second tail after the tap closes.
            return ! active() ? 0.0f : play ? 1.0f : juce::jlimit (0.0f, 1.0f, (duration - age) / 0.85f);
        }
    };

    // One per editor; monotonic time continues even after the audio host stops.
    // A stop burst is separate so Play travellers are allowed to finish falling.
    struct RainClock
    {
        double started = -1.0;
        float age = 0.0f;
        bool starting = true, manual = false, ready = false;
        bool armed = false, running = false, tapeStopped = false;
        int song = 0;
        unsigned seed = 1;
        RainBurst playBurst, stopBurst;

        void initialise (bool a, bool r, bool t, int s)
        { armed = a; running = r; tapeStopped = t; song = s; ready = true; }

        void trigger (bool play, double now, bool direct = true)
        {
            starting = play; started = now; age = 0.0f; manual = direct;
            ++seed;
            playBurst.refresh (now);
            stopBurst.refresh (now);
            if (play)
            {
                // Repeated play presses never cancel an in-flight descent or
                // multiply the particle count. The next idle Play launches anew.
                if (! playBurst.active()) playBurst.launch (seed, true, now);
            }
            else stopBurst.launch (seed, false, now);
        }

        bool active() const { return playBurst.active() || stopBurst.active(); }

        bool update (bool a, bool r, bool t, int s, double now)
        {
            const bool was = active();
            if (! ready) initialise (a, r, t, s);
            if (a != armed || r != running || t != tapeStopped || s != song)
            {
                const bool play = s != song ? s != 0 : t != tapeStopped ? ! t : a != armed ? a : r;
                // Deduplicate a direct button event from the observed atomics.
                if (! (manual && play == starting && started >= 0.0 && now - started < 250.0 && now >= started))
                    trigger (play, now, false);
                initialise (a, r, t, s);
            }
            if (started >= 0.0) age = (float) juce::jmax (0.0, (now - started) / 1000.0);
            playBurst.refresh (now);
            stopBurst.refresh (now);
            return was || active();
        }
    };

    inline void drawFireflyBurst (juce::Graphics& g, const RainBurst& burst, float width, float height)
    {
        if (! burst.active()) return;
        const int count = burst.play ? playFireflies : stopFireflies;
        const float fade = burst.fade();
        for (int i = 0; i < count; ++i)
        {
            const auto motion = makeFirefly (burst.seed, i, burst.play);
            const float age = burst.age - motion.born;
            if (age < 0.0f) continue;
            const auto pos = motion.position (age, i, count, width);
            if (pos.y < -fireflyExitMargin || pos.y > height + fireflyExitMargin) continue;
            const float a = fade * juce::jlimit (0.0f, 1.0f, age * 5.0f);
            const auto gold = juce::Colour (0xffffbd35).interpolatedWith (juce::Colour (0xffffdf67), random01 (motion.key + 8u) * 0.65f);
            const float rad = 7.5f + random01 (motion.key + 9u) * 4.0f;
            // A gold halo and a changing little pixel-cross, as in the reference.
            // No long vertical tail: each is a floating firefly, not a raindrop.
            juce::ColourGradient halo (gold.withAlpha (a * 0.57f), pos,
                                       gold.withAlpha (0.0f), pos.translated (rad, 0), true);
            g.setGradientFill (halo);
            g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (pos));
            const int flutter = (int) std::floor (age * 8.0f + random01 (motion.key + 10u) * 3.0f) % 3;
            const float size = 2.4f;
            const float left = flutter == 1 ? 3.0f : 1.0f;
            const float right = flutter == 2 ? 3.0f : 1.0f;
            g.setColour (gold.withAlpha (a));
            g.fillRect (pos.x - left - size, pos.y - 1.0f, left + right + size * 2.0f, 2.0f);
            g.fillRect (pos.x - 1.0f, pos.y - 3.6f, 2.0f, 7.2f);
            g.setColour (juce::Colour (0xffffed91).withAlpha (a));
            g.fillRect (pos.x - 1.5f, pos.y - 1.5f, 3.0f, 3.0f);
        }
    }

    inline void drawRain (juce::Graphics& g, const RainClock& rain, float width, float height)
    {
        drawFireflyBurst (g, rain.playBurst, width, height);
        drawFireflyBurst (g, rain.stopBurst, width, height);
    }

    inline void drawRaster (juce::Graphics& g, float width, float height)
    {
        // Stationary scanlines in design coordinates: same visual raster at
        // any window size, never flickers or steals pointer events.
        g.setColour (juce::Colours::black.withAlpha (0.31f));
        for (float y = 2.0f; y < height; y += 3.0f)
            g.fillRect (0.0f, y, width, 0.9f);
        // The faint luminous half-row gives the CRT phosphor a little body.
        g.setColour (juce::Colour (0xff8298ff).withAlpha (0.025f));
        for (float y = 0.0f; y < height; y += 3.0f)
            g.fillRect (0.0f, y, width, 0.55f);
    }
}
