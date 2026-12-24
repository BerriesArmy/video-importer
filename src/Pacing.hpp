#pragma once

#include <algorithm>
#include <cstddef>

class Pacing {
public:
    Pacing() = default;

    Pacing(size_t maxStep, double scale)
        : m_maxStep(std::max<size_t>(1, maxStep)), m_scale(std::max(0.1, scale)) {}

    double frameBudget() const {
        return std::clamp(frameTargetMs * m_scale - m_otherMs, minBudgetMs * m_scale, maxBudgetMs * m_scale);
    }

    size_t nextCount(double allowedMs, size_t remaining, bool firstCall) const {
        double fit = std::min(allowedMs, callTargetMs * m_scale) / std::max(m_costMs, 0.05);
        size_t count = static_cast<size_t>(std::clamp(fit, 0.0, static_cast<double>(m_maxStep)));
        if (count == 0 && firstCall) count = 1;
        return std::min(count, remaining);
    }

    void record(size_t count, double ms) {
        if (count == 0) return;
        double perObject = ms / static_cast<double>(count);
        m_costMs = m_calls == 0 ? perObject : 0.6 * m_costMs + 0.4 * perObject;
        ++m_calls;
    }

    void observeFrame(double frameMs) {
        double other = std::max(0.0, frameMs - m_lastSpentMs);
        double smoothed = m_frames == 0 ? other : 0.7 * m_otherMs + 0.3 * other;
        m_otherMs = std::max(smoothed, other);
        ++m_frames;
    }

    void finishFrame(double spentMs) {
        m_lastSpentMs = spentMs;
    }

    double costPerObject() const {
        return m_costMs;
    }

    double otherCost() const {
        return m_otherMs;
    }

private:
    static constexpr double frameTargetMs = 33.0;
    static constexpr double minBudgetMs = 2.0;
    static constexpr double maxBudgetMs = 8.0;
    static constexpr double callTargetMs = 4.0;

    size_t m_maxStep = 10;
    double m_scale = 1.0;
    double m_costMs = 1.0;
    double m_otherMs = 0.0;
    double m_lastSpentMs = 0.0;
    size_t m_calls = 0;
    size_t m_frames = 0;
};
