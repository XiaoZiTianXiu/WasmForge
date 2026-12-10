// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/DescriptorHash.h"

#include "MuCO/CustomizableObject.h"
#include "MuCO/MutablePrimitiveTypeUtils.h"
#include "MuR/PrimitiveExpr.h"
#include "MuR/Types.h"
#include "UObject/ObjectKey.h"


namespace
{
	template<typename WrapperType>
	uint32 HashDescriptorParameters(const TMap<FString, WrapperType>& Parameters)
	{
		using ValueType = typename WrapperType::ValueType;

		uint32 Hash = 0;

		for (const TPair<FString, WrapperType>& Parameter : Parameters)
		{
			uint32 ParameterHash = GetTypeHash(Parameter.Key);

			const ValueType& Value = Parameter.Value.Value;
			if constexpr (std::is_same_v<ValueType, FInstancedStruct>)
			{
				ParameterHash = HashCombine(ParameterHash, UE::Mutable::Private::GetTypeHash(Value));
			}
			else if constexpr (std::is_same_v<ValueType, TInstancedStruct<FCustomizableObjectPrimitive>>)
			{
				ParameterHash = HashCombine(ParameterHash, UE::Mutable::Private::ComputeHash(PrimitiveUtils::MakePrimitiveExpr(Value)));
			}
			else if constexpr (std::is_same_v<ValueType, TSubclassOf<UAnimInstance>>)
			{
				ParameterHash = HashCombine(ParameterHash, GetTypeHash(GetPathNameSafe(Value.Get())));
			}
			else
			{
				ParameterHash = HashCombine(ParameterHash, GetTypeHash(Value));
			}

			// Combined order independently since the TMap iteration order depends on the order in which parameters were set.
			Hash ^= ParameterHash;
		}

		return Hash;
	}
}


FDescriptorHash::FDescriptorHash(const FCustomizableObjectInstanceDescriptor& Descriptor)
{
	// The descriptor only stores the values set by the user, which can be identical for different Customizable Objects.
	Hash = HashCombine(Hash, GetTypeHash(FObjectKey(Descriptor.CustomizableObject)));

	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.BoolParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.IntParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.FloatParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.TextureParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.SkeletalMeshParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.AnimClassParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.VectorParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.ProjectorParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.TransformParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.ExternalTypeParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.MaterialParameterValues));
	Hash = HashCombine(Hash, HashDescriptorParameters(Descriptor.PrimitiveParameterValues));

	Hash = HashCombine(Hash, GetTypeHash(Descriptor.State.Get(FString())));
	Hash = HashCombine(Hash, GetTypeHash(Descriptor.GetBuildParameterRelevancy()));
}


FString FDescriptorHash::ToString() const
{
	return FString::Printf(TEXT("(Hash=%u,"), Hash);
}
