// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassEntityTypes.h"
#include "Mass/EntityHandle.h"
#include "MassEntityLinkFragments.generated.h"

/**
 * Add this to an entity to link it to another entity.
 * Groups entities that access the same LinkedEntityHandle indirectly for better cache behavior.
 * Use this to minimize random access when many entities access the same shared data.
 */
USTRUCT()
struct FMassEntityLinkFragment : public FMassConstSharedFragment
{
	UPROPERTY()
	FMassEntityHandle LinkedEntityHandle;

	GENERATED_BODY()
};
