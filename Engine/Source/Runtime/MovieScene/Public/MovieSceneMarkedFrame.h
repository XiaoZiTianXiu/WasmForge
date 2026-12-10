// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Decorations/MovieSceneDecorationContainer.h"
#include "Math/Color.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "MovieSceneFrameMigration.h"

#include "MovieSceneMarkedFrame.generated.h"

#define UE_API MOVIESCENE_API

struct FFrameRate;

/**
 * A user marked frame: either a single frame or a half-open [Start, End) mark range.
 *
 * A mark is also a decoration container, so a feature can attach its own data to a mark without the mark
 * knowing about it (see FMovieSceneDecorationContainer). Only struct decorations belong on a mark: they are
 * stored by value and copy with the mark, so they survive sorting, SetMarkedFrame's canonicalizing copy and
 * Blueprint round trips. A UObject decoration would be shared between those copies, and a mark is a value
 * struct with no UObject of its own to outer one to.
 *
 * In the editor a mark a movie scene has taken also carries a stable identity (GetId). Marks re-sort as they
 * move, so an index can name a different mark by the time a menu or dialog that captured it acts. Capture
 * the id instead and re-find the mark with UMovieScene::FindMarkedFrameById. UMovieScene mints the id when a
 * mark is added and keeps it when a mark is stored back over itself, so a mark keeps its identity across
 * every edit.
 *
 * The copy overload of UMovieScene::SetMarkedFrame replaces the decorations along with the rest of the mark,
 * which is also how they are edited: copy the stored mark, change its decorations and set it back.
 */
