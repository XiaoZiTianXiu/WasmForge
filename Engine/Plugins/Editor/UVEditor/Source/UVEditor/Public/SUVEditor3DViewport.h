// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "SAssetEditorViewport.h"

#define UE_API UVEDITOR_API

/**
 * Viewport used for live preview in UV editor. Has a custom toolbar overlay at the top.
 */
class SUVEditor3DViewport : public SAssetEditorViewport 
{
public:

	// SAssetEditorViewport
	UE_API virtual void BindCommands() override;
	UE_API virtual TSharedPtr<SWidget> BuildViewportToolbar() override;

};

#undef UE_API
