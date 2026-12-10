// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "SLevelViewport.h"
#include "LevelEditorMenuContext.h"

#include "LevelViewportContext.generated.h"


#define UE_API LEVELEDITOR_API

PRAGMA_DISABLE_DEPRECATION_WARNINGS
// Customizes ULevelViewportToolBarContext for backwards compatability
// TODO: Remove this once the old toolbars are deprecated.
UCLASS(MinimalAPI)
class ULegacyLevelViewportToolbarContext : public ULevelViewportToolBarContext
{
	GENERATED_BODY()
	
public:
	TWeakPtr<SLevelViewport> LevelViewport;
	
	UE_API virtual FLevelEditorViewportClient* GetLevelViewportClient() const override;
};
PRAGMA_ENABLE_DEPRECATION_WARNINGS

#undef UE_API
