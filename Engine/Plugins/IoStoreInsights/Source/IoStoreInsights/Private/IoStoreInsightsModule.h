// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "IoStoreInsightsTraceModule.h"
#include "ViewModels/IoStoreInsightsTimingViewExtender.h"

struct FInsightsMajorTabExtender;
class FTabManager;

namespace UE::IoStoreInsights
{
	class SIoStoreAnalysisTab;

	class FIoStoreInsightsModule : public IModuleInterface
	{
	public:
		static FIoStoreInsightsModule& Get();

		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

		TSharedPtr<SIoStoreAnalysisTab> GetIoStoreAnalysisViewTab(bool bInvoke);

	private:
		void RegisterTimingProfilerLayoutExtensions(FInsightsMajorTabExtender& InOutExtender);
		TWeakPtr<SIoStoreAnalysisTab> IoStoreAnalysisView;
		TWeakPtr<FTabManager> InsightsTabManager;

		FIoStoreInsightsTraceModule TraceModule;
		FIoStoreInsightsTimingViewExtender TimingViewExtender;
	};

} // namespace UE::IoStoreInsights
