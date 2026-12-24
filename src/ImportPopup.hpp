#pragma once

#include "Pacing.hpp"

#include <Geode/Geode.hpp>

#include <chrono>
#include <filesystem>
#include <memory>

struct ImportJob;

class ImportPopup : public geode::Popup {
public:
    static ImportPopup* create();

protected:
    bool init();
    void update(float dt) override;
    void onClose(cocos2d::CCObject* sender) override;

public:
    ~ImportPopup();

private:
    struct PlaceStats {
        size_t objects = 0;
        size_t calls = 0;
        size_t frames = 0;
        double placeMs = 0.0;
        double maxCallMs = 0.0;
        double frameMs = 0.0;
    };

    std::shared_ptr<ImportJob> m_job;
    Pacing m_pacing;
    PlaceStats m_window;
    size_t m_nextChunk = 0;
    size_t m_placedObjects = 0;
    size_t m_totalObjects = 0;
    size_t m_nextLogAt = 0;
    double m_totalPlaceMs = 0.0;
    std::chrono::steady_clock::time_point m_placingSince;
    bool m_hideEditor = true;
    geode::Ref<LevelEditorLayer> m_hiddenEditor;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    CCMenuItemSpriteExtra* m_fileButton = nullptr;
    CCMenuItemSpriteExtra* m_folderButton = nullptr;

    void onPickFile(cocos2d::CCObject*);
    void onPickFolder(cocos2d::CCObject*);
    void startJob(std::filesystem::path source);
    void setBusy(bool busy);
    void fail(std::string const& message);
    void hideEditor(LevelEditorLayer* editor);
    std::string statusText() const;
    void restoreEditor();
};
