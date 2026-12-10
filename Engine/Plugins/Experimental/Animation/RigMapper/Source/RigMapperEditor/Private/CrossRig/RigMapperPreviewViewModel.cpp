// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPreviewViewModel.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "CrossRig/RigMapperPreviewScene.h"
#include "Engine/SkeletalMesh.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"

namespace UE::RigMapper::CrossRig::Preview
{
	/** Fraction of the combined rig radius to leave between the two previewed rigs. */
	static constexpr double SeparationFactor = 1.25;

	static double GetRigRadius(const USkeletalMesh* InMesh)
	{
		return InMesh ? InMesh->GetBounds().SphereRadius : 0.0;
	}
}

FRigMapperPreviewViewModel::FRigMapperPreviewViewModel() = default;

FRigMapperPreviewViewModel::~FRigMapperPreviewViewModel()
{
	UnbindPreviewMeshesChanged();

	if (const TSharedPtr<FRigMapperPreviewScene> PreviewScene = PreviewScenePtr.Pin())
	{
		if (SourceComponent.IsValid())
		{
			PreviewScene->RemoveComponent(SourceComponent.Get());
		}

		if (TargetComponent.IsValid())
		{
			PreviewScene->RemoveComponent(TargetComponent.Get());
		}
	}

	SourceComponent.Reset();
	TargetComponent.Reset();
	ScratchDefinition.Reset();
}

void FRigMapperPreviewViewModel::Initialize(const TSharedRef<FRigMapperPreviewScene>& InPreviewScene)
{
	PreviewScenePtr = InPreviewScene;

	SourceComponent.Reset(NewObject<UDebugSkelMeshComponent>());
	TargetComponent.Reset(NewObject<UDebugSkelMeshComponent>());

	// Both components must keep ticking even when the viewport tab is not focused, since the target
	// mapping depends on the source's evaluated curves every frame.
	SourceComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	TargetComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	InPreviewScene->AddComponent(SourceComponent.Get(), FTransform::Identity);
	InPreviewScene->AddComponent(TargetComponent.Get(), FTransform::Identity);

	if (WatchedDefinition.IsValid())
	{
		AdoptSharedMeshes();
	}
}

void FRigMapperPreviewViewModel::SetSourceMesh(USkeletalMesh* InMesh)
{
	SetSourceMeshPath(InMesh ? FSoftObjectPath(InMesh) : FSoftObjectPath());
}

void FRigMapperPreviewViewModel::SetTargetMesh(USkeletalMesh* InMesh)
{
	SetTargetMeshPath(InMesh ? FSoftObjectPath(InMesh) : FSoftObjectPath());
}

void FRigMapperPreviewViewModel::SetSourceMeshPath(const FSoftObjectPath& InMeshPath)
{
	if (URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		const bool bChanged = UE::RigMapper::EditorGraph::SetPreviewMeshes(
			Definition,
			InMeshPath,
			Definition->TargetSkeletalMesh.ToSoftObjectPath());
		if (!bChanged)
		{
			ApplyPreviewMeshes(Definition->SourceSkeletalMesh.ToSoftObjectPath(), Definition->TargetSkeletalMesh.ToSoftObjectPath());
		}
		return;
	}

	// Unbound: keep the requested path even when it cannot load, so the getter reports it and setting it
	// again retries the load, matching the definition-backed behavior.
	ApplyPreviewMeshes(InMeshPath, GetUnboundMeshPath(false));
}

void FRigMapperPreviewViewModel::SetTargetMeshPath(const FSoftObjectPath& InMeshPath)
{
	if (URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		const bool bChanged = UE::RigMapper::EditorGraph::SetPreviewMeshes(
			Definition,
			Definition->SourceSkeletalMesh.ToSoftObjectPath(),
			InMeshPath);
		if (!bChanged)
		{
			ApplyPreviewMeshes(Definition->SourceSkeletalMesh.ToSoftObjectPath(), Definition->TargetSkeletalMesh.ToSoftObjectPath());
		}
		return;
	}

	ApplyPreviewMeshes(GetUnboundMeshPath(true), InMeshPath);
}

