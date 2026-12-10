// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Containers/Ticker.h"

#include "InsightsFrontend/ITraceInsightsFrontendModule.h"

#define UE_API TRACEINSIGHTSFRONTEND_API

DECLARE_LOG_CATEGORY_EXTERN(InsightsAutomationController, Log, All);

namespace UE::Insights
{

class FInsightsAutomationController : public TSharedFromThis<FInsightsAutomationController>
{
private:
	enum class ETestsState
	{
		NotStarted,
		Running,
		Finished,
	};

public:
	UE_API virtual ~FInsightsAutomationController();

	UE_API virtual void Initialize();
	UE_API virtual void Shutdown();

	UE_API bool Tick(float DeltaTime);

	void SetAutoQuit(bool InAutoQuit) { bAutoQuit = InAutoQuit; }
	bool GetAutoQuit() const { return bAutoQuit; }

	UE_API void RunTests(const FString& InCmd);

private:
	/** The delegate to be invoked when this manager ticks. */
	FTickerDelegate OnTick;

	/** Handle to the registered OnTick. */
	FTSTicker::FDelegateHandle OnTickHandle;

	bool bAutoQuit = false;
	ETestsState RunningTestsState = ETestsState::NotStarted;

	static UE_API const TCHAR* AutoQuitMsgOnComplete;
};

} // namespace UE::Insights

#undef UE_API
