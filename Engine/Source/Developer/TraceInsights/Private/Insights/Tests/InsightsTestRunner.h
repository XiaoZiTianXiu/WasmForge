// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Containers/Ticker.h"

#if !UE_BUILD_SHIPPING && !WITH_EDITOR

#include "Insights/IUnrealInsightsModule.h"

#define UE_API TRACEINSIGHTS_API

DECLARE_LOG_CATEGORY_EXTERN(InsightsTestRunner, Log, All);

namespace UE::Insights
{

class FInsightsTestRunner : public TSharedFromThis<FInsightsTestRunner>, public IInsightsComponent
{
private:
	enum class ETestsState
	{
		NotStarted,
		Running,
		Finished,
	};

public:
	UE_API virtual ~FInsightsTestRunner();

	UE_API virtual void Initialize(IUnrealInsightsModule& InsightsModule) override;
	UE_API virtual void Shutdown() override;
	UE_API virtual void RegisterMajorTabs(IUnrealInsightsModule& InsightsModule) override;
	UE_API virtual void UnregisterMajorTabs() override;

	static UE_API TSharedPtr<FInsightsTestRunner> CreateInstance();
	static UE_API TSharedPtr<FInsightsTestRunner> Get();

	UE_API bool Tick(float DeltaTime);

	void SetAutoQuit(bool InAutoQuit) { bAutoQuit = InAutoQuit; }
	bool GetAutoQuit() const { return bAutoQuit; }

	void SetInitAutomationModules(bool InInitAutomationModules) { bInitAutomationModules = InInitAutomationModules; }
	bool GetInitAutomationModules() const { return bInitAutomationModules; }

	UE_API void ScheduleCommand(const FString& InCmd);
	UE_API void RunTests();

private:
	UE_API TSharedRef<SDockTab> SpawnAutomationWindowTab(const FSpawnTabArgs& Args);
	UE_API void OnSessionAnalysisCompleted();

private:
	/** The delegate to be invoked when this manager ticks. */
	FTickerDelegate OnTick;

	/** Handle to the registered OnTick. */
	FTSTicker::FDelegateHandle OnTickHandle;

	FDelegateHandle SessionAnalysisCompletedHandle;

	FString CommandToExecute;

	bool bAutoQuit = false;
	bool bInitAutomationModules = false;
	ETestsState RunningTestsState = ETestsState::NotStarted;

	static UE_API const TCHAR* AutoQuitMsgOnComplete;

	static UE_API TSharedPtr<FInsightsTestRunner> Instance;
};

} // namespace UE::Insights

#undef UE_API

#endif //UE_BUILD_SHIPPING && !WITH_EDITOR
