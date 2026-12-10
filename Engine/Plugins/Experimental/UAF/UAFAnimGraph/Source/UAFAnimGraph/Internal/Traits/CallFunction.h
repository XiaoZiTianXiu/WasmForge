// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimNextFunctionReference.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "TraitCore/Trait.h"
#include "TraitInterfaces/IUpdate.h"
#include "CallFunction.generated.h"

#define UE_API UAFANIMGRAPH_API

UENUM()
enum class EAnimNextCallFunctionCallSite : uint8
{
	// Called each time the trait becomes relevant
	BecomeRelevant,

	// Called on update before the trait and any stack super-traits update
	PreUpdate,

	// Called on update after the trait and any stack super-traits update
	PostUpdate,
};


// Retained for PostSerialize migration only.
USTRUCT(meta = (DisplayName = "UAF Function", Deprecated))
struct FUAFCallFunctionInfo
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FRigVMGraphFunctionHeader FunctionHeader;

	UPROPERTY()
	FName Function;

	UPROPERTY()
	FName FunctionEvent;
#endif
};


/** A trait that calls a RigVM function at the specified update point */
USTRUCT(meta = (DisplayName = "Call RigVM Function", AllowDuplicates = "true"))
struct FAnimNextCallFunctionSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	UPROPERTY(meta=(Hidden, DeprecatedProperty))
	FRigVMGraphFunctionHeader FunctionHeader;
	
	/** The function to call */
	UPROPERTY(meta=(Hidden, DeprecatedProperty))
	FName Function;
	
	/** Internal event name derived from Function above */
	UPROPERTY(meta=(Hidden, DeprecatedProperty))
	FName FunctionEvent;
#endif

	/** Rename-robust function reference (GUID + owning asset). Runtime dispatch uses this. */
	UPROPERTY(EditAnywhere, Category = "Call Function", meta=(DisplayName="Function"))
	FAnimNextFunctionReference FunctionReference;

	/** The call site to use */
	UPROPERTY(EditAnywhere, Category = "Call Function", meta=(PinHiddenByDefault))
	EAnimNextCallFunctionCallSite CallSite = EAnimNextCallFunctionCallSite::BecomeRelevant;

	// Latent pin support boilerplate
	#define TRAIT_LATENT_PROPERTIES_ENUMERATOR(GeneratorMacro) \
		GeneratorMacro(CallSite) \
		GeneratorMacro(FunctionReference) \

	GENERATE_TRAIT_LATENT_PROPERTIES(FAnimNextCallFunctionSharedData, TRAIT_LATENT_PROPERTIES_ENUMERATOR)
	#undef TRAIT_LATENT_PROPERTIES_ENUMERATOR
};

namespace UE::UAF
{
/**
 * FCallFunctionTrait
 *
 * A trait that calls a RigVM function at the specified update point
 */
struct FCallFunctionTrait : FAdditiveTrait, IUpdate
{
	DECLARE_ANIM_TRAIT(FCallFunctionTrait, FAdditiveTrait)

	using FSharedData = FAnimNextCallFunctionSharedData;

	struct FInstanceData : FTrait::FInstanceData
	{
	};

	// IUpdate impl
	virtual void OnBecomeRelevant(FUpdateTraversalContext& Context, const TTraitBinding<IUpdate>& Binding, const FTraitUpdateState& TraitState) const override;
	virtual void PreUpdate(FUpdateTraversalContext& Context, const TTraitBinding<IUpdate>& Binding, const FTraitUpdateState& TraitState) const override;
	virtual void PostUpdate(FUpdateTraversalContext& Context, const TTraitBinding<IUpdate>& Binding, const FTraitUpdateState& TraitState) const override;

	// Calls the RigVM function that is assigned to us
	void CallFunctionForMatchingSite(const TTraitBinding<IUpdate>& InBinding, const FTraitUpdateState& InTraitState, EAnimNextCallFunctionCallSite InCallSite) const;
};
}

#undef UE_API
