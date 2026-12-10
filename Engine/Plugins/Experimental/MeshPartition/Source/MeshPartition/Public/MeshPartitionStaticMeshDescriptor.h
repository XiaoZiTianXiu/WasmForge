// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

namespace UE::MeshPartition
{
	struct FStaticMeshDescriptor
	{
		FName CollisionProfileName = NAME_None;
		
		bool bCanEverAffectNavigation = true;
		
		FBox2f UVRegion = FBox2f(FVector2f::Zero(), FVector2f::One());
	};
}
