// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTagHandle.h"
#include "AvaTransitionScene.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "AvaTransitionPreviewScene.generated.h"

class ULevelStreaming;
class UWorld;
struct FAvaTransitionPreviewLevelState;

USTRUCT()
struct FAvaTransitionPreviewScene : public FAvaTransitionScene
{
	GENERATED_BODY()

	FAvaTransitionPreviewScene() = default;

	explicit FAvaTransitionPreviewScene(FAvaTransitionPreviewLevelState* InLevelState);

	//~ Begin FAvaTransitionScene
	virtual EAvaTransitionComparisonResult Compare(const FAvaTransitionScene& InOther) const override;
	virtual ULevel* GetLevel() const override;
	virtual void GetOverrideTransitionLayer(FAvaTagHandle& OutTransitionLayer) const override;
	virtual void OnFlagsChanged() override;
	//~ End FAvaTransitionScene

	TOptional<FAvaTagHandle> OverrideTransitionLayer;
};
