// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"

#include "RigMapperCrossRigTypes.h"

#include "RigMapperCrossRigPose.generated.h"

#define UE_API RIGMAPPEREDITOR_API

/**
 * Which mechanism captured a pose snapshot.
 *
 * Ordered by how directly the values reflect an artist's posing intent: control values are what the
 * artist actually moved, curves are what the rig emitted for them, an animation frame is authored
 * data replayed rather than posed live.
 */
UENUM(BlueprintType)
enum class ERigMapperPoseCaptureProvider : uint8
{
	// Read from a skeletal mesh component's evaluated curve buffer.
	Curves,

	// Sampled from an animation sequence at a specific time.
	AnimFrame,

	// Read from a ControlRig hierarchy's current control values (the Face Control Board path).
	ControlRigControls
};

/**
 * Which side of a capture session a snapshot belongs to.
 *
 * Reference and mapped targets are SEPARATE buffers by design: the reference is the pose the artist
 * actually wants the target in, the mapped buffer is what the current definition produces. Treating
 * them as one would let an evaluation overwrite the very answer the artist is trying to teach.
 */
UENUM(BlueprintType)
enum class ERigMapperPoseBuffer : uint8
{
	// The source rig's current pose.
	Source,

	// The target rig posed by hand - the answer the pair teaches.
	TargetReference,

	// The target rig as the in-progress definition drives it - feedback, never an answer.
	TargetMapped
};

/**
 * One named scalar in a pose snapshot.
 *
 * Stored as an ARRAY of name/value pairs, not a TMap: UHT does not support custom KeyFuncs, and the
 * stock TMap<FString, ...> key funcs compare case-insensitively (see FRigMapperNameKeyFuncs for the
 * full rationale). Pose names leave the engine as text where casing is significant, so lookups here
 * are case-sensitive linear finds - snapshots are small enough that this is not a hot path.
 */
USTRUCT(BlueprintType)
struct FRigMapperPoseValue
{
	GENERATED_BODY()

	// Curve or control channel name, exactly as the rig exposes it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString Name;

	// Double to match the definition's weight/range precision; curves are floats but a pose that
	// feeds weight fitting should not lose precision before the fit runs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	double Value = 0.0;

	FRigMapperPoseValue() = default;

	FRigMapperPoseValue(const FString& InName, double InValue)
		: Name(InName)
		, Value(InValue)
	{
	}
};

/**
 * The pose of one rig at one moment: a set of named scalar values with provenance.
 *
 * Missing means MISSING, never zero: a name absent from Values says "not measured" and must be
 * excluded from any fit, while an explicit entry of 0 is negative evidence the fit should honor.
 * FindValue returning null is how that distinction is expressed.
 */
USTRUCT(BlueprintType)
struct FRigMapperPoseSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperPoseValue> Values;

	// Which mechanism produced this snapshot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	ERigMapperPoseCaptureProvider Provider = ERigMapperPoseCaptureProvider::Curves;

	// When the snapshot was taken, so a stale capture can be spotted after further posing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FDateTime CapturedAtUtc;

	bool IsEmpty() const
	{
		return Values.IsEmpty();
	}

	/**
	 * Case-sensitive lookup. Returns null when the name was not measured - callers must not treat
	 * that as 0.0.
	 */
	UE_API const FRigMapperPoseValue* FindValue(const FString& InName) const;

	/** Insert or replace by exact name match. */
	UE_API void SetValue(const FString& InName, double InValue);

	UE_API void Reset();

	UE_API FString ToString() const;
};

/**
 * One artist-authored correspondence: the source posed one way, the target posed by hand to match.
 * One pair yields one constraint per measured target value at fit time (Phase 2); nothing here
 * fits or emits definition edits.
 */
USTRUCT(BlueprintType)
struct FRigMapperPosePair
{
	GENERATED_BODY()

	// Human label for review UI and diagnostics ("brow raise", "smile left"). Unique within a library.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FString Label;

	// The source pose that should produce the reference.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperPoseSnapshot Source;

	// The hand-posed target - never the mapped pose. See ERigMapperPoseBuffer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperPoseSnapshot TargetReference;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FDateTime CapturedAtUtc;

	bool IsValid() const
	{
		return !Label.IsEmpty() && !Source.IsEmpty() && !TargetReference.IsEmpty();
	}

	UE_API FString ToString() const;
};

/**
 * The accumulating set of pose pairs for one rig pair, plus the live capture buffers.
 *
 * Editor-only by design: pairs describe an authoring session, not a rig mapping, and are
 * deliberately NOT persisted to URigMapperDefinition - the same decision as
 * ERigMapperCandidateReviewState's Transient specifier. The intended escape hatch, if session
 * survival is needed, is a sidecar file next to the definition, not fields on the runtime asset.
 *
 * INVARIANT: TargetReferenceBuffer and TargetMappedBuffer are written through separate APIs and
 * never alias. CommitCurrentPair consumes only SourceBuffer and TargetReferenceBuffer.
 */
USTRUCT(BlueprintType)
struct FRigMapperPoseLibrary
{
	GENERATED_BODY()

	// The rigs these pairs constrain. Informational; the capture session owns posing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperRigDescriptor SourceRig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperRigDescriptor TargetRig;

	// Committed pairs, oldest first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FRigMapperPosePair> Pairs;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperPoseSnapshot SourceBuffer;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperPoseSnapshot TargetReferenceBuffer;

	// What the current definition maps the source pose to. Compared against TargetReferenceBuffer
	// for artist feedback; CommitCurrentPair NEVER reads it.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Animation|Rig Mapper|Cross Rig")
	FRigMapperPoseSnapshot TargetMappedBuffer;

	/** Case-sensitive label lookup. */
	UE_API const FRigMapperPosePair* FindPair(const FString& InLabel) const;

	/**
	 * Commit the current source + reference buffers as a new pair.
	 *
	 * @param InLabel  Unique (case-sensitive) label for the pair.
	 * @param OutError Receives why a commit was rejected.
	 * @return True when the pair was added. On false, nothing was modified.
	 */
	UE_API bool CommitCurrentPair(const FString& InLabel, FString& OutError);

	/** Remove by exact label. @return Whether a pair was removed. */
	UE_API bool RemovePair(const FString& InLabel);

	UE_API FString ToString() const;
};

UE_API FString LexToString(ERigMapperPoseCaptureProvider InProvider);
UE_API FString LexToString(ERigMapperPoseBuffer InBuffer);

#undef UE_API
