// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutomationTestToolset.h"
#include "Engine/Engine.h"
#include "UObject/Object.h"

#include "AutomationTestToolsetTestBridge.generated.h"

UCLASS()
class UAutomationTestToolsetTestBridge : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void ChainDiscovery(UAsyncFunctionResult* CompletedResult)
	{
		check(CompletedResult);
		check(Toolset);
		ChainedDiscoveryResult = Toolset->DiscoverTests(true);
	}

	UFUNCTION()
	void ChainTestRun(UAsyncFunctionResult* CompletedResult)
	{
		check(CompletedResult);
		check(Toolset);
		ChainedRunResult = NewObject<UToolCallAsyncResultAutomationTestRun>();
		Toolset->SetPendingRunResult(ChainedRunResult, { TEXT("Chained.Test") });
	}

	void CompleteDiscovery()
	{
		check(Toolset);
		Toolset->CompleteDiscovery(true);
	}

	UToolCallAsyncResultAutomationTestRun* SetPendingTestRun()
	{
		check(Toolset);
		UToolCallAsyncResultAutomationTestRun* Result = NewObject<UToolCallAsyncResultAutomationTestRun>();
		Toolset->SetPendingRunResult(Result, { TEXT("Initial.Test") });
		return Result;
	}

	bool IsChainedRunStatePending() const
	{
		check(Toolset);
		return Toolset->PendingRunResult.Get() == ChainedRunResult.Get() && Toolset->RunningTestNames.Contains(TEXT("Chained.Test"));
	}

	void CompleteTestRun()
	{
		check(Toolset);
		Toolset->CompleteTestRun();
	}

	// What a Live Coding reload does to the subsystem: copy its reflected state onto an object of
	// the new class, then announce the replacement.
	static void Reinstance(UAutomationTestToolset* Superseded, UAutomationTestToolset* Replacement)
	{
		check(Superseded);
		check(Replacement);
		UEngine::CopyPropertiesForUnrelatedObjects(Superseded, Replacement);
		TMap<UObject*, UObject*> OldToNewInstanceMap;
		OldToNewInstanceMap.Add(Superseded, Replacement);
		UAutomationTestToolset::HandleObjectsReinstanced(OldToNewInstanceMap);
	}

	static void Unbind(UAutomationTestToolset* InToolset)
	{
		check(InToolset);
		InToolset->UnbindFromAutomationController();
	}

	UPROPERTY()
	TObjectPtr<UAutomationTestToolset> Toolset;

	UPROPERTY()
	TObjectPtr<UAsyncFunctionResultBool> ChainedDiscoveryResult;

	UPROPERTY()
	TObjectPtr<UToolCallAsyncResultAutomationTestRun> ChainedRunResult;
};
