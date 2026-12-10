// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Interface.h"
#include "DestructibleInterface.generated.h"

UINTERFACE(MinimalAPI)
class UDestructibleInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IDestructibleInterface
{
	GENERATED_IINTERFACE_BODY()
public:
	// Take damage
	virtual void ApplyDamage(float DamageAmount, const FVector& HitLocation, const FVector& ImpulseDir, float ImpulseStrength) = 0;

	// Take radius damage
	virtual void ApplyRadiusDamage(float BaseDamage, const FVector& HurtOrigin, float DamageRadius, float ImpulseStrength, bool bFullDamage) = 0;
};
