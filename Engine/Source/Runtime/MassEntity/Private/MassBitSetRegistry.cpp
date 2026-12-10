// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassBitSetRegistry.h"

namespace UE::Mass
{
	template<>
	FFragmentBitRegistry::TBitTypeRegistry()
		: StructTracker(FMassFragment::StaticStruct()
			, [](const UStruct* Struct)
				{
					return UE::Mass::IsA<FMassFragment>(Struct);
				})
	{
	}

	template<>
	FTagBitRegistry::TBitTypeRegistry()
		: StructTracker(FMassTag::StaticStruct()
			, [](const UStruct* Struct)
				{
					return UE::Mass::IsA<FMassTag>(Struct);
				})
	{
	}
} // namespace UE::Mass
