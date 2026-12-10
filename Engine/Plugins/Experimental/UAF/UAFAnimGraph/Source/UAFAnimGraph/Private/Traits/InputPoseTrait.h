// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TraitCore/Trait.h"
#include "TraitInterfaces/IEvaluate.h"
#include "Graph/AnimNext_LODPose.h"

#include "InputPoseTrait.generated.h"

USTRUCT(meta = (Deprecated = "5.8", DisplayName = "Input Pose (Outdated)", ShowTooltip=true))
struct FAnimNextInputPoseTraitSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

	UPROPERTY()
	FAnimNextGraphLODPose Input;

	// Latent pin support boilerplate
#define TRAIT_LATENT_PROPERTIES_ENUMERATOR(GeneratorMacro) \
		GeneratorMacro(Input)

	GENERATE_TRAIT_LATENT_PROPERTIES(FAnimNextInputPoseTraitSharedData, TRAIT_LATENT_PROPERTIES_ENUMERATOR)
#undef TRAIT_LATENT_PROPERTIES_ENUMERATOR
};

namespace UE::UAF
{
	struct FInputPoseTrait : FBaseTrait, IEvaluate
	{
		DECLARE_ANIM_TRAIT(FInputPoseTrait, FBaseTrait)

		using FSharedData = FAnimNextInputPoseTraitSharedData;

		// IEvaluate impl
		virtual void PreEvaluate(FEvaluateTraversalContext& Context, const TTraitBinding<IEvaluate>& Binding) const override;

		// FTrait interface
		virtual FRigVMStructUpgradeInfo GetUpgradeInfo() const override;
	};
}