// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"

#include "Algo/AnyOf.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Engine/SkeletalMesh.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/Attributes/UAFAttributeSchemaRegistry.h"
#include "UObject/GarbageCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbstractSkeletonSetBinding)

void FAbstractSkeleton_AttributeBinding::SetAttributeType(const TNonNullPtr<const UScriptStruct> InAttributeType)
{
	AttributeTypePath = InAttributeType.Get();
	AttributeType = InAttributeType.Get();
}

void FAbstractSkeleton_AttributeBinding::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading())
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (!Attribute_DEPRECATED.GetName().IsNone())
	{
		AttributeName = Attribute_DEPRECATED.GetName();
		AttributeTypePath = Attribute_DEPRECATED.GetScriptStructPath();
		Attribute_DEPRECATED = FAnimationAttributeIdentifier();
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITORONLY_DATA

	AttributeType = Cast<UScriptStruct>(AttributeTypePath.ResolveObject());
}

#if WITH_EDITOR

void UAbstractSkeletonSetBinding::PostLoad()
{
	Super::PostLoad();

	AddDefaultAttributes();
	FilterOrphanedBindings();

	RegisterSkeletonDelegates();
	RegisterSetCollectionDelegates();
}

void UAbstractSkeletonSetBinding::PreEditUndo()
{
	Super::PreEditUndo();

	UnregisterSkeletonDelegates();
	UnregisterSetCollectionDelegates();
}

void UAbstractSkeletonSetBinding::PostEditUndo()
{
	Super::PostEditUndo();

	RegisterSkeletonDelegates();
	RegisterSetCollectionDelegates();

	OnBindingsChanged();
}

void UAbstractSkeletonSetBinding::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	if (PropertyAboutToChange)
	{
		const FName PropertyName = PropertyAboutToChange->GetFName();

		if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonSetBinding, Skeleton))
		{
			UnregisterSkeletonDelegates();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonSetBinding, SetCollection))
		{
			UnregisterSetCollectionDelegates();
		}
	}
}

void UAbstractSkeletonSetBinding::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonSetBinding, Skeleton))
	{
		ClearBindings();
		RegisterSkeletonDelegates();
		OnSkeletonChanged();
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbstractSkeletonSetBinding, SetCollection))
	{
		ClearBindings();
		RegisterSetCollectionDelegates();
	}
}

#endif // WITH_EDITOR

void UAbstractSkeletonSetBinding::GetPreloadDependencies(TArray<UObject*>& OutDeps)
{
	Super::GetPreloadDependencies(OutDeps);

	if (Skeleton)
	{
		OutDeps.Add(Skeleton);
	}

	if (SetCollection)
	{
		OutDeps.Add(SetCollection);
	}
}

void UAbstractSkeletonSetBinding::BeginDestroy()
{
	UE::UAF::UnregisterSchemaOwner(this);

	Super::BeginDestroy();
}

// Reads the schema store without taking SchemaLock.
// This means every write to SkeletonSchema/MeshSchemas must never overlap a GC collection pass calling this function.
// This is why we have FGCScopeGuard in GetOrAddAttributeSchema and ResetAttributeSchemas.
// GC can only ever be kicked off from the game thread, so a game-thread write already can't be interleaved with a GC pass either.
void UAbstractSkeletonSetBinding::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);

	UAbstractSkeletonSetBinding* This = CastChecked<UAbstractSkeletonSetBinding>(InThis);

	Collector.AddReferencedObject(This->SkeletonSchema, This);

	for (TPair<TObjectKey<USkeletalMesh>, TObjectPtr<UUAFAttributeSchema>>& Pair : This->MeshSchemas)
	{
		Collector.AddReferencedObject(Pair.Value, This);
	}
}

// Bone Bindings

