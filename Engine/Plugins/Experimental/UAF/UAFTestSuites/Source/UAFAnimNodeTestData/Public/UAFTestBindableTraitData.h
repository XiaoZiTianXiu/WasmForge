// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TraitCore/Trait.h"
#include "TraitCore/TraitBinding.h"
#include "TraitCore/TraitSharedData.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFTestBindableTraitData.generated.h"

/** Test-only struct that nests a bindable, so a bindable pin sits under a plain struct pin. */
USTRUCT()
struct FUAFTestBindableNestedStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableFloat Inner;
};

/**
 * Test-only trait shared data with bindable properties.
 * Used by CQTests to exercise SetPinDefaultValue round-trip on FBindable
 * types within trait pins, verifying that the RigVM controller detects
 * value changes through text comparison, and to exercise the load-time
 * pin default fixups on array and nested struct pins.
 */
USTRUCT()
struct FUAFTestBindableTraitSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableBool bTestBool = false;

	UPROPERTY(EditAnywhere, Category = "Test", meta = (Inline))
	TArray<FBindableFloat> TestFloatArray;

	UPROPERTY(EditAnywhere, Category = "Test", meta = (Inline))
	FUAFTestBindableNestedStruct TestNested;

#define TRAIT_LATENT_PROPERTIES_ENUMERATOR(GeneratorMacro) \
	GeneratorMacro(bTestBool) \

	GENERATE_TRAIT_LATENT_PROPERTIES(FUAFTestBindableTraitSharedData, TRAIT_LATENT_PROPERTIES_ENUMERATOR)
#undef TRAIT_LATENT_PROPERTIES_ENUMERATOR
};

namespace UE::UAF
{
	/**
	 * Minimal test-only trait that uses FUAFTestBindableTraitSharedData.
	 * Required so that FRigDecorator_AnimNextCppDecorator can resolve the
	 * shared data struct to a registered trait during AddTrait.
	 */
	struct FTestBindableTrait : FBaseTrait
	{
		DECLARE_ANIM_TRAIT(FTestBindableTrait, FBaseTrait)

		using FSharedData = FUAFTestBindableTraitSharedData;
	};
}
