// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AbstractSkeletonSetCollection.generated.h"

#define UE_API UAF_API

USTRUCT()
struct FUAFSetGuid
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid Guid;

	UE_API void Regenerate();
	[[nodiscard]] UE_API bool IsValid() const;
	
	bool operator==(const FUAFSetGuid& Other) const
	{
		return Guid == Other.Guid;
	}

	friend uint32 GetTypeHash(const FUAFSetGuid& Key)
	{
		return GetTypeHash(Key.Guid);
	}
};

USTRUCT()
struct FUAFSet
{
	GENERATED_BODY()

	UPROPERTY()
	FUAFSetGuid Guid;

	UPROPERTY()
	FUAFSetGuid ParentGuid;

	UPROPERTY()
	FName SetName;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FName ParentSetName_DEPRECATED;
#endif
};

UCLASS(MinimalAPI, BlueprintType)
class UAbstractSkeletonSetCollection : public UObject
{
	GENERATED_BODY()

public:
	// UObject implementation
#if WITH_EDITOR
	virtual void PostLoad() override;
	virtual void PostEditUndo() override;
#endif
	virtual void PostDuplicate(bool bDuplicateForPIE) override;
	
	UE_API FUAFSetGuid AddSet(const FName SetName, const FUAFSetGuid& ParentSetName = FUAFSetGuid());

	UE_API bool HasSet(const FName SetName) const;
	UE_API bool HasSet(const FUAFSetGuid& SetGuid) const;

	UE_API bool RenameSet(const FUAFSetGuid& SetGuid, const FName NewSetName);

	UE_API bool ReparentSet(const FUAFSetGuid& SetGuid, const FUAFSetGuid& NewParentSetGuid);

	// Removes this set and moves its children to this set's parent
	UE_API bool RemoveSet(const FUAFSetGuid& SetGuid);

	enum class EOrdering { Before, After };

	UE_API bool ReorderSiblingSets(const FUAFSetGuid& SetA, EOrdering Ordering, const FUAFSetGuid& SetB);

	// Returns the sets in this set collection sorted topologically
	UE_API const TArrayView<const FUAFSet> GetSetHierarchy() const;

	// Returns true if SetGuid is a descendant of AncestorSetGuid.
	// This is for strict descendants, i.e. a set is not a descendant of itself.
	UE_API bool IsDescendantOf(const FUAFSetGuid& SetGuid, const FUAFSetGuid& AncestorSetGuid) const;

	UE_API bool IsSiblingOf(const FUAFSetGuid& SetGuid, const FUAFSetGuid& SiblingSetGuid) const;
	
	UE_API FName FindSetName(const FUAFSetGuid& SetGuid) const;
	UE_API FUAFSetGuid FindSetGuid(const FName SetName) const;
	
#if WITH_EDITOR
	UE_API FDelegateHandle RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnSetsChanged(const FDelegateHandle InHandle);
#endif

	UE_API const FUAFSet* FindSet(const FUAFSetGuid& SetGuid) const;
	
private:
	bool IsValidSetName(const FName SetName) const;

	int32 GetSetIndex(const FName SetName) const;
	int32 GetSetIndex(const FUAFSetGuid& SetGuid) const;
	
	FUAFSet* FindSet(const FUAFSetGuid& SetGuid);

	void SortSetHierarchy();

	UPROPERTY()
	TArray<FUAFSet> SetHierarchy_DEPRECATED;

	UPROPERTY()
	TArray<FUAFSet> Sets;

#if WITH_EDITOR
	FSimpleMulticastDelegate OnSetsChanged;
#endif
};

#undef UE_API
