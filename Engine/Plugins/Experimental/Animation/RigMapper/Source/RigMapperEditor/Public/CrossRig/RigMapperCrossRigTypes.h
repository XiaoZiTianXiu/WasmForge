// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Crc.h"
#include "UObject/SoftObjectPath.h"

#include "RigMapperDefinition.h"

#include "RigMapperCrossRigTypes.generated.h"

#define UE_API RIGMAPPEREDITOR_API

/**
 * Case-sensitive key funcs for rig element and curve names.
 *
 * Exists because the stock containers are the wrong tool here and silently so: `TSet<FString>` and
 * `TMap<FString, ...>` compare case-INSENSITIVELY - `FString::operator==` calls `Stricmp`, and
 * `GetTypeHash(FString)` is `FCrc::Strihash_DEPRECATED`. Using them for name lookups throws away the
 * entire reason this module chose FString over FName (see the plan's Chunk 0 deviation 1): these names
 * are written out as text - definition JSON, CSV, the offline solver - where the comparison IS
 * case-sensitive. A case-folded match is therefore a FALSE match, and nothing anywhere reports it.
 *
 * UE ships no stock case-sensitive FString key funcs; the Json module defines its own the same way
 * (`FCaseSensitiveStringKeyFuncs` in `Dom/JsonObject.h`).
 */
struct FRigMapperNameKeyFuncs : BaseKeyFuncs<FString, FString>
{
	static FORCEINLINE const FString& GetSetKey(const FString& InElement)
	{
		return InElement;
	}

	static FORCEINLINE bool Matches(const FString& InA, const FString& InB)
	{
		return InA.Equals(InB, ESearchCase::CaseSensitive);
	}

	static FORCEINLINE uint32 GetKeyHash(const FString& InKey)
	{
		// FCrc::StrCrc32 is case-sensitive; same choice, same reason, as ComputeElementListHash below.
		return FCrc::StrCrc32(*InKey);
	}
};

/**
 * A set of rig element / curve names that compares case-sensitively.
 *
 * Use this, never a bare `TSet<FString>`, anywhere names are looked up or deduplicated.
 */
using FRigMapperNameSet = TSet<FString, FRigMapperNameKeyFuncs>;

/**
 * Which mechanism proposed a candidate edge.
 * Ordered loosely by decreasing a-priori trust, but nothing depends on the ordering.
 */
UENUM(BlueprintType)
enum class ERigMapperCandidateProvider : uint8
{
	// Source and target curve names are identical.
	Exact,

	// Names matched through a curated alias/synonym table.
	Alias,

	// Names matched through tokenization, laterality and fuzzy comparison.
	Semantic,

	// Proposed by the deformation-field correspondence solver.
	Solver,

	// Authored by a human, or by an AI acting on a human instruction.
	Manual
};

/**
 * Human review verdict for a candidate edge.
 *
 * TRANSIENT BY DESIGN: review state describes an authoring session, not the rig mapping itself.
 * It is deliberately NOT persisted to URigMapperDefinition or any other asset - see the Transient
 * specifier on FRigMapperCandidateEdge::ReviewState. If you need review state to survive an editor
 * restart, revisit that decision explicitly (a sidecar file next to the definition is the intended
 * escape hatch) rather than serializing it onto the runtime asset.
 */
UENUM(BlueprintType)
enum class ERigMapperCandidateReviewState : uint8
{
	// Not yet looked at by a human.
	Pending,

	// Approved as proposed.
	Accepted,

	// Explicitly rejected; RejectionReason should say why.
	Rejected,

	// Accepted after the human or AI changed the proposed values.
	Modified
};

/**
 * One logical mutation of a RigMapper definition graph.
 * See FRigMapperGraphPatch for which fields each operation reads.
 */
UENUM(BlueprintType)
enum class ERigMapperGraphPatchOp : uint8
{
	// Create a feature node of NodeType named NodeName.
	AddNode,

	// Delete the node named NodeName and every connection to it.
	RemoveNode,

	// Replace the whole payload of an existing node (weights, range, keys, operation).
	RetuneNode,

	// Connect InputNames to the node named NodeName.
	ConnectPins,

	// Disconnect InputNames from the node named NodeName.
	DisconnectPins,

	// Set a single weight on a weighted sum node.
	SetNodeWeight,

	// Set the output range of a weighted sum node.
	SetNodeRange,

	// Replace the key table of an SDK node.
	SetSdkKeys
};

