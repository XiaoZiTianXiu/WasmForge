// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassCommonFragments.h"
#include "Module/SystemReference.h"
#include "UAF/UAFAssetData.h"
#include "Variables/UAFInputVariableContext.h"
#include "MassUAFFragment.generated.h"


/**
 * Fragment owning the UAF system associated to the entity.
 */
USTRUCT()
struct FMassUAFFragment : public FObjectWrapperFragment
{
	GENERATED_BODY()
	// @TODO: We don't need this data after UAF system creation. Remove this when we figure out the correct init flow i.e. shared/chunk fragment or Subsystem ownership.
	UPROPERTY(transient)
	TInstancedStruct<FUAFSystemFactoryAsset> Asset;

	UE::UAF::FSystemReference SystemReference;

	// Root input variable context for this entity's system. The fragment outlives system
	// swaps, so externally-written Input values persist across them.
	TSharedPtr<UE::UAF::FUAFInputVariableContext> InputVariableContext;
};

template<> 
struct TStructOpsTypeTraits<FMassUAFFragment> : public TStructOpsTypeTraitsBase2<FMassUAFFragment> 
{ 
	enum 
	{ 
		WithCopy = false 
	}; 
};

template<>
struct TMassFragmentTraits<FMassUAFFragment> final
{
	enum
	{
		AuthorAcceptsItsNotTriviallyCopyable = true
	};
};
