// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Core.h"
#include "Containers/UnrealString.h"

class FString;

namespace Chaos
{
	CHAOSCORE_API FString ToString(const FRotation3& V);
	CHAOSCORE_API FString ToString(const FRotation3f& V);
	CHAOSCORE_API FString ToString(const FVec3& V);
	CHAOSCORE_API FString ToString(const FVec3f& V);
	CHAOSCORE_API FString ToString(const TBitArray<>& BitArray);
}