FSoftObjectPath FRigMapperPreviewViewModel::GetUnboundMeshPath(bool bSource) const
{
	if (bHasAppliedPreviewMeshPaths)
	{
		return bSource ? AppliedSourceMeshPath : AppliedTargetMeshPath;
	}
	const USkeletalMesh* Mesh = bSource ? GetSourceMesh() : GetTargetMesh();
	return Mesh ? FSoftObjectPath(Mesh) : FSoftObjectPath();
}

FString FRigMapperPreviewViewModel::GetSourceMeshPath() const
{
	if (const URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		return Definition->SourceSkeletalMesh.ToSoftObjectPath().ToString();
	}
	return GetUnboundMeshPath(true).ToString();
}

FString FRigMapperPreviewViewModel::GetTargetMeshPath() const
{
	if (const URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		return Definition->TargetSkeletalMesh.ToSoftObjectPath().ToString();
	}
	return GetUnboundMeshPath(false).ToString();
}

USkeletalMesh* FRigMapperPreviewViewModel::GetSourceMesh() const
{
	return SourceComponent.IsValid() ? SourceComponent->GetSkeletalMeshAsset() : nullptr;
}

USkeletalMesh* FRigMapperPreviewViewModel::GetTargetMesh() const
{
	return TargetComponent.IsValid() ? TargetComponent->GetSkeletalMeshAsset() : nullptr;
}

void FRigMapperPreviewViewModel::ApplySourceMesh(USkeletalMesh* InMesh)
{
	if (!SourceComponent.IsValid())
	{
		return;
	}

	SourceComponent->SetSkeletalMesh(InMesh);

	// Re-enable preview so the component gets a fresh anim instance; SetSkeletalMesh re-initializes the
	// anim system and would otherwise leave the previous animation unbound.
	SourceComponent->EnablePreview(true, SourceAnimation.Get());
}

void FRigMapperPreviewViewModel::ApplyTargetMesh(USkeletalMesh* InMesh)
{
	if (!TargetComponent.IsValid())
	{
		return;
	}

	TargetComponent->SetSkeletalMesh(InMesh);

	// The target plays no animation - EnablePreview(true, nullptr) makes its UAnimPreviewInstance the
	// active anim instance, which is what FRigMapperPreviewEvaluator::ApplyToTarget writes overrides into.
	TargetComponent->EnablePreview(true, nullptr);
}

void FRigMapperPreviewViewModel::ApplyPreviewMeshes(const FSoftObjectPath& InSourceMeshPath, const FSoftObjectPath& InTargetMeshPath)
{
	if (!SourceComponent.IsValid() || !TargetComponent.IsValid())
	{
		bHasAppliedPreviewMeshPaths = false;
		return;
	}

	// A mesh already shown is resolved again once the user can no longer see it, so that it is cleared rather than
	// kept on screen for as long as its path stays the same.
	const auto IsShownMeshHidden = [](const USkeletalMesh* InShownMesh)
	{
		FString UnusedError;
		return InShownMesh && !UE::RigMapper::AssetAccess::CanReadAsset(*InShownMesh, UnusedError);
	};
	const bool bResolveSourceMesh = !bHasAppliedPreviewMeshPaths || AppliedSourceMeshPath != InSourceMeshPath
		|| (!InSourceMeshPath.IsNull() && !GetSourceMesh()) || IsShownMeshHidden(GetSourceMesh());
	const bool bResolveTargetMesh = !bHasAppliedPreviewMeshPaths || AppliedTargetMeshPath != InTargetMeshPath
		|| (!InTargetMeshPath.IsNull() && !GetTargetMesh()) || IsShownMeshHidden(GetTargetMesh());
	bool bComponentMeshChanged = false;

	if (bResolveSourceMesh)
	{
		USkeletalMesh* NewSourceMesh = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(InSourceMeshPath);
		if (NewSourceMesh != GetSourceMesh())
		{
			ApplySourceMesh(NewSourceMesh);
			bComponentMeshChanged = true;
		}
	}

	if (bResolveTargetMesh)
	{
		USkeletalMesh* NewTargetMesh = UE::RigMapper::AssetAccess::LoadVisibleAsset<USkeletalMesh>(InTargetMeshPath);
		if (NewTargetMesh != GetTargetMesh())
		{
			ApplyTargetMesh(NewTargetMesh);
			bComponentMeshChanged = true;
		}
	}

	AppliedSourceMeshPath = InSourceMeshPath;
	AppliedTargetMeshPath = InTargetMeshPath;
	bHasAppliedPreviewMeshPaths = true;

	if (bComponentMeshChanged)
	{
		UpdateComponentPlacement();

		// Re-apply after the target anim instance changes; it has no previous curve overrides.
		EvaluateAndApply();
	}
}

