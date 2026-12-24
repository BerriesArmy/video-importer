#include "ImportPopup.hpp"

#include "Config.hpp"
#include "ExtrasPopup.hpp"
#include "Planner.hpp"

#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <sstream>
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

constexpr size_t logEvery = 500;

std::filesystem::path toStdPath(asp::fs::Path const& path) {
    std::string text = path.string();
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

long readKb(char const* path, std::string const& key) {
#ifdef __linux__
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        if (line.rfind(key, 0) != 0) continue;
        std::istringstream parts(line.substr(key.size()));
        long value = -1;
        parts >> value;
        return value;
    }
#endif
    return -1;
}

std::string memoryText() {
    long resident = readKb("/proc/self/status", "VmRSS:");
    if (resident < 0) return "memory not available on this platform";
    long virtualSize = readKb("/proc/self/status", "VmSize:");
    long available = readKb("/proc/meminfo", "MemAvailable:");
    return fmt::format("rss {} MB, virtual {} MB, available {} MB", resident / 1024, virtualSize / 1024, available / 1024);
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
    if (!Popup::init(420.f, 220.f)) return false;

    this->setTitle("Import video");

    m_status = CCLabelBMFont::create(idleText, "chatFont.fnt");
    m_status->setScale(.8f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, ccp(0.f, 45.f));

    auto hint = CCLabelBMFont::create("Grid size and frame rate are in the mod settings", "chatFont.fnt");
    hint->setScale(.6f);
    hint->setOpacity(160);
    m_mainLayer->addChildAtPosition(hint, Anchor::Bottom, ccp(0.f, 28.f));

    auto fileSprite = ButtonSprite::create("Video or image");
    fileSprite->setScale(.75f);
    auto folderSprite = ButtonSprite::create("Frame folder");
    folderSprite->setScale(.75f);
    m_fileButton = CCMenuItemSpriteExtra::create(fileSprite, this, menu_selector(ImportPopup::onPickFile));
    m_folderButton = CCMenuItemSpriteExtra::create(folderSprite, this, menu_selector(ImportPopup::onPickFolder));
    m_buttonMenu->addChildAtPosition(m_fileButton, Anchor::Center, ccp(-90.f, -5.f));
    m_buttonMenu->addChildAtPosition(m_folderButton, Anchor::Center, ccp(90.f, -5.f));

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

std::string ImportPopup::statusText() const {
    std::string text = fmt::format("Placing objects {}/{}", m_placedObjects, m_totalObjects);
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_placingSince).count();
    if (m_placedObjects < 200 || seconds < 5.0) return text;
    double rate = static_cast<double>(m_placedObjects) / seconds;
    double left = static_cast<double>(m_totalObjects - m_placedObjects) / rate;
    if (left >= 5940.0) return text + ", over 99 min left";
    if (left >= 90.0) return text + fmt::format(", about {} min left", static_cast<int>(std::lround(left / 60.0)));
    return text + fmt::format(", about {} s left", static_cast<int>(std::lround(left)));
}

ImportPopup::~ImportPopup() {
    this->restoreEditor();
}

void ImportPopup::onClose(CCObject* sender) {
    this->restoreEditor();
    Popup::onClose(sender);
}

void ImportPopup::hideEditor(LevelEditorLayer* editor) {
    if (!m_hideEditor || m_hiddenEditor) return;
    m_hiddenEditor = editor;
    editor->setVisible(false);
    log::info("editor hidden while placing");
}

void ImportPopup::restoreEditor() {
    if (!m_hiddenEditor) return;
    m_hiddenEditor->setVisible(true);
    m_hiddenEditor = nullptr;
    log::info("editor shown again");
}

