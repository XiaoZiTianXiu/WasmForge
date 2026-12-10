// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/CustomizableObjectInstanceDescriptor.h"
#include "UObject/Object.h"

#include "DescriptorWrapper.generated.h"


/** Immutable copy of an instance descriptor. Shared by an update, the instance once the update has been committed, and the
 * Mutable runtime, which can keep reading it after the update has finished (e.g. texture and mesh streaming).
 *
 * It is a UObject so that the UObjects referenced by the descriptor stay reachable for as long as anyone holds it. */
UCLASS(MinimalAPI, Transient)
class UDescriptorWrapper : public UObject
{
	GENERATED_BODY()

public:
	/** Must not be modified once the wrapper is shared. */
	UPROPERTY()
	FCustomizableObjectInstanceDescriptor Descriptor;
};