void FRigMapperPreviewViewModel::AdoptSharedMeshes()
{
	if (const URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		ApplyPreviewMeshes(Definition->SourceSkeletalMesh.ToSoftObjectPath(), Definition->TargetSkeletalMesh.ToSoftObjectPath());
	}
}

void FRigMapperPreviewViewModel::UnbindPreviewMeshesChanged()
{
	if (URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		if (PreviewMeshesChangedHandle.IsValid())
		{
			Definition->OnPreviewMeshesChanged.Remove(PreviewMeshesChangedHandle);
		}
	}

	PreviewMeshesChangedHandle.Reset();
	WatchedDefinition.Reset();
}

void FRigMapperPreviewViewModel::UpdateComponentPlacement()
{
	using namespace UE::RigMapper::CrossRig::Preview;

	if (!SourceComponent.IsValid() || !TargetComponent.IsValid())
	{
		return;
	}

	const double Separation = (GetRigRadius(GetSourceMesh()) + GetRigRadius(GetTargetMesh())) * SeparationFactor;

	// Separated on X, not Y: the stock preview camera looks along -Y, so separating on Y would put the
	// rigs in depth instead of side by side. Straddles the origin so adding the second mesh does not
	// shove the first off to one side.
	SourceComponent->SetWorldLocation(FVector(-Separation * 0.5, 0.0, 0.0));
	TargetComponent->SetWorldLocation(FVector(Separation * 0.5, 0.0, 0.0));

	// Bounds are consumed immediately by GetPreviewBounds for framing.
	SourceComponent->UpdateBounds();
	TargetComponent->UpdateBounds();

	OnPlacementChanged.Broadcast();
}

FBox FRigMapperPreviewViewModel::GetPreviewBounds() const
{
	FBox Bounds(ForceInit);

	if (SourceComponent.IsValid() && GetSourceMesh())
	{
		Bounds += SourceComponent->Bounds.GetBox();
	}

	if (TargetComponent.IsValid() && GetTargetMesh())
	{
		Bounds += TargetComponent->Bounds.GetBox();
	}

	return Bounds;
}

void FRigMapperPreviewViewModel::SetSourceAnimation(UAnimSequence* InSequence)
{
	SourceAnimation = InSequence;

	if (!SourceComponent.IsValid())
	{
		return;
	}

	SourceComponent->EnablePreview(true, InSequence);

	if (UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance())
	{
		AnimInstance->SetLooping(true);
	}
}

UAnimSequence* FRigMapperPreviewViewModel::GetSourceAnimation() const
{
	return SourceAnimation.Get();
}

UAnimSingleNodeInstance* FRigMapperPreviewViewModel::GetSourceAnimInstance() const
{
	return SourceComponent.IsValid() ? Cast<UAnimSingleNodeInstance>(SourceComponent->GetAnimInstance()) : nullptr;
}

void FRigMapperPreviewViewModel::SetPlaying(bool bInPlaying)
{
	// Playback and injection both decide the same input values, so starting playback disables injection.
	if (bInPlaying && bInjectionEnabled)
	{
		SetInjectionEnabled(false);
	}

	if (UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance())
	{
		AnimInstance->SetPlaying(bInPlaying);
	}
}

void FRigMapperPreviewViewModel::SetInjectionEnabled(bool bInEnabled)
{
	if (bInjectionEnabled == bInEnabled)
	{
		return;
	}

	bInjectionEnabled = bInEnabled;

	if (bInjectionEnabled)
	{
		// Pause directly rather than via SetPlaying, which would recurse back into disabling injection.
		if (UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance())
		{
			AnimInstance->SetPlaying(false);
		}

		// Pulls the live selection rather than trusting the last pushed one, so selecting a node and then
		// enabling isolate works with no intervening selection-change event.
		if (OnRequestGraphSelection.IsBound())
		{
			InjectionSelection = OnRequestGraphSelection.Execute();
		}

		RefreshInjectedInputs();
	}
	else
	{
		// Retires the overrides injection wrote; ordinary evaluation may drive a different output set.
		Evaluator.ClearTargetOverrides(TargetComponent.Get());
		ForceRefreshPose(TargetComponent.Get());
	}

	EvaluateAndApply();
}

