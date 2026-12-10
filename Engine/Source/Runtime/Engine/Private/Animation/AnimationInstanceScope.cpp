// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Animation/AnimationInstanceScope.h"

namespace UE::Anim
{
IMPLEMENT_NOTIFY_CONTEXT_INTERFACE(FAnimNotifyAssetPlayerInstanceContext)

FAnimNotifyAssetPlayerInstanceContext::FAnimNotifyAssetPlayerInstanceContext(const uint32 InAssetPlayerInstanceID)
	: AssetPlayerInstanceID(InAssetPlayerInstanceID)
{
}
}
