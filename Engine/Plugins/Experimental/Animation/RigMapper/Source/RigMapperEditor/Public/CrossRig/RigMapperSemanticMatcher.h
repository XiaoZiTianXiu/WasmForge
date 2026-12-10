// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CrossRig/IRigMapperCandidateProvider.h"
#include "CrossRig/RigMapperCrossRigTypes.h"

#include "RigMapperSemanticMatcher.generated.h"

#define UE_API RIGMAPPEREDITOR_API

/**
 * Which side of the face a curve belongs to.
 *
 * Facial rigs encode this two different ways, and both appear in shipping definitions:
 * a leading marker (FN's "L_brow_up_pose", MetaHuman's "CTRL_L_mouth_dimple.ty") or a trailing one
 * (MetaHuman expression controls, "CTRL_expressions_browDownL").
 */
UENUM(BlueprintType)
enum class ERigMapperCurveSide : uint8
{
	// No side marker found. Common on rigs that leave centered controls unmarked ("jaw_open_pose").
	None,

	Left,

	Right,

	// Explicitly centered ("C_glabella_up_pose", "CTRL_C_jaw.tx").
	Center
};

/** Tunables for FRigMapperSemanticMatcher. */
USTRUCT(BlueprintType)
struct FRigMapperSemanticMatcherConfig
{
	GENERATED_BODY()

	/**
	 * Lowest confidence worth proposing.
	 *
	 * The default is a stated semantic rather than a tuned peak: 0.5 is the Dice score at which half the
	 * combined token mass of the two names agrees. It is deliberately NOT fitted against any answer key -
	 * doing that would be optimizing a proxy. Review UI should sort by confidence rather than hide what
	 * falls below this, so lowering it costs noise but never hides a match.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double MinConfidence = 0.5;

	// How many runner-up source curves to record per target, for a reviewer to switch to.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig", meta = (ClampMin = "0"))
	int32 MaxAlternativesPerTarget = 3;

	/**
	 * Drop pairs whose only disagreement is a pair of opposed direction words ("up" against "down",
	 * "left" against "right").
	 *
	 * Such a pair is usually an inverted mapping, and names alone cannot say whether the rig actually
	 * wants a negative gain there - that is a magnitude claim only measurement can make. Rejecting is
	 * therefore more honest than proposing a guessed sign. Turn this off to see them anyway.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	bool bRejectOpposedDirections = true;

	/**
	 * Confidence multiplier when one name is sided and the other is not, or one is centered and the other
	 * unmarked. Both are plausible - many rigs leave centered controls unmarked - but it is weaker
	 * evidence than two names agreeing outright.
	 *
	 * Left against Right is never softened by a penalty; it is rejected outright, because a silently
	 * mirrored mapping is the single most damaging error this matcher could make.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double UnmatchedSidePenalty = 0.75;

	// Extra token spellings to fold into a canonical form, for rigs this matcher has not met yet.
	// Keys and values are compared lowercase.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TMap<FString, FString> AdditionalAliases;

	// Extra tokens carrying no anatomical meaning, dropped before comparison. Compared lowercase.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	TArray<FString> AdditionalNoiseTokens;

	/**
	 * Also consider names a definition cannot drive - in practice, bones.
	 *
	 * Off by default because a RigMapperDefinition reads and writes float curves: an edge naming a bone
	 * would produce a definition that cannot be applied. Turn it on to get bone-to-bone correspondence for
	 * REPORTING, which is useful alongside the measurement-based solver because that solver works in bone
	 * space. A candidate set produced this way must not be handed to the patch applier.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Animation|Rig Mapper|Cross Rig")
	bool bIncludeNonDrivableElements = false;

	/** True when every tunable is within its UI clamp range; script callers bypass those clamps. */
	bool IsValid() const
	{
		return FMath::IsFinite(MinConfidence) && MinConfidence >= 0.0 && MinConfidence <= 1.0
			&& FMath::IsFinite(UnmatchedSidePenalty) && UnmatchedSidePenalty >= 0.0 && UnmatchedSidePenalty <= 1.0
			&& MaxAlternativesPerTarget >= 0;
	}
};

/**
 * One token of a curve name, with every canonical reading it could carry.
 *
 * Canonical is a set rather than a single value because rig vocabulary genuinely overloads words:
 * "lower" is both anatomy ("lower lip") and direction ("upper lip lower"), and "upper"/"U" likewise.
 * Collapsing each token to one reading would silently discard whichever half of the real matches
 * disagreed with the choice, so a token matches when the two readings intersect at all.
 *
 * Not reflected: TArray<TSet<>> is not a legal UPROPERTY, and nothing outside C++ needs the tokens.
 */