void ImportPopup::fail(std::string const& message) {
    this->restoreEditor();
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
    auto editorNow = LevelEditorLayer::get();
    size_t counted = static_cast<size_t>(std::max(0, editorNow->m_objectCount.value()));
    size_t inLayer = editorNow->m_objects ? static_cast<size_t>(editorNow->m_objects->count()) : 0;
    size_t existing = std::max(counted, inLayer);
    config.layout.objectLimit = config.layout.objectLimit > existing ? config.layout.objectLimit - existing : 0;
    log::info("object budget {} with {} already in the level, counter says {}, layer holds {}", config.layout.objectLimit, existing, counted, inLayer);
    auto job = std::make_shared<ImportJob>();
    config.load.progress = &job->progress;
    config.load.log = [](std::string const& message) { log::info("{}", message); };
    m_job = job;
    m_nextChunk = 0;
    m_placedObjects = 0;
    m_totalObjects = 0;
    m_nextLogAt = 0;
    m_totalPlaceMs = 0.0;
    m_window = PlaceStats();
    m_pacing = Pacing(config.placementStep, config.budgetScale);
    m_placingSince = std::chrono::steady_clock::now();
    m_hideEditor = config.hideEditor;
    this->setBusy(true);
    m_status->setString("Reading frames...");

    log::info("import started, {}", memoryText());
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
            log::info("build ready, {} objects, {}", job->built.info.objectCount, memoryText());
            job->state = 1;
        } catch (std::exception const& e) {
            log::error("import threw: {}", e.what());
            job->error = e.what();
            job->state = 2;
        }
    }).detach();
}

void ImportPopup::update(float dt) {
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
        log::info("placing {} objects, {}", m_totalObjects, memoryText());
        this->hideEditor(editor);
    } else {
        m_pacing.observeFrame(static_cast<double>(dt) * 1000.0);
    }

    double budgetMs = m_pacing.frameBudget();
    double spentMs = 0.0;
    bool first = true;
    while (m_nextChunk < chunks.size()) {
        size_t count = m_pacing.nextCount(budgetMs - spentMs, chunks.size() - m_nextChunk, first);
        if (count == 0) break;
        first = false;

        std::string batch;
        batch.reserve(count * 96);
        for (size_t i = 0; i < count; ++i) batch += chunks[m_nextChunk + i];

        auto before = std::chrono::steady_clock::now();
        editor->createObjectsFromString(batch, true, false);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();

        m_pacing.record(count, ms);
        spentMs += ms;
        m_totalPlaceMs += ms;
        m_window.objects += count;
        m_window.calls += 1;
        m_window.placeMs += ms;
        m_window.maxCallMs = std::max(m_window.maxCallMs, ms);
        m_placedObjects += count;
        m_nextChunk += count;

        if (spentMs >= budgetMs) break;
    }
    m_pacing.finishFrame(spentMs);
    m_window.frames += 1;
    m_window.frameMs += static_cast<double>(dt) * 1000.0;

    if (m_placedObjects >= m_nextLogAt) {
        double calls = static_cast<double>(std::max<size_t>(1, m_window.calls));
        double frames = static_cast<double>(std::max<size_t>(1, m_window.frames));
        log::info(
            "placed {}/{} objects, editor counter {} layer {}, {} calls avg {:.1f} ms max {:.1f} ms, frame avg {:.1f} ms with {:.1f} ms placing, other frame work {:.1f} ms, budget {:.1f} ms, {:.2f} ms per object, {}",
            m_placedObjects, m_totalObjects, editor->m_objectCount.value(), editor->m_objects ? editor->m_objects->count() : 0, m_window.calls,
            m_window.placeMs / calls, m_window.maxCallMs, m_window.frameMs / frames, m_window.placeMs / frames,
            m_pacing.otherCost(), m_pacing.frameBudget(), m_pacing.costPerObject(), memoryText()
        );
        m_window = PlaceStats();
        m_nextLogAt = m_placedObjects + logEvery;
    }

    m_status->setString(statusText().c_str());
    if (m_nextChunk < chunks.size()) return;

    log::info("placement finished, {} objects in {:.0f} ms of placing, editor counter {}, {}", m_placedObjects, m_totalPlaceMs, editor->m_objectCount.value(), memoryText());
    this->restoreEditor();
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
