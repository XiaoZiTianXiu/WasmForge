// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationEditorSubsystem.h"

#include "Components/PrimitiveComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"

#include "UnrealCanvasGBufferCapture.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationLabels.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "SceneCaptureService.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UnrealCanvasSpatialAnnotationEditorSubsystem)

#define LOCTEXT_NAMESPACE "UnrealCanvasSpatialAnnotationEditorSubsystem"

namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private
{
	/** Raises "[Code:Argument] Reason", the form the class comment promises. Callers return right after. */
	void Raise(const TCHAR* Code, const TCHAR* Argument, const FString& Reason)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Reason));
	}

	bool IsGroupNumber(int32 Group)
	{
		return Group >= 1 && Group <= UnrealCanvasAnnotationGroups::Count;
	}

	// Scripts count groups 1-8; the enum is 0-based.
	EUnrealCanvasAnnotationGroup ToGroup(int32 GroupNumber)
	{
		return static_cast<EUnrealCanvasAnnotationGroup>(GroupNumber - 1);
	}

	int32 ToGroupNumber(EUnrealCanvasAnnotationGroup Group)
	{
		return static_cast<int32>(Group) + 1;
	}

	bool CheckGroupNumber(int32 Group, const TCHAR* Argument = TEXT("Group"))
	{
		if (!IsGroupNumber(Group))
		{
			Raise(TEXT("InvalidArgument"), Argument,
				FString::Printf(TEXT("Group %d is out of range: colour groups are 1-%d."), Group, UnrealCanvasAnnotationGroups::Count));
			return false;
		}
		return true;
	}

	// 0 means "the active group", which the creation ops already apply when no group is set.
	bool ResolveNewGroup(int32 Group, TOptional<EUnrealCanvasAnnotationGroup>& OutGroup)
	{
		if (Group == 0)
		{
			OutGroup.Reset();
			return true;
		}
		if (!CheckGroupNumber(Group))
		{
			return false;
		}
		OutGroup = ToGroup(Group);
		return true;
	}

	UWorld* GetEditorWorld()
	{
		UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
		if (!World)
		{
			Raise(TEXT("NotFound"), TEXT("World"), TEXT("No editor level is open."));
		}
		return World;
	}

	// A handle kept from a level that has since closed points into another world.
	bool CheckAnnotation(const UUnrealCanvasSpatialAnnotationComponent* Annotation)
	{
		if (!IsValid(Annotation))
		{
			Raise(TEXT("NotFound"), TEXT("Annotation"), TEXT("The annotation is null or has been removed."));
			return false;
		}
		const UWorld* World = UnrealCanvasSpatialAnnotation::GetEditorWorld();
		if (!World || Annotation->GetWorld() != World)
		{
			Raise(TEXT("InvalidArgument"), TEXT("Annotation"), FString::Printf(TEXT("Annotation '%s' is not in the open editor level."), *Annotation->GetPathName()));
			return false;
		}
		return true;
	}

	// Refuses what the annotation ops cannot mark: annotations themselves and read-only level instance content.
	bool CheckSceneActor(const AActor* Actor, const TCHAR* Argument, const UWorld* World)
	{
		if (!IsValid(Actor))
		{
			Raise(TEXT("NotFound"), Argument, TEXT("The actor is null."));
			return false;
		}
		if (UnrealCanvasSpatialAnnotation::IsAnnotationActor(Actor))
		{
			Raise(TEXT("InvalidArgument"), Argument, FString::Printf(TEXT("'%s' is an annotation itself: edit it with the SetAnnotation functions."),
				*Actor->GetActorLabel()));
			return false;
		}
		if (Actor->GetWorld() != World)
		{
			Raise(TEXT("InvalidArgument"), Argument, FString::Printf(TEXT("'%s' is not in the open editor level."), *Actor->GetActorLabel()));
			return false;
		}
		if (UnrealCanvasSpatialAnnotation::IsInReadOnlyLevelInstance(Actor))
		{
			Raise(TEXT("ReadOnly"), Argument, FString::Printf(TEXT("'%s' is in a level instance that is not being edited. Edit the level instance first."),
				*Actor->GetActorLabel()));
			return false;
		}
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);
		if (Primitives.IsEmpty())
		{
			Raise(TEXT("InvalidArgument"), Argument, FString::Printf(TEXT("'%s' has no primitive component, so nothing of it can be marked in the matte."),
				*Actor->GetActorLabel()));
			return false;
		}
		return true;
	}

	/** Returns the target's label for an error message, or "an actor" while the target is unresolved. */
	FString DescribeTarget(UUnrealCanvasSpatialAnnotationComponent* Annotation)
	{
		const AActor* Target = Annotation->GetResolvedTargetActor();
		return Target ? Target->GetActorLabel() : FString(TEXT("an actor"));
	}

	// Returns true for a proxy region. Otherwise raises an error and returns false: shape, mesh, transform and depth
	// mode belong to a proxy region alone.
	bool CheckProxy(UUnrealCanvasSpatialAnnotationComponent* Annotation, const TCHAR* What, const TCHAR* Hint = TEXT(""))
	{
		if (!UnrealCanvasSpatialAnnotation::IsProxyAnnotation(Annotation))
		{
			Raise(TEXT("InvalidArgument"), TEXT("Annotation"), FString::Printf(TEXT("Only a proxy region has its own %s. This annotation marks '%s'.%s"),
				What, *DescribeTarget(Annotation), Hint));
			return false;
		}
		return true;
	}

	/** Returns the script view of an annotation. Annotation must not be null. */
	FUnrealCanvasSpatialAnnotationInfo MakeInfo(UUnrealCanvasSpatialAnnotationComponent* Annotation)
	{
		FUnrealCanvasSpatialAnnotationInfo Info;
		Info.Annotation = Annotation;
		Info.Id = Annotation->Id;
		Info.ObjectId = Annotation->ObjectId;
		Info.Prompt = Annotation->Prompt;
		Info.Group = ToGroupNumber(Annotation->Group);
		Info.AnnotationActor = Annotation->GetOwner();
		Info.bIsProxy = UnrealCanvasSpatialAnnotation::IsProxyAnnotation(Annotation);
		Info.bPersisted = !UnrealCanvasSpatialAnnotation::IsAnnotationTransient(Annotation);
		if (Annotation->HasTarget())
		{
			Info.Target = Annotation->GetResolvedTargetActor();
			Info.TargetComponent = Cast<UPrimitiveComponent>(Annotation->GetResolvedTarget());
			Info.bTargetResolved = Info.Target != nullptr;
			TStringBuilder<256> Locator;
			Annotation->Target.ToString(Locator);
			Info.TargetLocator = Locator.ToString();
		}
		else if (!Info.bIsProxy)
		{
			// An annotation in the old format sits on the scene actor it marks.
			Info.Target = Annotation->GetOwner();
		}
		return Info;
	}
}

