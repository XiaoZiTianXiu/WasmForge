// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AbstractSkeletonLabelCollection.h"
#include "LabelReference.h"

#include "AbstractSkeletonLabelBinding.generated.h"

#define UE_API UAF_API

class UAbstractSkeletonLabelCollection;
class USkeleton;

USTRUCT()
struct FAbstractSkeleton_LabelBinding
{
	GENERATED_BODY()

	UPROPERTY()
	FUAFLabelReference Label;

	UPROPERTY()
	FName AttributeName;
};

UCLASS(MinimalAPI, BlueprintType)
class UAbstractSkeletonLabelBinding : public UObject
{
	GENERATED_BODY()

public:
	// UObject implementation
#if WITH_EDITOR
	virtual void PostLoad() override;
	virtual void PreEditUndo() override;
	virtual void PostEditUndo() override;
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif // WITH_EDITOR
	
	UE_API bool BindAttribute(const FUAFLabelReference InLabel, const FName AttributeName);

#if WITH_EDITOR
	UE_API bool UnbindAttribute(const FUAFLabelReference InLabel);

	UE_API bool AddLabelCollection(const TNonNullPtr<UAbstractSkeletonLabelCollection> InCollection);

	UE_API bool RemoveLabelCollection(const TNonNullPtr<UAbstractSkeletonLabelCollection> InCollection);
#endif // WITH_EDITOR

	UE_API bool SetSkeleton(const TObjectPtr<USkeleton> InSkeleton);
	
	UE_API bool IsLabelBound(const FUAFLabelReference InLabel) const;

	UE_API TOptional<FAbstractSkeleton_LabelBinding> FindBinding(const FUAFLabelReference InLabel) const;
	UE_API int32 FindBindingIndex(const FUAFLabelReference InLabel);

	// Resolve a label to its bound attribute name.
	// NAME_None if the label is not bound in this binding.
	UE_API FName ResolveAttributeName(const FUAFLabelReference InLabel) const;

	UE_API TConstArrayView<FAbstractSkeleton_LabelBinding> GetLabelBindings() const;
	
	UE_API TObjectPtr<USkeleton> GetSkeleton() const;

	UE_API TConstArrayView<TObjectPtr<UAbstractSkeletonLabelCollection>> GetLabelCollections() const;

#if WITH_EDITOR
	[[nodiscard]] UE_API FDelegateHandle RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnBindingsChanged(const FDelegateHandle InHandle);

	// Delegate to allow external systems to respond to whenever the skeleton this set binding is bound to changes
	[[nodiscard]] UE_API FDelegateHandle RegisterOnSkeletonChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnSkeletonChanged(const FDelegateHandle InHandle);
#endif
	
private:
	// Called internally whenever a change is made to the bindings
	void OnBindingsChanged() const;
	

#if WITH_EDITOR
	// Called whenever the skeleton asset we are bound to is changed to another skeleton
	// or if the skeleton's hierarchy is changed.
	void OnSkeletonChanged() const;

	// If a change is made to the label collection while we are loaded/unloaded we need
	// to remove any bindings that are bound to invalid labels
	void FilterOrphanedBindings();
	
	void OnLabelCollectionsChanged();
	
	void RegisterSkeletonDelegates();
	void UnregisterSkeletonDelegates();

	void RegisterLabelCollectionDelegates();
	void UnregisterLabelCollectionDelegates();
#endif

	void ClearBindings();
	
	UPROPERTY()
	TArray<TObjectPtr<UAbstractSkeletonLabelCollection>> LabelCollections;

	UPROPERTY(EditAnywhere, Category = Default, AssetRegistrySearchable)
	TObjectPtr<USkeleton> Skeleton;

	UPROPERTY()
	TArray<FAbstractSkeleton_LabelBinding> LabelBindings;

#if WITH_EDITOR
	FSimpleMulticastDelegate OnBindingsChangedDelegate;

	// Called to notify external systems when the skeleton asset this set binding links to changes
	// OR if the bound skeleton's hierarchy changes
	FSimpleMulticastDelegate OnSkeletonChangedDelegate;

	TArray<FDelegateHandle> OnLabelBindingChangedDelegates;
#endif
};

#undef UE_API
