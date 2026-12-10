// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperCrossRigPose.h"
#include "CrossRig/RigMapperPreviewEvaluator.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API RIGMAPPEREDITOR_API

class UAnimSequence;
class UControlRig;
class URigMapperDefinition;
class URigMapperDefinitionEditorGraph;
class USkeletalMeshComponent;

/**
 * FRigMapperPosePairViewModel
 *
 * Capture/eval unit over FRigMapperPoseLibrary: dispatches FRigMapperPoseCapture, evaluates the
 * mapped pose through the live graph, and commits pairs. Not owned by the Pose Pairs wizard —
 * that session is FRigMapperPoseAuthoringViewModel. This class is currently exercised by the
 * RigMapperPosePairViewModelTests automation suite; a host that instantiates it must call SetGraph
 * once before first use and NotifyGraphEdited on every graph edit or external patch.
 *
 * The mapped pose is NOT read from the preview scene: a Face Board capture poses ControlRig
 * controls the preview's curve buffer never sees, so evaluating the preview would map a different
 * pose than the one just captured. Instead EvaluateMapped compiles the live graph into a scratch
 * definition (same pattern as FRigMapperPreviewViewModel::RefreshFromGraph) and runs
 * FRigMapperPreviewEvaluator::EvaluatePose on the captured SourceBuffer. Missing source names stay
 * unset, so "not measured" is never turned into a zero by the fit's raw material.
 *
 * Writes nothing to URigMapperDefinition: the library is editor-session state by design (see
 * FRigMapperPoseLibrary), and graph edits only flip the mapped-stale flag.
 */
class FRigMapperPosePairViewModel : public TSharedFromThis<FRigMapperPosePairViewModel>
{
public:
	UE_API FRigMapperPosePairViewModel();

	/** Sets the graph the mapped pose is compiled from. Called once by the owning host before first use. */
	UE_API void SetGraph(URigMapperDefinitionEditorGraph* InGraph);

	/**
	 * Marks the mapped pose stale (and drops the cached coverage summary). The owner must call this
	 * on any graph edit or external patch;
	 * successful source captures and SetSourceValueForTest also mark stale, since the mapped buffer
	 * maps the previous source pose. Cleared by a successful EvaluateMapped. Deliberately not
	 * auto-reevaluating: recompiling on every node drag would fight the artist mid-edit.
	 */
	void NotifyGraphEdited()
	{
		bMappedStale = true;
		bCoverageValid = false;
	}

	/** True when the graph or the captured source has changed since the last successful mapped evaluation. */
	bool IsMappedStale() const
	{
		return bMappedStale;
	}

	/**
	 * Capture the source pose from a component's evaluated curve buffer.
	 * On false, OutError is set and the source buffer is unchanged.
	 */
	UE_API bool CaptureSourceFromComponent(const USkeletalMeshComponent* InComponent, FString& OutError);

	/** Capture the source pose by sampling an animation sequence at a time in seconds. */
	UE_API bool CaptureSourceFromAnimSequence(const UAnimSequence* InSequence, float InTimeSeconds, FString& OutError);

	/**
	 * Capture the source pose from a ControlRig's CURRENT control values (Face Board path).
	 * The rig must already be posed - this never ticks Sequencer or evaluates the rig.
	 */
	UE_API bool CaptureSourceFromControlRig(const UControlRig* InControlRig, FString& OutError);

	/** Reference-side counterparts. Only TargetReferenceBuffer is ever written. */
	UE_API bool CaptureReferenceFromComponent(const USkeletalMeshComponent* InComponent, FString& OutError);
	UE_API bool CaptureReferenceFromAnimSequence(const UAnimSequence* InSequence, float InTimeSeconds, FString& OutError);
	UE_API bool CaptureReferenceFromControlRig(const UControlRig* InControlRig, FString& OutError);

	/**
	 * Evaluate the captured source pose through the current graph into TargetMappedBuffer.
	 * Recompiles the scratch definition from the graph first, so unsaved edits are what gets
	 * evaluated. On false the mapped buffer is unchanged. Never writes the reference buffer.
	 */
	UE_API bool EvaluateMapped(FString& OutError);

	/** The pose library this session is building. Read-only to widgets; mutations go through the methods above. */
	const FRigMapperPoseLibrary& GetLibrary() const
	{
		return Library;
	}

	/** Commit/remove passthroughs so the panel never mutates the library directly. */
	UE_API bool CommitCurrentPair(const FString& InLabel, FString& OutError);
	UE_API bool RemovePair(const FString& InLabel);

