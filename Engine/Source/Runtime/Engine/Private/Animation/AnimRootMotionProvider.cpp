// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimRootMotionProvider.h"
#include "Features/IModularFeatures.h"


namespace UE { namespace Anim {

const FName IAnimRootMotionProvider::ModularFeatureName(TEXT("AnimationWarping"));

const FName IAnimRootMotionProvider::AttributeName(TEXT("RootMotionDelta"));

const IAnimRootMotionProvider* IAnimRootMotionProvider::Get()
{
	if (IsAvailable())
	{
		IModularFeatures::FScopedLockModularFeatureList ScopedLockModularFeatureList;
		return &IModularFeatures::Get().GetModularFeature<const IAnimRootMotionProvider>(ModularFeatureName);
	}
	return nullptr;
}

bool IAnimRootMotionProvider::IsAvailable()
{
	IModularFeatures::FScopedLockModularFeatureList ScopedLockModularFeatureList;
	return IModularFeatures::Get().IsModularFeatureAvailable(ModularFeatureName);
}

}}; // namespace UE::Anim