// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Attribute.h"

#include "WorkspaceViewportMenuContext.generated.h"

class UWorkspaceViewportSceneDescription;

UCLASS()
class UWorkspaceViewportMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TAttribute<bool> bIsPinned;
	TAttribute<FSoftObjectPath> PreviewAssetPath;
	FSimpleDelegate OnPinnedClicked;

	UPROPERTY()
	TObjectPtr<UWorkspaceViewportSceneDescription> SceneDescription;
};