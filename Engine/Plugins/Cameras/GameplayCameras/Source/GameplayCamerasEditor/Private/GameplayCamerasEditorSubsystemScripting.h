// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class UBaseCameraObject;
class UCameraObjectInterfaceParameterBase;
class UObject;

// Helpers shared by the UGameplayCamerasEditorSubsystem implementation files.
namespace UE::Cameras::Private
{
	/** Reports a script error to the calling script. Callers must return immediately afterwards: this does not unwind. */
	void RaiseScriptingError(const FString& Message);

	/** Whether scripts may read, or write, the asset that owns this object in this editor; raises when they may not. */
	bool CheckScriptAccess(const UObject& Object, bool bForWriting);

	/** The interface parameter of a camera rig or camera shake with this name, skipping entries whose class failed to load. */
	UCameraObjectInterfaceParameterBase* FindInterfaceParameter(const UBaseCameraObject& CameraObject, const FString& Name);
}
