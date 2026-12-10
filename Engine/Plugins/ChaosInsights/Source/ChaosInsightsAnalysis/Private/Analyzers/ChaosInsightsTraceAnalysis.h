// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/Analyzer.h"
#include "Templates/SharedPointer.h"

namespace TraceServices
{
	class IAnalysisSession;
}

namespace ChaosInsightsAnalysis
{
	class FLockRegionProvider;

	class FLockRegionsTraceAnalyzer : public UE::Trace::IAnalyzer
	{
	public:
		FLockRegionsTraceAnalyzer(TraceServices::IAnalysisSession& Session, FLockRegionProvider& RegionProvider);

		virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
		virtual void OnAnalysisEnd() override;
		virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

	private:
		enum class ELockRegionEventId : uint16
		{
			LockBegin,
			LockAcquire,
			LockEnd
		};

		TraceServices::IAnalysisSession& Session;
		FLockRegionProvider& RegionProvider;
	};


}
