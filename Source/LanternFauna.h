#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Original hand-authored pixel reliefs for the Lantern Well skin. No game sprites.
namespace lantern
{
    constexpr int spriteW = 36, spriteH = 44;
    inline constexpr const char* rabbit[spriteH] = {
        "000000000000000000000000000000000000",
        "000000001000000000000000010000000000",
        "000000011111000000000000111110000000",
        "000000111211100000000000111110000000",
        "000001123331110000000001123211000000",
        "000001113332111000000001123211000000",
        "000001133331311000000011233321100000",
        "000001133333211000000011223321100000",
        "000001133343211000000011333321100000",
        "000001123233211000000011432321100000",
        "000001122332211000000011333331100000",
        "000001122232311100000013333231000000",
        "000001122333321100000112333211000000",
        "000001132233311100000112322211000000",
        "000001122233321100000113323211000000",
        "000000122233221100000112343111000000",
        "000000112322211110000122423211000000",
        "000000112322222111111122322210000000",
        "000000112222232333343331222110000000",
        "000000012234433333233333221100000000",
        "000000012233433423333233231100000000",
        "000000012133433233333333334110000000",
        "000000012333312121222221433110000000",
        "000000113330032221122220023311000000",
        "000000113305501222222105503311000000",
        "000001132005500222222005500331100000",
        "000001132000000122122000000321100000",
        "000001132100001122232200002331100000",
        "000000133220022444444220023331100000",
        "000000113332232144442211233331000000",
        "000000113323332244142233233321000000",
        "000000111333222224132213333211000000",
        "000000011133342121112233331111000000",
        "000000000111333113331133211110000000",
        "000000000011123333332322111000000000",
        "000000000001113231212121110000000000",
        "000000000000112322232221100000000000",
        "000000000000111212232211100000000000",
        "000000034333311233343331223333000000",
        "000000011111111111111111111111000000",
        "000001222222222222322322222221310000",
        "000001111111111111111111111111110000",
        "000001111111111111111111111111110000",
        "000000000000000000000000000000000000",
    };
    inline constexpr const char* cat[spriteH] = {
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000001000000000000000000000000000",
        "000001111100000000000000000010000000",
        "000001111100000000000000000111100000",
        "000001111110000000000000000111100000",
        "000001121110000000000000001121100000",
        "000001142111000000000000011221100000",
        "000001144211100000000000111231100000",
        "000001144211100000000000113331100000",
        "000001144421111111111111121331100000",
        "000001144442111111111111124331100000",
        "000001144441122232222212243331100000",
        "000001244441122223222222233331100000",
        "000011244442332334334233233421100000",
        "000011242233323334233433422231100000",
        "000011322323333333323433323221100000",
        "000011233333333333333332333321100000",
        "000011232433332233433333334333100000",
        "000111223343222222222223333321110000",
        "000112223222120222122220223222110000",
        "000111210000500021222200500000111000",
        "000111220000500022222000500001211000",
        "001122122000500001220000500002211100",
        "001122222000500231221200500023221100",
        "001122222000002221232220000023221100",
        "000112212222212444444422223211211000",
        "003333212112222244444221234333211000",
        "000111233333222224142222222221223330",
        "000011221232222222132222222212111000",
        "033333132322322221111222233333110000",
        "000000333333212112221132222211323333",
        "000000011122312222222222232111000000",
        "000000000112332222223213321110000000",
        "000000000011222322233332211000000000",
        "000000000001122233322222110000000000",
        "000000000001121222211232110000000000",
        "000000333333112222222211133333400000",
        "000000111111111111111111111111100000",
        "000012221322222222131122222123121000",
        "000011111111111111111111111111111000",
        "000011111111111111111111111111111000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
    };
    inline constexpr const char* giraffe[spriteH] = {
        "000000000000000000000000000000000000",
        "000000000000000100000000100000000000",
        "000000000000001110000111110000000000",
        "000000000000111110000111111000000000",
        "000000000000111210000112111000000000",
        "000000000000131110000112210000000000",
        "000000000000122110000112110000000000",
        "000000000000011210000112110000000100",
        "000001000000022211111112300000011100",
        "001111110000012211111122100000111110",
        "001121111000012232122212111111113110",
        "000113211111112334333332111111221100",
        "000112212111114333333233222212221100",
        "000111222122331111133333332112211000",
        "000001112222333111133333333211111000",
        "000000011124333111113323333211100000",
        "000000001114000011113300003111000000",
        "000000000042055012222305502200000000",
        "000000000032000022222200003300000000",
        "000000000033000021213200002300000000",
        "000000000033122333333322212300000000",
        "000000000003322333322231233000000000",
        "000000000002333112333113433000000000",
        "000000000001233113333112330000000000",
        "000000000000133323333443210000000000",
        "000000000000014323433333100000000000",
        "000000000000011244444421100000000000",
        "000000000000001133333321000000000000",
        "000000000000000111111111000000000000",
        "000000000000000211111111000000000000",
        "000000000000000211111111000000000000",
        "000000000000000321111111000000000000",
        "000000000000001322112221100000000000",
        "000000000000001311111211100000000000",
        "000000000000001211111221100000000000",
        "000000000000001311111211100000000000",
        "000000000000001331121111100000000000",
        "000000000000001231211111100000000000",
        "000000000000011131321111110000000000",
        "000000000003311222221112113300000000",
        "000000000001111111111111111100000000",
        "000000000122221222222222222221000000",
        "000000000111111111111111111111000000",
        "000000000111111111111111111111000000",
    };
    inline constexpr const char* lizard[spriteH] = {
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000002000000000000000000000000000",
        "000000030000010000000000000000000000",
        "000000003011111111110000000000000000",
        "000000013111121111111000000000000000",
        "000000111333332321211100000000000000",
        "000000112332333333221110000000000000",
        "000001123333333333323111000000000000",
        "000011333333343333333211000000000000",
        "000013333323233333332211100000000000",
        "000111333333000243323211100000000000",
        "000112234430550033233321111100000000",
        "000122223300550003312221111111000000",
        "001122323300550003322323222111111000",
        "001111333300550003332312222222211100",
        "001112223330000033323332222321221110",
        "001122222333000333222223333330523111",
        "000113322233332232222212122320032211",
        "000113222323432322212122212222222211",
        "000112232212232212222232222212200010",
        "000112223322233000222222000000022110",
        "000011123422122222000000223212211110",
        "000001112223332223224444444441111110",
        "000001122223322212222111111111110000",
        "000000112212212332232111111111000000",
        "000000011222221332221100000000000000",
        "000000001122222132211000000000000000",
        "000000001322222222111000000000000000",
        "000000000331213223110000000000000000",
        "000000000111223322210000000000000000",
        "000000000011223323211000000000000000",
        "000000000011122321221000000000000000",
        "000000000012332222221100000000000000",
        "000000000112322223232100000000000000",
        "000000033111111111111112334333000000",
        "000000011111111111111111111111000000",
        "000001222112212222322222222221210000",
        "000001111111111111111111111111110000",
        "000001111111111111111111111111110000",
        "000000000000000000000000000000000000",
    };
    inline constexpr const char* owl[spriteH] = {
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
        "000001000000000000000000000000010000",
        "000001100000000000000000000000110000",
        "000001110000000000000000000001110000",
        "000011111000000000000000000011111000",
        "000011111100000000000000000111111000",
        "000011211110000000000000001112211000",
        "000011221111111111111111111121211000",
        "000011422111111111111111111222411000",
        "000011242221111111111111112224111000",
        "000011124421222222232222222442111000",
        "000011122144444322223244444221111000",
        "000011222333334222222333233322221000",
        "000112223333333432223333233322221100",
        "000112233330003333333430003333321100",
        "000112233255500322243355500333221100",
        "000112333055500033333055500033321100",
        "000112333055500023333055500023321100",
        "000112332000000033433000000034331100",
        "000112333000000034234000000033321100",
        "000112443000000033333000000023311100",
        "000112233400000444444400000333211100",
        "000111233330003244444330003333211000",
        "000111323333333244444233323332211000",
        "000011322333323314442334333312111000",
        "000011222232333224443133333222111000",
        "000011222432222221422222233231110000",
        "000011122322221222422213333111110000",
        "000011112332332212223223421211110000",
        "000001111222332231222213333111100000",
        "000000111212332223322222221111000000",
        "000000001122122322223323211100000000",
        "000000000112123332123332111000000000",
        "000000000011123322223321110000000000",
        "000000000001113212222211100000000000",
        "000000033333311322222111343333000000",
        "000000011111111111111111111111000000",
        "000001222222122212222322122222210000",
        "000001111111111111111111111111110000",
        "000001111111111111111111111111110000",
        "000000000000000000000000000000000000",
        "000000000000000000000000000000000000",
    };
}

