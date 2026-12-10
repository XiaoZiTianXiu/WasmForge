// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphInterfaces/AnimNextNativeDataInterface_BlendSpacePlayer.h"
#include "Animation/BlendSpace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextNativeDataInterface_BlendSpacePlayer)

void FAnimNextNativeDataInterface_BlendSpacePlayer::BindToFactoryObject(const FBindToFactoryObjectContext& InContext)
{
	BlendSpace = CastChecked<UBlendSpace>(InContext.FactoryObject);
}
