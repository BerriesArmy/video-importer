#include "Writer.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>

namespace {

constexpr size_t extrasReserve = 12;
constexpr float blockUnits = 30.f;
constexpr float unitsPerSecond = 311.58f;
constexpr int backgroundLayer = -5;
constexpr int movieLayer = 3;
constexpr int colorTriggerId = 899;
constexpr int moveTriggerId = 901;
constexpr int spawnTriggerId = 1268;
constexpr int endTriggerId = 3600;
constexpr int optionsTriggerId = 2899;
constexpr int disableTrailId = 33;
constexpr int backgroundChannel = 1000;
constexpr float triggerSpacing = 3.f;
constexpr size_t triggersPerRow = 400;

class ObjectList {
public:
    std::vector<std::string> chunks;
    size_t total = 0;

    explicit ObjectList(size_t size) : limit(std::max<size_t>(1, size)) {}

    void add(std::string const& object) {
        current += object;
        current += ';';
        ++pending;
        ++total;
        if (pending == limit) flush();
    }

    void flush() {
        if (pending == 0) return;
        chunks.push_back(std::move(current));
        current.clear();
        pending = 0;
    }

private:
    std::string current;
    size_t pending = 0;
    size_t limit;
};

std::string pixel(int id, float x, float y, int channel, int layer, float scale, int group) {
    return fmt::format(
        "1,{},2,{:.2f},3,{:.2f},21,{},22,{},24,{},32,{:.3f},57,{},64,1,67,1,121,1",
        id, x, y, channel, channel, layer, scale, group
    );
}

std::string colorChange(float x, float y, int channel, Rgb color, int group) {
    return fmt::format(
        "1,{},2,{:.1f},3,{:.1f},7,{},8,{},9,{},10,0,23,{},62,1,87,1,57,{}",
        colorTriggerId, x, y, int(color.r), int(color.g), int(color.b), channel, group
    );
}

std::string spawnAfter(float x, float y, int target, double delay, int group) {
    return fmt::format(
        "1,{},2,{:.1f},3,{:.1f},51,{},63,{:.4f},62,1,87,1,57,{}",
        spawnTriggerId, x, y, target, delay, group
    );
}

std::string spawnOnReach(float x, float y, int target) {
    return fmt::format("1,{},2,{:.1f},3,{:.1f},51,{}", spawnTriggerId, x, y, target);
}

std::string spawned(int id, float x, float y, int group) {
    return fmt::format("1,{},2,{:.1f},3,{:.1f},62,1,87,1,57,{}", id, x, y, group);
}

}

