// Copyright (C) 2026 Intel Corporation
// SPDX-License-Identifier: MIT
#include "CppUnitTest.h"

#include "../PresentData/PresentMonTraceConsumer.hpp"

#include <CommonUtilities/mc/MetricsTypes.h>
#include <memory>
#include <string>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace PcLatencyFrameGenerationTests
{
    using Nvidia_PCL::PCLMarker;

    namespace
    {
        constexpr uint32_t ProcessId = 1;
        constexpr uint32_t DwmProcessId = 2;

        void Configure_(PMTraceConsumer& consumer)
        {
            consumer.mTrackFrameType = true;
            consumer.mTrackPcLatency = true;
            consumer.mDeferralTimeLimit = 1000000;
            consumer.mHasCompletedAPresent = true;
        }

        // TraceLogging schema: length, tags, event name, then (name, type) pairs.
        // Exercise TDH and both SDK event names without starting a system trace.
        void EmitMarker_(PMTraceConsumer& consumer, const char* eventName, uint32_t marker, uint64_t time)
        {
            std::string schema(3, '\0');
            schema.append(eventName);
            constexpr char fields[] = "\0FrameID\0\x0a" "Marker\0\x08";
            schema.append(fields, sizeof(fields) - 1);
            schema[0] = (char)schema.size();

            // TDH requires provider traits as well as the per-event metadata.
            constexpr char traits[] = "\x07\0Test";
            EVENT_HEADER_EXTENDED_DATA_ITEM items[2]{};
            items[0].ExtType = EVENT_HEADER_EXT_TYPE_EVENT_SCHEMA_TL;
            items[0].DataSize = (uint16_t)schema.size();
            items[0].DataPtr = reinterpret_cast<ULONG64>(schema.data());
            items[1].ExtType = EVENT_HEADER_EXT_TYPE_PROV_TRAITS;
            items[1].DataSize = sizeof(traits);
            items[1].DataPtr = reinterpret_cast<ULONG64>(traits);

            struct {
                uint64_t FrameID;
                uint32_t Marker;
            } payload{ 42, marker };
            EVENT_RECORD record{};
            record.EventHeader.ProviderId = Nvidia_PCL::GUID;
            record.EventHeader.ProcessId = ProcessId;
            record.EventHeader.TimeStamp.QuadPart = time;
            record.EventHeader.Flags = EVENT_HEADER_FLAG_64_BIT_HEADER | EVENT_HEADER_FLAG_EXTENDED_INFO;
            record.ExtendedData = items;
            record.ExtendedDataCount = _countof(items);
            record.UserData = &payload;
            record.UserDataLength = sizeof(payload.FrameID) + sizeof(payload.Marker);
            consumer.HandleTraceLoggingEvent(&record);
        }

        void AddPclFrame_(PMTraceConsumer& consumer, uint32_t pclFrameId, uint64_t simStartTime, uint64_t presentStartTime)
        {
            AppTimingData data;
            data.ProcessId = ProcessId;
            data.FrameId = pclFrameId;
            data.PclSimStartTime = simStartTime;
            data.PclPresentStartTime = presentStartTime;
            consumer.mPclTimingDataByPclFrameId.emplace(std::make_pair(pclFrameId, ProcessId), data);
        }

        std::shared_ptr<PresentEvent> MakePresent_(PMTraceConsumer& consumer, uint64_t presentStartTime,
            FrameType frameType, uint32_t frameId)
        {
            auto present = std::make_shared<PresentEvent>();
            present->ProcessId = ProcessId;
            present->ThreadId = ProcessId;
            present->PresentStartTime = presentStartTime;
            present->TimeInPresent = 10;
            auto& event = consumer.mPendingPresentFrameTypeEvents[present->ThreadId];
            event.FrameId = frameId;
            event.FrameType = frameType;
            consumer.ApplyPresentFrameType(present);
            return present;
        }

        // A composed present that has seen Present_Stop and waits for DWM to compose it.
        std::shared_ptr<PresentEvent> MakeComposedPresent_(PMTraceConsumer& consumer, uint64_t presentStartTime,
            FrameType frameType, uint32_t frameId)
        {
            auto present = MakePresent_(consumer, presentStartTime, frameType, frameId);
            present->Runtime = Runtime::DXGI;
            present->PresentMode = PresentMode::Composed_Flip;
            present->Hwnd = 0x1000;
            present->SwapChainAddress = 0x2000;
            consumer.TrackPresent(present, &consumer.mOrderedPresentsByProcessId[present->ProcessId]);

            // Present_Stop ends the lookup by thread.
            consumer.mPresentByThreadId.erase(present->ThreadId);
            return present;
        }
    }

    TEST_CLASS(PcLatencyFrameGenerationTests)
    {
    public:
        TEST_METHOD(TraceLoggingMarkersReachMetricSnapshot)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            EmitMarker_(consumer, "ReflexStatsEvent", 0, 400);
            for (uint32_t marker = 13; marker <= 22; ++marker) {
                EmitMarker_(consumer, "PCLStatsEvent", marker, 500 + marker);
            }
            auto present = MakePresent_(consumer, 600, FrameType::Application, 1);
            consumer.CompletePresent(present);
            auto frame = pmon::util::metrics::FrameData::CopyFrameData(*present);
            Assert::AreEqual(42u, frame.pclFrameId);
            Assert::AreEqual(400ull, frame.pclSimStartTime);
            auto const& m = frame.pclMarkers;
            Assert::AreEqual(513ull, m.ControllerInputSample);
            Assert::AreEqual(514ull, m.DeltaTCalculation);
            Assert::AreEqual(515ull, m.LateWarpPresentStart);
            Assert::AreEqual(516ull, m.LateWarpPresentEnd);
            Assert::AreEqual(517ull, m.CameraConstructed);
            Assert::AreEqual(518ull, m.LateWarpRenderSubmitStart);
            Assert::AreEqual(519ull, m.LateWarpRenderSubmitEnd);
            Assert::AreEqual(520ull, m.VendorInternalAsyncPresentStart);
            Assert::AreEqual(521ull, m.VendorInternalAsyncPresentEnd);
            Assert::AreEqual(522ull, m.NumPresentsInBatch);
            Assert::AreEqual(515ull, m.MatchedPresentStart);
            Assert::IsTrue(m.FrameWarpDetected());
        }

        TEST_METHOD(CameraAndAsyncMarkersDoNotIndicateWarp)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            for (auto id : { 13, 14, 17, 20, 21, 22 }) {
                consumer.HandlePclMarker(ProcessId, 0, (PCLMarker)id, 500 + id);
            }
            consumer.HandlePclMarker(ProcessId, 0, PCLMarker::PresentStart, 550);
            consumer.HandlePclMarker(DwmProcessId, 0, PCLMarker::OutOfBandPresentStart, 560);
            consumer.HandlePclMarker(DwmProcessId, 0, PCLMarker::LateWarpPresentStart, 570);
            auto present = MakePresent_(consumer, 600, FrameType::Application, 1);
            consumer.CompletePresent(present);
            Assert::AreEqual(550ull, present->PclMarkers.MatchedPresentStart);
            Assert::AreEqual(517ull, present->PclMarkers.CameraConstructed);
            Assert::IsFalse(present->PclMarkers.FrameWarpDetected());
        }

        TEST_METHOD(WarpEvidenceIsLocalToOnePclFrame)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            consumer.HandlePclMarker(ProcessId, 7, PCLMarker::LateWarpRenderSubmitStart, 900);
            consumer.HandlePclMarker(ProcessId, 7, PCLMarker::PresentStart, 1000);
            auto generated = MakePresent_(consumer, 1100, FrameType::AMD_FSR_FG, 1);
            auto app = MakePresent_(consumer, 1200, FrameType::Application, 1);
            consumer.CompletePresent(generated);
            consumer.CompletePresent(app);
            Assert::IsTrue(generated->PclMarkers.FrameWarpDetected());
            Assert::IsTrue(app->PclMarkers.FrameWarpDetected());
            Assert::AreEqual(7u, app->PclFrameId);

            consumer.HandlePclMarker(ProcessId, 8, PCLMarker::PresentStart, 1400);
            auto next = MakePresent_(consumer, 1500, FrameType::Application, 2);
            consumer.CompletePresent(next);
            Assert::AreEqual(8u, next->PclFrameId);
            Assert::IsFalse(next->PclMarkers.FrameWarpDetected());
        }

        TEST_METHOD(SupersededOrExpiredWarpDoesNotAttachToAnotherPresent)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            consumer.HandlePclMarker(ProcessId, 6, PCLMarker::LateWarpPresentStart, 900);
            consumer.HandlePclMarker(ProcessId, 7, PCLMarker::PresentStart, 1000);
            auto first = MakePresent_(consumer, 1100, FrameType::Application, 1);
            auto next = MakePresent_(consumer, 1200, FrameType::Application, 2);
            consumer.CompletePresent(first);
            consumer.CompletePresent(next);
            Assert::AreEqual(7u, first->PclFrameId);
            Assert::AreEqual(0ull, next->PclMarkers.MatchedPresentStart);

            consumer.HandlePclMarker(ProcessId, 8, PCLMarker::LateWarpPresentStart, 1300);
            auto late = MakePresent_(consumer, 1300 + consumer.mDeferralTimeLimit, FrameType::Application, 3);
            consumer.CompletePresent(late);
            Assert::AreEqual(0ull, late->PclMarkers.MatchedPresentStart);
        }

        TEST_METHOD(OrphanMarkersExpireAndUnknownIdsAreIgnored)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            consumer.HandlePclMarker(ProcessId, 7, (PCLMarker)99, 100);
            Assert::IsTrue(consumer.mPclTimingDataByPclFrameId.empty());
            consumer.HandlePclMarker(ProcessId, 7, PCLMarker::CameraConstructed, 101);
            consumer.HandlePclMarker(DwmProcessId, 7, PCLMarker::LateWarpRenderSubmitEnd, 102);
            auto present = MakePresent_(consumer, 5000000, FrameType::Application, 1);
            consumer.CompletePresent(present);
            Assert::IsTrue(consumer.mPclTimingDataByPclFrameId.empty());
            Assert::AreEqual(0ull, present->PclMarkers.MatchedPresentStart);
            Assert::IsFalse(present->PclMarkers.FrameWarpDetected());
        }

        // With runtime frame generation (e.g., FSR FG) the generated frame is presented and
        // completed first, and both presents follow the PCL PresentStart marker of the
        // application frame.
        TEST_METHOD(GeneratedPresentDoesNotTakeApplicationPclData)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            AddPclFrame_(consumer, 7, 500, 1000);

            auto generated = MakePresent_(consumer, 2000, FrameType::AMD_FSR_FG, 10);
            auto application = MakePresent_(consumer, 2100, FrameType::Application, 10);

            consumer.CompletePresent(generated);
            Assert::AreEqual((uint64_t)500, generated->PclSimStartTime);

            consumer.CompletePresent(application);
            Assert::AreEqual((uint64_t)500, application->PclSimStartTime);
            Assert::AreEqual((uint32_t)7, application->PclFrameId);
        }

        // When one DWM frame composes both presents of the window, the generated present is
        // discarded and its Displayed list is cleared.  It must still leave the PCL data to the
        // application present.
        TEST_METHOD(DiscardedGeneratedPresentDoesNotTakeApplicationPclData)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            AddPclFrame_(consumer, 7, 500, 1000);

            auto generated = MakeComposedPresent_(consumer, 2000, FrameType::AMD_FSR_FG, 10);
            auto application = MakeComposedPresent_(consumer, 2100, FrameType::Application, 10);

            auto dwm = std::make_shared<PresentEvent>();
            dwm->ProcessId = DwmProcessId;
            dwm->ThreadId = DwmProcessId;
            dwm->PresentStartTime = 2200;
            dwm->TimeInPresent = 10;
            dwm->FinalState = PresentResult::Presented;
            dwm->Displayed.emplace_back(FrameType::Application, 3000);
            dwm->DependentPresents.push_back(generated);
            dwm->DependentPresents.push_back(application);

            consumer.CompletePresent(dwm);
            Assert::AreEqual((int)PresentResult::Discarded, (int)generated->FinalState);
            Assert::IsTrue(generated->Displayed.empty());
            Assert::AreEqual((uint64_t)500, application->PclSimStartTime);
            Assert::AreEqual((uint32_t)7, application->PclFrameId);
        }

        // With XeSS-FG the application frame is presented first and the generated frame has no
        // PCL data of its own; it must not use older data that no application present took.
        TEST_METHOD(GeneratedPresentIgnoresStalePclData)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            AddPclFrame_(consumer, 5, 300, 500);
            AddPclFrame_(consumer, 7, 900, 1000);

            auto application = MakePresent_(consumer, 2000, FrameType::Application, 10);
            auto generated = MakePresent_(consumer, 2100, FrameType::Intel_XEFG, 11);

            consumer.CompletePresent(application);
            Assert::AreEqual((uint64_t)900, application->PclSimStartTime);

            consumer.CompletePresent(generated);
            Assert::AreEqual((uint64_t)0, generated->PclSimStartTime);
        }

        TEST_METHOD(ApplicationPresentAssignsPclData)
        {
            PMTraceConsumer consumer;
            Configure_(consumer);
            AddPclFrame_(consumer, 7, 500, 1000);

            auto first = MakePresent_(consumer, 2000, FrameType::Application, 10);
            auto second = MakePresent_(consumer, 3000, FrameType::Application, 11);

            consumer.CompletePresent(first);
            consumer.CompletePresent(second);
            Assert::AreEqual((uint64_t)500, first->PclSimStartTime);
            Assert::AreEqual((uint64_t)0, second->PclSimStartTime);
        }
    };
}
