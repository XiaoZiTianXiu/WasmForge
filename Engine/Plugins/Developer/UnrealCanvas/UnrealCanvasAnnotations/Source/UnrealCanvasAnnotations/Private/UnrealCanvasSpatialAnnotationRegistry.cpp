// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationRegistry.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	UUnrealCanvasSpatialAnnotationRegistry* FindRegistry(const UUnrealCanvasSpatialAnnotationComponent* Component)
	{
		UWorld* World = Component ? Component->GetWorld() : nullptr;
		return World ? World->GetSubsystem<UUnrealCanvasSpatialAnnotationRegistry>() : nullptr;
	}

	/** Returns true when the primitive's custom depth settings match the mark of an annotation group. */
	bool LooksMarked(const UPrimitiveComponent& Primitive)
	{
		const int32 FirstStencil = UnrealCanvasAnnotationGroups::StencilValue(EUnrealCanvasAnnotationGroup::Group1);
		return Primitive.bRenderCustomDepth
			&& Primitive.CustomDepthStencilValue >= FirstStencil
			&& Primitive.CustomDepthStencilValue < FirstStencil + UnrealCanvasAnnotationGroups::Count;
	}

	/** Sets the primitive's custom depth settings without dirtying its package. */
	void ApplyCustomDepth(UPrimitiveComponent& Primitive, bool bRenderCustomDepth, int32 StencilValue)
	{
		// Both setters return early on an unchanged value, and neither calls Modify.
		Primitive.SetRenderCustomDepth(bRenderCustomDepth);
		Primitive.SetCustomDepthStencilValue(StencilValue);
	}
}

UUnrealCanvasSpatialAnnotationRegistry::FOnAnnotationsChanged UUnrealCanvasSpatialAnnotationRegistry::AnnotationsChangedDelegate;

UUnrealCanvasSpatialAnnotationRegistry::FOnAnnotationsChanged::RegistrationType& UUnrealCanvasSpatialAnnotationRegistry::OnAnnotationsChanged()
{
	return AnnotationsChangedDelegate;
}

