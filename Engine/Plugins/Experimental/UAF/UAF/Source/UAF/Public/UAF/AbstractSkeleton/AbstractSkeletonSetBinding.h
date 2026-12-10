// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AbstractSkeletonSetCollection.h"
#include "Animation/AnimData/AttributeIdentifier.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Misc/TransactionallySafeRWLock.h"
#include "Templates/NonNullPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"

#include "AbstractSkeletonSetBinding.generated.h"

#define UE_API UAF_API

class UAbstractSkeletonSetCollection;
class USkeletalMesh;
class USkeleton;
class UUAFAttributeSchema;

// TODO: Merge FAbstractSkeleton_BoneBinding and FAbstractSkeleton_AttributeBinding
USTRUCT()
struct FAbstractSkeleton_BoneBinding
{
	GENERATED_BODY()

	UPROPERTY()
	FUAFSetGuid SetGuid;

	UPROPERTY()
	FName BoneName;
};

// TODO: Merge FAbstractSkeleton_BoneBinding and FAbstractSkeleton_AttributeBinding
// Curves are represented as float attributes detached from any bone
USTRUCT()
struct FAbstractSkeleton_AttributeBinding
{
	GENERATED_BODY()

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FAbstractSkeleton_AttributeBinding() = default;
	~FAbstractSkeleton_AttributeBinding() = default;
	FAbstractSkeleton_AttributeBinding(const FAbstractSkeleton_AttributeBinding&) = default;
	FAbstractSkeleton_AttributeBinding(FAbstractSkeleton_AttributeBinding&&) = default;
	FAbstractSkeleton_AttributeBinding& operator=(const FAbstractSkeleton_AttributeBinding&) = default;
	FAbstractSkeleton_AttributeBinding& operator=(FAbstractSkeleton_AttributeBinding&&) = default;

	FAbstractSkeleton_AttributeBinding(const FName InAttributeName, const TNonNullPtr<const UScriptStruct> InAttributeType, const FUAFSetGuid& InSetGuid)
		: SetGuid(InSetGuid)
		, AttributeName(InAttributeName)
		, AttributeTypePath(InAttributeType.Get())
		, AttributeType(InAttributeType.Get())
	{
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	[[nodiscard]] const UScriptStruct* GetAttributeType() const { return AttributeType; }

	void SetAttributeType(TNonNullPtr<const UScriptStruct> InAttributeType);

	void PostSerialize(const FArchive& Ar);

	UPROPERTY()
	FUAFSetGuid SetGuid;

	UPROPERTY()
	FName AttributeName;

private:
	UPROPERTY()
	FSoftObjectPath AttributeTypePath;

	UPROPERTY(Transient)
	TObjectPtr<const UScriptStruct> AttributeType;

#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(6.0, "Use AttributeName and GetAttributeType instead.")
	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Use AttributeName and GetAttributeType instead."))
	FAnimationAttributeIdentifier Attribute_DEPRECATED;
#endif // WITH_EDITORONLY_DATA
};

template<>
struct TStructOpsTypeTraits<FAbstractSkeleton_AttributeBinding> : public TStructOpsTypeTraitsBase2<FAbstractSkeleton_AttributeBinding>
{
	enum
	{
		WithPostSerialize = true,
	};
};

UCLASS(MinimalAPI, BlueprintType)
class UAbstractSkeletonSetBinding : public UObject
{
	GENERATED_BODY()

public:
	// Begin UObject implementation
#if WITH_EDITOR
	virtual void PostLoad() override;
	virtual void PreEditUndo() override;
	virtual void PostEditUndo() override;
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	virtual void GetPreloadDependencies(TArray<UObject*>& OutDeps) override;
	virtual void BeginDestroy() override;
	// A cluster runs its members' AddReferencedObjects once when it is created.
	// This world leave schemas added to the store afterwards unreported.
	virtual bool CanBeInCluster() const override { return false; }
	// End UObject implementation
	
	static UE_API void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);
	


	UE_API bool SetSkeleton(const TObjectPtr<USkeleton> InSkeleton);

	UE_API TObjectPtr<USkeleton> GetSkeleton() const;

	UE_API bool SetSetCollection(const TObjectPtr<UAbstractSkeletonSetCollection> InSetCollection);
	
	UE_API TObjectPtr<const UAbstractSkeletonSetCollection> GetSetCollection() const;
	
	// Bone Bindings

	UE_API bool AddBoneToSet(const FName BoneName, const FUAFSetGuid& SetGuid);

	UE_API bool RemoveBoneFromSet(const FName BoneName);

	UE_API bool IsBoneInSet(const FName BoneName) const;

	UE_API bool IsBoneInSet(const FName BoneName, const FUAFSetGuid& SetGuid) const;

	// Returns the name of the set that the provided bone is in or NAME_None if bone is unbound.
	UE_API FUAFSetGuid GetBoneSet(const FName BoneName);

	UE_API const TConstArrayView<FAbstractSkeleton_BoneBinding> GetBoneBindings() const;
		
	// Attribute Bindings

	// Adds all the default attributes that should always be present
	UE_API void AddDefaultAttributes();

	UE_API bool AddAttributeToSet(FName AttributeName, TNonNullPtr<const UScriptStruct> AttributeType, const FUAFSetGuid& SetGuid);

