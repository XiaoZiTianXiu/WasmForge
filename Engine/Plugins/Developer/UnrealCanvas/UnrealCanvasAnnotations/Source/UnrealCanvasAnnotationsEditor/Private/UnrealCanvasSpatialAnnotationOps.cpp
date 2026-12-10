// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationRegistry.h"
#include "UnrealCanvasSpatialAnnotationsSettings.h"
#include "UnrealCanvasSpatialAnnotationTargetActor.h"

#include "Editor.h"
#include "EditorModeManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "LevelEditorViewport.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "SceneView.h"
#include "Selection.h"
#include "UObject/Package.h"
#include "SceneCaptureService.h"
#include "UnrealCanvasGBufferCapture.h"
#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ScopedTransaction.h"
#include "Engine/Engine.h"
#include "Misc/ScopeExit.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotation"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasAnnotationOps, Log, All);

DEFINE_STAT(STAT_UnrealCanvasAnnotationTickGather);
DEFINE_STAT(STAT_UnrealCanvasAnnotationGather);
DEFINE_STAT(STAT_UnrealCanvasAnnotationsFound);

namespace UnrealCanvasSpatialAnnotation
{
	FGroupState& GroupState()
	{
		static FGroupState State;
		return State;
	}

	// ActiveGroup is stamped onto new annotations, so a hidden one makes the next annotation invisible.
	void ReconcileActiveGroup(FGroupState& State)
	{
		const int32 ActiveIdx = static_cast<int32>(State.ActiveGroup);
		if (ActiveIdx >= 0 && ActiveIdx < UnrealCanvasAnnotationGroups::Count && State.Visible[ActiveIdx])
		{
			return;
		}
		for (int32 i = 0; i < UnrealCanvasAnnotationGroups::Count; ++i)
		{
			if (State.Visible[i])
			{
				State.ActiveGroup = static_cast<EUnrealCanvasAnnotationGroup>(i);
				return;
			}
		}
		// Nothing visible: leave ActiveGroup alone -- the caller must show something before annotating.
	}

	void IsolateAnnotationGroup(int32 GroupNumber)
	{
		FGroupState& State = GroupState();
		for (int32 i = 0; i < UnrealCanvasAnnotationGroups::Count; ++i)
		{
			State.Visible[i] = (i + 1 == GroupNumber);
		}
		ReconcileActiveGroup(State);
	}

	void SetAllAnnotationGroupsVisible(bool bVisible)
	{
		FGroupState& State = GroupState();
		for (int32 i = 0; i < UnrealCanvasAnnotationGroups::Count; ++i)
		{
			State.Visible[i] = bVisible;
		}
		ReconcileActiveGroup(State);
	}

	void SetVisibleAnnotationGroups(const TArray<int32>& GroupNumbers)
	{
		FGroupState& State = GroupState();
		for (int32 i = 0; i < UnrealCanvasAnnotationGroups::Count; ++i)
		{
			State.Visible[i] = GroupNumbers.Contains(i + 1);
		}
		ReconcileActiveGroup(State);
	}

	UWorld* GetEditorWorld()
	{
		return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	}

	void CollectAnnotations(UWorld* World, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvasAnnotationGather);
		SCOPE_CYCLE_COUNTER(STAT_UnrealCanvasAnnotationGather);

