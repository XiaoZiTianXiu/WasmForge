// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/Transactor.h"
#endif

#include "AsyncFunctionResult/AsyncFunctionResultString.h"

#include "ObjectFunctionToolCallTest.generated.h"

class UTransactor;

UCLASS(BlueprintType)
class UToolCallFakeClass : public UObject
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY(EditAnywhere, Category="Main")
	float Float = 0.0f;
	
	UFUNCTION(BlueprintCallable, Category="Main") 
	float TestFuncWithRequiredParam(const float InFloat) const 
	{
		return 100.0f + Float + InFloat; 
	}
	
	UFUNCTION(BlueprintCallable, Category="Main")
	float TestFuncWithOptionalParam(const float InFloat = 3.0f) const
	{
		return 100.0f + Float + InFloat;
	}

	// Counts how often the function below ran, so a test can see that a rejected argument never reached it.
	static inline int32 IntParamCallCount = 0;

	UFUNCTION(BlueprintCallable, Category="Main")
	int32 TestFuncWithIntParam(const int32 InInt) const
	{
		++IntParamCallCount;
		return InInt;
	}

	UFUNCTION(BlueprintCallable, Category="Main")
	bool TestFuncWithTOptionalParam(TOptional<FVector> InOpt) const
	{
		return InOpt.IsSet();
	}

	// What GEditor->Trans was while the tool below ran, so a test can see whether the dispatch
	// bracketed the invocation with the call's capture buffer installed.
	static inline TWeakObjectPtr<UTransactor> BufferSeenDuringInvoke;

	UFUNCTION(BlueprintCallable, Category="Main")
	static float TestFuncRecordingTheEditorsBuffer()
	{
#if WITH_EDITOR
		BufferSeenDuringInvoke = GEditor ? GEditor->Trans.Get() : nullptr;
#endif
		return 0.0f;
	}

	// Returns a result that is never completed here, so a test can inspect what the dispatch path
	// did to it while the "tool" is still notionally running. Weak so the fixture never roots a
	// UObject past a test; the future handler holds the strong reference for the call's duration.
	static inline TWeakObjectPtr<UAsyncFunctionResultString> LastPendingAsyncResult;

	UFUNCTION(BlueprintCallable, Category="Main")
	static UAsyncFunctionResultString* TestFuncReturningPendingAsyncResult()
	{
		UAsyncFunctionResultString* Result = NewObject<UAsyncFunctionResultString>();
		LastPendingAsyncResult = Result;
		return Result;
	}
};
