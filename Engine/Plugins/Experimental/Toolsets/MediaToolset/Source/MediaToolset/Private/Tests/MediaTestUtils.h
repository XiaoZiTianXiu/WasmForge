// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Array.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Templates/Function.h"
#include "ToolsetCore/ToolsetPermissionProvider.h"
#include "MediaTestUtils.generated.h"

UCLASS(Hidden)
class UTestMediaPermissionProvider final : public UObject, public IToolsetPermissionProvider
{
	GENERATED_BODY()
public:
	virtual TArray<FString> GetGrantedRoles() const override
	{
		return {};
	}

	virtual bool IsRestricted() const override
	{
		return bRestricted;
	}

	bool bRestricted = false;
};

/**
 * Runs a spec's own code from inside a result's completion broadcast.
 *
 * OnCompleted is a dynamic delegate, so a listener has to be a UFUNCTION on a UObject; this
 * forwards to whatever the spec assigned, keeping the spec's logic in the spec.
 *
 * A spec must clear Handler on every exit path. A request can outlive the spec frame, and it must
 * not be able to run spec code once it has.
 */
UCLASS(Hidden)
class UTestMediaCompletionListener final : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION()
	void HandleCompleted(UAsyncFunctionResult* Result)
	{
		if (Handler)
		{
			Handler(Result);
		}
	}

	TFunction<void(UAsyncFunctionResult*)> Handler;
};

namespace UE::MediaToolset::Tests
{
	/**
	 * Pumps the game thread and the core ticker until Result completes or ten seconds pass.
	 *
	 * Drives FTSTicker::GetCoreTicker() directly, so this must never be called from inside a
	 * ticker delegate: re-entering the ticker it is already executing is not supported. A
	 * completion callback can be reached from a tick, so that rules it out of one.
	 *
	 * Nor from inside a game-thread task: it also calls ProcessThreadUntilIdle, and nested
	 * named-thread processing trips a verify that is fatal in every configuration. It is left
	 * unguarded deliberately, so that a change to how automation is driven fails loudly here
	 * rather than silently skipping the pump these specs depend on.
	 */
	inline bool WaitForCompletion(FAutomationTestBase& Test, UAsyncFunctionResult* Result)
	{
		if (!Test.TestNotNull(TEXT("Async result"), Result))
		{
			return false;
		}
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return Test.TestTrue(TEXT("Async result completed"), Result->bIsComplete);
	}

	/** Authored 256x144 H.264: five seconds at 5 fps, red/green/blue/yellow/white bands. */
	TArray<uint8> GetFiveColorVideo();
	TArray<uint8> GetVideoWithAudio();
	TArray<uint8> GetCorruptVideo();
}
