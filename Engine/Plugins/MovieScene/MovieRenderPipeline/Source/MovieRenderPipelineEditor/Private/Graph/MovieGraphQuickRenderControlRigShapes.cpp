// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphQuickRender.h"

#include "Components/SceneComponent.h"
#include "ControlRig.h"
#include "ControlRigGizmoActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "IMovieSceneRootMotionOffsetProvider.h"
#include "IControlRigObjectBinding.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Rigs/RigHierarchy.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"

/** Returns the scene component currently bound to a Control Rig, if any. */
static USceneComponent* GetControlRigBoundComponent(const UControlRig* InControlRig)
{
	const TSharedPtr<IControlRigObjectBinding> ObjectBinding = InControlRig ? InControlRig->GetObjectBinding() : nullptr;
	return ObjectBinding ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
}

/** Finds the MovieScene entity linker used by the Quick Render level sequence in the PIE world. */
UMovieSceneEntitySystemLinker* UMovieGraphQuickRenderSubsystem::FindQuickRenderPIEEntityLinker(UWorld* InPIEWorld, const ULevelSequence* InRenderingLevelSequence) const
{
	if (!InPIEWorld || !InRenderingLevelSequence)
	{
		return nullptr;
	}

	for (TActorIterator<ALevelSequenceActor> It(InPIEWorld); It; ++It)
	{
		ALevelSequenceActor* LevelSequenceActor = *It;
		if (!LevelSequenceActor || LevelSequenceActor->GetSequence() != InRenderingLevelSequence)
		{
			continue;
		}

		if (ULevelSequencePlayer* SequencePlayer = LevelSequenceActor->GetSequencePlayer())
		{
			if (TSharedPtr<UE::MovieScene::FSharedPlaybackState> SharedPlaybackState = SequencePlayer->FindSharedPlaybackState())
			{
				return SharedPlaybackState->GetLinker();
			}
		}
	}

	return nullptr;
}

/** Returns the bound component transform with Sequencer root-motion compensation applied. */
static FTransform GetControlRigBoundComponentTransform(const UControlRig* InControlRig, const UMovieSceneEntitySystemLinker* InEntityLinker)
{
	USceneComponent* BoundComponent = GetControlRigBoundComponent(InControlRig);
	if (!BoundComponent)
	{
		return FTransform::Identity;
	}

	FTransform ComponentTransform = BoundComponent->GetComponentTransform();
	if (!InEntityLinker)
	{
		return ComponentTransform;
	}

	// Match FControlRigEditMode::GetHostingSceneComponentTransform(): when root motion is extracted
	// to the actor, remove that offset so control shapes are not double-transformed.
	TArray<IMovieSceneRootMotionOffsetProvider*> Providers =
		IModularFeatures::Get().GetModularFeatureImplementations<IMovieSceneRootMotionOffsetProvider>(
			IMovieSceneRootMotionOffsetProvider::GetModularFeatureName());
	for (IMovieSceneRootMotionOffsetProvider* Provider : Providers)
	{
		if (!Provider)
		{
			continue;
		}

		const FTransform RootMotionOffset = Provider->GetRootMotionOffset(InEntityLinker, BoundComponent, InControlRig);
		if (!RootMotionOffset.Equals(FTransform::Identity))
		{
			ComponentTransform = RootMotionOffset.Inverse() * ComponentTransform;
			break;
		}
	}

	return ComponentTransform;
}

