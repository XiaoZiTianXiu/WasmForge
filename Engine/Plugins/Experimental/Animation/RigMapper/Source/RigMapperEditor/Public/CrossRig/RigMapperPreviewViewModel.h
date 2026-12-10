// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperInjectionResolver.h"
#include "CrossRig/RigMapperPreviewEvaluator.h"
#include "Delegates/Delegate.h"
#include "Math/Box.h"
#include "UObject/StrongObjectPtr.h"

#define UE_API RIGMAPPEREDITOR_API

class FRigMapperPreviewScene;
class UAnimSequence;
class UAnimSingleNodeInstance;
class UDebugSkelMeshComponent;
class URigMapperDefinition;
class URigMapperDefinitionEditorGraph;
class USkeletalMesh;

/**
 * Returns the graph's current selection.
 *
 * Bound by the toolkit, which owns the graph editor widget. Called when injection is enabled, to pick
 * up a selection made before that point.
 */
DECLARE_DELEGATE_RetVal(TArray<FRigMapperInjectionNode>, FRigMapperOnRequestGraphSelection);

/**
 * Owns the source and target preview components in an FRigMapperPreviewScene and drives an
 * FRigMapperPreviewEvaluator between them once per frame.
 *
 * Handles component lifecycle, asset selection and playback; the mapping itself lives in the evaluator.
 *
 * Previews the live editor graph, not the saved asset: RefreshFromGraph() compiles the current graph
 * into an owned transient scratch definition. It must be called after a graph edit for the preview to
 * reflect it - not every edit path broadcasts a change notification, which is why the panel carries a
 * Refresh button.
 */
class FRigMapperPreviewViewModel : public TSharedFromThis<FRigMapperPreviewViewModel>
{
public:
	UE_API FRigMapperPreviewViewModel();
	UE_API ~FRigMapperPreviewViewModel();

	/**
	 * Creates the source and target preview components. Call exactly once, before anything else.
	 *
	 * @param InPreviewScene Scene to register the components with.
	 */
	UE_API void Initialize(const TSharedRef<FRigMapperPreviewScene>& InPreviewScene);

	/** Sets the rig the definition reads curves from. @param InMesh Source mesh, or null to clear. */
	UE_API void SetSourceMesh(USkeletalMesh* InMesh);

	/** Sets the rig the definition writes curves to. @param InMesh Target mesh, or null to clear. */
	UE_API void SetTargetMesh(USkeletalMesh* InMesh);

	/** Sets a preview mesh from its soft path, retaining paths that cannot currently resolve. */
	UE_API void SetSourceMeshPath(const FSoftObjectPath& InMeshPath);
	UE_API void SetTargetMeshPath(const FSoftObjectPath& InMeshPath);

	/** @return The source mesh's persisted path, including unresolved paths. */
	UE_API FString GetSourceMeshPath() const;

	/** @return The target mesh's persisted path, including unresolved paths. */
	UE_API FString GetTargetMeshPath() const;

	/** @return The source rig, or null. */
	UE_API USkeletalMesh* GetSourceMesh() const;

	/** @return The target rig, or null. */
	UE_API USkeletalMesh* GetTargetMesh() const;

	/**
	 * Sets the animation the source rig plays.
	 *
	 * @param InSequence Animation to play, or null. Without one the source holds its reference pose and
	 *                   every curve reads zero, which GetSetupWarning() reports.
	 */
	UE_API void SetSourceAnimation(UAnimSequence* InSequence);

	/** @return The animation the source rig is playing, or null. */
	UE_API UAnimSequence* GetSourceAnimation() const;

	/** Starts or stops source playback. Starting playback disables injection. */
	UE_API void SetPlaying(bool bInPlaying);

	/** @return True while the source animation is playing. */
	UE_API bool IsPlaying() const;

	/**
	 * Scrubs the source animation and re-evaluates immediately.
	 *
	 * @param InPosition Playback position in seconds.
	 */
	UE_API void SetPlaybackPosition(float InPosition);

	/** @return Current source playback position in seconds. */
	UE_API float GetPlaybackPosition() const;

	/** @return Length of the source animation in seconds, or 0 if none is set. */
	UE_API float GetPlaybackLength() const;

	/** Sets the graph this preview compiles from. Called once by the toolkit. */
	UE_API void SetGraph(URigMapperDefinitionEditorGraph* InGraph);

	/**
	 * Enables injection mode: pauses the source animation and drives the selected graph node through the
	 * definition at a fixed value. Mutually exclusive with playback.
	 */
	UE_API void SetInjectionEnabled(bool bInEnabled);

	/** @return True while injection mode is active. */
	bool IsInjectionEnabled() const
	{
		return bInjectionEnabled;
	}

	/**
	 * Sets the graph selection to inject, resolved to Input names via FRigMapperInjectionResolver.
	 * Safe to call on every selection change; does nothing visible while injection is disabled.
	 *
	 * @param InSelectedNodes Currently selected graph nodes.
	 */
	UE_API void SetInjectionSelection(const TArray<FRigMapperInjectionNode>& InSelectedNodes);

	/** Bound by the toolkit; queried when injection is enabled. */
	FRigMapperOnRequestGraphSelection OnRequestGraphSelection;

