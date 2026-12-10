// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	Experiments.cpp: Implements an A/B bucketing system to allow us to test features on X% of users
	An Experiment can contain any number of Variants with a % rollout on each Variant
	The EpicUserID gets hashed to determine if they are in a Variant or if they are a Control
=============================================================================*/

#include "Experiments.h"
#include "Hash/CityHash.h"
#include "Misc/ConfigCacheIni.h"

namespace BuildPatchServices
{
	const Experiments::Experiment& Experiments::HTTP2()
	{
		// Build and cache Experiment on first call to allow GConfig to initialize
		static Experiment CachedExperiment = []()
			{
				Experiment HTTP2ExperimentDefinition;
				HTTP2ExperimentDefinition.Id = EExperiment::HTTP2;
				HTTP2ExperimentDefinition.ExperimentName = LexToString(EExperiment::HTTP2);

				int32 HTTP2Rollout = 0;

				if (GConfig->IsReadyForUse())
				{
					GConfig->GetInt(TEXT("Portal.BuildPatch"), TEXT("ExperimentHTTP2Rollout"), HTTP2Rollout, GEngineIni);
					HTTP2Rollout = FMath::Clamp(HTTP2Rollout, 0, 100);
				}

				const uint32 ControlPercent = 100u - static_cast<uint32>(HTTP2Rollout);

				HTTP2ExperimentDefinition.Variants.Reserve(2);
				HTTP2ExperimentDefinition.Variants.Emplace(EVariant::USE_HTTP2, static_cast<uint32>(HTTP2Rollout));
				HTTP2ExperimentDefinition.Variants.Emplace(EVariant::Control, ControlPercent);

				return HTTP2ExperimentDefinition;
			}();

		return CachedExperiment;
	}

	Experiments::Experiments() {}

	Experiments::EVariant Experiments::GetVariant(const Experiment& Experiment, const FString& UserId)
	{
		FString ExperimentUser = UserId + Experiment.ExperimentName;
		uint32 Hash = CityHash32(TCHAR_TO_ANSI(*ExperimentUser), ExperimentUser.Len() * sizeof(ANSICHAR));

		// Iterate through all variations of an experiment, adding their rollout% and either assigning users to a bucket or marking as control
		const uint64 Bucket = Hash % 100ull;
		uint32 Total = 0u;
		for (const Variant& Entry : Experiment.Variants)
		{
			uint32 RolloutPercent = FMath::Clamp(Entry.RolloutPercent, 0u, 100u);
			if (Total >= 100u) break;
			const uint32 Next = (Total + RolloutPercent > 100u) ? 100u : Total + RolloutPercent;

			if (Bucket < static_cast<uint64>(Next)) {
				if (Bucket >= static_cast<uint64>(Total)) {
					return Entry.VariantId;
				}
			}
			Total = Next;
		}

		return EVariant::Control;
	}
}