namespace lantern
{
    // Static miniature phosphor icons are cached once. The editor modulates
    // opacity, never paints them into the interaction layer.
    inline juce::Image makeSprite (const char* const* pixels)
    {
        static const juce::uint32 palette[] { 0x00000000, 0xff0c193c, 0xff1c3f7b,
                                             0xff306bd2, 0xff61c1ff, 0xffd5ffe5 };
        juce::Image im (juce::Image::ARGB, spriteW, spriteH, true);
        juce::Image::BitmapData bm (im, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < spriteH; ++y)
            for (int x = 0; x < spriteW; ++x)
                bm.setPixelColour (x, y, juce::Colour (palette[(int) (pixels[y][x] - '0')]));
        return im;
    }

    inline void drawFauna (juce::Graphics& g, const juce::Image& sprite,
                           juce::Rectangle<float> bounds, float alpha)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
        g.setOpacity (juce::jlimit (0.0f, 1.0f, alpha));
        g.drawImage (sprite, bounds);
    }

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
        // All births occur in the initial short burst. Slower constant gravity
        // gives the reference-like floating, rather than a rain-streak look.
        return { key, random01 (key + 1u) * (play ? 1.55f : 0.85f),
                 125.0f + 55.0f * random01 (key + 3u) };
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
            duration = p ? playDescentDuration (s) : 4.0f;
        }
        float fade() const
        {
            // A Play firefly is never time-faded halfway down the screen.
            // STOP retains the original four-second fade-out.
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