bool UAbstractSkeletonSetBinding::AddBoneToSet(const FName BoneName, const FUAFSetGuid& SetGuid)
{
	if (!SetCollection)
	{
		return false;
	}

	if (!SetCollection->HasSet(SetGuid) && SetGuid.IsValid())
	{
		return false; // Set does not exist
	}

	if (IsBoneInSet(BoneName))
	{
		return false; // Already exists in a set
	}

	Modify();

	FAbstractSkeleton_BoneBinding& Binding = BoneBindings.AddDefaulted_GetRef();
	Binding.BoneName = BoneName;
	Binding.SetGuid = SetGuid;

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::RemoveBoneFromSet(const FName BoneName)
{
	const int32 BindingIndex = BoneBindings.IndexOfByPredicate([&](const FAbstractSkeleton_BoneBinding& Binding)
	{
		return Binding.BoneName == BoneName;
	});

	if (BindingIndex == INDEX_NONE)
	{
		return false;
	}

	Modify();

	BoneBindings.RemoveAtSwap(BindingIndex);

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::IsBoneInSet(const FName BoneName) const
{
	return BoneBindings.ContainsByPredicate([&](const FAbstractSkeleton_BoneBinding& Binding)
	{
		return Binding.BoneName == BoneName;
	});
}

bool UAbstractSkeletonSetBinding::IsBoneInSet(const FName BoneName, const FUAFSetGuid& SetGuid) const
{
	return BoneBindings.ContainsByPredicate([&](const FAbstractSkeleton_BoneBinding& Binding)
	{
		return Binding.BoneName == BoneName && Binding.SetGuid == SetGuid;
	});
}

FUAFSetGuid UAbstractSkeletonSetBinding::GetBoneSet(const FName BoneName)
{
	const FAbstractSkeleton_BoneBinding* const Binding = BoneBindings.FindByPredicate([&](const FAbstractSkeleton_BoneBinding& Binding)
	{
		return Binding.BoneName == BoneName;
	});

	return Binding ? Binding->SetGuid : FUAFSetGuid();
}

const TConstArrayView<FAbstractSkeleton_BoneBinding> UAbstractSkeletonSetBinding::GetBoneBindings() const
{
	return BoneBindings;
}

// Attribute Bindings

void UAbstractSkeletonSetBinding::AddDefaultAttributes()
{
	if (!ContainsAttribute(UE::Anim::IAnimRootMotionProvider::AttributeName))
	{
		AddAttributeToSet(UE::Anim::IAnimRootMotionProvider::AttributeName, FTransformAnimationAttribute::StaticStruct(), FUAFSetGuid());
	}
}

bool UAbstractSkeletonSetBinding::AddAttributeToSet(const FName AttributeName, const TNonNullPtr<const UScriptStruct> AttributeType, const FUAFSetGuid& SetGuid)
{
	if (IsAttributeInSet(AttributeName))
	{
		return false; // Already exists in a named set
	}

	if (SetGuid.IsValid())
	{
		if (!SetCollection || !SetCollection->HasSet(SetGuid))
		{
			return false; // Set does not exist
		}

		if (IsAttributeInSet(AttributeName, FUAFSetGuid()))
		{
			// Our attribute existed in the everything set, update it
			return SetAttributeSet(AttributeName, SetGuid);
		}
	}

	if (IsAttributeInSet(AttributeName, FUAFSetGuid()))
	{
		return false;	// Already exists in the everything set
	}

	Modify();

	AttributeBindings.Emplace(AttributeName, AttributeType, SetGuid);

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::RemoveAttributeFromSet(const FName AttributeName)
{
	const int32 BindingIndex = AttributeBindings.IndexOfByPredicate([AttributeName](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.AttributeName == AttributeName;
	});

	if (BindingIndex == INDEX_NONE)
	{
		return false;
	}

	Modify();

	FAbstractSkeleton_AttributeBinding& Binding = AttributeBindings[BindingIndex];

	if (!Binding.SetGuid.IsValid())
	{
		AttributeBindings.RemoveAtSwap(BindingIndex);
	}
	else
	{
		Binding.SetGuid = FUAFSetGuid();
	}

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::RemoveAllFromSet(const FUAFSetGuid& SetGuid)
{
	Modify();

	int32 bCountRemoved = 0;

	bCountRemoved += BoneBindings.RemoveAll([&](const FAbstractSkeleton_BoneBinding& Binding)
	{
		return Binding.SetGuid == SetGuid;
	});

	bCountRemoved += AttributeBindings.RemoveAll([&](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.SetGuid == SetGuid;
	});

	if (bCountRemoved > 0)
	{
		OnBindingsChanged();
		return true;
	}

	return false;
}

bool UAbstractSkeletonSetBinding::SetAttributeSet(const FName AttributeName, const FUAFSetGuid& SetGuid)
{
	if (SetGuid.IsValid() && (!SetCollection || !SetCollection->HasSet(SetGuid)))
	{
		return false; // Set does not exist
	}

	FAbstractSkeleton_AttributeBinding* const Binding = FindAttributeBinding(AttributeName);

	if (Binding == nullptr)
	{
		return false;
	}

	if (Binding->SetGuid == SetGuid)
	{
		return true; // Ignore calls to set identical data
	}

	Modify();

	Binding->SetGuid = SetGuid;

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::SetAttributeType(const FName AttributeName, const TNonNullPtr<const UScriptStruct> AttributeType)
{
	FAbstractSkeleton_AttributeBinding* const Binding = FindAttributeBinding(AttributeName);

	if (Binding == nullptr)
	{
		return false;
	}

	if (Binding->GetAttributeType() == AttributeType.Get())
	{
		return true; // Ignore calls to set identical data
	}

	Modify();

	Binding->SetAttributeType(AttributeType);

	OnBindingsChanged();

	return true;
}

bool UAbstractSkeletonSetBinding::RenameAttribute(const FName AttributeName, const FName NewAttributeName)
{
	if (AttributeName == NewAttributeName)
	{
		return true; // Ignore calls to set identical data
	}

	if (NewAttributeName.IsNone() || ContainsAttribute(NewAttributeName))
	{
		return false;
	}

	FAbstractSkeleton_AttributeBinding* const Binding = FindAttributeBinding(AttributeName);

	if (Binding == nullptr)
	{
		return false;
	}

	Modify();

	Binding->AttributeName = NewAttributeName;

	OnBindingsChanged();

	return true;
}

FAbstractSkeleton_AttributeBinding* UAbstractSkeletonSetBinding::FindAttributeBinding(const FName AttributeName)
{
	return AttributeBindings.FindByPredicate([AttributeName](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.AttributeName == AttributeName;
	});
}

[[nodiscard]] bool UAbstractSkeletonSetBinding::ContainsAttribute(const FName AttributeName) const
{
	return AttributeBindings.ContainsByPredicate([AttributeName](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.AttributeName == AttributeName;
	});
}

bool UAbstractSkeletonSetBinding::IsAttributeInSet(const FName AttributeName) const
{
	return AttributeBindings.ContainsByPredicate([AttributeName](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.AttributeName == AttributeName && Binding.SetGuid.IsValid();
	});
}

bool UAbstractSkeletonSetBinding::IsAttributeInSet(const FName AttributeName, const FUAFSetGuid& SetGuid) const
{
	return AttributeBindings.ContainsByPredicate([AttributeName, &SetGuid](const FAbstractSkeleton_AttributeBinding& Binding)
	{
		return Binding.AttributeName == AttributeName && Binding.SetGuid == SetGuid;
	});
}

const TConstArrayView<FAbstractSkeleton_AttributeBinding> UAbstractSkeletonSetBinding::GetAttributeBindings() const
{
	return AttributeBindings;
}

void UAbstractSkeletonSetBinding::ClearBindings()
{
	BoneBindings.Empty();
	AttributeBindings.Empty();

	OnBindingsChanged();
}

void UAbstractSkeletonSetBinding::OnBindingsChanged()
{
	ResetAttributeSchemas();

#if WITH_EDITOR
	// Notify external listeners a change has been made
	OnBindingsChangedDelegate.Broadcast();
#endif
}

UUAFAttributeSchema* UAbstractSkeletonSetBinding::GetOrAddAttributeSchema(const USkeletalMesh* SkeletalMesh) const
{
	if (SkeletalMesh != nullptr && SkeletalMesh->GetSkeleton() != Skeleton)
	{
		UE_LOGF(LogAnimation, Error, "Cannot use set binding %ls with skeletal mesh %ls whose skeleton does not match the set binding's skeleton.", *GetName(), *SkeletalMesh->GetName());
		return nullptr;
	}

	UUAFAttributeSchema* Schema = nullptr;

	{
		UE::TReadScopeLock Lock(SchemaLock);

		if (SkeletalMesh == nullptr)
		{
			Schema = SkeletonSchema.Get();
		}
		else if (const TObjectPtr<UUAFAttributeSchema>* MeshSchema = MeshSchemas.Find(SkeletalMesh))
		{
			Schema = MeshSchema->Get();
		}
	}

	if (Schema != nullptr)
	{
		return Schema;
	}

	UUAFAttributeSchema* BakedSchema = nullptr;

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UAbstractSkeletonSetBinding::BakeAttributeSchema);

		BakedSchema = UE::UAF::MakeAttributeSchema(this, SkeletalMesh);
	}

	if (BakedSchema != nullptr)
	{
		// See the FGCScopeGuard comment on AddReferencedObjects
		FGCScopeGuard GCGuard;

		{
			UE::TWriteScopeLock Lock(SchemaLock);

			if (SkeletalMesh == nullptr)
			{
				if (SkeletonSchema == nullptr)
				{
					SkeletonSchema = BakedSchema;
				}

				Schema = SkeletonSchema;
			}
			else
			{
				TObjectPtr<UUAFAttributeSchema>& MeshSchema = MeshSchemas.FindOrAdd(SkeletalMesh);

				if (MeshSchema == nullptr)
				{
					MeshSchema = BakedSchema;
				}

				Schema = MeshSchema;
			}
		}

		// Registering keeps us out of the post garbage collection prune until we have something to prune.
		UE::UAF::RegisterSchemaOwner(this);

		if (!IsInGameThread())
		{
			(void)BakedSchema->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
		}
	}

	return Schema;
}

void UAbstractSkeletonSetBinding::ResetAttributeSchemas() const
{
	// TODO: It is possible to throw away a schema when a USkeletalMesh unloads only to regenerate it with identical contents.
	// In this case the sets will be identical but the pointers will be different which will cause transformers to fail their checks.
	// We should use some hash.

	bool bHasStoredSchema = false;

	{
		UE::TReadScopeLock Lock(SchemaLock);

		bHasStoredSchema = SkeletonSchema != nullptr || !MeshSchemas.IsEmpty();
	}

	if (bHasStoredSchema)
	{
		// See the FGCScopeGuard comment on AddReferencedObjects
		FGCScopeGuard GCGuard;

		{
			UE::TWriteScopeLock Lock(SchemaLock);

			SkeletonSchema = nullptr;
			MeshSchemas.Empty();
		}

		UE::UAF::UnregisterSchemaOwner(this);
	}
}

void UAbstractSkeletonSetBinding::PruneAttributeSchemas() const
{
	check(IsInGameThread());

	bool bHasStaleEntry = false;
	bool bStoreIsEmpty = false;

	// Fast path: have any skeletal meshes unloaded?
	{
		UE::TReadScopeLock Lock(SchemaLock);

		bHasStaleEntry = Algo::AnyOf(MeshSchemas, [](const TPair<TObjectKey<USkeletalMesh>, TObjectPtr<UUAFAttributeSchema>>& Pair)
		{
			return Pair.Key.ResolveObjectPtr() == nullptr;
		});

		bStoreIsEmpty = MeshSchemas.IsEmpty() && SkeletonSchema == nullptr;
	}

	// Remove all schemas tied to skeletal meshes that have now unloaded
	if (bHasStaleEntry)
	{
		UE::TWriteScopeLock Lock(SchemaLock);

		for (auto It = MeshSchemas.CreateIterator(); It; ++It)
		{
			if (It.Key().ResolveObjectPtr() == nullptr)
			{
				It.RemoveCurrent();
			}
		}

		bStoreIsEmpty = MeshSchemas.IsEmpty() && SkeletonSchema == nullptr;
	}

	// Drop off the prune list whenever the store is empty, however it came to be empty
	if (bStoreIsEmpty)
	{
		UE::UAF::UnregisterSchemaOwner(this);
	}
}

#if WITH_EDITOR

void UAbstractSkeletonSetBinding::RegisterSkeletonDelegates()
{
	if (Skeleton)
	{
		Skeleton->RegisterOnSkeletonHierarchyChanged(USkeleton::FOnSkeletonHierarchyChanged::CreateUObject(this, &UAbstractSkeletonSetBinding::OnSkeletonChanged));
		Skeleton->RegisterOnReferenceSkeletonChanged(USkeleton::FOnReferenceSkeletonChanged::CreateUObject(this, &UAbstractSkeletonSetBinding::OnSkeletonChanged));
	}
}

void UAbstractSkeletonSetBinding::UnregisterSkeletonDelegates()
{
	if (Skeleton)
	{
		Skeleton->UnregisterOnSkeletonHierarchyChanged(this);
		Skeleton->UnregisterOnReferenceSkeletonChanged(this);
	}
}

void UAbstractSkeletonSetBinding::RegisterSetCollectionDelegates()
{
	if (SetCollection)
	{
		SetCollectionChangedHandle = SetCollection->RegisterOnSetsChanged(FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &UAbstractSkeletonSetBinding::OnSetCollectionChanged));
	}
}

void UAbstractSkeletonSetBinding::UnregisterSetCollectionDelegates()
{
	if (SetCollection)
	{
		SetCollection->UnregisterOnSetsChanged(SetCollectionChangedHandle);
	}
}

void UAbstractSkeletonSetBinding::FilterOrphanedBindings()
{
	Modify();

	TSet<FUAFSetGuid> ValidSetGuids;

	// While 'None' is not a valid set name, it is used internally
	// to contain known unbound attributes
	ValidSetGuids.Add(FUAFSetGuid());

	if (SetCollection)
	{
		for (const FUAFSet& Set : SetCollection->GetSetHierarchy())
		{
			ValidSetGuids.Add(Set.Guid);
		}
	}

	int32 CountRemoved = 0;

	CountRemoved += BoneBindings.RemoveAll([&](FAbstractSkeleton_BoneBinding& Binding)
	{
		return !ValidSetGuids.Contains(Binding.SetGuid);
	});

	CountRemoved += AttributeBindings.RemoveAll([&](FAbstractSkeleton_AttributeBinding& Binding)
	{
		return !ValidSetGuids.Contains(Binding.SetGuid);
	});

	if (CountRemoved > 0)
	{
		UE_LOGF(LogAnimation, Warning, "Removed %d bindings whilst loading '%ls' due to those sets no longer existing in Set Collection '%ls'",
			CountRemoved,
			*GetFullName(),
			SetCollection ? *SetCollection->GetFullName() : TEXT("None"));
	}

	OnBindingsChanged();
}

#endif // WITH_EDITOR

bool UAbstractSkeletonSetBinding::SetSkeleton(const TObjectPtr<USkeleton> InSkeleton)
{
	if (Skeleton == InSkeleton)
	{
		// Ignore calls to set identical data
		return true;
	}

#if WITH_EDITOR
	UnregisterSkeletonDelegates();
#endif

	Modify();
	Skeleton = InSkeleton;
	ClearBindings();

#if WITH_EDITOR
	RegisterSkeletonDelegates();
#endif

	return true;
}

TObjectPtr<USkeleton> UAbstractSkeletonSetBinding::GetSkeleton() const
{
	return Skeleton;
}

bool UAbstractSkeletonSetBinding::SetSetCollection(const TObjectPtr<UAbstractSkeletonSetCollection> InSetCollection)
{
	if (SetCollection == InSetCollection)
	{
		// Ignore calls to set identical data
		return true;
	}

#if WITH_EDITOR
	UnregisterSetCollectionDelegates();
#endif

	SetCollection = InSetCollection;
	ClearBindings();

#if WITH_EDITOR
	RegisterSetCollectionDelegates();
#endif

	return true;
}

TObjectPtr<const UAbstractSkeletonSetCollection> UAbstractSkeletonSetBinding::GetSetCollection() const
{
	return SetCollection;
}

#if WITH_EDITOR

void UAbstractSkeletonSetBinding::OnSkeletonChanged()
{
	ResetAttributeSchemas();

#if WITH_EDITOR
	// Notify external listeners a change has been made
	OnSkeletonChangedDelegate.Broadcast();
#endif
}

void UAbstractSkeletonSetBinding::OnSetCollectionChanged()
{
	FilterOrphanedBindings();
	OnBindingsChanged();
}

FDelegateHandle UAbstractSkeletonSetBinding::RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnBindingsChangedDelegate.Add(InDelegate);
}

bool UAbstractSkeletonSetBinding::UnregisterOnBindingsChanged(const FDelegateHandle InHandle)
{
	return OnBindingsChangedDelegate.Remove(InHandle);
}

FDelegateHandle UAbstractSkeletonSetBinding::RegisterOnSkeletonChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate)
{
	return OnSkeletonChangedDelegate.Add(InDelegate);
}

bool UAbstractSkeletonSetBinding::UnregisterOnSkeletonChanged(const FDelegateHandle InHandle)
{
	return OnSkeletonChangedDelegate.Remove(InHandle);
}

#endif // WITH_EDITOR
