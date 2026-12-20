#include "ImportPopup.hpp"

#include "Config.hpp"
#include "ExtrasPopup.hpp"
#include "Planner.hpp"

#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>

#include <algorithm>
#include <atomic>
#include <thread>

using namespace geode::prelude;

struct ImportJob {
    std::atomic<int> state{0};
    std::atomic<int> progress{0};
    std::string error;
    BuiltLevel built;
};

namespace {

constexpr char const* idleText = "Pick a video, a GIF, an image or a folder of frames";

std::filesystem::path toStdPath(asp::fs::Path const& path) {
    std::string text = path.string();
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

}

ImportPopup* ImportPopup::create() {
    auto popup = new ImportPopup();
    if (popup->init()) {
        popup->autorelease();
        return popup;
    }
    delete popup;
    return nullptr;
}

bool ImportPopup::init() {
    if (!Popup::init(360.f, 220.f)) return false;

    this->setTitle("Import video");

    m_status = CCLabelBMFont::create(idleText, "chatFont.fnt");
    m_status->setScale(.8f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, ccp(0.f, 45.f));

    auto hint = CCLabelBMFont::create("Grid size and frame rate are in the mod settings", "chatFont.fnt");
    hint->setScale(.6f);
    hint->setOpacity(160);
    m_mainLayer->addChildAtPosition(hint, Anchor::Bottom, ccp(0.f, 28.f));

    m_fileButton = CCMenuItemSpriteExtra::create(
        ButtonSprite::create("Video or image"), this, menu_selector(ImportPopup::onPickFile)
    );
    m_folderButton = CCMenuItemSpriteExtra::create(
        ButtonSprite::create("Frame folder"), this, menu_selector(ImportPopup::onPickFolder)
    );
    m_buttonMenu->addChildAtPosition(m_fileButton, Anchor::Center, ccp(-80.f, -5.f));
    m_buttonMenu->addChildAtPosition(m_folderButton, Anchor::Center, ccp(80.f, -5.f));

    this->scheduleUpdate();
    return true;
}

void ImportPopup::onPickFile(CCObject*) {
    file::FilePickOptions options;
    options.filters.push_back({"Videos, GIFs and images", {"*.mp4", "*.m4v", "*.mov", "*.gif", "*.png", "*.jpg", "*.jpeg", "*.bmp"}});

    Ref<ImportPopup> self(this);
    async::spawn(
        file::pick(file::PickMode::OpenFile, options),
        [self](file::PickResult result) {
            if (!result.isOk()) return;
            auto picked = result.unwrap();
            if (!picked) return;
            log::info("picked {}", picked->string());
            self->startJob(toStdPath(*picked));
        }
    );
}

void ImportPopup::onPickFolder(CCObject*) {
    Ref<ImportPopup> self(this);
    async::spawn(
        file::pick(file::PickMode::OpenFolder, file::FilePickOptions{}),
        [self](file::PickResult result) {
            if (!result.isOk()) return;
            auto picked = result.unwrap();
            if (!picked) return;
            log::info("picked {}", picked->string());
            self->startJob(toStdPath(*picked));
        }
    );
}

void ImportPopup::setBusy(bool busy) {
    m_fileButton->setEnabled(!busy);
    m_folderButton->setEnabled(!busy);
}

void ImportPopup::fail(std::string const& message) {
    Notification::create(message, NotificationIcon::Error)->show();
    m_status->setString(idleText);
    this->setBusy(false);
    m_job.reset();
}

void ImportPopup::startJob(std::filesystem::path source) {
    if (m_job) return;
    if (!LevelEditorLayer::get()) {
        this->fail("Open a level in the editor first");
        return;
    }

    ImportConfig config = readConfig();
    auto existing = static_cast<size_t>(std::max(0, LevelEditorLayer::get()->m_objectCount.value()));
    config.layout.objectLimit = config.layout.objectLimit > existing ? config.layout.objectLimit - existing : 0;
    log::info("object budget {} with {} already in the level", config.layout.objectLimit, existing);
    auto job = std::make_shared<ImportJob>();
    config.load.progress = &job->progress;
    config.load.log = [](std::string const& message) { log::info("{}", message); };
    m_job = job;
    m_nextChunk = 0;
    m_placedObjects = 0;
    m_totalObjects = 0;
    this->setBusy(true);
    m_status->setString("Reading frames...");

    log::info("import started");
    std::thread([job, config, source = std::move(source)] {
        try {
            Clip clip = loadClip(source, config.load);
            if (!clip.error.empty()) {
                log::error("import failed: {}", clip.error);
                job->error = clip.error;
                job->state = 2;
                return;
            }
            Plan plan = makePlan(clip, config.threshold, config.paletteSize);
            job->built = buildLevel(plan, config.layout);
            if (job->built.info.frameCount == 0) {
                job->error = "No room for this in the editor, the level is nearly full or the grid is too wide";
                job->state = 2;
                return;
            }
            log::info("build ready, {} objects", job->built.info.objectCount);
            job->state = 1;
        } catch (std::exception const& e) {
            log::error("import threw: {}", e.what());
            job->error = e.what();
            job->state = 2;
        }
    }).detach();
}

void ImportPopup::update(float) {
    if (!m_job) return;

    int state = m_job->state.load();
    if (state == 0) {
        int percent = m_job->progress.load();
        if (percent > 0) m_status->setString(fmt::format("Reading video {}%", percent).c_str());
        return;
    }

    if (state == 2) {
        this->fail(m_job->error);
        return;
    }

    auto editor = LevelEditorLayer::get();
    if (!editor) {
        this->fail("The editor is no longer open");
        return;
    }

    auto& chunks = m_job->built.chunks;
    if (m_nextChunk == 0) {
        m_totalObjects = m_job->built.info.objectCount;
        log::info("placing {} objects in {} chunks", m_totalObjects, chunks.size());
    }
    if (m_nextChunk < chunks.size()) {
        auto const& chunk = chunks[m_nextChunk];
        editor->createObjectsFromString(chunk, true, false);
        m_placedObjects += static_cast<size_t>(std::count(chunk.begin(), chunk.end(), ';'));
        ++m_nextChunk;
        log::info("placed {}/{} objects", m_placedObjects, m_totalObjects);
        m_status->setString(fmt::format("Placing objects {}/{}", m_placedObjects, m_totalObjects).c_str());
        return;
    }

    log::info("placement finished");
    BuildInfo info = m_job->built.info;
    m_job.reset();
    if (info.truncated) {
        Notification::create(
            fmt::format("Cut to {:.1f} seconds to stay under the object limit", info.seconds),
            NotificationIcon::Warning
        )->show();
    }
    ExtrasPopup::create(info)->show();
    this->onClose(nullptr);
}
