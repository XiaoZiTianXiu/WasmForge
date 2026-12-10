// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tasks/SceneStateTaskDesc.h"
#include "SceneStateBlueprintableTaskDesc.generated.h"

/** Task Desc for FSceneStateBlueprintableTaskWrapper */
USTRUCT()
struct FSceneStateBlueprintableTaskDesc : public FSceneStateTaskDesc
{
	GENERATED_BODY()

	FSceneStateBlueprintableTaskDesc();

protected:
	//~ Begin FSceneStateTaskDesc
	virtual bool OnGetDisplayName(const FSceneStateTaskDescContext& InContext, FText& OutDisplayName) const override;
	virtual bool OnGetTooltip(const FSceneStateTaskDescContext& InContext, FText& OutDescription) const override;
	virtual bool OnGetJumpTarget(const FSceneStateTaskDescContext& InContext, UObject*& OutJumpTarget) const override;
	//~ End FSceneStateTaskDesc
};
