// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataStorage/CommonTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CommonTypes)

namespace UE
{
	namespace Editor::DataStorage
	{
		const FName& FValueTag::GetName() const
		{
			return Name;
		}
		
		FValueTag::FValueTag(const FName& InTypeName)
			: Name(InTypeName)
		{}
		
		uint32 GetTypeHash(const FValueTag& InName)
		{
			return GetTypeHash(InName.Name);
		}

		uint32 GetTypeHash(const FDynamicColumnDescription& Descriptor)
		{
			return HashCombineFast(PointerHash(Descriptor.TemplateType), GetTypeHash(Descriptor.Identifier));
		}
	}
}
