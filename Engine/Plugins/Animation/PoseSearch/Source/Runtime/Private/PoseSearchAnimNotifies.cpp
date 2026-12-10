// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/PoseSearchAnimNotifies.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PoseSearchAnimNotifies)

uint32 UAnimNotifyState_PoseSearchBranchIn::GetBranchInId() const
{
	const uint32 BranchInId = GetTypeHash(GetFullName());
	check(BranchInId != 0);
	return BranchInId;
}
