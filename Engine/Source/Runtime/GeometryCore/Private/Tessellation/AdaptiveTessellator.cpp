// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tessellation/AdaptiveTessellator.h"

#include "HAL/IConsoleManager.h"

namespace UE
{
namespace Geometry
{

bool GAdaptiveTessellationParallelSort = true;

static FAutoConsoleVariableRef CVarAdaptiveTessellationParallelSort(
	TEXT("r.Geometry.AdaptiveTessellation.ParallelSort"),
	GAdaptiveTessellationParallelSort,
	TEXT("If true (default), the per-vertex position-hash array in TAdaptiveTessellator is sorted with Algo::ParallelDeterministicSort. ")
	TEXT("If false, falls back to a serial Algo::Sort."),
	ECVF_Default);

}
}
