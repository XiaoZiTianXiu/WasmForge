// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "CoreMinimal.h"

#include "RigidPhysics/RigidFwd.h"

#if UE_RIGIDPHYSICS_API_ENABLED
#include "RigidPhysics/RigidBody.h"
#endif

#include "RigidAssetUserData.generated.h"


UCLASS(meta=(Experimental), MinimalAPI, NotBlueprintable, HideCategories = (Object))
class URigidAssetUserData : public UAssetUserData
{
	GENERATED_BODY()

#if UE_RIGIDPHYSICS_API_ENABLED
public:
	TArray<UE::Physics::FRigidBodyHandle> Bodies;
#endif

};