/**
 * Where a name in a rig descriptor came from.
 *
 * Provenance is not decoration: only some of these can be driven by a RigMapperDefinition, which reads
 * and writes float curves. A bone name is gathered for correspondence reporting and as the anchor the
 * measurement-based solver works in, but a definition can never name one as an output.
 */
UENUM(BlueprintType)
enum class ERigMapperRigElementSource : uint8
{
	// UAnimCurveMetaData on the USkeleton.
	SkeletonCurve,

	// UAnimCurveMetaData on the USkeletalMesh.
	MeshCurve,

	// A curve element of the mesh's default animating ControlRig.
	ControlRigCurve,

	// One animatable channel of a ControlRig control. A single-channel control contributes its bare name;
	// a transform control contributes one entry per channel ("CTRL_C_jaw.tx").
	ControlRigControl,

	// A skeleton bone. NOT drivable by a definition - see the note on ERigMapperRigElementSource.
	Bone
};

/**
 * One name a rig exposes, with the provenance needed to know what may be done with it.
 *
 * Name and Source together are the identity, because a ControlRig control conventionally mirrors the
 * bone it drives: "hand_l" can legitimately exist as both a bone and a control in the same rig, with
 * different drivability. Keying provenance by name alone would silently collapse the two.
 */
USTRUCT(BlueprintType)
struct FRigMapperRigElement
{
	GENERATED_BODY()

	// The name exactly as it would appear in a definition, including any channel suffix.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperRigElementSource Source = ERigMapperRigElementSource::MeshCurve;

	FRigMapperRigElement() = default;

	FRigMapperRigElement(const FString& InName, ERigMapperRigElementSource InSource)
		: Name(InName)
		, Source(InSource)
	{
	}

	// Whether a definition may read or write this name at all.
	bool IsDrivable() const
	{
		return Source != ERigMapperRigElementSource::Bone;
	}

	bool operator==(const FRigMapperRigElement& InOther) const
	{
		return Source == InOther.Source && Name.Equals(InOther.Name, ESearchCase::CaseSensitive);
	}
};

/**
 * Identity and name inventory of one side of a rig pair.
 *
 * Names are FString to match URigMapperDefinition::Inputs/Outputs and FRigMapperFeature::Name.
 * FName is deliberately avoided: its comparison is case-insensitive, and these names leave the engine
 * as text (definition JSON, CSV, the offline solver), where a case mismatch becomes a silent bad join.
 */
USTRUCT(BlueprintType)
struct FRigMapperRigDescriptor
{
	GENERATED_BODY()

	// The skeletal mesh this rig is described by. Soft so a descriptor can be held without loading the mesh.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FSoftObjectPath SkeletalMesh;

	// Every name the rig exposes, with provenance. Curves, ControlRig control channels and bones.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperRigElement> Elements;

	// Order-independent, case-sensitive hash of Elements. Identifies a rig revision without storing the
	// list twice. Not Blueprint-exposed: uint32 is not a Blueprint type.
	UPROPERTY()
	uint32 ElementListHash = 0;

	// A descriptor is usable once it names a mesh and has at least one element.
	bool IsValid() const
	{
		return SkeletalMesh.IsValid() && !Elements.IsEmpty();
	}

	// True when both descriptors point at the same mesh with the same inventory.
	bool MatchesRig(const FRigMapperRigDescriptor& InOther) const
	{
		return SkeletalMesh == InOther.SkeletalMesh && ElementListHash == InOther.ElementListHash;
	}

	// Names only, optionally restricted to what a definition may actually drive.
	UE_API TArray<FString> GetElementNames(bool bInDrivableOnly) const;

	UE_API int32 CountBySource(ERigMapperRigElementSource InSource) const;

	// Recompute ElementListHash from the current Elements. Call after mutating Elements.
	UE_API void RecomputeElementListHash();

	// Order-independent, case-sensitive hash of an element list. Folds in each element's source, since
	// name alone is not the identity.
	static UE_API uint32 ComputeElementListHash(const TArray<FRigMapperRigElement>& InElements);

	UE_API FString ToString() const;
};

/**
 * One proposed source-curve -> target-curve relationship, with the evidence that produced it.
 *
 * A candidate is a proposal, not a definition edit. Turning accepted candidates into graph changes is
 * the job of the patch applier, which lets the same review pipeline serve every provider.
 */
USTRUCT(BlueprintType)
struct FRigMapperCandidateEdge
{
	GENERATED_BODY()

