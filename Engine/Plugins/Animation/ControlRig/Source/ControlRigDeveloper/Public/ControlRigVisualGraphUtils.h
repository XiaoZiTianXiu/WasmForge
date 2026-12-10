// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "VisualGraphUtils.h"
#include "Rigs/RigHierarchy.h"

#define UE_API CONTROLRIGDEVELOPER_API

struct FControlRigVisualGraphUtils
{
	static UE_API FString DumpRigHierarchyToDotGraph(URigHierarchy* InHierarchy, const FName& InEventName = NAME_None);
};

#undef UE_API