BuiltLevel buildLevel(Plan const& plan, Layout const& layout) {
    BuiltLevel built;
    BuildInfo& info = built.info;
    info.videoGroup = layout.firstGroup;
    info.startGroup = layout.firstGroup + 1;
    info.endGroup = layout.firstGroup + 2;
    info.totalFrames = static_cast<int>(plan.frames.size());
    info.still = plan.still;

    double frameTime = 1.0 / std::max(1, plan.fps);
    size_t cells = static_cast<size_t>(plan.gridWidth) * plan.gridHeight;

    size_t fixed = cells + 1 + extrasReserve;
    size_t budget = layout.objectLimit > fixed ? layout.objectLimit - fixed : 0;
    size_t used = 0;
    int keep = 0;
    for (auto const& changes : plan.frames) {
        size_t cost = changes.empty() ? 0 : changes.size() + 1;
        if (used + cost > budget) break;
        used += cost;
        ++keep;
    }
    info.frameCount = keep;
    info.truncated = keep < info.totalFrames;
    info.seconds = info.truncated ? keep * frameTime : plan.seconds;

    float cell = layout.videoWidth / plan.gridWidth;
    float scale = cell / blockUnits;
    float videoHeight = cell * plan.gridHeight;
    float triggerX = layout.centerX - layout.videoWidth / 2.f;
    float triggerY = layout.centerY + videoHeight / 2.f + 200.f;
    info.anchorX = triggerX;
    info.anchorY = triggerY - 40.f;

    ObjectList list(layout.chunkSize);
    int layer = layout.background ? backgroundLayer : movieLayer;

    for (int row = 0; row < plan.gridHeight; ++row) {
        for (int col = 0; col < plan.gridWidth; ++col) {
            int cellIndex = row * plan.gridWidth + col;
            float x = layout.centerX + (col - (plan.gridWidth - 1) / 2.f) * cell;
            float y = layout.centerY + ((plan.gridHeight - 1) / 2.f - row) * cell;
            int channel = layout.firstChannel + plan.cellChannel[cellIndex];
            list.add(pixel(layout.blockId, x, y, channel, layer, scale, info.videoGroup));
        }
    }

    size_t placed = 0;
    auto nextX = [&] { return triggerX + static_cast<float>(placed % triggersPerRow) * triggerSpacing; };
    auto nextY = [&] { return triggerY + static_cast<float>(placed / triggersPerRow) * triggerSpacing; };

    int frameGroupBase = layout.firstGroup + 3;
    for (int k = 0; k < info.frameCount; ++k) {
        auto const& changes = plan.frames[k];
        if (changes.empty()) continue;
        int group = frameGroupBase + k;
        for (auto const& change : changes) {
            list.add(colorChange(nextX(), nextY(), layout.firstChannel + change.channel, change.color, group));
            ++placed;
        }
        list.add(spawnAfter(nextX(), nextY(), group, k * frameTime, info.startGroup));
        ++placed;
    }

    list.add(spawnOnReach(0.f, 15.f, info.startGroup));
    list.flush();

    info.objectCount = list.total;
    built.chunks = std::move(list.chunks);
    return built;
}

std::string buildExtras(Extras const& extras, BuildInfo const& info) {
    std::string out;
    int slot = 0;

    auto put = [&](auto&& make) {
        float x = info.anchorX + static_cast<float>(slot) * 6.f;
        ++slot;
        out += make(x, info.anchorY);
        out += ';';
    };

    bool loop = extras.loop && !extras.endLevel;
    bool hideGround = extras.hideGround || extras.blackBackground;

    std::string options;
    if (extras.hidePlayer) options += ",162,1,163,1";
    if (hideGround) options += ",161,1,195,1";
    if (extras.disableControls) options += ",165,1,199,1";
    if (!options.empty()) {
        put([&](float x, float y) {
            return fmt::format(
                "1,{},2,{:.1f},3,{:.1f}{},62,1,87,1,57,{}",
                optionsTriggerId, x, y, options, info.startGroup
            );
        });
    }

    if (extras.hidePlayer) {
        put([&](float x, float y) { return spawned(disableTrailId, x, y, info.startGroup); });
    }

    if (extras.lockCamera) {
        double lockSeconds = loop ? 3600.0 : info.seconds + 1.0;
        out += fmt::format(
            "1,{},2,0,3,{:.1f},10,{:.2f},51,{},141,1,142,1;",
            moveTriggerId, info.anchorY, lockSeconds, info.videoGroup
        );
    }

    if (loop) {
        put([&](float x, float y) { return spawnAfter(x, y, info.startGroup, info.seconds, info.startGroup); });
    }

    if (extras.endLevel) {
        float endX = std::max(60.f, static_cast<float>(info.seconds) * unitsPerSecond);
        out += fmt::format(
            "1,{},2,{:.1f},3,{:.1f},62,1,57,{};",
            endTriggerId, endX, info.anchorY, info.endGroup
        );
        put([&](float x, float y) { return spawnAfter(x, y, info.endGroup, info.seconds, info.startGroup); });
    }

    if (extras.blackBackground) {
        put([&](float x, float y) {
            return fmt::format(
                "1,{},2,{:.1f},3,{:.1f},7,0,8,0,9,0,10,0,23,{},62,1,87,1,57,{}",
                colorTriggerId, x, y, backgroundChannel, info.startGroup
            );
        });
    }

    return out;
}
