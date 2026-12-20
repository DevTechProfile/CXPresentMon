// Copyright (C) 2024 Intel Corporation
// SPDX-License-Identifier: MIT
//
// This file is manually created from the streamline definitions of PCL Stats found here:
// https://github.com/NVIDIAGameWorks/Streamline/blob/main/include/sl_pcl.h

#pragma once

#include <cstdint>
#include <guiddef.h>

namespace Nvidia_PCL {

    struct __declspec(uuid("{0D216F06-82A6-4D49-BC4F-8F38AE56EFAB}")) GUID_STRUCT;
    static const auto GUID = __uuidof(GUID_STRUCT);

    enum class PCLMarker : uint32_t {
        SimulationStart = 0,
        SimulationEnd = 1,
        RenderSubmitStart = 2,
        RenderSubmitEnd = 3,
        PresentStart = 4,
        PresentEnd = 5,
        PCLLatencyPing = 8,
        OutOfBandPresentStart = 11,
        ControllerInputSample = 13,
        DeltaTCalculation = 14,
        LateWarpPresentStart = 15,
        LateWarpPresentEnd = 16,
        CameraConstructed = 17,
        LateWarpRenderSubmitStart = 18,
        LateWarpRenderSubmitEnd = 19,
        VendorInternalAsyncPresentStart = 20,
        VendorInternalAsyncPresentEnd = 21,
        NumPresentsInBatch = 22,
    };

    // QPC timestamps for one PCL frame. Zero means the marker was not observed.
    struct MarkerTiming {
        uint64_t ControllerInputSample = 0;
        uint64_t DeltaTCalculation = 0;
        uint64_t LateWarpPresentStart = 0;
        uint64_t LateWarpPresentEnd = 0;
        uint64_t CameraConstructed = 0;
        uint64_t LateWarpRenderSubmitStart = 0;
        uint64_t LateWarpRenderSubmitEnd = 0;
        uint64_t VendorInternalAsyncPresentStart = 0;
        uint64_t VendorInternalAsyncPresentEnd = 0;
        uint64_t NumPresentsInBatch = 0;
        uint64_t MatchedPresentStart = 0;

        bool FrameWarpDetected() const
        {
            // Camera updates and asynchronous presentation alone do not prove a warp.
            return LateWarpPresentStart || LateWarpPresentEnd ||
                LateWarpRenderSubmitStart || LateWarpRenderSubmitEnd;
        }
    };
}