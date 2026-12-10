// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/BlendMask/UAFBlendMask.h"
#include "HierarchyTable.h"
#include "HierarchyTableBlendProfile.h"

#include "UAFSkeletonBlendMask.generated.h"

#define UE_API UAF_API

class UUAFBlendMaskEditorLibrary;
class UUAFBlendMaskFactory;
namespace UE::UAF
{
	class FBlendMaskEditorToolkit_Skeleton;
}

namespace UE::UAF::Tests { struct FUAFSkeletonBlendMaskTests; struct FUAFBlendMaskEditorLibraryTestAccess; }

UCLASS(MinimalAPI, EditInlineNew, BlueprintType)
class UUAFSkeletonBlendMask : public UUAFBlendMask
{
	GENERATED_BODY()

public:
	// UUAFBlendMask
	virtual void PopulateWeightsBundle(UE::UAF::FValueBundle& PerValueWeights) const override;
	
	using FSkeletonBoneWeightArray = TArray<float>;
	using FSkeletonCurveWeightArray = UE::Anim::TNamedValueArray<FDefaultAllocator, UE::Anim::FCurveElement>;
	using FSkeletonAttributeWeightArray = TArray<FBlendProfileStandaloneCachedData::FMaskedAttributeWeight>;

	// Begin UObject
	UE_API virtual void PostLoad() override;
#if WITH_EDITOR
	UE_API virtual void BeginDestroy() override;
	UE_API virtual void PreSave(FObjectPreSaveContext ObjectSaveContext) override;
	UE_API virtual void PostEditUndo() override;
#endif
	// End UObject

#if WITH_EDITOR
	UE_API void UpdateHierarchy();

	UE_API void UpdateCachedData();
#endif

	UE_API TObjectPtr<USkeleton> GetSkeleton() const;

	UE_API const FSkeletonBoneWeightArray& GetSkeletonBoneWeights() const;
	UE_API const FSkeletonCurveWeightArray& GetSkeletonCurveWeights() const;
	UE_API const FSkeletonAttributeWeightArray& GetSkeletonAttributeWeights() const;

private:
#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UHierarchyTable> Table;
#endif // WITH_EDITORONLY_DATA

	// The flattened version of the table data for use at runtime instead of,
	// slowly traversing the table tree.
	UPROPERTY()
	FBlendProfileStandaloneCachedData CachedBlendProfileData;

private:
#if WITH_EDITOR
	void SetSkeleton(TObjectPtr<USkeleton> InSkeleton);

	void HandleSkeletonHierarchyChanged();
#endif // WITH_EDITOR

	UPROPERTY(VisibleAnywhere, AssetRegistrySearchable, Category = Default)
	TObjectPtr<USkeleton> Skeleton;

	friend class UUAFBlendMaskFactory;
	friend class UUAFBlendMaskEditorLibrary;
	friend class UE::UAF::FBlendMaskEditorToolkit_Skeleton;
	friend struct UE::UAF::Tests::FUAFSkeletonBlendMaskTests;
	friend struct UE::UAF::Tests::FUAFBlendMaskEditorLibraryTestAccess;
};

#undef UE_API