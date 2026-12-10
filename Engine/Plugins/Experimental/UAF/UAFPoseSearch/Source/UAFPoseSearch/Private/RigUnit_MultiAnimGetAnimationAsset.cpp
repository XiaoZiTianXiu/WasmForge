// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_MultiAnimGetAnimationAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_MultiAnimGetAnimationAsset)

FRigUnit_MultiAnimGetAnimationAsset_Execute()
{
	if (MultiAnimAsset)
	{
		Result = MultiAnimAsset->GetAnimationAsset(Role);
	}
}
