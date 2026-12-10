// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Logging/LogMacros.h"

// TraceServices
#include "TraceServices/Model/TimingProfiler.h" // for TraceServices::EEventSortOrder

// TraceInsights
#include "Insights/Tests/InsightsTestUtils.h"

class FAutomationTestBase;

#define UE_API TRACEINSIGHTS_API



namespace UE::Insights
{

DECLARE_LOG_CATEGORY_EXTERN(TimingProfilerTests, Log, All);

namespace Automation
{

	namespace TestNames
	{
		inline const FString& GetTimingInsightsName()
		{
			static const FString TimingInsightsName = ViewerStaticTraceTests.GetData() + FString(TEXT("TimingInsights."));
			return TimingInsightsName;
		}
	} //namespace UE::Insights::Automation::Testnames

	

	////////////////////////////////////////////////////////////////////////////////////////////////////
	/**
		* A class containing code for parametric tests for Insight functionality
		* Intended to be called from automatic or user triggered tests
		*/
	class FTimingProfilerTests
	{
	public:
		struct FCheckValues
		{
			double TotalEventDuration = 0.0;
			uint64 EventCount = 0;
			uint32 SumDepth = 0;
			uint32 SumTimerIndex = 0;
			double SessionDuration = 0.0;
			double EnumerationDuration = 0.0;
		};

		struct FEnumerateTestParams
		{
			double Interval = 0.01;
			int32 NumEnumerations = 10000;
			TraceServices::EEventSortOrder SortOrder = TraceServices::EEventSortOrder::ByEndTime;
		};

		static UE_API void RunEnumerateBenchmark(const FEnumerateTestParams& InParams, FCheckValues& OutCheckValues);
		static UE_API void RunEnumerateAsyncBenchmark(const FEnumerateTestParams& InParams, FCheckValues& OutCheckValues);
		static UE_API void RunEnumerateAllTracksBenchmark(const FEnumerateTestParams& InParams, FCheckValues& OutCheckValues);
		static UE_API void RunEnumerateAsyncAllTracksBenchmark(const FEnumerateTestParams& InParams, FCheckValues& OutCheckValues);
		static UE_API bool RunEnumerateSyncAsyncComparisonTest(FAutomationTestBase& Test, const FEnumerateTestParams& InParam, bool bGameThreadOnly);

		static UE_API uint32 GetTimelineIndex(const TCHAR* InName);
		static UE_API void VerifyCheckValues(FAutomationTestBase& Test, FCheckValues First, FCheckValues Second);
	};

#undef UE_API
	} //namespace UE::Insights::Automation
} //namespace UE::Insights