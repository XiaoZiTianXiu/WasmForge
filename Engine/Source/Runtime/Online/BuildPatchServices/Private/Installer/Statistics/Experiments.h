// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

namespace BuildPatchServices
{
	class Experiments
	{
	public:
		enum class EExperiment : uint32
		{
			HTTP2 = 1u,
		};

		enum class EVariant : uint32
		{
			Control = 0,
			USE_HTTP2,
		};

		struct Variant
		{
			EVariant VariantId;
			uint32 RolloutPercent;
			Variant() : VariantId(EVariant::Control), RolloutPercent(0u) {}
			Variant(EVariant Id, uint32 Percent) : VariantId(Id), RolloutPercent(Percent) {}
		};

		struct Experiment
		{
			EExperiment Id;
			FString ExperimentName;
			TArray<Variant> Variants;
		};

		// If a user is in an experiment, choose the variant of the experiment they are in.
		// returns the variant, defaulting to Control
		static EVariant GetVariant(const Experiment& Experiment, const FString& UserId);

		// HTTP2 Experiment
		// This experiment will be used to test HTTP/2 performance for users in the launcher
		static const Experiment& HTTP2();

	private:
		Experiments();
	};
}

inline const TCHAR* LexToString(BuildPatchServices::Experiments::EExperiment Value)
{
	switch (Value)
	{
	case BuildPatchServices::Experiments::EExperiment::HTTP2:
		return TEXT("USE_HTTP2");
	default:
		return TEXT("");
	}
}

inline const TCHAR* LexToString(BuildPatchServices::Experiments::EVariant Value)
{
	switch (Value)
	{
	case BuildPatchServices::Experiments::EVariant::Control:
		return TEXT("Control");
	case BuildPatchServices::Experiments::EVariant::USE_HTTP2:
		return TEXT("USE_HTTP2");
	default:
		return TEXT("");
	}
}
