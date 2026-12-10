// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/UnrealMathUtility.h"

namespace Nanite
{
	struct FQualityScalingSettings
	{
		// Demand as a percentage of pool capacity: below Low is headroom, above High is pressure.
		float LowThresholdPercentage = 70.0f;
		float HighThresholdPercentage = 85.0f;

		// The scale is never driven below this. 1.0 disables scaling entirely.
		float MinScale = 0.3f;

		// Multipliers applied per adjustment.
		float DownRate = 0.97f;
		float UpRate = 1.01f;

		// Consecutive over/under budget updates required before the scale is adjusted.
		int32 OverBudgetUpdates = 2;
		int32 UnderBudgetUpdates = 30;
	};

	class FQualityScalingManager
	{
	public:
		float Update(float DemandPercentage, const FQualityScalingSettings& Settings)
		{
			const float MinPercentage = FMath::Clamp(Settings.LowThresholdPercentage, 10.0f, 100.0f);
			const float MaxPercentage = FMath::Clamp(Settings.HighThresholdPercentage, MinPercentage, 100.0f);

			const bool bOverBudget = (DemandPercentage > MaxPercentage);
			const bool bUnderBudget = (DemandPercentage < MinPercentage);

			OverBudgetCounter = bOverBudget ? (OverBudgetCounter + 1u) : 0u;
			UnderBudgetCounter = bUnderBudget ? (UnderBudgetCounter + 1u) : 0u;

			if (OverBudgetCounter >= (uint32)FMath::Max(1, Settings.OverBudgetUpdates))
			{
				// Ignore single frames that could be because of temporary disocclusion.
				// When we are over budget for more than one frame, adjust quality down rapidly.
				Scale *= Settings.DownRate;
			}
			else if (UnderBudgetCounter >= (uint32)FMath::Max(1, Settings.UnderBudgetUpdates))
			{
				// If we are under budget, slowly start increasing quality again.
				Scale *= Settings.UpRate;
			}

			const float MinScale = FMath::Clamp(Settings.MinScale, 0.0f, 1.0f);
			Scale = FMath::Clamp(Scale, MinScale, 1.0f);
			return Scale;
		}

		float GetScale() const
		{
			return Scale;
		}

		void Reset()
		{
			Scale = 1.0f;
			OverBudgetCounter = 0u;
			UnderBudgetCounter = 0u;
		}

	private:
		float Scale = 1.0f;
		uint32 OverBudgetCounter = 0u;
		uint32 UnderBudgetCounter = 0u;
	};

} // namespace Nanite
