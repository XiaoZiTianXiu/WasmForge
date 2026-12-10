// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VREditorWidgetComponent.h"
#include "VREditorCameraWidgetComponent.generated.h"

/**
 * A specialized WidgetComponent that color-corrects cameras previews (viewfinders) in VR
 */
UCLASS(hidedropdown)
class UVREditorCameraWidgetComponent : public UVREditorWidgetComponent
{
	GENERATED_BODY()

public:	
	UVREditorCameraWidgetComponent();
	
};
