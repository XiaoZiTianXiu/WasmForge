// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Volume/InterchangeVolumeDefinitions.h"

namespace UE::Interchange
{
	// Contains everything we need to query a factory for some FVolumePayloadData
	struct FVolumePayloadKey
	{
		FString FileName;
		Volume::FAssignmentInfo AssignmentInfo;
		FIntVector3 VolumeBoundsMin;
	};
}
