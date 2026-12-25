// Copyright (C) 2025 Intel Corporation
// SPDX-License-Identifier: MIT
#include "MetricsCalculator.h"
#include "MetricsCalculatorInternal.h"

#include <PresentData/PresentMonTraceConsumer.hpp>

namespace pmon::util::metrics
{
    namespace
    {
        // A displayed frame without a PC latency simulation start of its own, like a generated
        // frame, uses the previous one. An older simulation start than this belongs to a frame
        // that is long gone: PC latency would only count up with the clock.
        constexpr double kMaxReusedSimStartAgeMs_ = 250.0;

        // ---- Instrumented metrics ----
        double ComputeInstrumentedLatency(
            const QpcConverter& qpc,
            const FrameData& present,
            bool isDisplayed,
            bool isAppFrame,
            uint64_t screenTime)
        {
            if (!isDisplayed || !isAppFrame) {
                return MissingFrameMetricValue();
            }

            auto instrumentedStartTime = present.appSleepEndTime != 0 ?
                present.appSleepEndTime : present.appSimStartTime;

            if (instrumentedStartTime == 0) {
                // No instrumented start time: nothing to compute.
                return MissingFrameMetricValue();
            }

            return qpc.DeltaUnsignedMilliSeconds(instrumentedStartTime, screenTime);
        }

        double ComputeInstrumentedRenderLatency(
            const QpcConverter& qpc,
            const FrameData& present,
            bool isDisplayed,
            bool isAppFrame,
            uint64_t screenTime)
        {
            if (!isDisplayed || !isAppFrame) {
                return MissingFrameMetricValue();
            }

            if (present.appRenderSubmitStartTime == 0) {
                // No app provided render submit start time: nothing to compute.
                return MissingFrameMetricValue();
            }

            return qpc.DeltaUnsignedMilliSeconds(present.appRenderSubmitStartTime, screenTime);
        }

        double ComputeInstrumentedSleep(
            const QpcConverter& qpc,
            const FrameData& present,
            bool isAppFrame)
        {
            if (!isAppFrame) {
                return MissingFrameMetricValue();
            }

            if (present.appSleepStartTime == 0 || present.appSleepEndTime == 0) {
                // No app provided sleep times: nothing to compute.
                return MissingFrameMetricValue();
            }

            return qpc.DeltaUnsignedMilliSeconds(present.appSleepStartTime, present.appSleepEndTime);
        }

        double ComputeInstrumentedGpuLatency(
            const QpcConverter& qpc,
            const FrameData& present,
            bool isAppFrame)
        {
            if (!isAppFrame) {
                return MissingFrameMetricValue();
            }

            auto instrumentedStartTime = present.appSleepEndTime != 0 ?
                present.appSleepEndTime : present.appSimStartTime;

            if (instrumentedStartTime == 0) {
                // No provider sleep end or sim start time: nothing to compute.
                return MissingFrameMetricValue();
            }

            if (present.gpuStartTime == 0) {
                // No GPU start time: nothing to compute.
                return MissingFrameMetricValue();
            }

            return qpc.DeltaUnsignedMilliSeconds(instrumentedStartTime, present.gpuStartTime);
        }

        // ---- Simulation metrics ----
        double ComputeMsBetweenSimulationStarts(
            const QpcConverter& qpc,
            const SwapChainCoreState& chain,
            const FrameData& present,
            bool isAppFrame)
        {
            if (!isAppFrame) {
                return MissingFrameMetricValue();
            }

            // The current sim start time is only dependent on the current frame's simulation start times.
            // Preference is PCL, then App.
            uint64_t currentSimStartTime = 0;
            if (present.pclSimStartTime != 0) {
                currentSimStartTime = present.pclSimStartTime;
            }
            else if (present.appSimStartTime != 0) {
                currentSimStartTime = present.appSimStartTime;
            }
            if (chain.lastSimStartTime != 0 && currentSimStartTime != 0 &&
                currentSimStartTime > chain.lastSimStartTime) {
                return qpc.DeltaUnsignedMilliSeconds(
                    chain.lastSimStartTime,
                    currentSimStartTime);
            }
            else {
                return MissingFrameMetricValue();
            }
        }

    }

    double CalculatePcLatency(
        const QpcConverter& qpc,
        const SwapChainCoreState& chain,
        const FrameData& present,
        bool isDisplayed,
        uint64_t screenTime,
        ComputedMetrics::StateDeltas& stateDeltas)
    {
        const auto sim = present.pclSimStartTime;
        const auto ping = present.pclInputPingTime;
        const auto pending = chain.lastReceivedNotDisplayedPclInputTime;
        const auto& window = chain.pclInputWindow;

        // A new ping supersedes pending input from a dropped frame. A zero
        // duration is valid, but missing, repeated and reversed pings are not.
        const bool fresh = ping > window.LastPing() && ping > pending && ping <= sim;
        if (sim && (fresh || pending)) {
            stateDeltas.pclInputPing = fresh ? ping : pending;
            const double sample = fresh
                ? qpc.DeltaUnsignedMilliSeconds(ping, sim)
                : chain.accumulatedInput2FrameStartTime +
                    qpc.DeltaUnsignedMilliSeconds(chain.lastReceivedNotDisplayedPclSimStart, sim);
            if (isDisplayed) {
                stateDeltas.newInput2FrameStartSample = sample;
                stateDeltas.newAccumulatedInput2FrameStart = 0.0;
                stateDeltas.newLastReceivedPclSimStart = 0;
            } else {
                stateDeltas.newAccumulatedInput2FrameStart = sample;
            }
        }
        if (!isDisplayed) {
            if (sim) stateDeltas.newLastReceivedPclSimStart = sim;
            return MissingFrameMetricValue();
        }

        const auto start = sim ? sim : chain.lastSimStartTime;
        if (!start || (!window.LastPing() && !stateDeltas.newInput2FrameStartSample)) {
            return MissingFrameMetricValue();
        }
        const double simToDisplay = qpc.DeltaSignedMilliSeconds(start, screenTime);
        if (!sim && simToDisplay > kMaxReusedSimStartAgeMs_) {
            return MissingFrameMetricValue();
        }
        return window.Mean(stateDeltas.newInput2FrameStartSample) + simToDisplay;
    }

    void CalculateInstrumentedMetrics(
        const QpcConverter& qpc,
        const SwapChainCoreState& chain,
        const FrameData& present,
        bool isDisplayed,
        bool isAppFrame,
        uint64_t screenTime,
        FrameMetrics& metrics) {

        metrics.msInstrumentedLatency = ComputeInstrumentedLatency(
            qpc,
            present,
            isDisplayed,
            isAppFrame,
            screenTime);

        metrics.msInstrumentedRenderLatency = ComputeInstrumentedRenderLatency(
            qpc,
            present,
            isDisplayed,
            isAppFrame,
            screenTime);

        metrics.msInstrumentedSleep = ComputeInstrumentedSleep(
            qpc,
            present,
            isAppFrame);

        metrics.msInstrumentedGpuLatency = ComputeInstrumentedGpuLatency(
            qpc,
            present,
            isAppFrame);

        metrics.msBetweenSimStarts = ComputeMsBetweenSimulationStarts(
            qpc,
            chain,
            present,
            isAppFrame);
    }
}
