// Copyright (C) 2025 Intel Corporation
// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include "MetricsTypes.h"

namespace pmon::util::metrics {

// One sample per PCL ping, even if several display rows share its frame.
class PclInputWindow {
public:
    void Add(uint64_t ping, double sample)
    {
        sum += sample - samples[next];
        samples[next] = sample;
        next = (next + 1) % samples.size();
        if (count < samples.size()) ++count;
        lastPing = ping;
    }

    // Calculation precedes ApplyStateDeltas. Include a pending sample in the
    // current row without mutating the swap chain or copying the ring.
    double Mean(std::optional<double> pending = std::nullopt) const
    {
        if (pending) {
            return (sum + (*pending - samples[next])) / (count < samples.size() ? count + 1 : count);
        }
        return count ? sum / count : 0.0;
    }

    uint64_t LastPing() const { return lastPing; }

private:
    std::array<double, 10> samples{};
    double sum = 0.0;
    size_t count = 0;
    size_t next = 0;
    uint64_t lastPing = 0;
};

struct SwapChainCoreState {

    // Historical Presents

    // The most recent present that has been processed (e.g., output into CSV and/or used for frame
    // statistics).
    std::optional<FrameData> lastPresent;

    // The most recent app present that has been processed (e.g., output into CSV and/or used for frame
    // statistics).
    std::optional<FrameData> lastAppPresent;

    // Timing State

    // QPC of the last simulation start time regardless of whether it was displayed or not
    uint64_t lastSimStartTime = 0;

    // The simulation start time of the most recent displayed frame
    uint64_t lastDisplayedSimStartTime = 0;

    // The screen time of the most recent displayed frame (any type)
    uint64_t lastDisplayedScreenTime = 0;

    // The screen time of the most recent displayed application frame
    uint64_t lastDisplayedAppScreenTime = 0;

    // QPC of the first received simulation start time from the application provider
    uint64_t firstAppSimStartTime = 0;

    // Dropped Frame Input Tracking

    // QPC of last received all-input that did not make it to the screen (dropped Present)
    uint64_t lastReceivedNotDisplayedAllInputTime = 0;

    // QPC of last received mouse-click input that did not make it to the screen (dropped Present)
    uint64_t lastReceivedNotDisplayedMouseClickTime = 0;

    // QPC of the last received app provider input that did not make it to the screen (dropped Present)
    uint64_t lastReceivedNotDisplayedAppProviderInputTime = 0;

    // QPC of last received PC Latency simulation start that did not make it to the screen (dropped Present)
    uint64_t lastReceivedNotDisplayedPclSimStart = 0;

    // QPC of last received PC Latency input time that did not make it to the screen (dropped Present)
    uint64_t lastReceivedNotDisplayedPclInputTime = 0;

    // Animation Error Configuration
    AnimationErrorSource animationErrorSource = AnimationErrorSource::CpuStart;

    // PC Latency Accumulation

    // Accumulated PC latency input to frame start time due to dropped Present() calls
    double accumulatedInput2FrameStartTime = 0.0;

    PclInputWindow pclInputWindow;

    // NVIDIA Specific Tracking
    uint64_t lastDisplayedFlipDelay = 0;

    void UpdateAfterPresentV1(const FrameData& present);
    void UpdateAfterBootstrapPresentV2(const FrameData& present);
    void UpdateAfterReadyDisplayRow(const ReadyDisplayRow& row);
};

}