UObject* UUnrealCanvasSpatialAnnotationEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UUnrealCanvasSpatialAnnotationEditorSubsystem>() : nullptr;
}

FUnrealCanvasSpatialAnnotationInfo UUnrealCanvasSpatialAnnotationEditorSubsystem::PlaceAnnotation(
	const FString& Prompt,
	const FTransform& Transform,
	int32 Group,
	EUnrealCanvasAnnotationShape Shape)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	TOptional<EUnrealCanvasAnnotationGroup> NewGroup;
	if (!ResolveNewGroup(Group, NewGroup))
	{
		return {};
	}
	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return {};
	}
	UUnrealCanvasSpatialAnnotationComponent* Annotation = UnrealCanvasSpatialAnnotation::PlaceAnnotation(World, Transform, Prompt, NewGroup, Shape);
	if (!Annotation)
	{
		Raise(TEXT("OperationFailed"), TEXT("Transform"), TEXT("The proxy region could not be spawned."));
		return {};
	}
	return MakeInfo(Annotation);
}

FUnrealCanvasSpatialAnnotationInfo UUnrealCanvasSpatialAnnotationEditorSubsystem::AnnotateActor(
	AActor* Actor, const FString& Prompt, int32 Group, bool bShowLabel)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	TOptional<EUnrealCanvasAnnotationGroup> NewGroup;
	if (!ResolveNewGroup(Group, NewGroup))
	{
		return {};
	}
	UWorld* World = GetEditorWorld();
	if (!World || !CheckSceneActor(Actor, TEXT("Actor"), World))
	{
		return {};
	}

	// Cancelling a nested transaction cancels the caller's too, so only an outermost one is cancelled on failure.
	const bool bOutermostTransaction = GEditor && !GEditor->IsTransactionActive();
	// One undo step for the annotation, its prompt and its group.
	FScopedTransaction Transaction(LOCTEXT("AnnotateActor", "Annotate Actor"));
	UUnrealCanvasSpatialAnnotationComponent* Annotation = UnrealCanvasSpatialAnnotation::AnnotateExistingActor(Actor, Prompt, bShowLabel);
	if (!Annotation)
	{
		if (bOutermostTransaction)
		{
			Transaction.Cancel();
		}
		Raise(TEXT("OperationFailed"), TEXT("Actor"), FString::Printf(TEXT("'%s' could not be annotated."), *Actor->GetActorLabel()));
		return {};
	}
	if (NewGroup.IsSet())
	{
		UnrealCanvasSpatialAnnotation::ApplyGroup(Annotation, NewGroup.GetValue());
	}
	return MakeInfo(Annotation);
}

