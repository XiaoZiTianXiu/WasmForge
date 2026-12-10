// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "SurveyManager.h"
#include "SurveyTestMenu.h"
#include "EngineProviders/EngineSurveyAnalyticsSink.h"
#include "EngineProviders/EngineSurveyContextProvider.h"
#include "EngineProviders/EngineSurveyEndpointProvider.h"
#include "EngineProviders/EngineSurveyTokenProvider.h"

DEFINE_LOG_CATEGORY_STATIC(LogPolarisSurveysEditor, Warning, All);

/**
 * Editor module for PolarisSurveys: registers the dev-only survey test menu, and starts the survey system with the
 * default engine providers if no other host has and [PolarisSurveys] bInitializeWithEngineProviders is not false.
 */
class FPolarisSurveysEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		SurveyTestMenu::Register();

		// OnFEngineLoopInitComplete fires at the end of engine init, after every module's OnPostEngineInit
		// handler. Deciding here means a product that initializes the survey system itself in OnPostEngineInit
		// (e.g. UEFN) has already done so this ensures no dependency on delegate or config merge order.
		// Note that it is not broadcast for commandlets but surveys must not run there anyway.
		EngineLoopInitCompleteHandle = FCoreDelegates::OnFEngineLoopInitComplete.AddRaw(
			this, &FPolarisSurveysEditorModule::HandleEngineLoopInitComplete);
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnFEngineLoopInitComplete.Remove(EngineLoopInitCompleteHandle);

		if (bInitializedSurveys && !IsEngineExitRequested())
		{
			FSurveyManager::Get()->UnInitialize();
		}
	}

private:
	void HandleEngineLoopInitComplete()
	{
		bool bInitializeWithEngineProviders = true;
		GConfig->GetBool(TEXT("PolarisSurveys"), TEXT("bInitializeWithEngineProviders"), bInitializeWithEngineProviders, GEngineIni);
		if (!bInitializeWithEngineProviders)
		{
			UE_LOGF(LogPolarisSurveysEditor, Verbose, "Survey: engine providers disabled by config; the host product initializes surveys.");
			return;
		}

		if (FSurveyManager::Get()->IsInitialized())
		{
			UE_LOGF(LogPolarisSurveysEditor, Verbose, "Survey: already initialized by another host; engine providers not used.");
			return;
		}

		FSurveyProviders Providers;
		Providers.Token = MakeShared<FEngineSurveyTokenProvider>();
		Providers.Context = MakeShared<FEngineSurveyContextProvider>();
		Providers.Analytics = MakeShared<FEngineSurveyAnalyticsSink>();
		Providers.Endpoint = MakeShared<FEngineSurveyEndpointProvider>();
		FSurveyManager::Get()->Initialize(Providers);
		bInitializedSurveys = true;

		UE_LOGF(LogPolarisSurveysEditor, Verbose, "Survey: requested initialization with engine providers.");
	}

	FDelegateHandle EngineLoopInitCompleteHandle;
	bool bInitializedSurveys = false;
};

IMPLEMENT_MODULE(FPolarisSurveysEditorModule, PolarisSurveysEditor)