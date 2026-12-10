// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FakeConverter.h"

#include "Templates/UnrealTemplate.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ToolsetRegistry
{
	FFakeConverter::FFakeConverter() = default;

	FFakeConverter::~FFakeConverter() = default;

	FString FFakeConverter::GetName() const
	{
		static FString Name(TEXT("FakeConverter"));
		return Name;
	}
}

#endif