		// The editor points the world context at a level before InitWorld creates its subsystems, and a
		// viewport repaint in that window reaches the label draw.
		if (!World || !World->IsInitialized())
		{
			return;
		}
		if (UUnrealCanvasSpatialAnnotationRegistry* Registry = World->GetSubsystem<UUnrealCanvasSpatialAnnotationRegistry>())
		{
			Registry->GetAnnotations(Out);
		}
	}

	UUnrealCanvasSpatialAnnotationComponent* FindAnnotationById(UWorld* World, const FGuid& Id)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (C && C->Id == Id)
			{
				return C;
			}
		}
		return nullptr;
	}

	int32 AllocateObjectId(UWorld* World)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		TSet<int32> Used;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (C && C->ObjectId > 0)
			{
				Used.Add(C->ObjectId);
			}
		}
		int32 Candidate = 1;
		while (Used.Contains(Candidate))
		{
			++Candidate;
		}
		return Candidate;
	}

	void EnsureObjectIdsAssigned(UWorld* World)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		EnsureObjectIdsAssigned(All);
	}

	/** Labels the annotation's actor after its ObjectId. Sequencer names the actor's binding after its label. */
	static void LabelAnnotationActor(const UUnrealCanvasSpatialAnnotationComponent* C)
	{
		AActor* Owner = C ? C->GetOwner() : nullptr;
		if (!C || !IsAnnotationActor(Owner))
		{
			return;
		}
		const FString Label = FString::Printf(TEXT("3D Annotation #%d"), C->ObjectId);
		if (Owner->GetActorLabel() != Label)
		{
			// Never dirties the level on its own; the label saves with the actor's next change.
			Owner->SetActorLabel(Label, /*bMarkDirty*/ false);
		}
	}

	void EnsureObjectIdsAssigned(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All)
	{
		TSet<int32> Used;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (C && C->ObjectId > 0)
			{
				Used.Add(C->ObjectId);
			}
		}
		int32 Next = 1;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (C && C->ObjectId <= 0)
			{
				while (Used.Contains(Next))
				{
					++Next;
				}
				C->ObjectId = Next;
				Used.Add(Next);
				LabelAnnotationActor(C);
			}
		}
	}

	FVector DefaultSpawnLocation()
	{
		const FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient;
		if (VC && VC->IsPerspective())
		{
			return VC->GetViewLocation() + VC->GetViewRotation().Vector() * 300.0f;
		}
		return FVector::ZeroVector;
	}

	bool IsAnnotationActor(const AActor* Actor)
	{
		return Actor && (Actor->IsA<AUnrealCanvasSpatialAnnotationActor>() || Actor->IsA<AUnrealCanvasSpatialAnnotationTargetActor>());
	}

	bool IsProxyAnnotation(const UUnrealCanvasSpatialAnnotationComponent* C)
	{
		const AActor* Owner = C ? C->GetOwner() : nullptr;
		return Owner && Owner->IsA<AUnrealCanvasSpatialAnnotationActor>();
	}

	bool IsInReadOnlyLevelInstance(const AActor* Actor)
	{
		return Actor && Actor->IsInLevelInstance() && !Actor->IsInEditLevelInstance();
	}

	bool CanAnnotateActor(const AActor* Actor)
	{
		if (!Actor || IsAnnotationActor(Actor) || IsInReadOnlyLevelInstance(Actor))
		{
			return false;
		}
		// An actor without a primitive component has nothing to mark in the matte.
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);
		return !Primitives.IsEmpty();
	}

	UUnrealCanvasSpatialAnnotationComponent* FindAnnotationForTarget(UWorld* World, AActor* Actor)
	{
		if (!Actor)
		{
			return nullptr;
		}
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (C && C->HasTarget() && C->GetResolvedTarget() == Actor)
			{
				return C;
			}
		}
		return nullptr;
	}

	void FindAnnotationsTargeting(UWorld* World, const AActor* Actor, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
	{
		if (!World || !World->IsInitialized())
		{
			return;
		}
		if (UUnrealCanvasSpatialAnnotationRegistry* Registry = World->GetSubsystem<UUnrealCanvasSpatialAnnotationRegistry>())
		{
			Registry->FindAnnotationsTargeting(Actor, Out);
		}
	}

	FBox GetAnnotationBounds(UUnrealCanvasSpatialAnnotationComponent* C)
	{
		if (!C)
		{
			return FBox(ForceInit);
		}
		if (C->HasTarget())
		{
			UObject* Resolved = C->GetResolvedTarget();
			if (const UPrimitiveComponent* Component = Cast<UPrimitiveComponent>(Resolved))
			{
				return Component->Bounds.GetBox();
			}
			const AActor* TargetActor = Cast<AActor>(Resolved);
			return TargetActor ? TargetActor->GetComponentsBoundingBox(true) : FBox(ForceInit);
		}
		const AActor* Owner = C->GetOwner();
		return Owner ? Owner->GetComponentsBoundingBox(true) : FBox(ForceInit);
	}

	void AssignStencilId(UUnrealCanvasSpatialAnnotationComponent* C)
	{
		if (C && C->HasTarget())
		{
			C->RefreshTargetMarking();
			return;
		}
		// A proxy marks its own mesh with stencil 0, which keeps it clickable while its main pass is off.
		AActor* Owner = C ? C->GetOwner() : nullptr;
		if (!C || !Owner)
		{
			return;
		}
		const int32 StencilId = (C->RenderPath == EUnrealCanvasAnnotationRenderPath::SceneStencil)
			? UnrealCanvasAnnotationGroups::StencilValue(C->Group)
			: 0;
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Owner);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			// Free to call every tick: both setters early-out on an unchanged value.
			if (Primitive)
			{
				Primitive->SetRenderCustomDepth(true);
				Primitive->SetCustomDepthStencilValue(StencilId);
			}
		}
	}

	void ClearStencilId(AActor* Owner)
	{
		if (!Owner)
		{
			return;
		}
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Owner);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (Primitive)
			{
				Primitive->SetRenderCustomDepth(false);
				Primitive->SetCustomDepthStencilValue(0);
			}
		}
	}

	void EnsureStencilIdsAssigned(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All)
	{
		// Re-derived every tick so a Group change in the details panel updates the stencil id.
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			AssignStencilId(C);
		}
	}

	void BuildAnnotationStencilColorMap(UWorld* World, TArray<FUnrealCanvasStencilColorEntry>& Out)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		BuildAnnotationStencilColorMap(All, Out);
	}

	void BuildAnnotationStencilColorMap(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All, TArray<FUnrealCanvasStencilColorEntry>& Out)
	{
		Out.Reset();

		const bool bAnnotatedAlwaysOnTop = GetDefault<UUnrealCanvasSpatialAnnotationsSettings>()->bAnnotatedAlwaysOnTop;
		bool  GroupUsed[UnrealCanvasAnnotationGroups::Count]    = {};
		float GroupOpacity[UnrealCanvasAnnotationGroups::Count];
		for (int32 i = 0; i < UnrealCanvasAnnotationGroups::Count; ++i) { GroupOpacity[i] = 0.6f; }

		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (!C || C->RenderPath != EUnrealCanvasAnnotationRenderPath::SceneStencil)
			{
				continue;
			}
			const int32 GroupIndex = static_cast<int32>(C->Group);
			if (GroupIndex < 0 || GroupIndex >= UnrealCanvasAnnotationGroups::Count)
			{
				continue;
			}
			if (!GroupUsed[GroupIndex])
			{
				GroupUsed[GroupIndex]    = true;
				GroupOpacity[GroupIndex] = FMath::Clamp(C->FillOpacity, 0.0f, 1.0f);
			}
		}

		const FGroupState& GroupStateRef = GroupState();
		for (int32 GroupIndex = 0; GroupIndex < UnrealCanvasAnnotationGroups::Count; ++GroupIndex)
		{
			if (!GroupUsed[GroupIndex])
			{
				continue;
			}
			const EUnrealCanvasAnnotationGroup Group = static_cast<EUnrealCanvasAnnotationGroup>(GroupIndex);
			const FColor GroupColor = UnrealCanvasAnnotationGroups::GroupColorSRGB(Group);
			FUnrealCanvasStencilColorEntry Entry;
			Entry.StencilId    = static_cast<uint8>(UnrealCanvasAnnotationGroups::StencilValue(Group));
			Entry.R            = GroupColor.R;
			Entry.G            = GroupColor.G;
			Entry.B            = GroupColor.B;
			Entry.bVisible     = GroupStateRef.Visible[GroupIndex];
			Entry.bAlwaysOnTop = bAnnotatedAlwaysOnTop;
			Entry.Opacity      = GroupOpacity[GroupIndex];
			Out.Add(Entry);
		}
	}

	UUnrealCanvasSpatialAnnotationComponent* SpawnTargetAnnotation(AActor* Target, const FString& ComponentName, bool bPersist)
	{
		UWorld* World = Target ? Target->GetWorld() : nullptr;
		ULevel* Level = Target ? Target->GetLevel() : nullptr;
		if (!Target || !World || !Level)
		{
			return nullptr;
		}
		FActorSpawnParameters SpawnParams;
		// Same level as the target, so the locator resolves through the streaming level, level instances included.
		SpawnParams.OverrideLevel = Level;
		if (!bPersist)
		{
			SpawnParams.ObjectFlags |= RF_Transient;
		}
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.bHideFromSceneOutliner = true;

		AUnrealCanvasSpatialAnnotationTargetActor* AnnotationActor = World->SpawnActor<AUnrealCanvasSpatialAnnotationTargetActor>(
			AUnrealCanvasSpatialAnnotationTargetActor::StaticClass(), Target->GetActorLocation(), FRotator::ZeroRotator, SpawnParams);
		if (!AnnotationActor || !AnnotationActor->Annotation)
		{
			return nullptr;
		}
		UUnrealCanvasSpatialAnnotationComponent* C = AnnotationActor->Annotation;
		C->ObjectId = AllocateObjectId(World);
		LabelAnnotationActor(C);
		C->SetTarget(Target, ComponentName);
		if (bPersist)
		{
			AnnotationActor->MarkPackageDirty();
		}
		return C;
	}

	UUnrealCanvasSpatialAnnotationComponent* AnnotateExistingActor(AActor* Target, const FString& Prompt, bool bShowLabel)
	{
		UWorld* World = Target ? Target->GetWorld() : nullptr;
		ULevel* Level = Target ? Target->GetLevel() : nullptr;
		if (!World || !Level || !CanAnnotateActor(Target))
		{
			return nullptr;
		}

		// SpawnActor only records the level when a transaction is open, so the spawn would not undo.
		const FScopedTransaction Transaction(LOCTEXT("AnnotateActorTx", "Annotate Actor"));

		UUnrealCanvasSpatialAnnotationComponent* C = FindAnnotationForTarget(World, Target);
		// Re-annotating keeps the persistence the annotation was created with; only a new one reads the setting.
		const bool bPersist = C ? !IsAnnotationTransient(C) : ShouldPersistNewAnnotations();
		if (C)
		{
			C->Modify(/*bAlwaysMarkDirty*/ bPersist);
			if (AActor* AnnotationActor = C->GetOwner())
			{
				AnnotationActor->Modify(/*bAlwaysMarkDirty*/ bPersist);
			}
		}
		else
		{
			C = SpawnTargetAnnotation(Target, FString(), bPersist);
			if (!C)
			{
				return nullptr;
			}
		}

		C->Prompt     = Prompt;
		C->bShowLabel = bShowLabel;
		C->Group      = GroupState().ActiveGroup;
		C->ApplyGroupColor();
		if (C->ObjectId <= 0)
		{
			C->ObjectId = AllocateObjectId(World);
		}
		AssignStencilId(C);
		return C;
	}

	int32 TagActors(TConstArrayView<AActor*> Actors)
	{
		TArray<AActor*> Targets;
		for (AActor* A : Actors)
		{
			if (A && !IsAnnotationActor(A))
			{
				Targets.Add(A);
			}
		}
		if (Targets.IsEmpty())
		{
			return 0;
		}

		const EUnrealCanvasAnnotationGroup Group = GroupState().ActiveGroup;
		const FScopedTransaction Transaction(LOCTEXT("TagActors", "Tag Actors"));
		int32 Count = 0;
		for (AActor* A : Targets)
		{
			// Tagging must not wipe a prompt the user typed.
			if (UUnrealCanvasSpatialAnnotationComponent* Existing = FindAnnotationForTarget(A->GetWorld(), A))
			{
				if (Existing->Group != Group)
				{
					UpdateAnnotation(Existing, {}, Group);
				}
				++Count;
			}
			else if (AnnotateExistingActor(A, FString()))
			{
				++Count;
			}
		}
		if (Count > 0 && GEditor)
		{
			GEditor->NoteSelectionChange();
		}
		return Count;
	}

	int32 TagSelectedActors()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		if (!Selection)
		{
			return 0;
		}
		TArray<AActor*> Selected;
		Selection->GetSelectedObjects<AActor>(Selected);
		return TagActors(Selected);
	}

	void HideGizmoForTargetAnnotations()
	{
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		FEditorModeTools& ModeTools = GLevelEditorModeTools();
		if (!Selection || !ModeTools.SelectionHasSceneComponent())
		{
			return;
		}
		for (FSelectionIterator It(*Selection); It; ++It)
		{
			const AActor* Actor = Cast<AActor>(*It);
			if (Actor && !Actor->IsA<AUnrealCanvasSpatialAnnotationTargetActor>() && Actor->FindComponentByClass<USceneComponent>())
			{
				return;
			}
		}
		ModeTools.SetSelectionHasSceneComponent(false);
	}

	bool RemoveAnnotation(UUnrealCanvasSpatialAnnotationComponent* C)
	{
		if (!C)
		{
			return false;
		}
		// Removing scratch work must no more dirty the level than adding it did, and both DestroyActor
		// and DestroyComponent dirty unconditionally -- so the flag is restored rather than withheld.
		const bool bPersisted = !IsAnnotationTransient(C);
		UPackage* OwnerPackage = C->GetOwner() ? C->GetOwner()->GetPackage() : nullptr;
		const bool bWasDirty = OwnerPackage && OwnerPackage->IsDirty();
		ON_SCOPE_EXIT
		{
			if (!bPersisted && OwnerPackage && !bWasDirty)
			{
				OwnerPackage->SetDirtyFlag(false);
			}
		};

		// An annotation owns its actor; a component saved on a scene actor must undo its stencil.
		if (AActor* AnnotationActor = C->GetOwner(); IsAnnotationActor(AnnotationActor))
		{
			AnnotationActor->SetFlags(RF_Transactional);
			AnnotationActor->Modify(/*bAlwaysMarkDirty*/ bPersisted);
			// Destroy() does not deselect, and a second Remove Selected would report them removed again.
			if (GEditor)
			{
				GEditor->SelectActor(AnnotationActor, /*bInSelected*/ false, /*bNotify*/ false);
			}
			return AnnotationActor->Destroy();
		}
		if (AActor* Owner = C->GetOwner())
		{
			Owner->Modify(/*bAlwaysMarkDirty*/ bPersisted);
			ClearStencilId(Owner);
			C->DestroyComponent();
			if (bPersisted)
			{
				Owner->MarkPackageDirty();
			}
			return true;
		}
		C->DestroyComponent();
		return true;
	}

	int32 DestroyAllAnnotations(UWorld* World)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		if (All.Num() == 0)
		{
			return 0;
		}
		const FScopedTransaction Transaction(LOCTEXT("ClearAnnotations", "Clear Unreal Canvas Annotations"));
		int32 Count = 0;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (RemoveAnnotation(C))
			{
				++Count;
			}
		}
		// RemoveAnnotation deselects without notifying, so a batch costs one refresh, not one each.
		if (Count > 0 && GEditor)
		{
			GEditor->NoteSelectionChange();
		}
		return Count;
	}

	/**
	 * Appends the annotations of Actors in World, in actor order and each once. An annotation actor gives its own
	 * annotation, and a scene actor gives the annotations that mark it. Actors outside World give nothing.
	 */
	static void CollectAnnotationsOfActors(UWorld* World, TConstArrayView<AActor*> Actors, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
	{
		// A null World collects nothing, not everything.
		if (!World || Actors.IsEmpty())
		{
			return;
		}

		// One pass over the annotations, so many actors cost no more than a few.
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		TMap<const AActor*, TArray<UUnrealCanvasSpatialAnnotationComponent*>> ByTarget;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (const AActor* Target = C && C->HasTarget() ? C->GetResolvedTargetActor() : nullptr)
			{
				ByTarget.FindOrAdd(Target).Add(C);
			}
		}

		TSet<UUnrealCanvasSpatialAnnotationComponent*> Added;
		const auto AddOnce = [&Out, &Added](UUnrealCanvasSpatialAnnotationComponent* C)
		{
			bool bAlreadyAdded = false;
			Added.Add(C, &bAlreadyAdded);
			if (!bAlreadyAdded)
			{
				Out.Add(C);
			}
		};
		for (AActor* Actor : Actors)
		{
			if (!Actor || Actor->GetWorld() != World)
			{
				continue;
			}
			if (const TArray<UUnrealCanvasSpatialAnnotationComponent*>* Marking = IsAnnotationActor(Actor) ? nullptr : ByTarget.Find(Actor))
			{
				for (UUnrealCanvasSpatialAnnotationComponent* C : *Marking)
				{
					AddOnce(C);
				}
			}
			TInlineComponentArray<UUnrealCanvasSpatialAnnotationComponent*> Owned(Actor);
			for (UUnrealCanvasSpatialAnnotationComponent* C : Owned)
			{
				if (C)
				{
					AddOnce(C);
				}
			}
		}
	}

	static int32 RemoveAnnotationsFromActors(UWorld* World, TConstArrayView<AActor*> Actors, const FText& TransactionLabel)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> Found;
		CollectAnnotationsOfActors(World, Actors, Found);
		// Gathered first, and weak: removing a proxy destroys its actor, and may destroy a sibling.
		const TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> Doomed(Found);
		if (Doomed.Num() == 0)
		{
			return 0;
		}

		const FScopedTransaction Transaction(TransactionLabel);
		int32 Count = 0;
		for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Weak : Doomed)
		{
			if (RemoveAnnotation(Weak.Get()))
			{
				++Count;
			}
		}
		// RemoveAnnotation deselects without notifying, so a batch costs one refresh, not one each.
		if (Count > 0 && GEditor)
		{
			GEditor->NoteSelectionChange();
		}
		return Count;
	}

	int32 RemoveAnnotationsFromActors(UWorld* World, TConstArrayView<AActor*> Actors)
	{
		return RemoveAnnotationsFromActors(World, Actors, LOCTEXT("RemoveActorAnnotations", "Remove Unreal Canvas Annotations From Actors"));
	}

	int32 RemoveAnnotationsFromSelectedActors(UWorld* World)
	{
		if (!GEditor)
		{
			return 0;
		}
		USelection* Selection = GEditor->GetSelectedActors();
		if (!Selection)
		{
			return 0;
		}
		TArray<AActor*> Selected;
		Selection->GetSelectedObjects<AActor>(Selected);
		// The selection is global; the World check inside scopes it.
		return RemoveAnnotationsFromActors(World, Selected, LOCTEXT("RemoveSelectedAnnotations", "Remove Unreal Canvas Annotations From Selection"));
	}

	int32 PersistAnnotations(UWorld* World)
	{
		if (!World)
		{
			return 0;
		}
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		if (All.Num() == 0)
		{
			return 0;
		}

		const FScopedTransaction Transaction(LOCTEXT("PersistAnnotations", "Persist Unreal Canvas Annotations"));
		int32 Count = 0;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (!C)
			{
				continue;
			}
			AActor* Owner = C->GetOwner();
			// Already committed ones would only be re-dirtied for no state change.
			if (!Owner || !IsAnnotationTransient(C))
			{
				continue;
			}

			if (IsAnnotationActor(Owner))
			{
				Owner->Modify();
				Owner->ClearFlags(RF_Transient);
				Owner->SetFlags(RF_Transactional);
				TInlineComponentArray<UActorComponent*> Comps(Owner);
				for (UActorComponent* Comp : Comps)
				{
					if (Comp)
					{
						Comp->ClearFlags(RF_Transient);
						Comp->SetFlags(RF_Transactional);
					}
				}
				// A transient spawn gets no actor package, so a One File Per Actor level would never save it.
				const ULevel* Level = Owner->GetLevel();
				if (Level && Level->IsUsingExternalActors() && Owner->SupportsExternalPackaging())
				{
					Owner->SetPackageExternal(true);
				}
				Owner->MarkPackageDirty();
			}
			else
			{
				Owner->Modify();
				C->ClearFlags(RF_Transient);
				C->SetFlags(RF_Transactional);
				if (!Owner->GetInstanceComponents().Contains(C))
				{
					Owner->AddInstanceComponent(C);
				}
				Owner->MarkPackageDirty();
			}
			++Count;
		}

		if (Count > 0 && GEngine)
		{
			GEngine->BroadcastLevelActorListChanged();
		}
		return Count;
	}

	bool ShouldPersistNewAnnotations()
	{
		return GetDefault<UUnrealCanvasSpatialAnnotationsSettings>()->bPersistNewAnnotationsToLevel;
	}

	bool IsAnnotationTransient(const UUnrealCanvasSpatialAnnotationComponent* C)
	{
		const AActor* Owner = C ? C->GetOwner() : nullptr;
		if (!Owner)
		{
			return false;
		}
		// An annotation is transient with the actor it owns; on a scene actor only the component is ours.
		return IsAnnotationActor(Owner)
			? Owner->HasAnyFlags(RF_Transient)
			: C->HasAnyFlags(RF_Transient);
	}

	static int32 GTransientAnnotationCount = 0;

	void RefreshTransientAnnotationCount(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All)
	{
		int32 Count = 0;
		for (const UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (IsAnnotationTransient(C))
			{
				++Count;
			}
		}
		GTransientAnnotationCount = Count;
	}

	int32 TransientAnnotationCount()
	{
		return GTransientAnnotationCount;
	}

	// Annotations whose target stencil the last Scrub lifted, in the order they were lifted.
	static TArray<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> GScrubbedForSave;
	static int32 GScrubDepth = 0;

	void ScrubAnnotationsForSave(UWorld* World)
	{
		// A One File Per Actor save brackets the world save inside itself, so restoring on the inner
		// pair would put the stencil back before the actor packages are written. Only the outermost wins.
		if (GScrubDepth++ > 0)
		{
			return;
		}
		GScrubbedForSave.Reset();
		if (!World)
		{
			return;
		}
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			// bRenderCustomDepth/CustomDepthStencilValue live on the target's own meshes, so a save of the
			// target's package would otherwise record the stencil. Scratch annotation actors skip the save on their own.
			if (C && C->HasTarget())
			{
				C->RestoreTargetMarking();
				GScrubbedForSave.Add(C);
			}
		}
	}

	void RestoreAnnotationsAfterSave()
	{
		GScrubDepth = FMath::Max(0, GScrubDepth - 1);
		if (GScrubDepth > 0)
		{
			return;
		}
		// Deliberately unfiltered by world: during a sublevel save AActor::GetWorld() reports the
		// PERSISTENT world, so a world check here would skip -- and then discard -- every entry.
		for (const TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>& Weak : GScrubbedForSave)
		{
			if (UUnrealCanvasSpatialAnnotationComponent* C = Weak.Get())
			{
				C->RefreshTargetMarking();
			}
		}
		GScrubbedForSave.Reset();
	}

	void ReconcileAbandonedSaveScrub()
	{
		// A failed autosave returns between the two external-actor broadcasts, so the Post half never
		// fires and the depth would stay up, silently disabling scrubbing. The gather tick cannot run
		// mid-save, so any depth still standing when it does belongs to an abandoned bracket.
		if (GScrubDepth == 0)
		{
			return;
		}
		GScrubDepth = 1;
		RestoreAnnotationsAfterSave();
	}

	void CollectProxyInstances(UWorld* World, TArray<FUnrealCanvasProxyInstance>& Out, bool bShowInViewport)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		CollectProxyInstances(All, Out, bShowInViewport);
	}

	void CollectProxyInstances(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All, TArray<FUnrealCanvasProxyInstance>& Out, bool bShowInViewport)
	{
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (!C || C->RenderPath != EUnrealCanvasAnnotationRenderPath::ProxyPass)
			{
				continue;
			}
			{
				// Out of range is skipped, not just hidden: it would land as the white fallback.
				const int32 GroupIdx = static_cast<int32>(C->Group);
				if (GroupIdx < 0 || GroupIdx >= UnrealCanvasAnnotationGroups::Count || !GroupState().Visible[GroupIdx])
				{
					continue;
				}
			}
			AUnrealCanvasSpatialAnnotationActor* Actor = Cast<AUnrealCanvasSpatialAnnotationActor>(C->GetOwner());
			if (!Actor || !Actor->ProxyMesh)
			{
				continue;
			}
			Actor->ProxyMesh->SetRenderInMainPass(false);

			FBufferRHIRef ProxyPositionVB;
			FBufferRHIRef ProxyIndexBuffer;
			uint32 ProxyNumVertices = 0;
			uint32 ProxyNumIndices  = 0;
			if (const UStaticMesh* StaticMesh = Actor->ProxyMesh->GetStaticMesh())
			{
				if (const FStaticMeshRenderData* RenderData = StaticMesh->GetRenderData())
				{
					if (RenderData->LODResources.Num() > 0)
					{
						// Co-own the LOD0 GPU buffers (ref-held) rather than caching a raw
						// FStaticMeshLODResources*, which would dangle if the user-swappable proxy mesh is
						// GC'd / streamed before the render-thread draw. Read on the game thread — safe for the
						// non-streaming meshes used as proxies (a streamable proxy would need a render-command grab).
						const FStaticMeshLODResources& LOD = RenderData->LODResources[0];
						ProxyPositionVB  = LOD.VertexBuffers.PositionVertexBuffer.VertexBufferRHI;
						ProxyIndexBuffer = LOD.IndexBuffer.IndexBufferRHI;
						ProxyNumVertices = LOD.VertexBuffers.PositionVertexBuffer.GetNumVertices();
						ProxyNumIndices  = LOD.IndexBuffer.GetNumIndices();
					}
				}
			}
			if (!ProxyPositionVB.IsValid() || !ProxyIndexBuffer.IsValid() || ProxyNumVertices < 3 || ProxyNumIndices < 3)
			{
				continue;
			}

			const FColor MatteSRGB = UnrealCanvasAnnotationGroups::GroupColorSRGB(C->Group);

			FUnrealCanvasProxyInstance Instance;
			Instance.LocalToWorld = FMatrix44f(Actor->ProxyMesh->GetComponentTransform().ToMatrixWithScale());
			Instance.ColorAlpha   = FVector4f(C->Color.R, C->Color.G, C->Color.B, FMath::Clamp(C->FillOpacity, 0.0f, 1.0f));
			// Same bytes StencilCS writes for this group, so both matte paths land on one value.
			Instance.MatteColor   = FVector4f(
				static_cast<float>(MatteSRGB.R) / 255.0f,
				static_cast<float>(MatteSRGB.G) / 255.0f,
				static_cast<float>(MatteSRGB.B) / 255.0f,
				1.0f);
			Instance.Params       = FVector4f(
				static_cast<float>(FMath::Clamp(C->ObjectId, 1, 65535)),
				C->DepthMode == EUnrealCanvasAnnotationDepthMode::AlwaysOnTop ? 1.0f : 0.0f,
				0.0f, 0.0f);
			Instance.PositionVertexBuffer = MoveTemp(ProxyPositionVB);
			Instance.IndexBuffer          = MoveTemp(ProxyIndexBuffer);
			Instance.NumVertices          = ProxyNumVertices;
			Instance.NumIndices           = ProxyNumIndices;
			Out.Add(MoveTemp(Instance));
		}
	}

	// Frame-relative: the captured frame crops the aspect-ratio bars, so the rect origin must not survive.
	bool ProjectBoxToScreen(const FSceneView* View, const FBox& WorldBox, FBox2D& OutPixelRect)
	{
		if (!View || !WorldBox.IsValid)
		{
			return false;
		}
		const FMatrix   WorldToClip = View->ViewMatrices.GetWorldToClip();
		const FIntRect  ViewRect    = View->UnscaledViewRect;
		const FVector2D ViewOrigin(ViewRect.Min);

		const FVector BoxMin = WorldBox.Min;
		const FVector BoxMax = WorldBox.Max;
		const FVector Corners[8] = {
			FVector(BoxMin.X, BoxMin.Y, BoxMin.Z), FVector(BoxMax.X, BoxMin.Y, BoxMin.Z),
			FVector(BoxMin.X, BoxMax.Y, BoxMin.Z), FVector(BoxMax.X, BoxMax.Y, BoxMin.Z),
			FVector(BoxMin.X, BoxMin.Y, BoxMax.Z), FVector(BoxMax.X, BoxMin.Y, BoxMax.Z),
			FVector(BoxMin.X, BoxMax.Y, BoxMax.Z), FVector(BoxMax.X, BoxMax.Y, BoxMax.Z),
		};

		bool bAnyProjected = false;
		for (const FVector& Corner : Corners)
		{
			FVector2D ScreenPoint;
			if (FSceneView::ProjectWorldToScreen(Corner, ViewRect, WorldToClip, ScreenPoint))
			{
				const FVector2D FramePoint = ScreenPoint - ViewOrigin;
				if (!bAnyProjected)
				{
					OutPixelRect = FBox2D(FramePoint, FramePoint);
					bAnyProjected = true;
				}
				else
				{
					OutPixelRect += FramePoint;
				}
			}
		}
		return bAnyProjected;
	}

	AUnrealCanvasSpatialAnnotationActor* PlaceProxy(
		UWorld* World,
		const FVector& Location,
		const FRotator& Rotation,
		const FString& Prompt,
		const FLinearColor& Color,
		double ScaleCm,
		bool bSelect,
		EUnrealCanvasAnnotationShape Shape)
	{
		// A play world (PIE or Simulate) is thrown away when play ends, and its actors are never saved.
		if (!World || World->IsGameWorld())
		{
			return nullptr;
		}

		const bool bPersist = ShouldPersistNewAnnotations();

		// SpawnActor only records the level when a transaction is open, so without this the placement
		// of what is now a saved actor is not undoable and Ctrl+Z hits the user's previous edit instead.
		const FScopedTransaction Transaction(LOCTEXT("PlaceAnnotation", "Place Unreal Canvas Annotation"));

		FActorSpawnParameters SpawnParams;
		if (!bPersist)
		{
			SpawnParams.ObjectFlags |= RF_Transient;
		}
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.bHideFromSceneOutliner = true;

		AUnrealCanvasSpatialAnnotationActor* Actor = World->SpawnActor<AUnrealCanvasSpatialAnnotationActor>(
			AUnrealCanvasSpatialAnnotationActor::StaticClass(), Location, Rotation, SpawnParams);
		if (!Actor || !Actor->Annotation)
		{
			return nullptr;
		}

		if (ScaleCm > 0.0)
		{
			Actor->SetActorScale3D(FVector(ScaleCm / 100.0));
		}

		Actor->SetShapeMesh(Shape);

		UUnrealCanvasSpatialAnnotationComponent* C = Actor->Annotation;
		C->Prompt     = Prompt;
		C->ObjectId   = AllocateObjectId(World);
		LabelAnnotationActor(C);
		C->RenderPath = EUnrealCanvasAnnotationRenderPath::ProxyPass;
		C->Group      = GroupState().ActiveGroup;
		C->ApplyGroupColor();
		Actor->SetColor(C->Color);

		if (Actor->ProxyMesh)
		{
			Actor->ProxyMesh->SetRenderInMainPass(false);
		}

		AssignStencilId(C);

		if (bPersist)
		{
			Actor->MarkPackageDirty();
		}

		if (bSelect && GEditor)
		{
			GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
			GEditor->SelectActor(Actor, /*bInSelected*/ true, /*bNotify*/ true);
		}

		return Actor;
	}

	UUnrealCanvasSpatialAnnotationComponent* PlaceAnnotation(
		UWorld* World,
		const FTransform& Transform,
		const FString& Prompt,
		TOptional<EUnrealCanvasAnnotationGroup> Group,
		EUnrealCanvasAnnotationShape Shape)
	{
		// Encloses PlaceProxy's own transaction so the group lands in the same undo step as the spawn;
		// applied after it closed, a redo brought the annotation back in the wrong group.
		const FScopedTransaction Transaction(LOCTEXT("PlaceAnnotationTx", "Place Unreal Canvas Annotation"));

		AUnrealCanvasSpatialAnnotationActor* Actor = PlaceProxy(
			World, Transform.GetLocation(), Transform.Rotator(), Prompt, FLinearColor::White, /*ScaleCm*/ 0.0, /*bSelect*/ false, Shape);
		if (!Actor || !Actor->Annotation)
		{
			return nullptr;
		}
		if (!Transform.GetScale3D().Equals(FVector::OneVector))
		{
			Actor->SetActorScale3D(Transform.GetScale3D());
		}
		if (Group.IsSet())
		{
			ApplyGroup(Actor->Annotation, Group.GetValue());
		}
		return Actor->Annotation;
	}

	void ApplyGroup(UUnrealCanvasSpatialAnnotationComponent* C, EUnrealCanvasAnnotationGroup Group)
	{
		if (!C)
		{
			return;
		}
		C->Group = Group;
		C->ApplyGroupColor();
		if (AUnrealCanvasSpatialAnnotationActor* Proxy = Cast<AUnrealCanvasSpatialAnnotationActor>(C->GetOwner()))
		{
			Proxy->SetColor(C->Color);
		}
		AssignStencilId(C);
	}

	void UpdateAnnotation(UUnrealCanvasSpatialAnnotationComponent* C, const TOptional<FString>& Prompt, TOptional<EUnrealCanvasAnnotationGroup> Group)
	{
		EditAnnotation(C, LOCTEXT("UpdateAnnotationTx", "Update Unreal Canvas Annotation"),
			[&Prompt, &Group](UUnrealCanvasSpatialAnnotationComponent& Annotation)
			{
				if (Prompt.IsSet())
				{
					Annotation.Prompt = Prompt.GetValue();
				}
				if (Group.IsSet())
				{
					ApplyGroup(&Annotation, Group.GetValue());
				}
			});
	}

	/** Runs Edit on a placed proxy in one undo step. Only a persisted proxy dirties the level. */
	static void EditProxy(AUnrealCanvasSpatialAnnotationActor& Proxy, const FText& TransactionLabel, TFunctionRef<void()> Edit)
	{
		const FScopedTransaction Transaction(TransactionLabel);
		// The actor's Modify also snapshots ProxyMesh, its root component.
		Proxy.Modify(/*bAlwaysMarkDirty*/ !Proxy.HasAnyFlags(RF_Transient));
		Edit();
	}

	bool SetAnnotationShape(UUnrealCanvasSpatialAnnotationComponent* C, EUnrealCanvasAnnotationShape Shape)
	{
		AUnrealCanvasSpatialAnnotationActor* Proxy = C ? Cast<AUnrealCanvasSpatialAnnotationActor>(C->GetOwner()) : nullptr;
		if (!Proxy || !Proxy->ProxyMesh)
		{
			return false;
		}
		EditProxy(*Proxy, LOCTEXT("SetAnnotationShapeTx", "Change Unreal Canvas Annotation Shape"),
			[Proxy, Shape]()
			{
				Proxy->SetShapeMesh(Shape);
			});
		return true;
	}

	bool SetAnnotationMesh(UUnrealCanvasSpatialAnnotationComponent* C, UStaticMesh* Mesh)
	{
		AUnrealCanvasSpatialAnnotationActor* Proxy = C ? Cast<AUnrealCanvasSpatialAnnotationActor>(C->GetOwner()) : nullptr;
		if (!Proxy || !Proxy->ProxyMesh || !Mesh)
		{
			return false;
		}
		EditProxy(*Proxy, LOCTEXT("SetAnnotationMeshTx", "Change Unreal Canvas Annotation Mesh"),
			[Proxy, Mesh]()
			{
				Proxy->SetProxyMesh(Mesh);
			});
		return true;
	}

	bool SetAnnotationTransform(UUnrealCanvasSpatialAnnotationComponent* C, const FTransform& Transform)
	{
		AUnrealCanvasSpatialAnnotationActor* Proxy = C ? Cast<AUnrealCanvasSpatialAnnotationActor>(C->GetOwner()) : nullptr;
		if (!Proxy)
		{
			return false;
		}
		EditProxy(*Proxy, LOCTEXT("SetAnnotationTransformTx", "Move Unreal Canvas Annotation"),
			[Proxy, &Transform]()
			{
				Proxy->SetActorTransform(Transform);
			});
		return true;
	}

	void EditAnnotation(UUnrealCanvasSpatialAnnotationComponent* C, const FText& TransactionLabel, TFunctionRef<void(UUnrealCanvasSpatialAnnotationComponent&)> Edit)
	{
		if (!C)
		{
			return;
		}
		// Editing a persisted annotation has to dirty the level, or the change is lost on reload.
		const bool bPersist = !IsAnnotationTransient(C);
		const FScopedTransaction Transaction(TransactionLabel);
		C->Modify(/*bAlwaysMarkDirty*/ bPersist);
		if (AActor* Owner = C->GetOwner())
		{
			Owner->Modify(/*bAlwaysMarkDirty*/ bPersist);
		}
		Edit(*C);
	}

	void SetAnnotationTarget(UUnrealCanvasSpatialAnnotationComponent* C, AActor* Actor)
	{
		EditAnnotation(C, LOCTEXT("SetAnnotationTargetTx", "Change Unreal Canvas Annotation Target"),
			[Actor](UUnrealCanvasSpatialAnnotationComponent& Annotation)
			{
				Annotation.SetTarget(Actor);
				Annotation.RefreshTargetMarking();
			});
	}

	void CollectSelectedAnnotations(UWorld* World, TArray<UUnrealCanvasSpatialAnnotationComponent*>& Out)
	{
		Out.Reset();
		USelection* Selection = GEditor ? GEditor->GetSelectedActors() : nullptr;
		if (!Selection)
		{
			return;
		}
		TArray<AActor*> Actors;
		Selection->GetSelectedObjects<AActor>(Actors);
		CollectAnnotationsOfActors(World, Actors, Out);
	}

	void SelectAnnotations(TConstArrayView<UUnrealCanvasSpatialAnnotationComponent*> Annotations)
	{
		if (!GEditor)
		{
			return;
		}
		const FScopedTransaction Transaction(LOCTEXT("SelectAnnotationsTx", "Select Unreal Canvas Annotations"));
		GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
		for (UUnrealCanvasSpatialAnnotationComponent* C : Annotations)
		{
			if (AActor* Owner = C ? C->GetOwner() : nullptr)
			{
				GEditor->SelectActor(Owner, /*bInSelected*/ true, /*bNotify*/ false);
			}
		}
		GEditor->NoteSelectionChange();
	}

	int32 MoveSelectedAnnotationsToGroup(EUnrealCanvasAnnotationGroup Group)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> Selected;
		CollectSelectedAnnotations(GetEditorWorld(), Selected);
		Selected.RemoveAll([Group](const UUnrealCanvasSpatialAnnotationComponent* C)
			{
				return C->Group == Group;
			});
		if (Selected.IsEmpty())
		{
			return 0;
		}
		const FScopedTransaction Transaction(LOCTEXT("MoveToGroupTx", "Move Unreal Canvas Annotations To Group"));
		for (UUnrealCanvasSpatialAnnotationComponent* C : Selected)
		{
			UpdateAnnotation(C, {}, Group);
		}
		return Selected.Num();
	}

	int32 ConvertLegacyAnnotations(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All)
	{
		// Warned once each, or the gather tick would repeat the warning every frame.
		static TSet<TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent>> GSkippedLegacy;
		for (auto It = GSkippedLegacy.CreateIterator(); It; ++It)
		{
			if (!It->IsValid())
			{
				It.RemoveCurrent();
			}
		}

		TMap<FString, int32> ConvertedPerLevel;
		for (UUnrealCanvasSpatialAnnotationComponent* Legacy : All)
		{
			AActor* Owner = Legacy ? Legacy->GetOwner() : nullptr;
			if (!Legacy || !Owner || IsAnnotationActor(Owner) || GSkippedLegacy.Contains(Legacy))
			{
				continue;
			}
			ULevel* Level = Owner->GetLevel();
			if (!Level)
			{
				continue;
			}
			const bool bReadOnly = IsInReadOnlyLevelInstance(Owner);
			if (bReadOnly || !Owner->GetInstanceComponents().Contains(Legacy))
			{
				GSkippedLegacy.Add(Legacy);
				UE_LOGF(LogUnrealCanvasAnnotationOps, Warning, "Can't convert the annotation on '%ls': %ls",
					*Owner->GetActorNameOrLabel(),
					bReadOnly
						? TEXT("it is in a level instance that is not being edited.")
						: TEXT("it comes from a Blueprint. Remove it from the Blueprint and annotate the actor again."));
				continue;
			}

			const bool bPersist = !Legacy->HasAnyFlags(RF_Transient) && !Owner->HasAnyFlags(RF_Transient);
			UUnrealCanvasSpatialAnnotationComponent* Converted = SpawnTargetAnnotation(Owner, FString(), bPersist);
			if (!Converted)
			{
				continue;
			}
			Converted->Id          = Legacy->Id;
			Converted->ObjectId    = Legacy->ObjectId;
			LabelAnnotationActor(Converted);
			Converted->Prompt      = Legacy->Prompt;
			Converted->Group       = Legacy->Group;
			Converted->FillOpacity = Legacy->FillOpacity;
			Converted->DepthMode   = Legacy->DepthMode;
			Converted->bShowLabel  = Legacy->bShowLabel;
			Converted->ApplyGroupColor();

			Owner->Modify(/*bAlwaysMarkDirty*/ bPersist);
			// The old form saved its stencil into the owner's package.
			ClearStencilId(Owner);
			Owner->RemoveInstanceComponent(Legacy);
			Legacy->DestroyComponent();
			++ConvertedPerLevel.FindOrAdd(Level->GetOutermost()->GetName());
		}

		int32 Total = 0;
		for (const TPair<FString, int32>& Pair : ConvertedPerLevel)
		{
			UE_LOGF(LogUnrealCanvasAnnotationOps, Log, "Converted %d annotations in %ls.", Pair.Value, *Pair.Key);
			Total += Pair.Value;
		}
		return Total;
	}

	static FString DescribeScreenRegion_Local(float X, float Y)
	{
		const TCHAR* Horizontal = X < 0.34f ? TEXT("left") : (X > 0.66f ? TEXT("right") : TEXT("center"));
		const TCHAR* Vertical = Y < 0.34f ? TEXT("top")  : (Y > 0.66f ? TEXT("bottom") : TEXT("middle"));
		const bool bHorizontalCenter = (FCString::Strcmp(Horizontal, TEXT("center")) == 0);
		const bool bVerticalMiddle = (FCString::Strcmp(Vertical, TEXT("middle")) == 0);
		if (bHorizontalCenter && bVerticalMiddle) { return TEXT("center"); }
		if (bVerticalMiddle)        { return FString(Horizontal); }
		if (bHorizontalCenter)        { return FString(Vertical); }
		return FString::Printf(TEXT("%s-%s"), Vertical, Horizontal);
	}

	void WriteAnnotationCoreJson(const UUnrealCanvasSpatialAnnotationComponent* C, FJsonDomBuilder::FObject& OutObj)
	{
		OutObj.Set(TEXT("id"),       C->Id.ToString(EGuidFormats::DigitsWithHyphens));
		OutObj.Set(TEXT("objectId"), C->ObjectId);
		OutObj.Set(TEXT("prompt"),   C->Prompt);

		FJsonDomBuilder::FObject ColorObj;
		ColorObj.Set(TEXT("r"), C->Color.R);
		ColorObj.Set(TEXT("g"), C->Color.G);
		ColorObj.Set(TEXT("b"), C->Color.B);
		ColorObj.Set(TEXT("a"), C->Color.A);
		OutObj.Set(TEXT("color"), ColorObj);

		OutObj.Set(TEXT("colorName"), FString(UnrealCanvasAnnotationGroups::GroupName(C->Group)));
		OutObj.Set(TEXT("group"),     static_cast<int32>(C->Group) + 1);
	}

	FString GatherVisibleAnnotationsJson(UWorld* World)
	{
		TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
		CollectAnnotations(World, All);
		return GatherVisibleAnnotationsJson(World, All);
	}

	FString GatherVisibleAnnotationsJson(UWorld* World, const TArray<UUnrealCanvasSpatialAnnotationComponent*>& All)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::GatherAnnotationsJson);
		if (!World)
		{
			return FString();
		}

		if (All.Num() == 0)
		{
			// Viewport size: with no coordinates to be relative to, naming the frame is not worth a CalcSceneView per tick.
			FIntPoint EmptyViewSize(0, 0);
			if (const FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
				ViewportClient && ViewportClient->Viewport)
			{
				EmptyViewSize = ViewportClient->Viewport->GetSizeXY();
			}
			FJsonDomBuilder::FObject Empty;
			Empty.Set(TEXT("stencilActive"), FSceneCaptureService::Get().IsCaptureActive());
			Empty.Set(TEXT("matteCount"),    0);
			FJsonDomBuilder::FObject EmptyViewSizeObj;
			EmptyViewSizeObj.Set(TEXT("w"), EmptyViewSize.X); EmptyViewSizeObj.Set(TEXT("h"), EmptyViewSize.Y);
			Empty.Set(TEXT("viewSize"), EmptyViewSizeObj);
			// 'viewRect' absent: naming the frame needs a scene view, and the viewport under that name would be wrong.
			Empty.Set(TEXT("annotations"), FJsonDomBuilder::FArray());

			FString EmptyOut;
			TSharedRef<TJsonWriter<>> EmptyWriter = TJsonWriterFactory<>::Create(&EmptyOut);
			FJsonSerializer::Serialize(Empty.AsJsonObject(), EmptyWriter);
			return EmptyOut;
		}

		// Stencil ids are re-asserted every gather (GOAL B could not be removed: Group is
		// EditAnywhere and the component's PostEditChangeProperty does not call AssignStencilId,
		// so a details-panel Group edit would otherwise leave a stale stencil value). Reuse the
		// already-collected list instead of re-sweeping the world (equivalent to AssignAllStencilIds).
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			AssignStencilId(C);
		}

		TArray<uint8> VisibleIds;
		FSceneCaptureService::Get().GetVisibleStencilIds(VisibleIds);
		const bool        bStreaming = FSceneCaptureService::Get().IsCaptureActive();
		const TSet<uint8> VisibleSet(VisibleIds);

		FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
		FSceneView* View = nullptr;
		// The rendered frame, not the viewport: every pixel value below is relative to this.
		FIntPoint   FrameSize(0, 0);
		FIntRect    FrameRect(0, 0, 0, 0);
		TUniquePtr<FSceneViewFamilyContext> ViewFamily;
		if (ViewportClient && ViewportClient->Viewport)
		{
			ViewFamily = MakeUnique<FSceneViewFamilyContext>(FSceneViewFamily::ConstructionValues(
				ViewportClient->Viewport, ViewportClient->GetScene(), ViewportClient->EngineShowFlags).SetRealtimeUpdate(ViewportClient->IsRealtime()));
			View = ViewportClient->CalcSceneView(ViewFamily.Get());
			FrameRect = View
				? View->UnscaledViewRect
				: FIntRect(FIntPoint::ZeroValue, ViewportClient->Viewport->GetSizeXY());
			FrameSize = FrameRect.Size();
		}

		FJsonDomBuilder::FArray Annotations;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (!C || !C->bShowLabel)
			{
				continue;
			}

			FJsonDomBuilder::FObject AnnotationObj;
			WriteAnnotationCoreJson(C, AnnotationObj);

			const FString ColorName = UnrealCanvasAnnotationGroups::GroupName(C->Group);

			bool bInView = false;
			if (View && FrameSize.X > 0 && FrameSize.Y > 0)
			{
				FBox2D PixelRect(ForceInit);
				if (ProjectBoxToScreen(View, GetAnnotationBounds(C), PixelRect))
				{
					const float NormMinX = PixelRect.Min.X / FrameSize.X, NormMinY = PixelRect.Min.Y / FrameSize.Y;
					const float NormMaxX = PixelRect.Max.X / FrameSize.X, NormMaxY = PixelRect.Max.Y / FrameSize.Y;

					FJsonDomBuilder::FObject Rect;
					Rect.Set(TEXT("x0"), NormMinX); Rect.Set(TEXT("y0"), NormMinY);
					Rect.Set(TEXT("x1"), NormMaxX); Rect.Set(TEXT("y1"), NormMaxY);
					AnnotationObj.Set(TEXT("screenRect"), Rect);

					const float NormCenterX = (NormMinX + NormMaxX) * 0.5f;
					const float NormCenterY = (NormMinY + NormMaxY) * 0.5f;
					FJsonDomBuilder::FObject Center;
					Center.Set(TEXT("x"), NormCenterX);
					Center.Set(TEXT("y"), NormCenterY);
					AnnotationObj.Set(TEXT("screenCenter"), Center);

					FJsonDomBuilder::FObject RectPx;
					RectPx.Set(TEXT("x0"), PixelRect.Min.X); RectPx.Set(TEXT("y0"), PixelRect.Min.Y);
					RectPx.Set(TEXT("x1"), PixelRect.Max.X); RectPx.Set(TEXT("y1"), PixelRect.Max.Y);
					AnnotationObj.Set(TEXT("screenRectPx"), RectPx);

					FJsonDomBuilder::FObject CenterPx;
					CenterPx.Set(TEXT("x"), NormCenterX * FrameSize.X);
					CenterPx.Set(TEXT("y"), NormCenterY * FrameSize.Y);
					AnnotationObj.Set(TEXT("screenCenterPx"), CenterPx);

					bInView = (NormMaxX > 0.f && NormMinX < 1.f && NormMaxY > 0.f && NormMinY < 1.f);

					const FString Region = DescribeScreenRegion_Local(NormCenterX, NormCenterY);
					AnnotationObj.Set(TEXT("screenRegion"), Region);
					const FString ContextPrompt = C->Prompt.IsEmpty()
						? FString::Printf(TEXT("(%s, %s of view)"), *ColorName, *Region)
						: FString::Printf(TEXT("%s (%s, %s of view)"), *C->Prompt, *ColorName, *Region);
					AnnotationObj.Set(TEXT("contextPrompt"), ContextPrompt);
				}
			}

			const int32 StencilVal = (C->RenderPath == EUnrealCanvasAnnotationRenderPath::SceneStencil)
				? UnrealCanvasAnnotationGroups::StencilValue(C->Group)
				: 0;
			const bool bInStencil = StencilVal > 0 && VisibleSet.Contains(static_cast<uint8>(StencilVal));
			const int32 GroupIdx  = static_cast<int32>(C->Group);
			// Out of range is not visible: 'visible' has to agree with the render.
			const bool bGroupVisible = GroupIdx >= 0 && GroupIdx < UnrealCanvasAnnotationGroups::Count
				&& GroupState().Visible[GroupIdx];
			// 'visible' = in frustum AND its group shown; a hidden group gets visible=false, which the WebUI uses to omit it from the prompt/list (matching the render). 'visibleStencil' is separate (occlusion).
			const bool bVisible   = bInView && bGroupVisible;

			AnnotationObj.Set(TEXT("inView"),         bInView);
			AnnotationObj.Set(TEXT("visibleStencil"), bInStencil);
			AnnotationObj.Set(TEXT("visible"),        bVisible);
			Annotations.Add(AnnotationObj);
		}

		// Annotations in a visible group; both render paths can reach the matte.
		int32 MatteCount = 0;
		for (UUnrealCanvasSpatialAnnotationComponent* C : All)
		{
			if (!C)
			{
				continue;
			}
			const int32 GroupIdx = static_cast<int32>(C->Group);
			if (GroupIdx >= 0 && GroupIdx < UnrealCanvasAnnotationGroups::Count && GroupState().Visible[GroupIdx])
			{
				++MatteCount;
			}
		}

		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("stencilActive"), bStreaming);
		Result.Set(TEXT("matteCount"),    MatteCount);
		// Frame size, so screenCenterPx == screenCenter * viewSize holds.
		FJsonDomBuilder::FObject ViewSizeObj;
		ViewSizeObj.Set(TEXT("w"), FrameSize.X); ViewSizeObj.Set(TEXT("h"), FrameSize.Y);
		Result.Set(TEXT("viewSize"), ViewSizeObj);

		// Same rect, viewport-absolute; omitted without a view rather than passing the viewport off as the frame.
		if (View)
		{
			FJsonDomBuilder::FObject ViewRectObj;
			ViewRectObj.Set(TEXT("x"), FrameRect.Min.X);  ViewRectObj.Set(TEXT("y"), FrameRect.Min.Y);
			ViewRectObj.Set(TEXT("w"), FrameRect.Width()); ViewRectObj.Set(TEXT("h"), FrameRect.Height());
			Result.Set(TEXT("viewRect"), ViewRectObj);
		}

		Result.Set(TEXT("annotations"), Annotations);

		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Result.AsJsonObject(), Writer);
		return Out;
	}
}

#undef LOCTEXT_NAMESPACE