USTRUCT(BlueprintType)
struct FMovieSceneMarkedFrame
	: public FMovieSceneDecorationContainer
{
	GENERATED_BODY()

	/** Construct an unmigrated mark with an empty range. The accessors read frame zero until
	 * MigrateLegacyFrameNumber or SetRange gives it a real position. */
	UE_API FMovieSceneMarkedFrame();

	/** Construct a single-frame mark at the specified frame */
	UE_API FMovieSceneMarkedFrame(const FFrameNumber InFrameNumber);

	/** Construct a mark with the specified start and end frames, normalizing inverted bounds */
	UE_API FMovieSceneMarkedFrame(const FFrameNumber InStartFrame, const FFrameNumber InEndFrame);

	// Workaround for clang deprecation warnings for any deprecated members in implicitly-defined special member functions
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FMovieSceneMarkedFrame(const FMovieSceneMarkedFrame&) = default;
	FMovieSceneMarkedFrame(FMovieSceneMarkedFrame&&) = default;
	FMovieSceneMarkedFrame& operator=(const FMovieSceneMarkedFrame&) = default;
	FMovieSceneMarkedFrame& operator=(FMovieSceneMarkedFrame&&) = default;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	/** Return the inclusive start frame. Meaningful only on a canonical range, so marks not read from
	 * a movie scene need MigrateLegacyFrameNumber or RepairRange first. */
	UE_API FFrameNumber GetStartFrame() const;

	/** Return the exclusive end frame for a range, or the start frame for a single-frame mark.
	 * Meaningful only on a canonical range, like GetStartFrame. */
	UE_API FFrameNumber GetEndFrame() const;

	/** @return True if the start frame is different from the end frame. Meaningful only on a canonical
	 * range, like GetStartFrame. */
	UE_API bool IsRange() const;

	/** @return True once a real Range has been serialized, requiring an inclusive lower bound AND a
	 * non-open upper bound. Acts as the migration sentinel for legacy marks. A constructed Range uses
	 * an inclusive lower bound, whereas a default/unserialized Range is TRange::Empty()
	 * (exclusive lower), so legacy data (Range absent) reads as not-serialized and is migrated from
	 * FrameNumber on load. Do not change the default to an inclusive-lower range or legacy marks will
	 * be treated as already-migrated and lose their frame. */
	UE_API bool HasSerializedRange() const;

	/** Migrate a legacy mark saved before ranges existed. When no Range was ever serialized, the
	 * position is taken from the deprecated FrameNumber. No-op for marks whose range reads as
	 * serialized, which per HasSerializedRange requires an inclusive lower bound and a non-open
	 * upper bound. */
	UE_API void MigrateLegacyFrameNumber();

	/** @return Frame range as a half-open [Start, End). For a single-frame mark (Start == End) this is an empty range. */
	UE_API TRange<FFrameNumber> GetRange() const;

	/** Set the frame range, normalizing so the stored range is [min, max) for a real range and inclusive
	 * [S, S] for a single-frame mark, keeping the stored TRange non-empty (all empty TRanges compare equal,
	 * which breaks per-member delta serialization and would make IsRange() disagree with
	 * GetRange()/OverlapsRange() on an inverted range). Inverted input (End < Start) is swapped. Equal
	 * Start/End is preserved (a single-frame mark). All marked frame range edits that can invert the
	 * bounds should go through this. */
	UE_API void SetRange(const FFrameNumber InStartFrame, const FFrameNumber InEndFrame);

	/** Set both bounds to the specified frame, converting this value to a single-frame mark */
	UE_API void SetRangeStartAndEnd(const FFrameNumber InFrameNumber);

	/** Set the range from independently remapped frames, ordering an inverted pair. A mark range is
	 * kept at least one frame wide when the remap would collapse it, so a remap never silently turns
	 * a range into a single-frame mark. */
	UE_API void SetRangeNoCollapse(FFrameNumber InStartFrame, FFrameNumber InEndFrame);

	/** Transform the range from one frame rate to another, rounding to whole frames and normalizing
	 * through SetRange. A range is kept at least one frame wide when independent rounding would
	 * collapse it, so a transform never silently turns a range into a single-frame mark. */
	UE_API void TransformFrames(const FFrameRate& InFromRate, const FFrameRate& InToRate);

	/** @return True if this mark or mark range overlaps the specified range */
	UE_API bool OverlapsRange(const TRange<FFrameNumber>& InRange) const;

	/**
	 * Check whether this mark range contains the specified frame.
	 * Always false for a single-frame mark (Start == End), even at the mark's own frame.
	 *
	 * @param InFrameNumber The frame to test
	 * @param bInInclusiveEnd When true, the end frame itself counts as contained. When false, the range is treated as half-open [Start, End).
	 * @return True if this is a mark range and the frame is contained
	 */
	UE_API bool ContainsFrame(const FFrameNumber InFrameNumber, const bool bInInclusiveEnd = false) const;

	/**
	 * Check whether this marked frame holds data identical to another. Content is compared through the
	 * struct's reflected equality, and in the editor two marks that both carry an identity must agree on it
	 * too, so two marks one scene has stored differ even when alike in everything else. A mark with no
	 * identity, such as one built by value, is compared by content alone.
	 * Empty TRanges all compare equal, so the frame bounds are compared before the remaining struct data.
	 */
	UE_API bool IsIdenticalTo(const FMovieSceneMarkedFrame& InOther) const;

	/**
	 * Reflected equality, used by Blueprint array Find and Contains and by the save path when deciding
	 * whether a mark differs from its archetype. Compares content only and ignores the editor-only identity,
	 * so the answer is the same in the editor and in a cooked build, and an instanced scene whose marks
	 * were minted apart from its archetype's does not read as changed. IsIdenticalTo adds the identity.
	 */
	bool Identical(const FMovieSceneMarkedFrame* InOther, const uint32 InPortFlags) const;

#if WITH_EDITORONLY_DATA
	/**
	 * @return The mark's stable identity, invalid for a mark that has never been in a movie scene. Only
	 *         UMovieScene mints one and it keeps them across edits, so callers read this and never assign
	 *         it. A mark built by value or authored in a Blueprint variable carries none until a scene
	 *         takes it, and a copy taken back out of a scene keeps the id it was given.
	 *
	 * An id survives a save, so it keeps naming its mark across sessions. A mark saved before ids existed is
	 * stamped on load without dirtying the package, with an id derived from the scene's path so it is the
	 * same on every load from that path. A load from another path, such as the depot copy a source control
	 * diff opens in a temporary package, stamps different ids until the asset is saved with them. Duplicating
	 * a sequence copies its marks' ids, so an id names a mark only within one scene.
	 */
	UE_API const FGuid& GetId() const;
#endif

	/** Registers FUE5MainStreamObjectVersion, which PostSerialize's gate reads, then defers to the
	 * default property serialization. Only UMovieScene registers it otherwise, so a package holding a
	 * mark without one would record no version for it. */
	UE_API bool Serialize(FArchive& Ar);

	/** Load-time canonicalization. Repairs a serialized range written without SetRange's normalization
	 * (hand-edited or externally generated assets), and migrates legacy marks with no serialized range
	 * from the deprecated FrameNumber, covering instances persisted outside a UMovieScene, which
	 * UMovieScene::PostLoad never visits. Editor edit paths that bypass SetRange are repaired by
	 * UMovieScene::PostEditChangeProperty instead. */
	UE_API void PostSerialize(const FArchive& Ar);

	/** Canonicalize the stored range after a reflection edit that bypassed SetRange. A never-serialized
	 * (empty) range is migrated from the deprecated FrameNumber so the mark keeps its position. An
	 * open bound carries no frame value, so it collapses onto the opposite bound, turning a partially
	 * open range into a single-frame mark (anchored on the end frame when the start was open). Also
	 * restores SetRange's canonical bound shape ([min, max) for a range, inclusive [S, S] for a
	 * single-frame mark) with Start <= End and refreshes the deprecated FrameNumber mirror. */
	UE_API void RepairRange();

private:
#if WITH_EDITORONLY_DATA
	friend class UMovieScene;

	/**
	 * The stable identity. UMovieScene::AddMarkedFrame mints it for a new mark, UMovieScene::PostLoad stamps
	 * one onto a mark saved before ids existed, UMovieScene::PostEditChangeProperty stamps a mark a reflection
	 * write left without one and re-mints the copy a duplicate made, and UMovieScene::SetMarkedFrame keeps the
	 * stored mark's.
	 * Private so no hand-written code outside UMovieScene writes it: a copy of a mark this scene already
	 * holds must not keep a shared identity, and AddMarkedFrame re-mints in that case. A mark arriving from
	 * another scene keeps its id, because ids are unique within one scene only. Serialization, transactions
	 * and CopyScriptStruct reach it through reflection regardless, which is what carries an id through a
	 * save, an undo and the details panel's backing copy.
	 * The friend declaration is wider than this member: it also opens Range and the private frame setters,
	 * which must still only be written through SetRange and SetRangeStartAndEnd.
	 *
	 * Editor-only because nothing outside the editor reads or maintains it: GetId, UMovieScene::FindMarkedFrameById
	 * and all four write paths are editor-only too. Runtime names a mark by its label instead, which is what
	 * FMovieSceneSequencePlaybackParams and FindMarkedFrameByLabel resolve against. PostLoad stamps a legacy
	 * mark with an id derived from the scene's path, so a cook that keeps editor-only data is deterministic
	 * even though the stamp never dirties the asset.
	 */
	UPROPERTY()
	FGuid Id;
#endif

	/** Private so every write goes through SetRange/SetRangeStartAndEnd, which keep the stored range
	 * canonical ([min, max) for a range, inclusive [S, S] for a single-frame mark, Start <= End) and
	 * preserve the HasSerializedRange migration sentinel. Serialization and the details panel access
	 * this through reflection regardless. */
	UPROPERTY(EditAnywhere, Category = "Mark")
	FMovieSceneFrameRange Range;

public:
	/** Legacy serialized start frame for marks saved before marked frame ranges, migrated into Range on load
	 * (see UMovieScene::PostLoad). This dropped EditAnywhere and write access, so any Blueprint or Python
	 * that wrote MarkedFrame.FrameNumber must move to SetRange()/SetRangeStartAndEnd(). BlueprintReadOnly is
	 * kept as a deprecation bridge so existing read pins keep working (SetRange keeps this mirroring the
	 * start frame); new code should read through GetStartFrame()/GetEndFrame() (or the Blueprint nodes
	 * GetMarkedFrameStartFrame / GetMarkedFrameEndFrame / IsMarkedFrameRange).
	 * The property is deliberately NOT editor-only. Packages cooked before marked frame ranges store this property, so it
	 * must exist (and the PostLoad migration must run) in runtime builds or legacy marks collapse to frame 0. */
	UE_DEPRECATED(5.9, "Direct FrameNumber access no longer drives the mark: use GetStartFrame()/GetEndFrame() to read and SetRange()/SetRangeStartAndEnd() to write.")
	UPROPERTY(BlueprintReadOnly, Category = "Mark", meta=(DeprecatedProperty, DeprecationMessage="FrameNumber is deprecated, use Get Start Frame / Get End Frame instead"))
	FFrameNumber FrameNumber;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mark")
	FString Label;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Mark")
	FString Comment;

	UPROPERTY(EditAnywhere, Category = "Mark", DisplayName = "Color", meta=(EditCondition = bUseCustomColor))
	FLinearColor CustomColor;

	UPROPERTY(EditAnywhere, Category = "Mark")
	bool bUseCustomColor = false;

	UPROPERTY()
	FLinearColor Color_DEPRECATED = FLinearColor(0.f, 1.f, 1.f, 0.4f);
#endif

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mark", DisplayName="Is Determinism Fence?", meta=(Tooltip="When checked, treat this mark as a fence for evaluation purposes. Fences cannot be crossed in a single evaluation, and force the evaluation to be split into 2 separate parts. Only single-frame marks act as fences; this flag is ignored on mark ranges."))
	bool bIsDeterminismFence;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mark", DisplayName="Inclusive?", meta=(EditCondition="bIsDeterminismFence", Tooltip="Defines how this determinism fence determines the previous and next range: when true, the range will be dissected as (X, Y] -> (Y, Z], when false it will be (X, Y) -> [Y, Z]."))
	bool bIsInclusiveTime;

private:
	/** Set the inclusive lower bound without normalizing. Call only from operations that maintain Start <= End. */
	void SetStartFrame(const FFrameNumber InFrameNumber);

	/** Set the exclusive upper bound without normalizing. Call only from operations that maintain Start <= End. */
	void SetEndFrame(const FFrameNumber InFrameNumber);
};

template<>
struct TStructOpsTypeTraits<FMovieSceneMarkedFrame> : public TStructOpsTypeTraitsBase2<FMovieSceneMarkedFrame>
{
	enum
	{
		WithIdentical = true,
		WithSerializer = true,
		WithPostSerialize = true
	};
};

#undef UE_API
