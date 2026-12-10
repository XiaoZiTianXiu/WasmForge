// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tasks/SceneStateTaskDesc.h"
#include "SceneStateMachineTaskDesc.generated.h"

/** Task Desc for FSceneStateMachineTask */
USTRUCT()
struct FSceneStateMachineTaskDesc : public FSceneStateTaskDesc
{
	GENERATED_BODY()

	FSceneStateMachineTaskDesc();

protected:
	//~ Begin FSceneStateTaskDesc
	virtual bool OnGetJumpTarget(const FSceneStateTaskDescContext& InContext, UObject*& OutJumpTarget) const override;
	virtual void OnStructIdsChanged(const FSceneStateTaskDescMutableContext& InContext, const UE::SceneState::FStructIdChange& InChange) const override;
	//~ End FSceneStateTaskDesc
};