	// Curve on the source rig that drives the target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString SourceCurveName;

	// Curve on the target rig being driven.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString TargetCurveName;

	// Signed multiplier applied to the source value. Negative means the target moves opposite the source.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	double Gain = 1.0;

	// Optional clamp on the resulting value. Reuses the definition's range type so one-sided clamps survive
	// the trip into a weighted sum feature without a lossy conversion.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperFeatureRange Range;

	// Which mechanism proposed this edge.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperCandidateProvider Provider = ERigMapperCandidateProvider::Manual;

	// Provider-reported confidence in [0,1]. Comparable only within one provider - see EvidenceSummary.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	double Confidence = 0.0;

	// Other source curves the provider considered for this target, best first. Lets a reviewer pick the
	// runner-up without re-running the provider.
	//
	// Alternatives are sources rather than targets because candidate generation enumerates TARGETS: a
	// definition's Outputs map is keyed by target curve, and a target is driven by one or more sources.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FString> AlternativeSourceCurveNames;

	// Version stamp of the solver configuration that produced this edge; empty for non-solver providers.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString SolverConfigVersion;

	// Human-readable justification, shown in the review UI. Free-form so providers can report whatever
	// they actually measured instead of being forced into a common numeric schema.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString EvidenceSummary;

	// Why a reviewer rejected this edge. Only meaningful when ReviewState is Rejected.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString RejectionReason;

	// Session-only review verdict. Transient so that storing a candidate set on an object cannot
	// accidentally persist it - see ERigMapperCandidateReviewState for the rationale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperCandidateReviewState ReviewState = ERigMapperCandidateReviewState::Pending;

	// An edge is usable once it names both endpoints.
	bool IsValid() const
	{
		return !SourceCurveName.IsEmpty() && !TargetCurveName.IsEmpty();
	}

	// True when the edge carries at least one clamp bound.
	bool HasRange() const
	{
		return Range.bHasLowerBound || Range.bHasUpperBound;
	}

	// True when the reviewer let this edge through, however it was reached.
	bool IsApproved() const
	{
		return ReviewState == ERigMapperCandidateReviewState::Accepted
			|| ReviewState == ERigMapperCandidateReviewState::Modified;
	}

	bool operator==(const FRigMapperCandidateEdge& InOther) const
	{
		// Case-sensitive; bare FString::operator== is Stricmp. See FRigMapperNameKeyFuncs.
		return SourceCurveName.Equals(InOther.SourceCurveName, ESearchCase::CaseSensitive)
			&& TargetCurveName.Equals(InOther.TargetCurveName, ESearchCase::CaseSensitive);
	}

	UE_API FString ToString() const;
};

/**
 * Everything one provider proposed for one rig pair.
 */
USTRUCT(BlueprintType)
struct FRigMapperCandidateSet
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperRigDescriptor SourceRig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperRigDescriptor TargetRig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperCandidateEdge> Edges;

	// Display name of the provider that produced this set.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString ProviderName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperCandidateProvider ProviderType = ERigMapperCandidateProvider::Manual;

	// When the set was generated, so a stale review session can be spotted after a rig or solver change.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FDateTime GeneratedAt;

	UE_API int32 CountByReviewState(ERigMapperCandidateReviewState InState) const;

	UE_API int32 CountByProvider(ERigMapperCandidateProvider InProvider) const;

	// Every edge a reviewer let through. Returned by value: the caller usually reorders or filters it further.
	UE_API TArray<FRigMapperCandidateEdge> GetApprovedEdges() const;

	UE_API const FRigMapperCandidateEdge* FindEdge(const FString& InSourceCurveName, const FString& InTargetCurveName) const;

	UE_API FString ToString() const;
};

/**
 * One logical mutation of a definition graph.
 *
 * Deliberately one operation per patch: a small vocabulary is easier for an AI to emit correctly and for
 * a human to read in an undo history than a single do-everything payload. Group related operations with
 * FRigMapperGraphPatchBatch when they must land together.
 *
 * Only the fields an operation documents as relevant are read; the rest are ignored.
 */