TArray<FUnrealCanvasSpatialAnnotationInfo> UUnrealCanvasSpatialAnnotationEditorSubsystem::GetAnnotations() const
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	TArray<FUnrealCanvasSpatialAnnotationInfo> Out;
	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return Out;
	}
	TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
	UnrealCanvasSpatialAnnotation::CollectAnnotations(World, All);
	Out.Reserve(All.Num());
	for (UUnrealCanvasSpatialAnnotationComponent* Annotation : All)
	{
		if (Annotation)
		{
			Out.Add(MakeInfo(Annotation));
		}
	}
	return Out;
}

FUnrealCanvasSpatialAnnotationInfo UUnrealCanvasSpatialAnnotationEditorSubsystem::FindAnnotation(const FGuid& Id) const
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return {};
	}
	UUnrealCanvasSpatialAnnotationComponent* Annotation = UnrealCanvasSpatialAnnotation::FindAnnotationById(World, Id);
	if (!Annotation)
	{
		Raise(TEXT("NotFound"), TEXT("Id"), FString::Printf(TEXT("No annotation has id %s. Use GetAnnotations to list them."),
			*Id.ToString(EGuidFormats::DigitsWithHyphens)));
		return {};
	}
	return MakeInfo(Annotation);
}

TArray<FUnrealCanvasSpatialAnnotationInfo> UUnrealCanvasSpatialAnnotationEditorSubsystem::GetSelectedAnnotations() const
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	TArray<FUnrealCanvasSpatialAnnotationInfo> Out;
	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return Out;
	}
	TArray<UUnrealCanvasSpatialAnnotationComponent*> Selected;
	UnrealCanvasSpatialAnnotation::CollectSelectedAnnotations(World, Selected);
	for (UUnrealCanvasSpatialAnnotationComponent* Annotation : Selected)
	{
		Out.Add(MakeInfo(Annotation));
	}
	return Out;
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SelectAnnotations(const TArray<UUnrealCanvasSpatialAnnotationComponent*>& Annotations)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	for (const UUnrealCanvasSpatialAnnotationComponent* Annotation : Annotations)
	{
		if (!CheckAnnotation(Annotation))
		{
			return;
		}
	}
	UnrealCanvasSpatialAnnotation::SelectAnnotations(Annotations);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationPrompt(UUnrealCanvasSpatialAnnotationComponent* Annotation, const FString& Prompt)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (CheckAnnotation(Annotation))
	{
		UnrealCanvasSpatialAnnotation::UpdateAnnotation(Annotation, Prompt, {});
	}
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationGroup(UUnrealCanvasSpatialAnnotationComponent* Annotation, int32 Group)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (CheckGroupNumber(Group) && CheckAnnotation(Annotation))
	{
		UnrealCanvasSpatialAnnotation::UpdateAnnotation(Annotation, {}, ToGroup(Group));
	}
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationFillOpacity(UUnrealCanvasSpatialAnnotationComponent* Annotation, float FillOpacity)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation))
	{
		return;
	}
	if (!(FillOpacity >= 0.0f && FillOpacity <= 1.0f))
	{
		Raise(TEXT("InvalidArgument"), TEXT("FillOpacity"), FString::Printf(TEXT("FillOpacity %g is out of range: use 0-1."), FillOpacity));
		return;
	}
	UnrealCanvasSpatialAnnotation::EditAnnotation(Annotation, LOCTEXT("SetFillOpacity", "Set Annotation Fill Opacity"),
		[FillOpacity](UUnrealCanvasSpatialAnnotationComponent& Edited)
		{
			Edited.FillOpacity = FillOpacity;
		});
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationLabelVisible(UUnrealCanvasSpatialAnnotationComponent* Annotation, bool bVisible)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (CheckAnnotation(Annotation))
	{
		UnrealCanvasSpatialAnnotation::EditAnnotation(Annotation, LOCTEXT("SetLabelVisible", "Set Annotation Label Visible"),
			[bVisible](UUnrealCanvasSpatialAnnotationComponent& Edited)
			{
				Edited.bShowLabel = bVisible;
			});
	}
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationDepthMode(UUnrealCanvasSpatialAnnotationComponent* Annotation, EUnrealCanvasAnnotationDepthMode DepthMode)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation) || !CheckProxy(Annotation, TEXT("depth mode"), TEXT(" Annotated actors follow SetAnnotatedActorsAlwaysOnTop.")))
	{
		return;
	}
	UnrealCanvasSpatialAnnotation::EditAnnotation(Annotation, LOCTEXT("SetDepthMode", "Set Annotation Depth Mode"),
		[DepthMode](UUnrealCanvasSpatialAnnotationComponent& Edited)
		{
			Edited.DepthMode = DepthMode;
		});
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationShape(UUnrealCanvasSpatialAnnotationComponent* Annotation, EUnrealCanvasAnnotationShape Shape)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation) || !CheckProxy(Annotation, TEXT("shape")))
	{
		return;
	}
	if (!UnrealCanvasSpatialAnnotation::SetAnnotationShape(Annotation, Shape))
	{
		Raise(TEXT("OperationFailed"), TEXT("Shape"), TEXT("The shape's mesh could not be loaded."));
	}
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationMesh(UUnrealCanvasSpatialAnnotationComponent* Annotation, UStaticMesh* Mesh)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation))
	{
		return;
	}
	if (!IsValid(Mesh))
	{
		Raise(TEXT("NotFound"), TEXT("Mesh"), TEXT("The mesh is null."));
		return;
	}
	if (!CheckProxy(Annotation, TEXT("mesh")))
	{
		return;
	}
	if (!UnrealCanvasSpatialAnnotation::SetAnnotationMesh(Annotation, Mesh))
	{
		Raise(TEXT("OperationFailed"), TEXT("Mesh"), FString::Printf(TEXT("'%s' could not be set on the proxy region."), *Mesh->GetName()));
	}
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationTransform(UUnrealCanvasSpatialAnnotationComponent* Annotation, const FTransform& Transform)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation) || !CheckProxy(Annotation, TEXT("transform"), TEXT(" An annotation on a scene actor follows that actor.")))
	{
		return;
	}
	UnrealCanvasSpatialAnnotation::SetAnnotationTransform(Annotation, Transform);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotationTarget(UUnrealCanvasSpatialAnnotationComponent* Annotation, AActor* Actor)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	UWorld* World = GetEditorWorld();
	if (!World || !CheckAnnotation(Annotation))
	{
		return;
	}
	if (UnrealCanvasSpatialAnnotation::IsProxyAnnotation(Annotation))
	{
		Raise(TEXT("InvalidArgument"), TEXT("Annotation"), TEXT("A proxy region marks no scene actor. Use AnnotateActor to mark one."));
		return;
	}
	// Retargeting an annotation in the old format would leave its mark on the actor it sits on, since the registry has no record of that mark.
	const AActor* AnnotationActor = Annotation->GetOwner();
	if (!UnrealCanvasSpatialAnnotation::IsAnnotationActor(AnnotationActor))
	{
		Raise(TEXT("InvalidArgument"), TEXT("Annotation"), TEXT("This annotation is in the old format and sits on the actor it marks. Remove it and annotate the new actor instead."));
		return;
	}
	if (!CheckSceneActor(Actor, TEXT("Actor"), World))
	{
		return;
	}
	// The annotation lives in its target's level, which is what lets the reference resolve per level instance.
	if (!AnnotationActor || AnnotationActor->GetLevel() != Actor->GetLevel())
	{
		Raise(TEXT("InvalidArgument"), TEXT("Actor"), FString::Printf(TEXT("'%s' is in another level than the annotation. Remove the annotation and annotate the actor instead."),
			*Actor->GetActorLabel()));
		return;
	}
	const UUnrealCanvasSpatialAnnotationComponent* Existing = UnrealCanvasSpatialAnnotation::FindAnnotationForTarget(World, Actor);
	if (Existing && Existing != Annotation)
	{
		Raise(TEXT("InvalidArgument"), TEXT("Actor"), FString::Printf(TEXT("'%s' already has an annotation. Edit that one, or remove it first."), *Actor->GetActorLabel()));
		return;
	}
	UnrealCanvasSpatialAnnotation::SetAnnotationTarget(Annotation, Actor);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::RemoveAnnotation(UUnrealCanvasSpatialAnnotationComponent* Annotation)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckAnnotation(Annotation))
	{
		return;
	}
	// Cancelling a nested transaction cancels the caller's too, so only an outermost one is cancelled on failure.
	const bool bOutermostTransaction = GEditor && !GEditor->IsTransactionActive();
	FScopedTransaction Transaction(LOCTEXT("RemoveAnnotation", "Remove Unreal Canvas Annotation"));
	if (!UnrealCanvasSpatialAnnotation::RemoveAnnotation(Annotation))
	{
		if (bOutermostTransaction)
		{
			Transaction.Cancel();
		}
		Raise(TEXT("OperationFailed"), TEXT("Annotation"), TEXT("The annotation's actor could not be destroyed."));
		return;
	}
	// RemoveAnnotation deselects without notifying.
	if (GEditor)
	{
		GEditor->NoteSelectionChange();
	}
}