void UUnrealCanvasSpatialAnnotationRegistry::Add(UUnrealCanvasSpatialAnnotationComponent* Component)
{
	if (UUnrealCanvasSpatialAnnotationRegistry* Registry = FindRegistry(Component))
	{
		Registry->Components.Add(Component);
		AnnotationsChangedDelegate.Broadcast(Registry->GetWorld());
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::Remove(UUnrealCanvasSpatialAnnotationComponent* Component)
{
	if (UUnrealCanvasSpatialAnnotationRegistry* Registry = FindRegistry(Component))
	{
		Registry->Components.Remove(Component);
		AnnotationsChangedDelegate.Broadcast(Registry->GetWorld());
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::SetMarkedPrimitives(UUnrealCanvasSpatialAnnotationComponent& Annotation, TConstArrayView<UPrimitiveComponent*> Primitives, int32 StencilValue)
{
	if (UUnrealCanvasSpatialAnnotationRegistry* Registry = FindRegistry(&Annotation))
	{
		// An unregistered annotation would keep its marks forever, as only OnUnregister releases them.
		Registry->SetMarks(&Annotation, Annotation.IsRegistered() ? Primitives : TConstArrayView<UPrimitiveComponent*>(), StencilValue);
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::ReleaseMarkedPrimitives(UUnrealCanvasSpatialAnnotationComponent& Annotation)
{
	if (UUnrealCanvasSpatialAnnotationRegistry* Registry = FindRegistry(&Annotation))
	{
		Registry->SetMarks(&Annotation, {}, 0);
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::GetUnmarkedCustomDepth(const UPrimitiveComponent& Primitive, bool& bOutRenderCustomDepth, int32& OutStencilValue)
{
	bOutRenderCustomDepth = Primitive.bRenderCustomDepth;
	OutStencilValue = Primitive.CustomDepthStencilValue;

	const UWorld* World = Primitive.GetWorld();
	const UUnrealCanvasSpatialAnnotationRegistry* Registry = World ? World->GetSubsystem<UUnrealCanvasSpatialAnnotationRegistry>() : nullptr;
	if (!Registry)
	{
		return;
	}
	const FMarkedPrimitiveKey Key{ Primitive.GetOwner(), Primitive.GetFName() };
	const FMarkedPrimitive* Record = Registry->MarkedPrimitives.Find(Key);
	if (!Record)
	{
		// A renamed primitive keeps its record under its old name until the next marking refresh.
		for (const TPair<FMarkedPrimitiveKey, FMarkedPrimitive>& Pair : Registry->MarkedPrimitives)
		{
			if (Pair.Value.Primitive.Get(/*bEvenIfGarbage*/ true) == &Primitive)
			{
				Record = &Pair.Value;
				break;
			}
		}
	}
	if (Record)
	{
		bOutRenderCustomDepth = Record->bRenderCustomDepth;
		OutStencilValue = Record->StencilValue;
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::SetMarks(const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& AnnotationKey, TConstArrayView<UPrimitiveComponent*> Primitives, int32 StencilValue)
{
	// Taken out while the marks change, so that PruneMarkers sees only the other annotations' keys.
	TSet<FMarkedPrimitiveKey> OldKeys;
	MarksByAnnotation.RemoveAndCopyValue(AnnotationKey, OldKeys);

	TSet<FMarkedPrimitiveKey> NewKeys;
	NewKeys.Reserve(Primitives.Num());
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		AActor* Owner = IsValid(Primitive) ? Primitive->GetOwner() : nullptr;
		if (!Primitive || !Owner)
		{
			continue;
		}
		const FMarkedPrimitiveKey Key{ Owner, Primitive->GetFName() };
		FMarkedPrimitive* Record = FindMarkedPrimitive(Key, *Primitive, OldKeys);
		if (!Record)
		{
			Record = &MarkedPrimitives.Add(Key);
			Record->bRenderCustomDepth = Primitive->bRenderCustomDepth;
			Record->StencilValue = Primitive->CustomDepthStencilValue;
		}
		else if (!LooksMarked(*Primitive))
		{
			// The user or an undo changed the settings after they were marked, so these are the settings to put back.
			// Settings that look like a mark can be an old copy of one, so they are ignored.
			Record->bRenderCustomDepth = Primitive->bRenderCustomDepth;
			Record->StencilValue = Primitive->CustomDepthStencilValue;
		}
		Record->Primitive = Primitive;
		PruneMarkers(*Record, Key, AnnotationKey);
		Record->Markers.AddUnique(AnnotationKey);
		// One annotation writes per primitive, so two groups do not swap the stencil on every refresh.
		if (Record->Markers[0] == AnnotationKey)
		{
			ApplyCustomDepth(*Primitive, true, StencilValue);
		}
		NewKeys.Add(Key);
	}

	for (const FMarkedPrimitiveKey& OldKey : OldKeys)
	{
		if (!NewKeys.Contains(OldKey))
		{
			Unmark(OldKey, AnnotationKey);
		}
	}

	if (!NewKeys.IsEmpty())
	{
		MarksByAnnotation.Add(AnnotationKey, MoveTemp(NewKeys));
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::Unmark(const FMarkedPrimitiveKey& Key, const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& Annotation)
{
	FMarkedPrimitive* Record = MarkedPrimitives.Find(Key);
	if (!Record)
	{
		return;
	}
	Record->Markers.Remove(Annotation);
	PruneMarkers(*Record, Key, TObjectKey<UUnrealCanvasSpatialAnnotationComponent>());
	if (!Record->Markers.IsEmpty())
	{
		// The next marker writes its own stencil on its next refresh.
		return;
	}
	UPrimitiveComponent* Primitive = FindPrimitive(Key, *Record);
	if (Primitive && !IsValid(Primitive))
	{
		// An undo of the delete brings back the marked settings from the transaction, so the saved ones are needed until then.
		// The record stays with no marker, and RestoreRevivedPrimitives checks it.
		return;
	}
	if (Primitive)
	{
		ApplyCustomDepth(*Primitive, Record->bRenderCustomDepth, Record->StencilValue);
	}
	MarkedPrimitives.Remove(Key);
}

void UUnrealCanvasSpatialAnnotationRegistry::RestoreRevivedPrimitives()
{
	for (auto It = MarkedPrimitives.CreateIterator(); It; ++It)
	{
		const FMarkedPrimitive& Record = It.Value();
		// Only a deleted primitive keeps a record with no marker.
		if (!Record.Markers.IsEmpty())
		{
			continue;
		}
		UPrimitiveComponent* Primitive = FindPrimitive(It.Key(), Record);
		if (Primitive && !IsValid(Primitive))
		{
			// Still deleted.
			continue;
		}
		if (Primitive)
		{
			ApplyCustomDepth(*Primitive, Record.bRenderCustomDepth, Record.StencilValue);
		}
		It.RemoveCurrent();
	}
}

UUnrealCanvasSpatialAnnotationRegistry::FMarkedPrimitive* UUnrealCanvasSpatialAnnotationRegistry::FindMarkedPrimitive(
	const FMarkedPrimitiveKey& Key,
	UPrimitiveComponent& Primitive,
	const TSet<FMarkedPrimitiveKey>& OldKeys)
{
	if (FMarkedPrimitive* Record = MarkedPrimitives.Find(Key))
	{
		return Record;
	}
	for (const FMarkedPrimitiveKey& OldKey : OldKeys)
	{
		FMarkedPrimitive* OldRecord = MarkedPrimitives.Find(OldKey);
		if (OldRecord && OldRecord->Primitive.Get(/*bEvenIfGarbage*/ true) == &Primitive)
		{
			FMarkedPrimitive Renamed = MoveTemp(*OldRecord);
			MarkedPrimitives.Remove(OldKey);
			return &MarkedPrimitives.Add(Key, MoveTemp(Renamed));
		}
	}
	return nullptr;
}

void UUnrealCanvasSpatialAnnotationRegistry::PruneMarkers(
	FMarkedPrimitive& Record,
	const FMarkedPrimitiveKey& Key,
	const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& Exempt) const
{
	// This also drops markers that are gone, and markers that listed the primitive under its name before a rename.
	Record.Markers.RemoveAll([this, &Key, &Exempt](const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& Marker)
	{
		if (Marker == Exempt)
		{
			return false;
		}
		const TSet<FMarkedPrimitiveKey>* MarkerKeys = MarksByAnnotation.Find(Marker);
		return !Marker.ResolveObjectPtr() || !MarkerKeys || !MarkerKeys->Contains(Key);
	});
}

UPrimitiveComponent* UUnrealCanvasSpatialAnnotationRegistry::FindPrimitive(const FMarkedPrimitiveKey& Key, const FMarkedPrimitive& Record)
{
	UPrimitiveComponent* Marked = Record.Primitive.Get(/*bEvenIfGarbage*/ true);
	if (IsValid(Marked) && Marked->GetFName() == Key.ComponentName)
	{
		return Marked;
	}
	// A component that replaced the marked one, as when a construction script runs again, has the same owner and name.
	if (AActor* Owner = Key.Owner.ResolveObjectPtr())
	{
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Owner);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (IsValid(Primitive) && Primitive->GetFName() == Key.ComponentName)
			{
				return Primitive;
			}
		}
	}
	// No primitive has that name now. The marked primitive was renamed, or it was deleted and an undo can bring it back.
	return Marked;
}

void UUnrealCanvasSpatialAnnotationRegistry::GetAnnotations(TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
{
	const int32 FirstAdded = Out.Num();
	Out.Reserve(FirstAdded + Components.Num());
	for (auto It = Components.CreateIterator(); It; ++It)
	{
		if (UUnrealCanvasSpatialAnnotationComponent* Component = It->ResolveObjectPtr())
		{
			Out.Add(Component);
		}
		else
		{
			// A component that skipped its unregister also skipped releasing its marks.
			SetMarks(*It, {}, 0);
			It.RemoveCurrent();
		}
	}
	RestoreRevivedPrimitives();

	// TSet order shifts as removals free slots for later adds, so callers would see annotations reorder.
	TArrayView<UUnrealCanvasSpatialAnnotationComponent*> Added(Out.GetData() + FirstAdded, Out.Num() - FirstAdded);
	Added.Sort([](const UUnrealCanvasSpatialAnnotationComponent& A, const UUnrealCanvasSpatialAnnotationComponent& B)
	{
		// Blueprint-templated components share an Id, so Sort being unstable needs a second key.
		return A.Id == B.Id ? A.GetPathName() < B.GetPathName() : A.Id < B.Id;
	});
}

void UUnrealCanvasSpatialAnnotationRegistry::FindAnnotationsTargeting(const AActor* Actor, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
{
	if (!Actor)
	{
		return;
	}
	TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
	GetAnnotations(All);
	for (UUnrealCanvasSpatialAnnotationComponent* Component : All)
	{
		if (Component->HasTarget() && Component->GetResolvedTargetActor() == Actor)
		{
			Out.Add(Component);
		}
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::MarkAllTargetsDirty()
{
	for (const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& AnnotationKey : Components)
	{
		if (UUnrealCanvasSpatialAnnotationComponent* Component = AnnotationKey.ResolveObjectPtr())
		{
			Component->MarkTargetDirty();
		}
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UUnrealCanvasSpatialAnnotationRegistry::HandleLevelChanged);
	LevelRemovedHandle = FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &UUnrealCanvasSpatialAnnotationRegistry::HandleLevelChanged);
#if WITH_EDITOR
	if (GEngine)
	{
		// Covers World Partition loading regions and undoing the deletion of a target.
		ActorAddedHandle = GEngine->OnLevelActorAdded().AddUObject(this, &UUnrealCanvasSpatialAnnotationRegistry::HandleActorChanged);
		ActorDeletedHandle = GEngine->OnLevelActorDeleted().AddUObject(this, &UUnrealCanvasSpatialAnnotationRegistry::HandleActorChanged);
	}
#endif
}

void UUnrealCanvasSpatialAnnotationRegistry::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	FWorldDelegates::LevelRemovedFromWorld.Remove(LevelRemovedHandle);
#if WITH_EDITOR
	if (GEngine)
	{
		GEngine->OnLevelActorAdded().Remove(ActorAddedHandle);
		GEngine->OnLevelActorDeleted().Remove(ActorDeletedHandle);
	}
#endif
	Super::Deinitialize();
}

void UUnrealCanvasSpatialAnnotationRegistry::HandleLevelChanged(ULevel* /*Level*/, UWorld* World)
{
	if (World == GetWorld())
	{
		MarkAllTargetsDirty();
	}
}

void UUnrealCanvasSpatialAnnotationRegistry::HandleActorChanged(AActor* Actor)
{
	if (Actor && Actor->GetWorld() == GetWorld())
	{
		MarkAllTargetsDirty();
	}
}
