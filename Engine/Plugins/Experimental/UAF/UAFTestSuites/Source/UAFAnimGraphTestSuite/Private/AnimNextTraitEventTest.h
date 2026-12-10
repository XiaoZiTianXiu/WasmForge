// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TraitCore/TraitUID.h"
#include "TraitCore/TraitEvent.h"

struct FTraitCoreTest_EventA : public FAnimNextTraitEvent
{
	DECLARE_ANIM_TRAIT_EVENT(FTraitCoreTest_EventA, FAnimNextTraitEvent)

	bool bAlwaysForwardToBase = true;

	TArray<UE::UAF::FTraitUID> VisitedTraits;
};

struct FTraitCoreTest_EventB : public FAnimNextTraitEvent
{
	DECLARE_ANIM_TRAIT_EVENT(FTraitCoreTest_EventB, FAnimNextTraitEvent)

	TArray<UE::UAF::FTraitUID> VisitedTraits;
};
