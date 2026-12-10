// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/MultilayerProjector.h"

#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectInstanceDescriptor.h"
#include "MuCO/CustomizableObjectInstancePrivate.h"
#include "MuCO/CustomizableObjectPrivate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MultilayerProjector)


void FMultilayerProjectorLayer::Read(const FCustomizableObjectInstanceDescriptor& Descriptor, const FString& ParamName, const int32 LayerIndex)
{
	LogDeprecatedRangeFunction(TEXT("FMultilayerProjectorLayer::Read"));
}


void FMultilayerProjectorLayer::Write(FCustomizableObjectInstanceDescriptor& Descriptor, const FString& ParamName, int32 LayerIndex) const
{
	LogDeprecatedRangeFunction(TEXT("FMultilayerProjectorLayer::Write"));
}


uint32 GetTypeHash(const FMultilayerProjectorLayer& Key)
{
	uint32 Hash = GetTypeHash(Key.Position);

	Hash = HashCombine(Hash, GetTypeHash(Key.Direction));
	Hash = HashCombine(Hash, GetTypeHash(Key.Up));
	Hash = HashCombine(Hash, GetTypeHash(Key.Scale));
	Hash = HashCombine(Hash, GetTypeHash(Key.Angle));
	Hash = HashCombine(Hash, GetTypeHash(Key.Image));
	Hash = HashCombine(Hash, GetTypeHash(Key.Opacity));

	return Hash;
}

