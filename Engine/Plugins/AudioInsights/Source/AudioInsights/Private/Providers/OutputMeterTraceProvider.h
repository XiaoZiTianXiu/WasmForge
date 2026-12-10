// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsTraceProviderBase.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Messages/OutputMeterTraceMessages.h"
#include "Queries/AudioInsightsQueryTypes.h"

namespace UE::Audio::Insights
{
	class FOutputMeterTraceProvider
		: public TDeviceDataMapTraceProvider<uint32, TSharedPtr<FOutputMeterDashboardEntry>>
		, public TSharedFromThis<FOutputMeterTraceProvider>
	{
	public:
		FOutputMeterTraceProvider()
			: TDeviceDataMapTraceProvider<uint32, TSharedPtr<FOutputMeterDashboardEntry>>(GetName_Static())
		{
		}

		virtual ~FOutputMeterTraceProvider() = default;
		
		virtual UE::Trace::IAnalyzer* ConstructAnalyzer(TraceServices::IAnalysisSession& InSession) override;

		static FName GetName_Static();

		// Latest loudness of the device InFilter selects, one result per measured main submix.
		TArray<FAudioInsightsOutputLoudness> Find(const FAudioInsightsOutputLoudnessFilter& InFilter) const;

		// One series per measured main submix and requested parameter, read from the cache. Main submixes are matched from the loaded and alive
		// messages around the window.
		TArray<FAudioInsightsHistorySeries> GetHistory(const FAudioInsightsOutputLoudnessFilter& InFilter, TConstArrayView<EAudioInsightsOutputLoudnessParameter> InParameters, const double InStartTime, const double InEndTime) const;

	private:
		virtual bool ProcessMessages() override;
		virtual void OnTimingViewTimeMarkerChanged(double TimeMarker) override;

		FOutputMeterMessages TraceMessages;
	};
} // namespace UE::Audio::Insights
