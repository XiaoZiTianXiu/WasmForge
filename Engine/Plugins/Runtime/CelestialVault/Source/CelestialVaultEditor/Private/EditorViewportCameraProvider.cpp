// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "EditorViewportCameraProvider.h"

#include "Editor.h"
#include "Subsystems/UnrealEditorSubsystem.h"

bool FEditorViewportCameraProvider::GetCamera(FVector& OutLocation, FRotator& OutRotation) const
{
	if (!GEditor) return false;

	// If we're playing (PIE), fallback to runtime behavior
	if (GEditor->GetPIEWorldContext())
	{
		static FRuntimeCameraProvider DefaultProvider;
		
		return DefaultProvider.GetCamera(OutLocation, OutRotation);
	}

	if (UUnrealEditorSubsystem* EditorSubsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>())
	{
		return EditorSubsystem->GetLevelViewportCameraInfo(OutLocation, OutRotation);
	}
	return false;
}