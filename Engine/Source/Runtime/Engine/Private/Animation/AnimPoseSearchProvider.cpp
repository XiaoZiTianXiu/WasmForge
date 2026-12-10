// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimPoseSearchProvider.h"
#include "Features/IModularFeatures.h"

namespace UE::Anim
{

FName IPoseSearchProvider::GetModularFeatureName()
{
	static FName FeatureName = FName("AnimPoseSearch");
	return FeatureName;
}
	
IPoseSearchProvider* IPoseSearchProvider::Get()
{
	IModularFeatures::FScopedLockModularFeatureList ScopedLockModularFeatureList;

	if (IModularFeatures::Get().IsModularFeatureAvailable(GetModularFeatureName()))
	{
		return &IModularFeatures::Get().GetModularFeature<IPoseSearchProvider>(GetModularFeatureName());
	}

	return nullptr;
}

bool IPoseSearchProvider::IsAvailable()
{
	IModularFeatures::FScopedLockModularFeatureList ScopedLockModularFeatureList;
	return IModularFeatures::Get().IsModularFeatureAvailable(GetModularFeatureName());
}

} // namespace UE::Anim