USTRUCT(BlueprintType)
struct FRigMapperGraphPatch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperGraphPatchOp Op = ERigMapperGraphPatchOp::AddNode;

	// Node the operation acts on. AddNode uses this exact name and fails if it is already taken;
	// the applier never uniquifies. The result echoes the same name.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString NodeName;

	// Feature type to create. Read by AddNode only. RetuneNode uses the existing node's type and ignores this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperFeatureType NodeType = ERigMapperFeatureType::WeightedSum;

	/**
	 * Weighted sum terms. Read by AddNode, RetuneNode and SetNodeWeight (which reads a single entry).
	 *
	 * KNOWN LIMITATION: these keys compare and hash case-insensitively. UHT does not support custom
	 * KeyFuncs on a reflected TMap, and the runtime store these are written into
	 * (FRigMapperWsFeature::Inputs) has the same property, so do not rely on case alone to distinguish
	 * two weighted-sum inputs.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TMap<FString, double> InputWeights;

	// Unweighted inputs for multiply/math payloads and named connections. SDK ConnectPins accepts one
	// name; MathOp ConnectPins is unsupported without an operand index. MathOp disconnect preserves slots.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FString> InputNames;

	// Output clamp. Read by AddNode, RetuneNode and SetNodeRange.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperFeatureRange Range;

	// SDK key table. Read by AddNode, RetuneNode and SetSdkKeys. SetSdkKeys needs at least two keys; AddNode and
	// RetuneNode accept none (keys set later) or at least two.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperSdkKey> SdkKeys;

	// Single input driving an SDK node. Read by AddNode and RetuneNode when NodeType is SDK.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString SdkInput;

	// Read by AddNode and RetuneNode when NodeType is MathOp.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperMathOperation MathOperation = ERigMapperMathOperation::Sum;

	// Where to place a newly created node, so AI-authored graphs stay readable instead of stacking at the origin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FVector2D NodePosition = FVector2D::ZeroVector;

	// NodePosition is only honored when this is set; an unset position lets the applier auto-layout.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	bool bHasNodePosition = false;

	// Why this edit was made. Populated by AI-driven edits so a human reading the undo history or the
	// diagnostics log can tell intent from accident.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString Rationale;

	// Shape-only check: does the patch name a node at all. Whether the operation is legal against a
	// particular graph is the applier's call, not the patch's.
	bool IsValid() const
	{
		return !NodeName.IsEmpty();
	}

	UE_API FString ToString() const;
};

/**
 * Outcome of applying one patch.
 */
USTRUCT(BlueprintType)
struct FRigMapperGraphPatchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	bool bSucceeded = false;

	// Echoes the operation that was attempted, so a result can be read without its patch alongside.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperGraphPatchOp Op = ERigMapperGraphPatchOp::AddNode;

	// Name of the affected node. Always the requested name: collisions are rejected, not renamed.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FString NodeName;

	// Errors and warnings, reusing the definition validation type so cross-rig diagnostics land in the
	// same message log as ordinary definition validation.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperValidationContext Validation;

	UE_API FString ToString() const;
};

/**
 * A group of patches that must land together.
 *
 * The applier stages the whole batch before committing it inside one transaction. One undo reverts
 * a committed batch. Failed batches leave live state untouched; canceling an undo transaction alone
 * would not restore mutations.
 */
USTRUCT(BlueprintType)
struct FRigMapperGraphPatchBatch
{
	GENERATED_BODY()

	// Applied in order. Later patches may reference nodes created by earlier ones.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperGraphPatch> Patches;

	// Shown in the editor's undo history, so an AI edit is identifiable there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString TransactionDescription;

	// When false, staging attempts every patch to collect diagnostics. This is not a dry run: a fully
	// successful batch still commits. Any operation failure rejects the entire batch without live edits.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	bool bStopOnFirstFailure = true;

	bool IsValid() const
	{
		return !Patches.IsEmpty();
	}
};

/**
 * Outcome of applying a batch.
 */
USTRUCT(BlueprintType)
struct FRigMapperGraphPatchBatchResult
{
	GENERATED_BODY()

	// True only when every patch succeeded and the transaction was kept.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	bool bSucceeded = false;

	// One entry per attempted patch, in submission order. Shorter than the batch when the applier stopped early.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperGraphPatchResult> Results;

	// Batch-level diagnostics that belong to no single patch, such as a rejected transaction.
	UPROPERTY(BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperValidationContext Validation;

	UE_API int32 GetSuccessCount() const;

	UE_API int32 GetFailureCount() const;

	UE_API FString ToString() const;
};

UE_API FString LexToString(ERigMapperRigElementSource InSource);
UE_API FString LexToString(ERigMapperCandidateProvider InProvider);
UE_API FString LexToString(ERigMapperCandidateReviewState InReviewState);
UE_API FString LexToString(ERigMapperGraphPatchOp InOp);

#undef UE_API