void FRigMapperPreviewViewModel::SetInjectionSelection(const TArray<FRigMapperInjectionNode>& InSelectedNodes)
{
	InjectionSelection = InSelectedNodes;
	RefreshInjectedInputs();

	if (bInjectionEnabled)
	{
		EvaluateAndApply();
	}
}

void FRigMapperPreviewViewModel::SetInjectionValue(float InValue)
{
	InjectionValue = FMath::Clamp(InValue, 0.0f, 1.0f);

	if (bInjectionEnabled)
	{
		EvaluateAndApply();
	}
}

void FRigMapperPreviewViewModel::RefreshInjectedInputs()
{
	InjectedInputNames = FRigMapperInjectionResolver::ResolveInjectionInputs(ScratchDefinition.Get(), InjectionSelection);
}

FString FRigMapperPreviewViewModel::GetInjectionSummary() const
{
	if (!bInjectionEnabled)
	{
		return FString();
	}

	if (InjectionSelection.IsEmpty())
	{
		return TEXT("Isolate: select a node.");
	}

	if (InjectedInputNames.IsEmpty())
	{
		return TEXT("Isolate: selection drives no inputs.");
	}

	return FString::Printf(
		TEXT("Isolating %d input(s) at %.2f: %s."),
		InjectedInputNames.Num(),
		InjectionValue,
		*FString::Join(InjectedInputNames, TEXT(", ")));
}

bool FRigMapperPreviewViewModel::IsPlaying() const
{
	const UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance();
	return AnimInstance && AnimInstance->IsPlaying();
}

void FRigMapperPreviewViewModel::SetPlaybackPosition(float InPosition)
{
	UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance();
	if (!AnimInstance)
	{
		return;
	}

	AnimInstance->SetPosition(InPosition, /*bFireNotifies=*/false);

	// The source has not caught up to the new position until it re-evaluates.
	ForceRefreshPose(SourceComponent.Get());

	EvaluateAndApply();
}

float FRigMapperPreviewViewModel::GetPlaybackPosition() const
{
	const UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance();
	return AnimInstance ? AnimInstance->GetCurrentTime() : 0.0f;
}

float FRigMapperPreviewViewModel::GetPlaybackLength() const
{
	UAnimSingleNodeInstance* AnimInstance = GetSourceAnimInstance();
	return AnimInstance ? AnimInstance->GetLength() : 0.0f;
}

void FRigMapperPreviewViewModel::SetGraph(URigMapperDefinitionEditorGraph* InGraph)
{
	if (WatchedGraph.Get() != InGraph)
	{
		UnbindPreviewMeshesChanged();
		WatchedGraph = InGraph;

		if (InGraph)
		{
			if (URigMapperDefinition* Definition = InGraph->GetDefinition())
			{
				WatchedDefinition = Definition;
				PreviewMeshesChangedHandle = Definition->OnPreviewMeshesChanged.AddRaw(
					this,
					&FRigMapperPreviewViewModel::AdoptSharedMeshes);
			}
		}
	}

	if (const URigMapperDefinition* Definition = WatchedDefinition.Get())
	{
		ApplyPreviewMeshes(Definition->SourceSkeletalMesh.ToSoftObjectPath(), Definition->TargetSkeletalMesh.ToSoftObjectPath());
	}

	RefreshFromGraph();
}

