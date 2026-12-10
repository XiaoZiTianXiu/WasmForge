// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Map.h"

#include <string>

namespace ChaosFlesh
{
#if WITH_EDITOR
	bool CHAOSFLESHENGINE_API ReadGEO(const std::string& filename, TMap<FString, int32>& IntVars, TMap<FString, TArray<int32>>& IntVectorVars, TMap<FString, TArray<float>>& FloatVectorVars, TMap<FString, TPair<TArray<std::string>, TArray<int32>>>& IndexedStringVars, std::ostream* errorStream=nullptr);
#endif // WITH_EDITOR
} // namespace ChaosFlesh
