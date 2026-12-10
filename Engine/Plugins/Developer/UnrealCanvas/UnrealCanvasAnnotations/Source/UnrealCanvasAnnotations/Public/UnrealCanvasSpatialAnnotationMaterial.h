// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

namespace UnrealCanvasSpatialAnnotation
{
	/** Translucent material of region proxies. Takes a "Color" vector and an "Opacity" scalar. */
	UNREALCANVASANNOTATIONS_API UMaterialInterface* GetProxyBaseMaterial();
}
