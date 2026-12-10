// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "WorkspaceViewportSceneDescription.generated.h"

#define UE_API WORKSPACEEDITOR_API

UCLASS(MinimalAPI)
class UWorkspaceViewportSceneDescription : public UObject
{
	GENERATED_BODY()

public:
	UE_API FSimpleMulticastDelegate& GetOnConfigChanged();

protected:
	UE_API void BroadcastOnConfigChanged();

private:
	FSimpleMulticastDelegate OnConfigChanged;
};

#undef UE_API