/** Spawns visible editor-world Control Rig shape actors into PIE and records bindings for transform sync. */
void UMovieGraphQuickRenderSubsystem::SpawnControlRigShapeActorsInPIE(UWorld* InEditorWorld, UWorld* InPIEWorld)
{
	if (!QuickRenderPIEEntityLinker.IsValid())
	{
		QuickRenderPIEEntityLinker = FindQuickRenderPIEEntityLinker(InPIEWorld, RenderingLevelSequence.Get());
	}

	// Control Rig shape actors are editor-only transient actors. Relying on PIE actor duplication to get them into the
	// render world is not viable because World Partition worlds explicitly block RF_NonPIEDuplicateTransient
	// from having any effect. Instead, spawn visible copies directly into the PIE world now that PIE is running.
	for (TActorIterator<AControlRigShapeActor> It(InEditorWorld); It; ++It)
	{
		AControlRigShapeActor* EditorShapeActor = *It;

		// The edit mode creates a shape actor for every control and folds all visibility state (per-control shape
		// visibility, rig/module visibility, edit mode settings) into the actor's editor-hidden state. Skip hidden
		// actors so the render matches the set of gizmos visible in the viewport.
		if (EditorShapeActor->IsHiddenEd())
		{
			continue;
		}

		UControlRig* EditorRig = EditorShapeActor->ControlRig.Get();
		UMovieSceneControlRigParameterTrack* EditorTrack = EditorRig ? EditorRig->GetTypedOuter<UMovieSceneControlRigParameterTrack>() : nullptr;
		if (!EditorTrack)
		{
			continue;
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.Template = EditorShapeActor;
		SpawnParams.ObjectFlags = RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// Shape actors are attached to their skeletal mesh in the editor world, so their root component
		// transform is relative to that attachment. OverrideRootScale ignores the template's relative
		// transform and uses the spawn transform (world transform) directly.
		SpawnParams.TransformScaleMethod = ESpawnActorScaleMethod::OverrideRootScale;

		AControlRigShapeActor* PieShapeActor = InPIEWorld->SpawnActor<AControlRigShapeActor>(
			AControlRigShapeActor::StaticClass(), EditorShapeActor->GetActorTransform(), SpawnParams);
		if (!PieShapeActor)
		{
			continue;
		}

		// The template copies the selection/hover state (and the material parameters that produce the highlight
		// color), but renders should always show the normal unselected look.
		PieShapeActor->SetSelected(false);
		PieShapeActor->SetHovered(false);

		// Keep the actor hidden until its transform has been synced to the PIE rig at least once (see
		// OnWorldPostActorTick). If the rig never resolves (eg, the track is muted, or the rig belongs to a sequence
		// that isn't being rendered), this prevents a frozen gizmo at the editor-world pose from appearing in the render.
		PieShapeActor->SetActorHiddenInGame(true);

		// The PIE ControlRig is created lazily by the sequence, so resolve it later in OnWorldPostActorTick.
		FPIEShapeActorBinding& Binding = PIEShapeActorBindings.AddDefaulted_GetRef();
		Binding.EditorControlRigTrack = EditorTrack;
		Binding.ControlName = EditorShapeActor->ControlName;
		Binding.PIEShapeActor = MakeWeakObjectPtr(PieShapeActor);
	}

	if (!PIEShapeActorBindings.IsEmpty())
	{
		PIEActorTransformSyncHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(
			this, &UMovieGraphQuickRenderSubsystem::OnWorldPostActorTick);
	}
}

/** Removes the PIE transform sync delegate and destroys any shape actors spawned by Quick Render. */
void UMovieGraphQuickRenderSubsystem::DestroyControlRigShapeActorsInPIE()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PIEActorTransformSyncHandle);
	PIEActorTransformSyncHandle.Reset();

	// Destroy any actors that were directly spawned into the PIE world.
	for (const FPIEShapeActorBinding& Binding : PIEShapeActorBindings)
	{
		if (AActor* SpawnedActor = Binding.PIEShapeActor.Get())
		{
			SpawnedActor->Destroy();
		}
	}
	PIEShapeActorBindings.Empty();
}

/** Updates spawned PIE shape actor transforms from their matching evaluated PIE Control Rigs. */
void UMovieGraphQuickRenderSubsystem::OnWorldPostActorTick(UWorld* InWorld, ELevelTick InTickType, float InDeltaTime)
{
	UWorld* CachedQuickRenderPIEWorld = QuickRenderPIEWorld.Get();
	if (!InWorld || InWorld != CachedQuickRenderPIEWorld)
	{
		return;
	}

	if (!QuickRenderPIEEntityLinker.IsValid())
	{
		QuickRenderPIEEntityLinker = FindQuickRenderPIEEntityLinker(InWorld, RenderingLevelSequence.Get());
	}

	const UMovieSceneEntitySystemLinker* CachedQuickRenderPIEEntityLinker = QuickRenderPIEEntityLinker.Get();

	for (FPIEShapeActorBinding& Binding : PIEShapeActorBindings)
	{
		AActor* PIEShapeActor = Binding.PIEShapeActor.Get();
		if (!PIEShapeActor || PIEShapeActor->GetWorld() != InWorld)
		{
			continue;
		}

		UMovieSceneControlRigParameterTrack* ControlRigTrack = Binding.EditorControlRigTrack.Get();
		UControlRig* PIERig = ControlRigTrack ? ControlRigTrack->FindEvaluatedGameWorldControlRig(InWorld) : nullptr;
		if (!PIERig)
		{
			continue;
		}

		URigHierarchy* Hierarchy = PIERig->GetHierarchy();
		FRigControlElement* ControlElement = PIERig->FindControl(Binding.ControlName);
		if (!Hierarchy || !ControlElement)
		{
			continue;
		}

		// The control's hierarchy transform is in the bound skeletal mesh component's space, so it must be
		// composed with the component's world transform to produce the shape actor's world transform. This
		// mirrors how FControlRigEditMode positions shape actors in the viewport.
		const FTransform ControlTransform = Hierarchy->GetTransform(ControlElement, ERigTransformType::CurrentGlobal);
		const FTransform ComponentTransform = GetControlRigBoundComponentTransform(PIERig, CachedQuickRenderPIEEntityLinker);

		PIEShapeActor->SetActorTransform(ControlTransform * ComponentTransform);

		// The actor is spawned hidden; only reveal it once it has a valid transform from the PIE rig.
		PIEShapeActor->SetActorHiddenInGame(false);
	}
}
