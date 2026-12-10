// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "GeometryCollection/ManagedArrayCollection.h"
#include "Dataflow/DataflowNode.h"
#include "ChaosFlesh/FleshAsset.h"

#include "ChaosFleshMakeFleshAssetNode.generated.h"

class USkeletalMesh;

/**
* Deprecated in 5.9. Replaced by FMakeFleshAssetNode_v2 which adds a SkeletalMesh input pin so the constructed FleshAsset's ref skeleton lines up with the collection's bone weights.
*/
USTRUCT(meta = (Deprecated = "5.9"))
struct FMakeFleshAssetNode : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FMakeFleshAssetNode, "MakeFleshAsset", "Flesh", "Asset")

public:
	FMakeFleshAssetNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid());

private:
	//~ Begin FDataflowNode interface
	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput*) const override;
	virtual TArray<UE::Dataflow::FPin> AddPins() override;
	virtual bool CanAddPin() const override { return true; }
	virtual bool CanRemovePin() const override { return CollectionLods.Num() > NumInitialCollectionLods; }
	virtual TArray<UE::Dataflow::FPin> GetPinsToRemove() const override;
	virtual void OnPinRemoved(const UE::Dataflow::FPin& Pin) override;
	virtual void PostSerialize(const FArchive& Ar) override;
	//~ End FDataflowNode interface

	TArray<TUniquePtr<FFleshCollection>> GetCleanedCollectionLodValues(UE::Dataflow::FContext& Context) const;
	UE::Dataflow::TConnectionReference<FManagedArrayCollection> GetConnectionReference(int32 Index) const;

	/** Input collection for this LOD. */
	UPROPERTY()
	TArray<FManagedArrayCollection> CollectionLods;


	UPROPERTY(meta = (DataflowOutput))
	TObjectPtr<UFleshAsset> Asset;

	// This is for runtime only--used to determine if only properties need to be updated.
	static constexpr int32 NumRequiredInputs = 0;
	static constexpr int32 NumInitialCollectionLods = 1;
};

/** Converts managed array collection to a FleshAsset. SkeletalMesh input drives the asset's ref skeleton so it lines up with the collection's bone-weight indices. */
USTRUCT(Meta = (DataflowFlesh))
struct FMakeFleshAssetNode_v2 : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FMakeFleshAssetNode_v2, "MakeFleshAsset", "Flesh", "Asset")

public:
	FMakeFleshAssetNode_v2(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid());

private:
	//~ Begin FDataflowNode interface
	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput*) const override;
	virtual TArray<UE::Dataflow::FPin> AddPins() override;
	virtual bool CanAddPin() const override { return true; }
	virtual bool CanRemovePin() const override { return CollectionLods.Num() > NumInitialCollectionLods; }
	virtual TArray<UE::Dataflow::FPin> GetPinsToRemove() const override;
	virtual void OnPinRemoved(const UE::Dataflow::FPin& Pin) override;
	virtual void PostSerialize(const FArchive& Ar) override;
	//~ End FDataflowNode interface

	TArray<TUniquePtr<FFleshCollection>> GetCleanedCollectionLodValues(UE::Dataflow::FContext& Context) const;
	UE::Dataflow::TConnectionReference<FManagedArrayCollection> GetConnectionReference(int32 Index) const;

	/** Input collection for this LOD. */
	UPROPERTY()
	TArray<FManagedArrayCollection> CollectionLods;

	/** SkeletalMesh whose ref skeleton owns the collection's bone-weight indices; required if the collection has multi-bone weights. */
	UPROPERTY(meta = (DataflowInput))
	TObjectPtr<USkeletalMesh> SkeletalMesh = nullptr;

	UPROPERTY(meta = (DataflowOutput))
	TObjectPtr<UFleshAsset> Asset;

	// This is for runtime only--used to determine if only properties need to be updated.
	static constexpr int32 NumRequiredInputs = 1;
	static constexpr int32 NumInitialCollectionLods = 1;
};
