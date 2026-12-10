// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Collision/CollisionContext.h"

#include "ChaosStats.h"

namespace Chaos
{
	class FPBDCollisionConstraints;
	class FEvolutionResimCache;

	class FCollisionDetector
	{
	public:
		FCollisionDetector(FPBDCollisionConstraints& InCollisionContainer)
			: CollisionContainer(InCollisionContainer)
		{
		}

		virtual ~FCollisionDetector() = default;

		UE_DEPRECATED(5.2, "Moved to FPBDCollisionConstraints")
		CHAOS_API const FCollisionDetectorSettings& GetSettings() const;

		UE_DEPRECATED(5.2, "Moved to FPBDCollisionConstraints")
		CHAOS_API void SetSettings(const FCollisionDetectorSettings& InSettings);

		UE_DEPRECATED(5.2, "Moved to FPBDCollisionConstraints and renamed to SetCullDistance")
		CHAOS_API void SetBoundsExpansion(const FReal InBoundsExpansion);

		UE_DEPRECATED(5.2, "No longer supported")
		void SetBoundsVelocityInflation(const FReal InBoundsVelocityInflation) {}

		FPBDCollisionConstraints& GetCollisionContainer() { return CollisionContainer; }

		virtual void DetectCollisions(const FReal Dt, FEvolutionResimCache* ResimCache) = 0;

	protected:
		FPBDCollisionConstraints& CollisionContainer;
	};

}
