// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Chaos/ParticleHandleFwd.h"
#include "Containers/Array.h"

namespace Chaos
{
	class FConstraintHandle;
}

namespace Chaos
{
	namespace Serialization::Private
	{
		/** Lightweight unversioned ustruct serializer */
		UE_INTERNAL CHAOS_API void FastStructSerialize(UScriptStruct* Struct, void* SourceData, FArchive& Ar, void* Defaults = nullptr);

		/** Lightweight unversioned ustruct serializer */
		template<typename StructType>
		UE_INTERNAL void FastStructSerialize(FArchive& Ar, StructType* Data)
		{
			StructType DefaultStruct = StructType();
			FastStructSerialize(StructType::StaticStruct(), reinterpret_cast<void*>(Data), Ar, &DefaultStruct);
		}
	}
}
