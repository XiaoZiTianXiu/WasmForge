// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/MutableMeshUVChannelInfo.h"

#include "MuR/Serialisation.h"

namespace UE::Mutable::Private
{
	bool FMutableMeshUVChannelInfo::operator==(const FMutableMeshUVChannelInfo& Other) const
	{
		if (bOverrideDensities != Other.bOverrideDensities)
		{
			return false;
		}

		for (int32 ChannelIndex = 0; ChannelIndex < TEXSTREAM_MAX_NUM_UVCHANNELS; ++ChannelIndex)
		{
			if (Densities[ChannelIndex] != Other.Densities[ChannelIndex])
			{
				return false;
			}
		}

		return true;
	}


	void FMutableMeshUVChannelInfo::Serialise(FOutputArchive& Arch) const
	{
		for (float Density : Densities)
		{
			Arch << Density;
		}

		Arch << bOverrideDensities;
	}


	void FMutableMeshUVChannelInfo::Unserialise(FInputArchive& Arch)
	{
		for (float& Density : Densities)
		{
			Arch >> Density;
		}

		Arch >> bOverrideDensities;
	}


	uint32 GetTypeHash(const FMutableMeshUVChannelInfo& In)
	{
		// Qualified because this namespace declares its own GetTypeHash overloads, and a float argument brings no
		// associated namespace for ADL to fall back on.
		const uint32 DensitiesHash = ::GetArrayHash(In.Densities, TEXSTREAM_MAX_NUM_UVCHANNELS);
		return HashCombineFast(DensitiesHash, In.bOverrideDensities ? 1u : 0u);
	}
}
