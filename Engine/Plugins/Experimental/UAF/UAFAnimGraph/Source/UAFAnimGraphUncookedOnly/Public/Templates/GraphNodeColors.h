// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"

#define UE_API UAFANIMGRAPHUNCOOKEDONLY_API

namespace UE::UAF::UncookedOnly
{

struct FGraphNodeColors
{
	static UE_API FLinearColor Blends;
	static UE_API FLinearColor Controls;
	static UE_API FLinearColor SubGraphs;
	static UE_API FLinearColor Generators;
};

}

#undef UE_API