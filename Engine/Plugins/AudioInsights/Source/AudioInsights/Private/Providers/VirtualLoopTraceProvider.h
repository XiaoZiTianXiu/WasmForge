// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsTraceProviderBase.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Messages/VirtualLoopTraceMessages.h"
#include "Queries/AudioInsightsQueryTypes.h"


namespace UE::Audio::Insights
{
	class FVirtualLoopTraceProvider
		: public TDeviceDataMapTraceProvider<uint32, TSharedPtr<FVirtualLoopDashboardEntry>>
		, public TSharedFromThis<FVirtualLoopTraceProvider>
	{
	public:
		FVirtualLoopTraceProvider()
			: TDeviceDataMapTraceProvider<uint32, TSharedPtr<FVirtualLoopDashboardEntry>>(GetName_Static())
		{
			
		}

		virtual ~FVirtualLoopTraceProvider() = default;
		virtual UE::Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override;

		static FName GetName_Static();

		// Latest values of the virtualized loops InFilter matches on the device it selects.
		TArray<FAudioInsightsVirtualLoop> Find(const FAudioInsightsVirtualLoopFilter& InFilter) const;

		// One series per matched loop and requested parameter, read from the cache. Loops are matched from the virtualize and still-virtualized
		// messages around the window, so loops realized or stopped within it are covered.
		TArray<FAudioInsightsHistorySeries> GetHistory(const FAudioInsightsVirtualLoopFilter& InFilter, TConstArrayView<EAudioInsightsVirtualLoopParameter> InParameters, const double InStartTime, const double InEndTime) const;

	private:
		virtual void OnTimingViewTimeMarkerChanged(double TimeMarker) override;
		void CollectParamsForTimestamp(const double InTimeMarker);

		virtual bool ProcessMessages() override;

		FVirtualLoopMessages TraceMessages;
	};
} // namespace UE::Audio::Insights
