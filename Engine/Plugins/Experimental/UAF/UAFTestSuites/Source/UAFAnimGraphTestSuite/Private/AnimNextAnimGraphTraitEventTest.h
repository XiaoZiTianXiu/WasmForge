// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TraitCore/TraitUID.h"
#include "TraitCore/TraitEvent.h"

struct FTraitAnimGraphTest_EventA : public FAnimNextTraitEvent
{
	DECLARE_ANIM_TRAIT_EVENT(FTraitAnimGraphTest_EventA, FAnimNextTraitEvent)

	bool bTestFlag = false;

	TArray<UE::UAF::FTraitUID> VisitedTraits;
};

struct FTraitAnimGraphTest_EventB : public FAnimNextTraitEvent
{
	DECLARE_ANIM_TRAIT_EVENT(FTraitAnimGraphTest_EventB, FAnimNextTraitEvent)

	bool bTestFlag0 = false;
	bool bTestFlag1 = false;

	TArray<UE::UAF::FTraitUID> VisitedTraits;

	FAnimNextTraitEventPtr ChildEvent;
};
