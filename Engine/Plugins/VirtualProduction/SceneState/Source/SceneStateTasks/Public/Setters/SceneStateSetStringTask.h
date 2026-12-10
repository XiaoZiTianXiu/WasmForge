// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStatePropertyReference.h"
#include "Tasks/SceneStateTask.h"
#include "Tasks/SceneStateTaskInstance.h"
#include "SceneStateSetStringTask.generated.h"

USTRUCT()
struct FSceneStateSetStringTaskInstance : public FSceneStateTaskInstance
{
	GENERATED_BODY()

	/** Target string property to set */
	UPROPERTY(EditAnywhere, Category="Setter", meta=(RefType="String"))
	FSceneStatePropertyReference Target;

	/** The string value to set. */
	UPROPERTY(EditAnywhere, Category="Setter")
	FString Value;
};

/** Sets a string value to the bound property reference */
USTRUCT(DisplayName="Set String", Category="Setter", meta=(CoreTask))
struct FSceneStateSetStringTask : public FSceneStateTask
{
	GENERATED_BODY()

	using FInstanceDataType = FSceneStateSetStringTaskInstance;

protected:
	//~ Begin FSceneStateTask
#if WITH_EDITOR
	virtual const UScriptStruct* OnGetTaskInstanceType() const override;
#endif
	virtual void OnStart(const FSceneStateExecutionContext& InContext, FStructView InTaskInstance) const override;
	//~ End FSceneStateTask
};
