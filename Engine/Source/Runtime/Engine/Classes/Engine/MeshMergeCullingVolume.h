// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Volume.h"
#include "MeshMergeCullingVolume.generated.h"

/** A volume that can be added a level in order to remove triangles from source meshes before generating HLOD or merged meshes */
UCLASS(Experimental, MinimalAPI)
class AMeshMergeCullingVolume : public AVolume
{
	GENERATED_UCLASS_BODY()

public:

};
