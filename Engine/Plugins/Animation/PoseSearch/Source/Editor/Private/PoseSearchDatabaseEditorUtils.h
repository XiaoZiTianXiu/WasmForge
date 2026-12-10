// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"

class UPoseSearchDatabase;

namespace UE::PoseSearch
{
	struct FPoseSearchEditorUtils
	{
		static bool IsAssetCompatibleWithDatabase(const UPoseSearchDatabase* InDatabase, const FAssetData & InAssetData);
	};
}