	/** Sets the value every injected input is driven to. @param InValue Clamped to [0,1]. */
	UE_API void SetInjectionValue(float InValue);

	/** @return The value injected inputs are driven to, in [0,1]. */
	float GetInjectionValue() const
	{
		return InjectionValue;
	}

	/**
	 * @return The Input names currently being injected. Selecting a single Output can resolve to several
	 *         inputs when its driver is a multi-input WeightedSum.
	 */
	const TArray<FString>& GetInjectedInputNames() const
	{
		return InjectedInputNames;
	}

	/** @return A description of what injection is currently driving, or an empty string when it is off. */
	UE_API FString GetInjectionSummary() const;

	/**
	 * Recompiles the scratch definition from the current graph and invalidates the evaluator.
	 * See the class comment for when this must be called.
	 */
	UE_API void RefreshFromGraph();

	/**
	 * Evaluates the mapping for this frame. Called by FRigMapperPreviewScene::Tick after the world - and
	 * therefore both components' anim graphs - has ticked.
	 */
	UE_API void TickPostWorldUpdate(float InDeltaTime);

	/** @return Diagnostics from the most recent evaluation. */
	const FRigMapperPreviewStats& GetLastStats() const
	{
		return Evaluator.GetLastStats();
	}

	/** @return Number of curve overrides currently driven on the target. */
	int32 GetAppliedOverrideCount() const
	{
		return Evaluator.GetAppliedOverrideCount();
	}

	/**
	 * @return A setup problem that would make the preview misleading, or an empty string if there is
	 *         none. Reported worst-first: graph validation, then missing meshes, animation, or a target
	 *         with no post-process anim blueprint to consume the output curves.
	 */
	UE_API FString GetSetupWarning() const;

	/** @return The source preview component, or null before Initialize. */
	UDebugSkelMeshComponent* GetSourceComponent() const
	{
		return SourceComponent.Get();
	}

	/** @return The target preview component, or null before Initialize. */
	UDebugSkelMeshComponent* GetTargetComponent() const
	{
		return TargetComponent.Get();
	}

	/**
	 * @return Combined world bounds of whichever rigs are set. Invalid when neither is set, so callers
	 *         must check IsValid before framing on it.
	 */
	UE_API FBox GetPreviewBounds() const;

	/** Raised after either rig's placement changes, so the viewport can re-frame. */
	FSimpleMulticastDelegate OnPlacementChanged;

private:
	UAnimSingleNodeInstance* GetSourceAnimInstance() const;

	/** Applies both persisted paths to the preview without writing them back to the definition. */
	void ApplyPreviewMeshes(const FSoftObjectPath& InSourceMeshPath, const FSoftObjectPath& InTargetMeshPath);
	/** Without a watched definition: the last requested path (kept even when unresolved), else the shown mesh. */
	FSoftObjectPath GetUnboundMeshPath(bool bSource) const;
	void ApplySourceMesh(USkeletalMesh* InMesh);
	void ApplyTargetMesh(USkeletalMesh* InMesh);
	void AdoptSharedMeshes();
	void UnbindPreviewMeshesChanged();

	/** Places the two rigs side by side, spaced off their own bounds. Re-run whenever either mesh changes. */
	void UpdateComponentPlacement();

	/**
	 * Forces a component to re-evaluate its animation outside the world tick, at the current time.
	 *
	 * @param InComponent Component to re-pose.
	 */
	static void ForceRefreshPose(UDebugSkelMeshComponent* InComponent);

	/** Maps the source's current curves onto the target, or the injected values while injection is on. */
	void EvaluateAndApply();

	/**
	 * Re-resolves the current selection against the scratch definition. Must be re-run after a graph
	 * edit as well as a selection change, since the same selection can resolve to different inputs.
	 */
	void RefreshInjectedInputs();

	TWeakPtr<FRigMapperPreviewScene> PreviewScenePtr;

	/** Registered with the preview scene, which references them for GC; also held strongly here. */
	TStrongObjectPtr<UDebugSkelMeshComponent> SourceComponent;
	TStrongObjectPtr<UDebugSkelMeshComponent> TargetComponent;

	TWeakObjectPtr<URigMapperDefinitionEditorGraph> WatchedGraph;
	TWeakObjectPtr<URigMapperDefinition> WatchedDefinition;
	FDelegateHandle PreviewMeshesChangedHandle;
	FSoftObjectPath AppliedSourceMeshPath;
	FSoftObjectPath AppliedTargetMeshPath;
	bool bHasAppliedPreviewMeshPaths = false;

	/** Transient, owned exclusively by this view model. Never the asset the editor has open, and never saved. */
	TStrongObjectPtr<URigMapperDefinition> ScratchDefinition;

	TWeakObjectPtr<UAnimSequence> SourceAnimation;

	/** First validation error from the last RefreshFromGraph, or empty. Cached because the status line polls every frame. */
	FString LastValidationError;

	bool bInjectionEnabled = false;

	float InjectionValue = 1.0f;

	/** Kept alongside the resolved inputs so resolution can be redone after a graph edit. */
	TArray<FRigMapperInjectionNode> InjectionSelection;

	TArray<FString> InjectedInputNames;

	FRigMapperPreviewEvaluator Evaluator;
};

#undef UE_API
