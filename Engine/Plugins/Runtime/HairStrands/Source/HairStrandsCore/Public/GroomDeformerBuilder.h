// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UGroomAsset;
class USkeletalMesh;

struct FGroomDeformerBuilder
{
	// Create skeletal mesh bones+physics asset from groom asset guides
	static HAIRSTRANDSCORE_API USkeletalMesh* CreateSkeletalMesh(UGroomAsset* GroomAsset);
};
