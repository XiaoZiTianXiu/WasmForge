// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/NameTypes.h"

namespace UE::ToolsetRegistry
{
	inline constexpr const TCHAR* SeedPackageName = TEXT("/ToolsetRegistry/ToolsetManifestSeed");
	inline constexpr const TCHAR* GeneratedManifestName = TEXT("ToolsetManifest");

	inline FString GetCookedManifestObjectPath(FName ModuleName)
	{
		return FString::Printf(TEXT("%s/_Generated_/%s.%s"),
			SeedPackageName, *ModuleName.ToString(), GeneratedManifestName);
	}
}
