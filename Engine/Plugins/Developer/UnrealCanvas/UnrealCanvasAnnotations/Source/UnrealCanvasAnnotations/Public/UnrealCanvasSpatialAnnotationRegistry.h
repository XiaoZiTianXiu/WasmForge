// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Delegates/Delegate.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UnrealCanvasSpatialAnnotationRegistry.generated.h"

class AActor;
class ULevel;
class UPrimitiveComponent;
class UUnrealCanvasSpatialAnnotationComponent;
class UWorld;

// Exists so callers never sweep the whole actor list to find annotations.
UCLASS()
class UNREALCANVASANNOTATIONS_API UUnrealCanvasSpatialAnnotationRegistry : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Event type of OnAnnotationsChanged. Its parameter is the world whose annotations changed. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnAnnotationsChanged, UWorld*);

	static void Add(UUnrealCanvasSpatialAnnotationComponent* Component);
	static void Remove(UUnrealCanvasSpatialAnnotationComponent* Component);

	/** Returns the event broadcast when an annotation is added to or removed from any world, PIE included. */
	static FOnAnnotationsChanged::RegistrationType& OnAnnotationsChanged();

	/**
	 * Marks Primitives with StencilValue for Annotation, and unmarks the primitives it marked before that are not in Primitives.
	 * The first annotation to mark a primitive saves the primitive's custom depth settings. The last one to unmark it puts them back.
	 * A component that replaces a marked one under the same name, or comes back through an undo, gets the saved settings back.
	 * Changes the primitives in memory only. Call ReleaseMarkedPrimitives before their package is saved.
	 */
	static void SetMarkedPrimitives(UUnrealCanvasSpatialAnnotationComponent& Annotation, TConstArrayView<UPrimitiveComponent*> Primitives, int32 StencilValue);

	/** Unmarks every primitive that Annotation marks. */
	static void ReleaseMarkedPrimitives(UUnrealCanvasSpatialAnnotationComponent& Annotation);

	/**
	 * Returns the custom depth settings that Primitive had before an annotation marked it, or its current settings when
	 * nothing marks it. A copy of a marked primitive needs these settings to be clean.
	 */
	static void GetUnmarkedCustomDepth(const UPrimitiveComponent& Primitive, bool& bOutRenderCustomDepth, int32& OutStencilValue);

	// Non-const: prunes entries whose component died without unregistering.
	// Also restores the primitives that an undo brought back.
	void GetAnnotations(TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out);

	/** Appends the annotations whose resolved target is Actor or one of its components. */
	void FindAnnotationsTargeting(const AActor* Actor, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out);

	/** Makes every annotation resolve its target again on its next refresh. */
	void MarkAllTargetsDirty();

	//~ Begin USubsystem Interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem Interface

private:
	/** Key of a marked primitive. The owner and the name stay the same when the component object is replaced. */
	struct FMarkedPrimitiveKey
	{
		/** Actor that owns the primitive. */
		TObjectKey<AActor> Owner;

		/** Name of the primitive component. */
		FName ComponentName;

		friend bool operator==(const FMarkedPrimitiveKey& A, const FMarkedPrimitiveKey& B)
		{
			return A.Owner == B.Owner && A.ComponentName == B.ComponentName;
		}

		friend uint32 GetTypeHash(const FMarkedPrimitiveKey& Key)
		{
			return HashCombineFast(GetTypeHash(Key.Owner), GetTypeHash(Key.ComponentName));
		}
	};

	/** Saved custom depth settings of a marked primitive, and the annotations that mark it. */
	struct FMarkedPrimitive
	{
		/** Primitive as last marked. */
		TWeakObjectPtr<UPrimitiveComponent> Primitive;

		/**
		 * Annotations that mark the primitive. The first one writes its stencil.
		 * The list is empty only while the primitive is deleted. The record then waits for an undo that brings the primitive back.
		 */
		TArray<TObjectKey<UUnrealCanvasSpatialAnnotationComponent>, TInlineAllocator<1>> Markers;

		/** Custom depth stencil value of the primitive before it was marked. */
		int32 StencilValue = 0;

		/** True when the primitive rendered custom depth before it was marked. */
		bool bRenderCustomDepth = false;
	};

	/** Marks every target dirty when a level of this world is added or removed. */
	void HandleLevelChanged(ULevel* Level, UWorld* World);

	/** Marks every target dirty when an actor of this world is added or deleted. */
	void HandleActorChanged(AActor* Actor);

	/** Implements SetMarkedPrimitives for an annotation of this world. Releases all its marks when Primitives is empty. */
	void SetMarks(const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& AnnotationKey, TConstArrayView<UPrimitiveComponent*> Primitives, int32 StencilValue);

	/**
	 * Removes Annotation from the markers of the primitive at Key.
	 * When no marker is left, puts the saved settings back, or keeps them while the primitive is deleted.
	 */
	void Unmark(const FMarkedPrimitiveKey& Key, const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& Annotation);

	/**
	 * Finds the saved settings of Primitive under Key, or under one of OldKeys when Primitive was renamed.
	 * Moves settings found under an old key to Key. Returns null when Primitive has no saved settings.
	 */
	FMarkedPrimitive* FindMarkedPrimitive(const FMarkedPrimitiveKey& Key, UPrimitiveComponent& Primitive, const TSet<FMarkedPrimitiveKey>& OldKeys);

	/** Removes the markers of Record that no longer list Key, except Exempt. */
	void PruneMarkers(FMarkedPrimitive& Record, const FMarkedPrimitiveKey& Key, const TObjectKey<UUnrealCanvasSpatialAnnotationComponent>& Exempt) const;

	/** Puts the saved settings back on deleted primitives that came back, and drops the saved settings of primitives that are gone. */
	void RestoreRevivedPrimitives();

	/** Returns the primitive that the saved settings at Key belong to now. Can return a deleted primitive that an undo can bring back. */
	static UPrimitiveComponent* FindPrimitive(const FMarkedPrimitiveKey& Key, const FMarkedPrimitive& Record);

	/** Delegate behind OnAnnotationsChanged. */
	static FOnAnnotationsChanged AnnotationsChangedDelegate;

	TSet<TObjectKey<UUnrealCanvasSpatialAnnotationComponent>> Components;

	/** Saved settings of each marked primitive in this world. */
	TMap<FMarkedPrimitiveKey, FMarkedPrimitive> MarkedPrimitives;

	/** Keys of the primitives that each annotation marks. */
	TMap<TObjectKey<UUnrealCanvasSpatialAnnotationComponent>, TSet<FMarkedPrimitiveKey>> MarksByAnnotation;

	FDelegateHandle LevelAddedHandle;
	FDelegateHandle LevelRemovedHandle;
	FDelegateHandle ActorAddedHandle;
	FDelegateHandle ActorDeletedHandle;
};
