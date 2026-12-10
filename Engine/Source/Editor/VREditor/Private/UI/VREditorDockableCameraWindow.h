// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UI/VREditorDockableWindow.h"
#include "VREditorDockableCameraWindow.generated.h"

/**
 * A specialized dockable window for camera viewfinders in VR that applies the correct material
 */
UCLASS()
class AVREditorDockableCameraWindow : public AVREditorDockableWindow
{
	GENERATED_BODY()
	
public:

	/** Default constructor */
  AVREditorDockableCameraWindow(const FObjectInitializer& ObjectInitializer);
};