	// Note this function does two different things depending on the type of attribute provided.
	// If the attribute is bound then it is unbound from its set. This does not remove it from the
	// set binding and instead just assigns it to the NANE_None set.
	// If the attribute is unbound then it is completely removed from the set binding.
	// TODO: This function needs to be changed to avoid confusion
	UE_API bool RemoveAttributeFromSet(FName AttributeName);

	// Unbinds all attributes bound to a set. Returns whether or not any attributes were removed.
	UE_API bool RemoveAllFromSet(const FUAFSetGuid& SetGuid);

	// Moves an attribute that this binding already stores into another set.
	// Pass an invalid set guid to unbind the attribute while keeping it stored.
	UE_API bool SetAttributeSet(FName AttributeName, const FUAFSetGuid& SetGuid);

	// Changes the type of an attribute that this binding already stores, keeping its set.
	UE_API bool SetAttributeType(FName AttributeName, TNonNullPtr<const UScriptStruct> AttributeType);

	// Renames an attribute that this binding already stores, keeping its set and its type.
	// Fails if an attribute called NewAttributeName is already stored.
	UE_API bool RenameAttribute(FName AttributeName, FName NewAttributeName);

	// Returns if an attribute with the given name is currently stored in this set binding.
	// Note that an attribute existing does not mean it is bound to a set.
	[[nodiscard]] UE_API bool ContainsAttribute(FName AttributeName) const;

	// Returns true if the provided attribute is in ANY set
	UE_API bool IsAttributeInSet(FName AttributeName) const;

	// Returns true if the provided attribute is in the provided set
	UE_API bool IsAttributeInSet(FName AttributeName, const FUAFSetGuid& SetGuid) const;

	UE_API const TConstArrayView<FAbstractSkeleton_AttributeBinding> GetAttributeBindings() const;

	// Attribute schemas

	// Returns the attribute schema baked from these bindings for the specified skeletal mesh.
	// Pass nullptr to retrieve the schema baked from the skeleton alone.
	// Can return nullptr if these bindings have no skeleton or the skeletal mesh's skeleton mismatches the set binding's skeleton.
	// The returned schema is owned by this binding, callers must not retain it beyond the lifetime of this binding and its mesh.
	// Thread-safe.
	[[nodiscard]] UE_API UUAFAttributeSchema* GetOrAddAttributeSchema(const USkeletalMesh* SkeletalMesh) const;

	// Discards every stored attribute schema, they will be rebaked on next use.
	// Thread-safe.
	UE_API void ResetAttributeSchemas() const;

	// Discards the stored attribute schemas of every skeletal mesh that no longer exists
	// Game thread only, must run after garbage collection has completed.
	UE_API void PruneAttributeSchemas() const;

#if WITH_EDITOR
	[[nodiscard]] UE_API FDelegateHandle RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnBindingsChanged(const FDelegateHandle InHandle);

	// Delegate to allow external systems to respond to whenever the skeleton this set binding is bound to changes
	[[nodiscard]] UE_API FDelegateHandle RegisterOnSkeletonChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnSkeletonChanged(const FDelegateHandle InHandle);
#endif

private:
#if WITH_EDITOR
	// Called whenever the skeleton asset we are bound to is changed to another skeleton
	// or if the skeleton's hierarchy is changed.
	void OnSkeletonChanged();

	void OnSetCollectionChanged();

	// If a change is made to the set collection while we are loaded/unloaded we need
	// to remove any bindings that are bound to invalid sets
	void FilterOrphanedBindings();
#endif

	[[nodiscard]] FAbstractSkeleton_AttributeBinding* FindAttributeBinding(FName AttributeName);

	void ClearBindings();

	// Called internally whenever a change is made to the attribute bindings (bones + attributes)
	void OnBindingsChanged();

#if WITH_EDITOR
	void RegisterSkeletonDelegates();
	void UnregisterSkeletonDelegates();

	void RegisterSetCollectionDelegates();
	void UnregisterSetCollectionDelegates();
#endif

	UPROPERTY(EditAnywhere, Category = Default, meta = (NoResetToDefault))
	TObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
	
	UPROPERTY(EditAnywhere, Category = Default, meta = (NoResetToDefault), AssetRegistrySearchable)
	TObjectPtr<USkeleton> Skeleton;

	UPROPERTY()
	TArray<FAbstractSkeleton_BoneBinding> BoneBindings;

	UPROPERTY()
	TArray<FAbstractSkeleton_AttributeBinding> AttributeBindings;

	// TODO: Cache sets in PostLoad for cooked builds

	// This schema baked without a skeletal mesh
	mutable TObjectPtr<UUAFAttributeSchema> SkeletonSchema;

	// A schema per skeletal mesh these bindings have been evaluated against
	mutable TMap<TObjectKey<USkeletalMesh>, TObjectPtr<UUAFAttributeSchema>> MeshSchemas;

	// Guards the schema store as evaluation queries it from worker threads
	mutable FTransactionallySafeRWLock SchemaLock;

#if WITH_EDITOR
	FDelegateHandle SetCollectionChangedHandle;

	FSimpleMulticastDelegate OnBindingsChangedDelegate;

	// Called to notify external systems when the skeleton asset this set binding links to changes
	// OR if the bound skeleton's hierarchy changes
	FSimpleMulticastDelegate OnSkeletonChangedDelegate;
#endif
};

#undef UE_API
