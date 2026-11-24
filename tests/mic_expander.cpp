#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <vector>
#include "../Config.h"
#include "../MicExpander.h"

static MicExpander makeExpander() {
    return MicExpander(MIC_EXPANDER_OPEN_LEVEL, MIC_EXPANDER_CLOSE_LEVEL,
                       SAMPLE_RATE * MIC_EXPANDER_HOLD_MS / 1000,
                       SAMPLE_RATE * MIC_EXPANDER_ATTACK_MS / 1000,
                       SAMPLE_RATE * MIC_EXPANDER_RELEASE_MS / 1000,
                       MIC_EXPANDER_MIN_GAIN_Q15);
}

static std::vector<int16_t> constant(MicExpander& expander, int16_t level, size_t count) {
    std::vector<int16_t> samples(count, level);
    expander.process(samples.data(), samples.size(), true);
    return samples;
}

static void closeExpander(MicExpander& expander) {
    constant(expander, 0, SAMPLE_RATE);
}

int main() {
    static_assert(sizeof(MicExpander) < 256, "Expander state exceeds the memory budget");
    const size_t hold = SAMPLE_RATE * MIC_EXPANDER_HOLD_MS / 1000;
    const size_t attack = SAMPLE_RATE * MIC_EXPANDER_ATTACK_MS / 1000;
    const size_t release = SAMPLE_RATE * MIC_EXPANDER_RELEASE_MS / 1000;

    {
        MicExpander expander = makeExpander();
        closeExpander(expander);
        std::vector<int16_t> samples = {-32768, -1200, -1, 0, 1, 1200, 32767};
        const auto original = samples;
        expander.process(samples.data(), samples.size(), false);
        assert(samples == original);
        auto firstAfterBypass = constant(expander, 100, 1);
        assert(firstAfterBypass[0] == 100);
    }

    {
        MicExpander expander = makeExpander();
        auto silence = constant(expander, 0, SAMPLE_RATE);
        assert(std::all_of(silence.begin(), silence.end(), [](int16_t x) { return x == 0; }));
        auto low = constant(expander, 100, 1000);
        assert(low.back() >= 24 && low.back() <= 26);
        auto between = constant(expander, 300, 1000);
        assert(between.back() >= 74 && between.back() <= 76);

        auto voice = constant(expander, 1200, 1000);
        assert(voice.front() < voice.back());
        assert(voice.back() == 1200);
        for (size_t i = 1; i < voice.size(); ++i) {
            assert(voice[i] >= voice[i - 1]);
            assert(voice[i] - voice[i - 1] <= 12);
        }
        assert(voice[attack * 4] == 1200);

        between = constant(expander, 300, hold + release);
        assert(between.back() == 300);
        auto below = constant(expander, 100, hold - 1);
        assert(below.back() == 100);
        below = constant(expander, 100, release + 1000);
        assert(below.back() >= 24 && below.back() <= 26);
        for (size_t i = 1; i < below.size(); ++i) {
            assert(below[i] <= below[i - 1]);
            assert(below[i - 1] - below[i] <= 1);
        }
    }

    {
        MicExpander expander = makeExpander();
        closeExpander(expander);
        std::vector<int16_t> extremes(1000);
        for (size_t i = 0; i < extremes.size(); ++i) extremes[i] = i % 2 ? 32767 : -32768;
        expander.process(extremes.data(), extremes.size(), true);
        assert(extremes[0] < 0);
        assert(extremes.back() == 32767);
        assert(extremes[extremes.size() - 2] == -32768);
        expander.reset();
        auto afterMute = constant(expander, 100, 1);
        assert(afterMute[0] == 100);
    }

    {
        std::vector<int16_t> samples(SAMPLE_RATE * 2);
        for (size_t i = 0; i < samples.size(); ++i) {
            const int amplitude = (i / 6000) % 3 == 0 ? 100 : ((i / 6000) % 3 == 1 ? 1200 : 300);
            samples[i] = static_cast<int16_t>((i % 40 < 20) ? amplitude : -amplitude);
        }
        auto whole = samples;
        auto chunks = samples;
        MicExpander one = makeExpander();
        MicExpander many = makeExpander();
        one.process(whole.data(), whole.size(), true);
        for (size_t offset = 0; offset < chunks.size();) {
            const size_t count = std::min<size_t>((offset % 997) + 1, chunks.size() - offset);
            many.process(chunks.data() + offset, count, true);
            offset += count;
        }
        assert(whole == chunks);
    }
}
