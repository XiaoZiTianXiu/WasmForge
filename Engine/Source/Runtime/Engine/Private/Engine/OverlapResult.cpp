// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/OverlapResult.h"

#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OverlapResult)

int32 FOverlapResult::GetItemIndexInternal() const
{
	return ItemIndex;
}

int32 FOverlapResult::GetItemIndex() const
{
	if (const IPhysicsBodyInstanceOwner* BodyInstanceOwner = IPhysicsBodyInstanceOwner::GetPhysicsBodyInstanceOwnerFromOverlapResult(*this))
	{
		return BodyInstanceOwner->IsMultiBodyOverlap() ? ItemIndex : INDEX_NONE;
	}
	return INDEX_NONE;
}

void FOverlapResult::SetItemIndex(const int32 InItemIndex)
{
	ItemIndex = InItemIndex;
}
