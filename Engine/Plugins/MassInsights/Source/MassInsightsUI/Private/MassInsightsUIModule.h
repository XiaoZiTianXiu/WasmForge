// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Modules/ModuleInterface.h"
#include "MassInsightsTimingTrack.h"

namespace MassInsights
{
	class SMassInsightsAnalysisTab;
}

struct FInsightsMajorTabExtender;
class FTabManager;

namespace MassInsightsUI
{
	

class FMassInsightsUIModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface
	
	static FMassInsightsUIModule& Get();

	TSharedPtr<MassInsights::SMassInsightsAnalysisTab> GetAnalysisTab();

private:
	void RegisterLayoutExtension(FInsightsMajorTabExtender& Extender);
	FMassInsightsSharedState TimingViewExtender;
	TWeakPtr<FTabManager> InsightsTabManager;

	TWeakPtr<MassInsights::SMassInsightsAnalysisTab> AnalysisTab;
};

} //namespace MassInsightsUI