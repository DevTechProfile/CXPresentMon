// Copyright (C) 2026 Intel Corporation
// SPDX-License-Identifier: MIT
#include "CppUnitTest.h"

#include "../PresentData/PresentMonTraceConsumer.hpp"

#include <memory>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace DependentPresentOrderTests
{
    namespace
    {
        constexpr uint32_t dwmProcessId = 1;
        constexpr uint32_t appProcessId = 2;
        constexpr uint64_t appSwapChain = 0x100;
        constexpr uint64_t appHwnd = 0x200;

        std::shared_ptr<PresentEvent> MakePresent_(PMTraceConsumer& consumer, uint32_t processId,
            uint64_t swapChain, uint64_t hwnd, uint64_t presentStartTime)
        {
            auto present = std::make_shared<PresentEvent>();
            present->ProcessId = processId;
            present->ThreadId = processId;
            present->SwapChainAddress = swapChain;
            present->Hwnd = hwnd;
            present->PresentStartTime = presentStartTime;
            present->TimeInPresent = 1;
            present->PresentMode = PresentMode::Composed_Flip;
            consumer.mOrderedPresentsByProcessId[processId].emplace(presentStartTime, present);
            return present;
        }

        std::shared_ptr<PresentEvent> MakeDwmPresent_(PresentResult finalState,
            std::vector<std::shared_ptr<PresentEvent>> const& dependentPresents)
        {
            auto present = std::make_shared<PresentEvent>();
            present->ProcessId = dwmProcessId;
            present->ThreadId = dwmProcessId;
            present->PresentStartTime = 10000;
            present->TimeInPresent = 1;
            present->FinalState = finalState;
            if (finalState == PresentResult::Presented) {
                present->Displayed.emplace_back(FrameType::NotSet, 20000);
            }
            present->DependentPresents.assign(dependentPresents.begin(), dependentPresents.end());
            return present;
        }

        std::vector<std::shared_ptr<PresentEvent>> CompleteAndDequeue_(PMTraceConsumer& consumer,
            std::shared_ptr<PresentEvent> const& present)
        {
            consumer.CompletePresent(present);
            std::vector<std::shared_ptr<PresentEvent>> presents;
            consumer.DequeuePresentEvents(presents);
            return presents;
        }
    }

    TEST_CLASS(DependentPresentOrderTests)
    {
    public:
        // A game that leaves composition: the last DWM present that contains its frames is never
        // displayed.
        TEST_METHOD(DependentPresentsOfDiscardedDwmPresentKeepTheirOrder)
        {
            PMTraceConsumer consumer;
            consumer.mHasCompletedAPresent = true;

            auto first = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 1000);
            auto second = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 2000);
            auto third = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 3000);
            auto dwm = MakeDwmPresent_(PresentResult::Discarded, { first, second, third });

            auto presents = CompleteAndDequeue_(consumer, dwm);
            Assert::AreEqual((size_t)4, presents.size());
            Assert::IsTrue(presents[0] == first);
            Assert::IsTrue(presents[1] == second);
            Assert::IsTrue(presents[2] == third);
            Assert::IsTrue(presents[3] == dwm);
            for (auto const& present : { first, second, third }) {
                Assert::IsTrue(present->FinalState == PresentResult::Discarded);
                Assert::IsTrue(present->Displayed.empty());
            }
        }

        TEST_METHOD(OnlyLastDependentPresentOfDisplayedDwmPresentIsDisplayed)
        {
            PMTraceConsumer consumer;
            consumer.mHasCompletedAPresent = true;

            auto first = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 1000);
            auto second = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 2000);
            auto dwm = MakeDwmPresent_(PresentResult::Presented, { first, second });

            auto presents = CompleteAndDequeue_(consumer, dwm);
            Assert::AreEqual((size_t)3, presents.size());
            Assert::IsTrue(presents[0] == first);
            Assert::IsTrue(presents[1] == second);
            Assert::IsTrue(presents[2] == dwm);
            Assert::IsTrue(first->FinalState == PresentResult::Discarded);
            Assert::IsTrue(first->Displayed.empty());
            Assert::IsTrue(second->FinalState == PresentResult::Presented);
            Assert::AreEqual((size_t)1, second->Displayed.size());
            Assert::AreEqual((uint64_t)20000, second->Displayed[0].second);
        }

        // An earlier present that no DWM present picked up still comes first.
        TEST_METHOD(EarlierPresentOfSwapChainComesBeforeDisplayedDependentPresent)
        {
            PMTraceConsumer consumer;
            consumer.mHasCompletedAPresent = true;

            auto earlier = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 500);
            auto first = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 1000);
            auto second = MakePresent_(consumer, appProcessId, appSwapChain, appHwnd, 2000);
            auto dwm = MakeDwmPresent_(PresentResult::Presented, { first, second });

            auto presents = CompleteAndDequeue_(consumer, dwm);
            Assert::AreEqual((size_t)4, presents.size());
            Assert::IsTrue(presents[0] == earlier);
            Assert::IsTrue(presents[1] == first);
            Assert::IsTrue(presents[2] == second);
            Assert::IsTrue(presents[3] == dwm);
        }
    };
}
