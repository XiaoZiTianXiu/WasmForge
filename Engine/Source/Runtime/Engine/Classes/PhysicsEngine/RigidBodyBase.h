// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//=============================================================================
// RigidBodyBase: The base class of all rigid bodies.
//=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Actor.h"
#include "RigidBodyBase.generated.h"

UCLASS(ClassGroup=Physics, abstract,MinimalAPI)
class ARigidBodyBase : public AActor
{
	GENERATED_UCLASS_BODY()

};

