#pragma once

#include "Media.hpp"
#include "Writer.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>

struct ImportConfig {
    LoadSettings load;
    int threshold = 12;
    int paletteSize = 256;
    size_t placementStep = 10;
    double budgetScale = 1.0;
    bool hideEditor = true;
    Layout layout;
};

inline ImportConfig readConfig() {
    auto mod = geode::Mod::get();
    auto whole = [mod](char const* key) {
        return static_cast<int>(mod->getSettingValue<int64_t>(key));
    };

    ImportConfig config;
    int firstGroup = whole("first-group");
    int firstChannel = whole("first-channel");

    config.load.gridWidth = whole("grid-width");
    config.load.fps = whole("fps");
    config.load.colorLevels = std::max(2, whole("color-levels"));
    config.load.maxCells = std::max(1, 999 - firstChannel + 1);
    config.load.maxFrames = std::max(1, std::min(whole("max-frames"), 9999 - firstGroup - 3));
    config.threshold = whole("change-threshold");

    int limit = std::clamp(whole("object-limit"), 1000, 40000);
    int channels = std::max(1, 999 - firstChannel + 1);
    config.paletteSize = std::min(channels, 256);
    config.load.stillWidth = whole("still-grid-width");
    config.load.stillMaxCells = std::max(100, limit - 600 - config.paletteSize);
    config.load.stillSeconds = static_cast<double>(whole("still-seconds"));
    config.layout.objectLimit = static_cast<size_t>(limit);
    config.placementStep = static_cast<size_t>(std::clamp(whole("placement-step"), 1, 1000));
    config.hideEditor = mod->getSettingValue<bool>("hide-editor-while-importing");
    std::string speed = mod->getSettingValue<std::string>("import-speed");
    config.budgetScale = speed == "Fast" ? 12.0 : (speed == "Balanced" ? 4.0 : 1.0);

    config.layout.background = mod->getSettingValue<std::string>("placement") == "Background";
    config.layout.centerX = static_cast<float>(whole("center-x"));
    config.layout.centerY = static_cast<float>(whole("center-y"));
    config.layout.videoWidth = static_cast<float>(whole("video-width"));
    config.layout.blockId = whole("block-id");
    config.layout.firstChannel = firstChannel;
    config.layout.firstGroup = firstGroup;
    return config;
}
