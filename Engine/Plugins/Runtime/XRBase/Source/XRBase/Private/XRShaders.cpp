// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRShaders.h"

IMPLEMENT_SHADER_TYPE(, FXRCubemapPS, TEXT("/Engine/Private/XRShaders.usf"), TEXT("MainForCubemap"), SF_Pixel);