	/**
	 * Test helper: write a named value into the source buffer without going through a capture
	 * provider. Production capture still uses CaptureSourceFrom*.
	 */
	UE_API void SetSourceValueForTest(const FString& InName, double InValue);

	/** Test helper: write a named value into the reference buffer without going through a capture. */
	UE_API void SetReferenceValueForTest(const FString& InName, double InValue);

	/** One live ControlRig instance offered to the picker, with a human-readable label. */
	struct FLiveRigEntry
	{
		TWeakObjectPtr<UControlRig> Rig;
		FString Label;
	};

	/**
	 * Enumerates ControlRig instances that can actually be captured right now: live (not a CDO or
	 * archetype), with a hierarchy. Bound rigs (Sequencer/level) are labelled by their hosting actor;
	 * Control Rig editor instances by object name. Callers hold TWeakObjectPtr - Sequencer recreates
	 * rig instances when a sequence reopens, so a stale entry fails capture rather than reading a dead rig.
	 */
	UE_API static void GetLiveControlRigs(TArray<TSharedPtr<FLiveRigEntry>>& OutEntries);

	/** One row of the reference-vs-mapped comparison. */
	struct FDiffRow
	{
		FString Name;
		bool bHasReference = false;
		double Reference = 0.0;
		bool bHasMapped = false;
		double Mapped = 0.0;
		/** Reference names differing only by case were captured with different values; Reference is the first. */
		bool bReferenceCaseConflict = false;
	};

	/**
	 * Union of reference and mapped names joined as FName (case-insensitive, matching EvaluateMapped).
	 * A name present on only one side stays present with its own flag - missing is never rendered as 0.
	 * Reference case variants with different values keep the first and set bReferenceCaseConflict.
	 * Sorted by |reference - mapped| descending.
	 */
	UE_API TArray<TSharedPtr<FDiffRow>> BuildDiffRows() const;

	/**
	 * "N/M source names are definition inputs; K/L reference names are definition outputs."
	 * The join matches EvaluateMapped (FName keys, case-insensitive): a case-only mismatch counts
	 * as joined, so the summary describes the same mapping the evaluation runs. Compiled from the
	 * live graph (unsaved edits included) and honest about zero overlap. Cached, but the cache is
	 * keyed on a cheap fingerprint of the graph's nodes and links, so it stays live even if the host
	 * misses a NotifyGraphEdited call. A name-join bug looks
	 * exactly like a working capture until something consumes the pair, so this is the earliest
	 * place to catch it. Returns empty when nothing is captured or the graph is unavailable.
	 */
	UE_API FString GetCoverageSummary() const;

	/** Last capture/evaluation error, or empty. Polled by the panel's status line. */
	const FString& GetLastError() const
	{
		return LastError;
	}

private:
	/**
	 * Compiles the watched graph into the scratch definition and points the evaluator at it.
	 * Mirrors FRigMapperPreviewViewModel::RefreshFromGraph: never compiles the asset itself, and
	 * validates so a half-wired graph is reported instead of silently mapping nothing.
	 */
	bool RefreshMappedDefinition(FString& OutError);

	/** FName overlap (case-insensitive, matching EvaluateMapped) between a snapshot and definition names. */
	static int32 CountOverlap(const FRigMapperPoseSnapshot& InSnapshot, const TArray<FString>& InDefinitionNames);
	static int32 CountOverlap(const FRigMapperPoseSnapshot& InSnapshot, const TMap<FString, FString>& InDefinitionNames);

	/** Node identity, names, types and pin link counts: everything the coverage join depends on. */
	static uint32 ComputeCoverageGraphFingerprint(const URigMapperDefinitionEditorGraph& InGraph);

	TWeakObjectPtr<URigMapperDefinitionEditorGraph> WatchedGraph;

	/** Transient, owned exclusively by this view model. Never the asset the editor has open. */
	TStrongObjectPtr<URigMapperDefinition> MappedScratchDefinition;

	/** Separate from MappedScratchDefinition so GetCoverageSummary never touches evaluator state. */
	mutable TStrongObjectPtr<URigMapperDefinition> CoverageScratchDefinition;

	/** Component-free evaluator: EvaluatePose only, never ApplyToTarget. */
	FRigMapperPreviewEvaluator MappedEvaluator;

	FRigMapperPoseLibrary Library;

	bool bMappedStale = true;
	FString LastError;
	mutable FString CachedCoverageSummary;
	mutable uint32 CoverageGraphFingerprint = 0;
	mutable bool bCoverageValid = false;
};

#undef UE_API