int32 UUnrealCanvasSpatialAnnotationEditorSubsystem::RemoveAnnotationsFromActors(const TArray<AActor*>& Actors)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	UWorld* World = GetEditorWorld();
	if (!World)
	{
		return 0;
	}
	// The op skips actors outside the level; a script naming one has made a mistake worth hearing about.
	for (const AActor* Actor : Actors)
	{
		if (!IsValid(Actor))
		{
			Raise(TEXT("NotFound"), TEXT("Actors"), TEXT("Actors contains a null actor."));
			return 0;
		}
		if (Actor->GetWorld() != World)
		{
			Raise(TEXT("InvalidArgument"), TEXT("Actors"), FString::Printf(TEXT("'%s' is not in the open editor level."), *Actor->GetActorLabel()));
			return 0;
		}
	}
	return UnrealCanvasSpatialAnnotation::RemoveAnnotationsFromActors(World, Actors);
}

int32 UUnrealCanvasSpatialAnnotationEditorSubsystem::RemoveAllAnnotations()
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	UWorld* World = GetEditorWorld();
	return World ? UnrealCanvasSpatialAnnotation::DestroyAllAnnotations(World) : 0;
}

TArray<int32> UUnrealCanvasSpatialAnnotationEditorSubsystem::GetVisibleGroups() const
{
	const UnrealCanvasSpatialAnnotation::FGroupState& State = UnrealCanvasSpatialAnnotation::GroupState();
	TArray<int32> Groups;
	for (int32 Index = 0; Index < UnrealCanvasAnnotationGroups::Count; ++Index)
	{
		if (State.Visible[Index])
		{
			Groups.Add(Index + 1);
		}
	}
	return Groups;
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetVisibleGroups(const TArray<int32>& Groups)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	// An MCP call that omits the argument arrives as an empty array, which would blank every annotation.
	if (Groups.IsEmpty())
	{
		Raise(TEXT("InvalidArgument"), TEXT("Groups"),
			TEXT("Groups is empty: list the groups to show (1-8). ShowAllGroups shows every group, and SetOverlayVisible(false) hides the overlay."));
		return;
	}
	for (const int32 Group : Groups)
	{
		if (!CheckGroupNumber(Group, TEXT("Groups")))
		{
			return;
		}
	}
	UnrealCanvasSpatialAnnotation::SetVisibleAnnotationGroups(Groups);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::ShowAllGroups()
{
	UnrealCanvasSpatialAnnotation::SetAllAnnotationGroupsVisible(true);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::IsolateGroup(int32 Group)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (CheckGroupNumber(Group))
	{
		UnrealCanvasSpatialAnnotation::IsolateAnnotationGroup(Group);
	}
}

int32 UUnrealCanvasSpatialAnnotationEditorSubsystem::GetActiveGroup() const
{
	return UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private::ToGroupNumber(UnrealCanvasSpatialAnnotation::GroupState().ActiveGroup);
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetActiveGroup(int32 Group)
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	if (!CheckGroupNumber(Group))
	{
		return;
	}
	UnrealCanvasSpatialAnnotation::FGroupState& State = UnrealCanvasSpatialAnnotation::GroupState();
	if (!State.Visible[Group - 1])
	{
		Raise(TEXT("InvalidArgument"), TEXT("Group"),
			FString::Printf(TEXT("Group %d is hidden, so annotations created in it would not show. Show it first with SetVisibleGroups or ShowAllGroups."), Group));
		return;
	}
	State.ActiveGroup = ToGroup(Group);
}

bool UUnrealCanvasSpatialAnnotationEditorSubsystem::AreLabelsVisible() const
{
	return UnrealCanvasSpatialAnnotation::AreLabelsVisible();
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetLabelsVisible(bool bVisible)
{
	UnrealCanvasSpatialAnnotation::SetLabelsVisible(bVisible);
}

bool UUnrealCanvasSpatialAnnotationEditorSubsystem::IsOverlayVisible() const
{
	return FSceneCaptureService::Get().IsShowAnnotationsInViewport();
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetOverlayVisible(bool bVisible)
{
	FSceneCaptureService::Get().SetShowAnnotationsInViewport(bVisible);
}

int32 UUnrealCanvasSpatialAnnotationEditorSubsystem::PersistAnnotations()
{
	using namespace UE::UnrealCanvasSpatialAnnotationEditorSubsystem::Private;

	UWorld* World = GetEditorWorld();
	return World ? UnrealCanvasSpatialAnnotation::PersistAnnotations(World) : 0;
}

bool UUnrealCanvasSpatialAnnotationEditorSubsystem::ShouldPersistNewAnnotations() const
{
	return UnrealCanvasSpatialAnnotation::ShouldPersistNewAnnotations();
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetPersistNewAnnotations(bool bPersist)
{
	GetMutableDefault<UUnrealCanvasSpatialAnnotationsSettings>()->bPersistNewAnnotationsToLevel = bPersist;
}

bool UUnrealCanvasSpatialAnnotationEditorSubsystem::AreAnnotatedActorsAlwaysOnTop() const
{
	return GetDefault<UUnrealCanvasSpatialAnnotationsSettings>()->bAnnotatedAlwaysOnTop;
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetAnnotatedActorsAlwaysOnTop(bool bAlwaysOnTop)
{
	GetMutableDefault<UUnrealCanvasSpatialAnnotationsSettings>()->bAnnotatedAlwaysOnTop = bAlwaysOnTop;
}

EUnrealCanvasAnnotationCaptureStage UUnrealCanvasSpatialAnnotationEditorSubsystem::GetCaptureStage() const
{
	return GetDefault<UUnrealCanvasSpatialAnnotationsSettings>()->CaptureStage;
}

void UUnrealCanvasSpatialAnnotationEditorSubsystem::SetCaptureStage(EUnrealCanvasAnnotationCaptureStage Stage)
{
	GetMutableDefault<UUnrealCanvasSpatialAnnotationsSettings>()->CaptureStage = Stage;
	// The gather tick reapplies the setting every tick; pushing it now covers a capture in this same frame.
	FSceneCaptureService::Get().SetCaptureStage(static_cast<EUnrealCanvasCaptureStage>(Stage));
}

#undef LOCTEXT_NAMESPACE
