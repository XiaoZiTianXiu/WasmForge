// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

#define UE_API ANIMGENOFFLINERUNTIME_API

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineVersion
	{
		FAnimGenOfflineVersion() = delete;

		enum EType
		{
			InitialVersion,
			MovementSource,
			ExplicitCharacterTarget,
			TrajectorySpeedProfiles,

			VersionPlusOne,
			LatestVersion = VersionPlusOne - 1
		};

		// The GUID for this custom version number.
		UE_API const static FGuid GUID;
	};
} // namespace UE::AnimGenOffline

#undef UE_API
