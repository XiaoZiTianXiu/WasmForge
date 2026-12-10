// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AndroidCameraRuntimeSettings.h"

//////////////////////////////////////////////////////////////////////////
// UAndroidCameraRuntimeSettings

UAndroidCameraRuntimeSettings::UAndroidCameraRuntimeSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, bEnablePermission(true)
	, bRequiresAnyCamera(false)
	, bRequiresBackFacingCamera(false)
	, bRequiresFrontFacingCamera(false)
{
}
