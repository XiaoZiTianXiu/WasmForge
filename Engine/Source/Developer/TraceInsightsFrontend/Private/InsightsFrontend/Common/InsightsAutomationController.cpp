// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InsightsAutomationController.h"

#if INSIGHTS_ENABLE_AUTOMATION

#include "IAutomationControllerModule.h"
#include "IAutomationWorkerModule.h"
#include "ISessionManager.h"
#include "ISessionServicesModule.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Widgets/Docking/SDockTab.h"

#endif

// TraceInsightsCore
#include "InsightsCore/Common/InsightsCoreStyle.h"

////////////////////////////////////////////////////////////////////////////////////////////////////

DEFINE_LOG_CATEGORY(InsightsAutomationController);

#define LOCTEXT_NAMESPACE "UE::Insights::FInsightsAutomationController"

////////////////////////////////////////////////////////////////////////////////////////////////////

namespace UE::Insights
{

const TCHAR* FInsightsAutomationController::AutoQuitMsgOnComplete = TEXT("Application is closing because it was started with the AutoQuit parameter and session analysis is complete and all scheduled tests have completed.");

////////////////////////////////////////////////////////////////////////////////////////////////////

FInsightsAutomationController::~FInsightsAutomationController()
{
	Shutdown();
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FInsightsAutomationController::Initialize()
{
#if INSIGHTS_ENABLE_AUTOMATION
	FApp::SetSessionName(TEXT("UnrealInsights"));
	ISessionServicesModule& SessionServicesModule = FModuleManager::LoadModuleChecked<ISessionServicesModule>("SessionServices");
	auto SessionService = SessionServicesModule.GetSessionService();
	SessionService->Start();

	// Create Session Manager.
	SessionServicesModule.GetSessionManager();

	IAutomationControllerModule& AutomationControllerModule = FModuleManager::LoadModuleChecked<IAutomationControllerModule>(TEXT("AutomationController"));
	AutomationControllerModule.Init();

	// Initialize the target platform manager as it is needed by Automation Window.
	GetTargetPlatformManager();
	FModuleManager::Get().LoadModule("AutomationWindow");
	FModuleManager::Get().LoadModule("AutomationWorker");

	// Register tick functions.
	// Pump the automation controller/worker every frame (delay 0). In standalone Insights there is no
	// engine loop ticking the worker, so this ticker is the only pump - a non-zero delay paces every
	// automation test to that interval (a 1s delay made each test take ~1s).
	OnTick = FTickerDelegate::CreateSP(this, &FInsightsAutomationController::Tick);
	OnTickHandle = FTSTicker::GetCoreTicker().AddTicker(OnTick, 0.0f);
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FInsightsAutomationController::Shutdown()
{
#if INSIGHTS_ENABLE_AUTOMATION
	FTSTicker::RemoveTicker(OnTickHandle);
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////

void FInsightsAutomationController::RunTests(const FString& InCmd)
{
#if INSIGHTS_ENABLE_AUTOMATION
	FString ActualCmd = InCmd.Replace(TEXT("\""), TEXT(""));
	if (!ActualCmd.StartsWith(TEXT("Automation RunTests")))
	{
		UE_LOGF(InsightsAutomationController, Warning, "[FInsightsAutomationController] Command %ls does not start with Automation RunTests. Command will be ignored.", *InCmd);
		return;
	}

	IAutomationControllerModule& AutomationControllerModule = FModuleManager::LoadModuleChecked<IAutomationControllerModule>(TEXT("AutomationController"));
	IAutomationControllerManagerRef AutomationControllerManager = AutomationControllerModule.GetAutomationController();

	AutomationControllerManager->OnTestsComplete().AddLambda(
		[this]()
		{
			RunningTestsState = ETestsState::Finished;
		});

	RunningTestsState = ETestsState::Running;
	StaticExec(NULL, *ActualCmd);
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////

bool FInsightsAutomationController::Tick(float DeltaTime)
{
#if INSIGHTS_ENABLE_AUTOMATION
	if (bAutoQuit && RunningTestsState == ETestsState::Finished)
	{
		RequestEngineExit(AutoQuitMsgOnComplete);
	}

	IAutomationWorkerModule& AutomationWorkerModule = FModuleManager::LoadModuleChecked<IAutomationWorkerModule>("AutomationWorker");
	IAutomationControllerModule& AutomationControllerModule = FModuleManager::LoadModuleChecked<IAutomationControllerModule>(TEXT("AutomationController"));

	AutomationControllerModule.Tick();
	AutomationWorkerModule.Tick();
#endif

	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights

#undef LOCTEXT_NAMESPACE
