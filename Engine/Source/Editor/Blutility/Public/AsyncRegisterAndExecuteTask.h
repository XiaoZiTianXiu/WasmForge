// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EditorUtilityTask.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "AsyncRegisterAndExecuteTask.generated.h"

class UObject;
struct FFrame;

UCLASS(MinimalAPI)
class UAsyncRegisterAndExecuteTask : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UAsyncRegisterAndExecuteTask();

	UFUNCTION(BlueprintCallable, meta=( BlueprintInternalUseOnly="true" ))
	static UAsyncRegisterAndExecuteTask* RegisterAndExecuteTask(UEditorUtilityTask* Task, UEditorUtilityTask* OptionalParentTask = nullptr);

public:

	UPROPERTY(BlueprintAssignable)
	FOnEditorUtilityTaskDynamicDelegate OnFinished;

public:

	void Start(UEditorUtilityTask* Task, UEditorUtilityTask* OptionalParentTask);

private:

	void HandleFinished(UEditorUtilityTask* Task);
};