void FRigMapperPreviewViewModel::RefreshFromGraph()
{
	URigMapperDefinitionEditorGraph* Graph = WatchedGraph.Get();
	if (!Graph)
	{
		Evaluator.SetDefinition(nullptr);

		// The graph can disappear while isolate mode still has overrides applied to the target.
		// Clear both the cached injection description and the target overrides before returning.
		InjectedInputNames.Reset();
		Evaluator.ClearTargetOverrides(TargetComponent.Get());
		ForceRefreshPose(TargetComponent.Get());

		LastValidationError.Reset();
		return;
	}

	if (!ScratchDefinition.IsValid())
	{
		// Reused across refreshes: the evaluator clears this object's cache entry before every rebuild,
		// so a fresh object per refresh would leave one dead cache entry per edit.
		ScratchDefinition.Reset(NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient));
	}

	// Compiles the current graph, including unsaved edits. Never pass the asset itself here.
	Graph->ApplyToDefinition(ScratchDefinition.Get());

	// Validates so a half-finished graph is reported rather than rendering as an inert target, and to
	// suppress the processor's "not validated" warning on every recompile.
	FRigMapperValidationContext ValidationContext;
	LastValidationError.Reset();

	const bool bDefinitionValid = ScratchDefinition->Validate(&ValidationContext);
	if (!bDefinitionValid)
	{
		// Reports the first error; validation errors on a partially wired graph tend to cascade.
		for (const FRigMapperValidationMessage& Message : ValidationContext.Messages)
		{
			if (Message.Severity == ERigMapperValidationSeverity::Error)
			{
				LastValidationError = FString::Printf(TEXT("The graph does not currently validate: %s"), *Message.Message);
				break;
			}
		}

		if (LastValidationError.IsEmpty())
		{
			LastValidationError = TEXT("The graph does not currently validate.");
		}
	}

	Evaluator.SetDefinition(bDefinitionValid ? ScratchDefinition.Get() : nullptr);

	// Re-resolved on every recompile, since the same selection can resolve to different inputs.
	RefreshInjectedInputs();

	EvaluateAndApply();
}

void FRigMapperPreviewViewModel::ForceRefreshPose(UDebugSkelMeshComponent* InComponent)
{
	if (!InComponent || !InComponent->GetSkeletalMeshAsset())
	{
		return;
	}

	InComponent->TickAnimation(0.0f, /*bNeedsValidRootMotion=*/false);
	InComponent->RefreshBoneTransforms(nullptr);
}

void FRigMapperPreviewViewModel::EvaluateAndApply()
{
	if (!SourceComponent.IsValid() || !TargetComponent.IsValid())
	{
		return;
	}

	if (bInjectionEnabled)
	{
		// Only the injected inputs are supplied; every other input is left unset rather than zeroed, so
		// isolating one expression does not also drive the rest of the face to rest.
		TMap<FName, float> InjectedCurves;
		InjectedCurves.Reserve(InjectedInputNames.Num());

		for (const FString& InputName : InjectedInputNames)
		{
			InjectedCurves.Add(FName(*InputName), InjectionValue);
		}

		Evaluator.ApplyCurvesToTarget(InjectedCurves, TargetComponent.Get());
	}
	else
	{
		Evaluator.ApplyToTarget(SourceComponent.Get(), TargetComponent.Get());
	}

	// Re-poses unconditionally: an apply that drives nothing still retires prior overrides, and skipping
	// the re-pose would leave the last result visually frozen.
	ForceRefreshPose(TargetComponent.Get());
}

void FRigMapperPreviewViewModel::TickPostWorldUpdate(float InDeltaTime)
{
	if (bInjectionEnabled)
	{
		// Nothing changes frame to frame while injecting: the source is paused and injected values are
		// constant. The paths that can change it re-evaluate explicitly.
		return;
	}

	EvaluateAndApply();
}

FString FRigMapperPreviewViewModel::GetSetupWarning() const
{
	if (!LastValidationError.IsEmpty())
	{
		return LastValidationError;
	}

	if (!GetSourceMesh())
	{
		return TEXT("No source rig.");
	}

	if (!GetTargetMesh())
	{
		return TEXT("No target rig.");
	}

	// The source animation is irrelevant while isolating.
	if (!bInjectionEnabled && !SourceAnimation.IsValid())
	{
		return TEXT("No source animation; inputs read zero.");
	}

	// Output curves can be written correctly with nothing consuming them; deliberately does not name
	// RigLogic specifically, since other rig types use a PoseAsset, morph targets, or curve-driven bones.
	const USkeletalMesh* TargetMesh = GetTargetMesh();
	if (TargetMesh && !TargetMesh->GetPostProcessAnimBlueprint())
	{
		return TEXT("Target has no post-process AnimBP; outputs won't deform it.");
	}

	return FString();
}
