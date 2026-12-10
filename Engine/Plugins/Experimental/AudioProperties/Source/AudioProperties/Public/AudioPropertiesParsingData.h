// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "UObject/NameTypes.h"

class UClass;
struct FAudioPropertiesSheet;

namespace UE
{
	namespace AudioGameplay
	{
		using FAudioPropertiesBindings = TMap<FName, FName>;

		struct FAudioPropertiesParsingData
		{
			const FAudioPropertiesSheet* SourcePropertySheet = nullptr;
			UClass* TargetClass = nullptr;
			FAudioPropertiesBindings SourceToTargetPropertyBindings;
			bool bCreateNewObjects = false;
			TArray<FAudioPropertiesParsingData> InstancedObjectsParsingData;
		};
	}
}

