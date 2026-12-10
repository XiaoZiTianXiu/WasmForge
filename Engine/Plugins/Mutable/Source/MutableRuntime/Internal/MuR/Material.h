// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuR/ResourceID.h"
#include "MuR/Types.h"
#include "MuR/Operations.h"
#include "MuR/SystemTypes.h"
#include "MuR/TVariant.h"

#include "UObject/StrongObjectPtr.h"
#include "Materials/MaterialInterface.h"
#include "MuR/PassthroughObject.h"
#include "Templates/TypeHash.h"

#define UE_API MUTABLERUNTIME_API

namespace UE::Mutable::Private
{
	class FImage;

	struct FParameterKey
	{
		FName ParameterName;
		int8 LayerIndex = -1;

		inline void Serialise(FOutputArchive& arch) const;
		inline void Unserialise(FInputArchive& arch);

		bool operator==(const FParameterKey& Other) const = default;
	};


	inline uint32 GetTypeHash(const FParameterKey& Key)
	{
		uint32 GuidHash = ::GetTypeHash(Key.LayerIndex);
		GuidHash = HashCombineFast(GuidHash, GetTypeHash(Key.ParameterName));

		return GuidHash;
	}

    /** Material type resource */
	class FMaterial : public FResource
	{
	public:

		//-----------------------------------------------------------------------------------------
		// Life cycle
		//-----------------------------------------------------------------------------------------

		//! Serialisation
		static UE_API void Serialise(const FMaterial* MaterialPtr, FOutputArchive& Arch);
		static UE_API TManagedPtr<FMaterial> StaticUnserialise(FInputArchive& Arch);

        //! Clone this material
		UE_API TManagedPtr<FMaterial> Clone() const;

		// Resource interface
		virtual int32 GetDataSize() const override { return 0; };

		//-----------------------------------------------------------------------------------------
		// Own interface
		//-----------------------------------------------------------------------------------------
		UE_API bool operator==(const FMaterial& Other) const;
		UE_API void Serialise(FOutputArchive&) const;
		UE_API void Unserialise(FInputArchive&);

		/** Id of the passthrough material. This is the identity of the material at compile time. */
		PASSTHROUGH_ID PassthroughId = PASSTHROUGH_ID_INVALID;

		/** Future to the passthrough material, only requested at run-time. */
		UE::Tasks::TTask<TStrongObjectPtr<UMaterialInterface>> PassthroughObject;

		struct FImageParameterData 
		{
			TVariant<FCacheAddress, TManagedPtr<const FImage>> ImageParameter;
			int32 ImagePropertyIndex;

			inline void Serialise(FOutputArchive& arch) const;
			inline void Unserialise(FInputArchive& arch);

			bool operator==(const FImageParameterData& Other) const = default;
		};

		TMap<FParameterKey, FImageParameterData> ImageParameters;
		TMap<FParameterKey, FVector4f> ColorParameters;
		TMap<FParameterKey, float> ScalarParameters;
	};
}

#undef UE_API
