// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/Collision/CollisionDetector.h"
#include "Chaos/PBDCollisionConstraints.h"
#include "ChaosLog.h"
#include "ChaosStats.h"

namespace Chaos
{
	const FCollisionDetectorSettings& FCollisionDetector::GetSettings() const
	{
		return CollisionContainer.GetDetectorSettings();
	}

	void FCollisionDetector::SetSettings(const FCollisionDetectorSettings& InSettings)
	{
		CollisionContainer.SetDetectorSettings(InSettings);
	}

	void FCollisionDetector::SetBoundsExpansion(const FReal InBoundsExpansion)
	{
		CollisionContainer.SetCullDistance(InBoundsExpansion);
	}
}