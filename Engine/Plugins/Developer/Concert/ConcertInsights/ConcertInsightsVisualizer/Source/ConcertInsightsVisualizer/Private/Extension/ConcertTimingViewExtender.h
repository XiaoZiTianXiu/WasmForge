// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertTimingViewSession.h"

#include "Insights/ITimingViewExtender.h"
#include "Templates/UniquePtr.h"

namespace UE::ConcertInsightsVisualizer
{
	/** Keeps track of FConcertTimingViewSession per analytics session. */
	class FConcertTimingViewExtender : public UE::Insights::Timing::ITimingViewExtender
	{
	public:

		//~ Begin UE::Insights::Timing::ITimingViewExtender Interface
		virtual void OnBeginSession(UE::Insights::Timing::ITimingViewSession& InSession) override;
		virtual void OnEndSession(UE::Insights::Timing::ITimingViewSession& InSession) override;
		UE_DEPRECATED_OVERRIDE(5.7, "Use newer Tick overload taking TimingViewExtenderTickParams. Be advised that one can be called with a null AnalysisSession.")
		virtual void Tick(UE::Insights::Timing::ITimingViewSession& InTimingSession, const TraceServices::IAnalysisSession& InAnalysisSession) override;
		virtual void ExtendFilterMenu(UE::Insights::Timing::ITimingViewSession& InSession, FMenuBuilder& InMenuBuilder) override;
		//~ End UE::Insights::Timing::ITimingViewExtender Interface

	private:

		struct FPerSessionData
		{
			TUniquePtr<FConcertTimingViewSession> SharedData;
		};

		//** The data we host per-session */
		TMap<UE::Insights::Timing::ITimingViewSession*, FPerSessionData> PerSessionDataMap;
	};
}
