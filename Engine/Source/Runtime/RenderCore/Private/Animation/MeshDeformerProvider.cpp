// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/MeshDeformerProvider.h"
#include "Features/IModularFeatures.h"

const FName IMeshDeformerProvider::ModularFeatureName(TEXT("MeshDeformer"));

IMeshDeformerProvider* IMeshDeformerProvider::Get()
{
	if (IsAvailable())
	{
		return &IModularFeatures::Get().GetModularFeature<IMeshDeformerProvider>(ModularFeatureName);
	}
	return nullptr;
}

bool IMeshDeformerProvider::IsAvailable()
{
	return IModularFeatures::Get().IsModularFeatureAvailable(ModularFeatureName);
}
