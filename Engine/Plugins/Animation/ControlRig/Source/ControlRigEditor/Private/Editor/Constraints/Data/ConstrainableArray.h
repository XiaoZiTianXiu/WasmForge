// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Constrainable.h"
#include "ConstrainableArray.generated.h"

/**
 * FControlRig_ConstrainableArray wraps a list of FControlRig_Constrainable (the children of a constraint).
 *
 * It exists as a distinct struct so it can be edited through its own detail customization
 * (FConstrainableArrayDetailsCustomization) rather than the default array layout.
 */
USTRUCT()
struct FControlRig_ConstrainableArray
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FControlRig_Constrainable> Constrainables;
	
	int32 Num() const { return Constrainables.Num(); }
};
