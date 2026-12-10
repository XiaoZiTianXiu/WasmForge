// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/BlendMask/UAFBlendMask.h"

#include "UAFAbstractBlendMask.generated.h"

#define UE_API UAF_API

class UAbstractSkeletonSetCollection;

namespace UE::UAF::Tests { struct FUAFAbstractBlendMaskTests; }


USTRUCT(meta = (Hidden))
struct FUAFNamedSetWeight
{
	GENERATED_BODY()

	UPROPERTY()
	FUAFSetGuid SetGuid;
	
	UPROPERTY()
	FUAFSetGuid ParentSetGuid;
	
	UPROPERTY()
	float Weight = 0.0f;
	
	UPROPERTY()
	bool bIsOverridden = false;
};

UCLASS(MinimalAPI, EditInlineNew, BlueprintType)
class UUAFAbstractBlendMask : public UUAFBlendMask
{
	GENERATED_BODY()

#if WITH_EDITOR
	// UObject implementation
	virtual void PostLoad() override;
	virtual void PreEditUndo() override;
	virtual void PostEditUndo() override;
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	
public:
	// UUAFBlendMask
	virtual void PopulateWeightsBundle(UE::UAF::FValueBundle& PerValueWeights) const override;
	
	UE_API TObjectPtr<UAbstractSkeletonSetCollection> GetSetCollection() const;
	
	UE_API TConstArrayView<FUAFNamedSetWeight> GetSetWeights() const;
	UE_API const FUAFNamedSetWeight* FindSetWeight(const FUAFSetGuid& InSetGuid) const; // O(n)

#if WITH_EDITOR
	UE_API bool SetSetIsOverridden(const FUAFSetGuid& InSetGuid, bool bIsOverridden);
	UE_API bool SetSetWeight(const FUAFSetGuid& InSetGuid, TOptional<float> SetWeight);
	UE_API void SetSetCollection(TNonNullPtr<UAbstractSkeletonSetCollection> InSetCollection);
	
	[[nodiscard]] UE_API FDelegateHandle RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
    UE_API bool UnregisterOnSetsChanged(const FDelegateHandle InHandle);
	
	[[nodiscard]] UE_API FDelegateHandle RegisterOnWeightsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnWeightsChanged(const FDelegateHandle InHandle);
#endif

private:
#if WITH_EDITOR
	void RegisterSetCollectionDelegates();
	void UnregisterSetCollectionDelegates();
	
	// Called when the sets which make up the mask have changed.
	// e.g. when the sets inside the set collection change topology or the set collection we're bound to is swapped.
	void HandleSetsChanged();

	// Called when the weights inside the mask have changed.
	// e.g. when a set weight is set or a override is set/unset.
	void HandleWeightsChanged();
	
	void RefreshSetWeights();
#endif

	UE_API FUAFNamedSetWeight* FindSetWeight(const FUAFSetGuid& InSetGuid); // O(n)

	UPROPERTY(EditAnywhere, Category = "Default")
	TObjectPtr<UAbstractSkeletonSetCollection> SetCollection;

	UPROPERTY()
	TArray<FUAFNamedSetWeight> SetWeights;
	
#if WITH_EDITOR
	FDelegateHandle SetCollectionSetsChangedHandle;
	
	FSimpleMulticastDelegate OnSetsChangedDelegates;
	FSimpleMulticastDelegate OnWeightsChangedDelegates;
#endif

	friend struct UE::UAF::Tests::FUAFAbstractBlendMaskTests;
};

#undef UE_API