struct FRigMapperCurveToken
{
	// The token as it appeared, lowercased. Kept for diagnostics.
	FString Text;

	// Every canonical form this token could mean. Aliases replace Text ("raise" -> {"up"});
	// unknown tokens keep Text so they still match themselves.
	TSet<FString> Canonical;

	/**
	 * How much this token contributes to a score, relative to an anatomy or action word at 1.0.
	 *
	 * Chain indices are discounted because an index says WHICH joint within a chain, never which chain:
	 * "thumb_01_l" and "pinky_01_l" share their index and nothing else, and at equal weight that shared
	 * digit alone would lift two different fingers to the default threshold.
	 */
	double Weight = 1.0;

	bool Matches(const FRigMapperCurveToken& InOther) const
	{
		for (const FString& Form : Canonical)
		{
			if (InOther.Canonical.Contains(Form))
			{
				return true;
			}
		}
		return false;
	}
};

/** A curve name decomposed into the parts worth comparing. */
struct FRigMapperCurveTokens
{
	// The name exactly as it appeared. This is what goes back into a definition; never the canonical form,
	// because definitions are matched by literal string and the casing has to survive the round trip.
	FString OriginalName;

	// Anatomy and action tokens, in name order, with noise and side markers removed.
	TArray<FRigMapperCurveToken> Tokens;

	ERigMapperCurveSide Side = ERigMapperCurveSide::None;

	// Trailing channel, without the dot ("ty", "tx"), or empty. Informational: rigs disagree on whether a
	// control is one channel or many, so channels are reported but not required to agree.
	FString Channel;

	bool HasTokens() const
	{
		return !Tokens.IsEmpty();
	}
};

/**
 * FRigMapperSemanticMatcher
 *
 * Proposes source-curve -> target-curve pairs by comparing names: strip the boilerplate, split into
 * tokens, fold synonyms together, then score the overlap.
 *
 * This is the cheap provider that runs first. It knows nothing about geometry, so it can only claim that
 * two names describe the same thing - never how strongly one should drive the other. Every edge it emits
 * carries a gain of exactly 1.0 and no range, and says so in its evidence. Gains and signs come from the
 * measurement-based solver, which is a separate provider.
 *
 * Deliberately asset-free: it takes curve name lists, so it is testable without loading a rig.
 */
class FRigMapperSemanticMatcher : public IRigMapperCandidateProvider
{
public:
	UE_API FRigMapperSemanticMatcher();

	UE_API explicit FRigMapperSemanticMatcher(const FRigMapperSemanticMatcherConfig& InConfig);

	virtual ~FRigMapperSemanticMatcher() override = default;

	// IRigMapperCandidateProvider
	UE_API virtual FString GetProviderName() const override;
	UE_API virtual ERigMapperCandidateProvider GetProviderType() const override;
	UE_API virtual bool SupportsRigPair(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig) const override;
	UE_API virtual FRigMapperCandidateSet GenerateCandidates(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig) override;
	// End IRigMapperCandidateProvider

	const FRigMapperSemanticMatcherConfig& GetConfig() const
	{
		return Config;
	}

	/**
	 * Decompose a curve name. Exposed because canonicalization is the part most worth inspecting when a
	 * match looks wrong, and the part most worth testing directly.
	 */
	UE_API FRigMapperCurveTokens Tokenize(const FString& InCurveName) const;

	/**
	 * Score one pair in [0,1]. Zero means "do not propose", and OutRejectionReason says why - either the
	 * names simply disagree, or a rule refused the pair outright (mirrored side, opposed direction).
	 *
	 * @param OutEvidenceSummary	Human-readable account of what matched, for the review UI.
	 * @param OutRejectionReason	Set only when the score is zero.
	 */
	UE_API double ScorePair(
		const FRigMapperCurveTokens& InSource,
		const FRigMapperCurveTokens& InTarget,
		FString& OutEvidenceSummary,
		FString& OutRejectionReason) const;

	// True when the two sides may describe the same control at all. Left against Right never may.
	static UE_API bool AreSidesCompatible(ERigMapperCurveSide InSourceSide, ERigMapperCurveSide InTargetSide);

	// True when these two canonical forms name opposite directions.
	static UE_API bool AreDirectionsOpposed(const FString& InCanonicalA, const FString& InCanonicalB);

private:
	FRigMapperSemanticMatcherConfig Config;
};

UE_API FString LexToString(ERigMapperCurveSide InSide);

#undef UE_API
