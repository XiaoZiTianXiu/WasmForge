// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperSemanticMatcher.h"

namespace UE::RigMapper::CrossRig::Private
{
	/**
	 * Prefixes carrying no anatomical meaning, longest first so the more specific one wins.
	 * "CTRL_expressions_" must be tried before "CTRL_".
	 */
	static const TArray<FString>& GetStrippablePrefixes()
	{
		static const TArray<FString> Prefixes =
		{
			TEXT("CTRL_expressions_"),
			TEXT("CTRL_expression_"),
			TEXT("CTRL_")
		};
		return Prefixes;
	}

	/** Channel suffixes recognized after a trailing dot. */
	static const TSet<FString>& GetKnownChannels()
	{
		static const TSet<FString> Channels =
		{
			TEXT("tx"), TEXT("ty"), TEXT("tz"),
			TEXT("rx"), TEXT("ry"), TEXT("rz"),
			TEXT("sx"), TEXT("sy"), TEXT("sz")
		};
		return Channels;
	}

	/**
	 * Tokens that appear everywhere and therefore discriminate nothing.
	 *
	 * The joint and terminator markers come from body skeletons rather than faces: mGear and Fortnite
	 * rig joints carry a "_jnt"/"_Jnt" suffix, and most motion-capture conventions terminate chains with
	 * "_End"/"_end"/"End". Neither says anything about which body part a name refers to.
	 */
	static const TSet<FString>& GetNoiseTokens()
	{
		static const TSet<FString> Noise =
		{
			TEXT("ctrl"), TEXT("ctrls"),
			TEXT("expression"), TEXT("expressions"),
			TEXT("pose"), TEXT("poses"),
			TEXT("jnt"), TEXT("jt"), TEXT("joint"), TEXT("bone"), TEXT("bn"),
			TEXT("end"),

			// Fortnite rig-module classifiers. They say which rig module built the joint, not which body
			// part it is: "L_BipedLeg_A_Knee_Jnt" is a knee whether the module was biped, pawed or hoofed.
			// Left in, they pad the denominator and push correct matches below the threshold.
			TEXT("biped"), TEXT("quad"), TEXT("quadruped"), TEXT("pawed"), TEXT("hoofed"),
			TEXT("leaf"), TEXT("main")
		};
		return Noise;
	}

	/**
	 * Weight of a chain-index token relative to an anatomy or action word.
	 *
	 * An index distinguishes joints WITHIN a chain and says nothing about which chain, so "thumb_01_l"
	 * and "pinky_01_l" agree on their index and disagree on everything that matters. At equal weight that
	 * lone shared digit scores them at the default threshold, which would propose one finger for another.
	 */
	static constexpr double NumericTokenWeight = 0.5;

	/** True when every character is a digit. */
	static bool IsNumericToken(const FString& InToken)
	{
		if (InToken.IsEmpty())
		{
			return false;
		}

		for (int32 CharIndex = 0; CharIndex < InToken.Len(); ++CharIndex)
		{
			if (!FChar::IsDigit(InToken[CharIndex]))
			{
				return false;
			}
		}

		return true;
	}

	/**
	 * Token spelling -> canonical readings.
	 *
	 * Two rules kept this table honest, and both cost real matches when broken:
	 *
	 * - Only fold words that name the same thing. Squeeze and squint really are one concept across these
	 *   rigs; purse and narrow are not, however similar they read, and folding them invents matches.
	 * - Give a word every reading it genuinely has. "lower" is anatomy in "lower lip" and direction in
	 *   "upper lip lower"; MetaHuman's trailing "U"/"D" mean upper/lower on some controls and up/down on
	 *   others. Both readings are listed so a pair matches if either reading agrees.
	 *
	 * Vocabulary drawn from shipping FN Legacy, FN 3L and MetaHuman definitions.
	 */
	static const TMap<FString, TSet<FString>>& GetCanonicalForms()
	{
		auto MakeTable = []()
		{
			TMap<FString, TSet<FString>> Table;

			auto Alias = [&Table](const TCHAR* InToken, const TSet<FString>& InCanonical)
			{
				// Merge, never overwrite: a later Alias of the same token (e.g. "medial" as both inner
				// and a chain-position) must keep every reading. TMap::Add would silently drop the first.
				TSet<FString>& Existing = Table.FindOrAdd(FString(InToken));
				Existing.Append(InCanonical);
			};

			// Vertical direction.
			Alias(TEXT("up"), { TEXT("up") });
			Alias(TEXT("raise"), { TEXT("up") });
			Alias(TEXT("raiser"), { TEXT("up") });
			Alias(TEXT("elevate"), { TEXT("up") });
			Alias(TEXT("elevator"), { TEXT("up") });
			Alias(TEXT("lift"), { TEXT("up") });
			Alias(TEXT("down"), { TEXT("down") });
			Alias(TEXT("depress"), { TEXT("down") });
			Alias(TEXT("depressor"), { TEXT("down") });
			Alias(TEXT("drop"), { TEXT("down") });

			// Vertical position, which doubles as direction - see the note above.
			Alias(TEXT("upper"), { TEXT("upper"), TEXT("up") });
			Alias(TEXT("u"), { TEXT("upper"), TEXT("up") });
			Alias(TEXT("lower"), { TEXT("lower"), TEXT("down") });
			Alias(TEXT("d"), { TEXT("lower"), TEXT("down") });

			// Horizontal direction.
			Alias(TEXT("in"), { TEXT("in") });
			Alias(TEXT("inner"), { TEXT("in") });
			Alias(TEXT("medial"), { TEXT("in") });
			Alias(TEXT("out"), { TEXT("out") });
			Alias(TEXT("outer"), { TEXT("out") });
			Alias(TEXT("lateral"), { TEXT("out") });
			Alias(TEXT("left"), { TEXT("left") });
			Alias(TEXT("right"), { TEXT("right") });

			// Depth.
			Alias(TEXT("forward"), { TEXT("forward") });
			Alias(TEXT("fwd"), { TEXT("forward") });
			Alias(TEXT("front"), { TEXT("forward") });
			Alias(TEXT("back"), { TEXT("back") });
			Alias(TEXT("backward"), { TEXT("back") });
			Alias(TEXT("retract"), { TEXT("back") });

			// Aperture.
			Alias(TEXT("open"), { TEXT("open") });
			Alias(TEXT("close"), { TEXT("close") });
			Alias(TEXT("closed"), { TEXT("close") });
			Alias(TEXT("shut"), { TEXT("close") });
			Alias(TEXT("wide"), { TEXT("wide") });
			Alias(TEXT("widen"), { TEXT("wide") });
			Alias(TEXT("narrow"), { TEXT("narrow") });
			Alias(TEXT("narrower"), { TEXT("narrow") });

			// Actions.
			Alias(TEXT("squeeze"), { TEXT("squeeze") });
			Alias(TEXT("squint"), { TEXT("squeeze") });
			Alias(TEXT("blink"), { TEXT("blink") });
			Alias(TEXT("smile"), { TEXT("smile") });
			Alias(TEXT("frown"), { TEXT("frown") });
			Alias(TEXT("pull"), { TEXT("pull") });
			Alias(TEXT("press"), { TEXT("press") });
			Alias(TEXT("compress"), { TEXT("press") });
			Alias(TEXT("wrinkle"), { TEXT("wrinkle") });
			Alias(TEXT("wrinkler"), { TEXT("wrinkle") });
			Alias(TEXT("look"), { TEXT("look") });
			Alias(TEXT("gaze"), { TEXT("look") });

			// Anatomy.
			Alias(TEXT("brow"), { TEXT("brow") });
			Alias(TEXT("eyebrow"), { TEXT("brow") });
			Alias(TEXT("lid"), { TEXT("lid") });
			Alias(TEXT("eyelid"), { TEXT("lid") });
			Alias(TEXT("lip"), { TEXT("lip") });
			Alias(TEXT("lips"), { TEXT("lip") });
			Alias(TEXT("nose"), { TEXT("nose") });
			Alias(TEXT("nasal"), { TEXT("nose") });
			Alias(TEXT("glabella"), { TEXT("glabella") });
			Alias(TEXT("midbrow"), { TEXT("glabella") });

			// ----------------------------------------------------------------------------------------
			// Body vocabulary.
			//
			// Drawn from the skeleton tables in IKRigAutoCharacterizer.cpp, which enumerate real bone
			// names for UE4, UE5, Fortnite (human, biped, quadruped, raptor, amphibian), Mixamo, Daz3d,
			// CC4, HumanIK, Vicon, Xsense, mGear, Rokoko, Rigify, AdvancedSkeleton, Mocopi, Qualisys and
			// MoveOne. Those conventions disagree far more than facial ones do, and three words are
			// outright contradictory between them - see the multi-reading entries below.
			// ----------------------------------------------------------------------------------------

			// Upper limb. Fortnite, mGear and AdvancedSkeleton name the upper arm "Shoulder" (it follows a
			// separate Clavicle bone), while Mixamo and the mocap conventions use "Shoulder" for the
			// clavicle itself and "Arm" for the upper arm. Both readings are kept rather than picking one,
			// because either choice would silently mismap half of these skeletons.
			Alias(TEXT("upperarm"), { TEXT("upperarm") });
			Alias(TEXT("uparm"), { TEXT("upperarm") });
			Alias(TEXT("low"), { TEXT("lower"), TEXT("down") });
			Alias(TEXT("humerus"), { TEXT("upperarm") });
			Alias(TEXT("arm"), { TEXT("upperarm"), TEXT("arm") });
			Alias(TEXT("shoulder"), { TEXT("clavicle"), TEXT("upperarm") });
			Alias(TEXT("shldr"), { TEXT("clavicle"), TEXT("upperarm") });
			Alias(TEXT("clavicle"), { TEXT("clavicle") });
			Alias(TEXT("collar"), { TEXT("clavicle") });
			Alias(TEXT("scapula"), { TEXT("clavicle") });
			Alias(TEXT("lowerarm"), { TEXT("lowerarm") });
			Alias(TEXT("forearm"), { TEXT("lowerarm") });
			Alias(TEXT("elbow"), { TEXT("lowerarm") });
			Alias(TEXT("ulna"), { TEXT("lowerarm") });
			Alias(TEXT("hand"), { TEXT("hand") });
			Alias(TEXT("wrist"), { TEXT("hand") });

			// Lower limb. "Leg" is the shin in Mixamo, HumanIK and Vicon ("LeftUpLeg" then "LeftLeg") but a
			// whole-limb prefix in Fortnite and mGear ("leg_L0_thigh_jnt"); "Hip" is the pelvis in Mixamo
			// but the thigh in AdvancedSkeleton ("Hip_R" then "Knee_R"). Both keep both readings.
			Alias(TEXT("thigh"), { TEXT("thigh") });
			Alias(TEXT("femur"), { TEXT("thigh") });
			Alias(TEXT("hip"), { TEXT("pelvis"), TEXT("thigh") });
			Alias(TEXT("hips"), { TEXT("pelvis") });
			Alias(TEXT("calf"), { TEXT("calf") });
			Alias(TEXT("shin"), { TEXT("calf") });
			Alias(TEXT("knee"), { TEXT("calf") });
			Alias(TEXT("tibia"), { TEXT("calf") });
			Alias(TEXT("leg"), { TEXT("calf"), TEXT("leg") });
			Alias(TEXT("foot"), { TEXT("foot") });
			Alias(TEXT("ankle"), { TEXT("foot") });
			Alias(TEXT("ball"), { TEXT("ball") });
			Alias(TEXT("toebase"), { TEXT("ball") });
			Alias(TEXT("metatarsals"), { TEXT("ball") });
			Alias(TEXT("toe"), { TEXT("toe") });
			Alias(TEXT("toes"), { TEXT("toe") });
			Alias(TEXT("heel"), { TEXT("heel") });

			// Torso, neck and head.
			Alias(TEXT("pelvis"), { TEXT("pelvis") });
			Alias(TEXT("waist"), { TEXT("pelvis") });
			Alias(TEXT("spine"), { TEXT("spine") });
			Alias(TEXT("torso"), { TEXT("spine") });
			Alias(TEXT("abdomen"), { TEXT("spine") });
			Alias(TEXT("chest"), { TEXT("chest") });
			Alias(TEXT("neck"), { TEXT("neck") });
			Alias(TEXT("head"), { TEXT("head") });
			Alias(TEXT("tail"), { TEXT("tail") });

			// Digits. "Mid" is the middle finger in Daz3d, CC4 and Fortnite, but is also a chain position
			// in names like "NeckMid" and "IndexMid" - a low-precision overlap that the surrounding
			// anatomy tokens are relied on to outweigh.
			Alias(TEXT("thumb"), { TEXT("thumb") });
			Alias(TEXT("index"), { TEXT("index") });
			Alias(TEXT("middle"), { TEXT("middle") });
			Alias(TEXT("mid"), { TEXT("middle") });
			Alias(TEXT("ring"), { TEXT("ring") });
			Alias(TEXT("pinky"), { TEXT("pinky") });
			Alias(TEXT("little"), { TEXT("pinky") });
			Alias(TEXT("finger"), { TEXT("finger") });
			Alias(TEXT("metacarpal"), { TEXT("metacarpal") });
			Alias(TEXT("carpal"), { TEXT("metacarpal") });
			Alias(TEXT("meta"), { TEXT("metacarpal") });
			Alias(TEXT("palm"), { TEXT("metacarpal") });
			Alias(TEXT("inhand"), { TEXT("metacarpal") });

			// Position along a finger or limb chain.
			Alias(TEXT("proximal"), { TEXT("proximal") });
			Alias(TEXT("base"), { TEXT("proximal") });
			// Second reading of "medial": chain position (finger/limb mid joint). Merges with the
			// horizontal-direction reading ("in") added above - both are genuine across these rigs.
			Alias(TEXT("medial"), { TEXT("medial") });
			Alias(TEXT("distal"), { TEXT("distal") });
			Alias(TEXT("tip"), { TEXT("distal") });

			// Helper and corrective joints.
			Alias(TEXT("twist"), { TEXT("twist") });
			Alias(TEXT("roll"), { TEXT("twist") });
			Alias(TEXT("part"), { TEXT("twist") });
			Alias(TEXT("bend"), { TEXT("bend") });
			Alias(TEXT("root"), { TEXT("root") });

			return Table;
		};

		static const TMap<FString, TSet<FString>> Table = MakeTable();
		return Table;
	}

	/** Canonical forms that name opposite directions. Stored one way round; lookups try both. */
	static const TArray<TPair<FString, FString>>& GetDirectionOppositions()
	{
		static const TArray<TPair<FString, FString>> Oppositions =
		{
			{ TEXT("up"), TEXT("down") },
			{ TEXT("upper"), TEXT("lower") },
			{ TEXT("in"), TEXT("out") },
			{ TEXT("left"), TEXT("right") },
			{ TEXT("open"), TEXT("close") },
			{ TEXT("wide"), TEXT("narrow") },
			{ TEXT("forward"), TEXT("back") },

			// Chain position: confusing the near and far end of a finger is as wrong as confusing up with
			// down, and Rokoko names every finger joint this way.
			{ TEXT("proximal"), TEXT("distal") }
		};
		return Oppositions;
	}

	/**
	 * Split on separators, on lower-to-upper case boundaries, and on letter-to-digit boundaries.
	 *
	 * "L_mouth_upperLipRaise" yields mouth, upper, lip, raise. Digit splitting exists for body skeletons,
	 * where the same joint is spelled "Spine1", "Spine01", "spine_01" and "spine_001" across conventions;
	 * without it those are four unrelated tokens. Facial definitions in this project contain no digits at
	 * all, so the extra rule cannot disturb them.
	 *
	 * Runs of capitals are kept whole ("SDK" stays one token) because splitting them produces single
	 * letters that collide with the side and upper/lower markers.
	 *
	 * A colon is treated as a separator so namespaced names ("mixamorig:LeftForeArm") lose the namespace,
	 * which is then dropped as an unrecognized token rather than skewing the score.
	 */
	static void SplitIntoRawTokens(const FString& InText, TArray<FString>& OutTokens)
	{
		FString Current;

		for (int32 CharIndex = 0; CharIndex < InText.Len(); ++CharIndex)
		{
			const TCHAR Char = InText[CharIndex];

			if (Char == TEXT('_') || Char == TEXT('.') || Char == TEXT(' ') || Char == TEXT(':') || Char == TEXT('|'))
			{
				if (!Current.IsEmpty())
				{
					OutTokens.Add(Current);
					Current.Reset();
				}
				continue;
			}

			const bool bIsUpper = FChar::IsUpper(Char);
			const bool bIsDigit = FChar::IsDigit(Char);
			const TCHAR PreviousChar = Current.IsEmpty() ? TEXT('\0') : Current[Current.Len() - 1];
			const bool bPreviousWasLower = FChar::IsLower(PreviousChar);
			const bool bPreviousWasDigit = FChar::IsDigit(PreviousChar);
			const bool bPreviousWasLetter = FChar::IsAlpha(PreviousChar);

			const bool bStartsNewToken = !Current.IsEmpty()
				&& ((bIsUpper && (bPreviousWasLower || bPreviousWasDigit))
					|| (bIsDigit && bPreviousWasLetter)
					|| (!bIsDigit && bPreviousWasDigit));

			if (bStartsNewToken)
			{
				OutTokens.Add(Current);
				Current.Reset();
			}

			Current.AppendChar(Char);
		}

		if (!Current.IsEmpty())
		{
			OutTokens.Add(Current);
		}
	}

	/**
	 * Reduce an all-digit token to a canonical number, so "1", "01" and "001" compare equal.
	 *
	 * Chain indices are the one place body conventions differ purely in zero padding: UE writes
	 * "spine_01", Mixamo "Spine1", Rigify "spine_001". Non-numeric tokens are returned unchanged.
	 */
	static FString NormalizeNumericToken(const FString& InToken)
	{
		for (int32 CharIndex = 0; CharIndex < InToken.Len(); ++CharIndex)
		{
			if (!FChar::IsDigit(InToken[CharIndex]))
			{
				return InToken;
			}
		}

		if (InToken.IsEmpty())
		{
			return InToken;
		}

		int32 FirstSignificantIndex = 0;
		while (FirstSignificantIndex < InToken.Len() - 1 && InToken[FirstSignificantIndex] == TEXT('0'))
		{
			++FirstSignificantIndex;
		}

		return InToken.RightChop(FirstSignificantIndex);
	}

	/**
	 * Maps an abbreviated side marker to a side, or None when the token is not one.
	 *
	 * Restricted to abbreviations so it can be applied to any token position without false positives:
	 * no anatomy or action word in any convention surveyed is a lone l, r, c or m. "M" is
	 * AdvancedSkeleton's middle marker ("Head_M"); "C" is the center marker used by Fortnite, mGear and
	 * MetaHuman. The other meaningful single letters, "U" and "D" for upper and lower, are deliberately
	 * absent - the canonical table handles those.
	 */
	static ERigMapperCurveSide GetSideFromAbbreviation(const FString& InLowerToken)
	{
		if (InLowerToken == TEXT("l") || InLowerToken == TEXT("lt"))
		{
			return ERigMapperCurveSide::Left;
		}

		if (InLowerToken == TEXT("r") || InLowerToken == TEXT("rt"))
		{
			return ERigMapperCurveSide::Right;
		}

		if (InLowerToken == TEXT("c") || InLowerToken == TEXT("m"))
		{
			return ERigMapperCurveSide::Center;
		}

		return ERigMapperCurveSide::None;
	}

	/**
	 * Maps a spelled-out side marker to a side, or None when the token is not one.
	 *
	 * Kept separate from the abbreviations because these words are only side markers in the LEADING
	 * position. "middle" is not a side word: it is the middle finger in every surveyed convention
	 * (UE middle_01_l, Daz3d/CC4 MiddleFinger). Center is spelled "center" or abbreviated "c"/"m".
	 */
	static ERigMapperCurveSide GetSideFromWord(const FString& InLowerToken)
	{
		if (InLowerToken == TEXT("left"))
		{
			return ERigMapperCurveSide::Left;
		}

		if (InLowerToken == TEXT("right"))
		{
			return ERigMapperCurveSide::Right;
		}

		if (InLowerToken == TEXT("center"))
		{
			return ERigMapperCurveSide::Center;
		}

		return ERigMapperCurveSide::None;
	}

	/**
	 * Merge adjacent token pairs that name one body part together.
	 *
	 * Case splitting is what makes this necessary: "LeftForeArm" becomes fore + arm and "LeftUpLeg"
	 * becomes up + leg, at which point neither can reach "lowerarm" or "thigh" no matter what the
	 * canonical table says. Merging the pair is the honest fix. The alternative - teaching "arm" to also
	 * mean lower arm and "leg" to also mean thigh - would make those words match nearly everything.
	 *
	 * None of these pairs occur in facial vocabulary, so this pass cannot affect face matching.
	 */
	static void MergeCompoundTokens(TArray<FString>& InOutLowerTokens)
	{
		struct FCompound
		{
			const TCHAR* First;
			const TCHAR* Second;
			const TCHAR* Merged;
		};

		static const FCompound Compounds[] =
		{
			{ TEXT("up"), TEXT("arm"), TEXT("upperarm") },
			{ TEXT("upper"), TEXT("arm"), TEXT("upperarm") },
			{ TEXT("low"), TEXT("arm"), TEXT("lowerarm") },
			{ TEXT("lower"), TEXT("arm"), TEXT("lowerarm") },
			{ TEXT("fore"), TEXT("arm"), TEXT("lowerarm") },
			{ TEXT("up"), TEXT("leg"), TEXT("thigh") },
			{ TEXT("upper"), TEXT("leg"), TEXT("thigh") },
			{ TEXT("low"), TEXT("leg"), TEXT("calf") },
			{ TEXT("lower"), TEXT("leg"), TEXT("calf") },
			{ TEXT("toe"), TEXT("base"), TEXT("ball") },
			{ TEXT("in"), TEXT("hand"), TEXT("metacarpal") },
			{ TEXT("head"), TEXT("top"), TEXT("head") }
		};

		for (int32 TokenIndex = 0; TokenIndex + 1 < InOutLowerTokens.Num(); ++TokenIndex)
		{
			for (const FCompound& Compound : Compounds)
			{
				if (InOutLowerTokens[TokenIndex] == Compound.First && InOutLowerTokens[TokenIndex + 1] == Compound.Second)
				{
					InOutLowerTokens[TokenIndex] = Compound.Merged;
					InOutLowerTokens.RemoveAt(TokenIndex + 1);
					break;
				}
			}
		}
	}

	/** Reads a leading side marker, consuming it from InOutText when found. */
	static ERigMapperCurveSide ConsumeLeadingSide(FString& InOutText)
	{
		struct FSideMarker
		{
			const TCHAR* Prefix;
			ERigMapperCurveSide Side;
		};

		static const FSideMarker Markers[] =
		{
			{ TEXT("L_"), ERigMapperCurveSide::Left },
			{ TEXT("R_"), ERigMapperCurveSide::Right },
			{ TEXT("C_"), ERigMapperCurveSide::Center },
			{ TEXT("M_"), ERigMapperCurveSide::Center },
			{ TEXT("l_"), ERigMapperCurveSide::Left },
			{ TEXT("r_"), ERigMapperCurveSide::Right },
			{ TEXT("c_"), ERigMapperCurveSide::Center },
			{ TEXT("m_"), ERigMapperCurveSide::Center }
		};

		for (const FSideMarker& Marker : Markers)
		{
			if (InOutText.StartsWith(Marker.Prefix, ESearchCase::CaseSensitive))
			{
				InOutText.RightChopInline(FCString::Strlen(Marker.Prefix));
				return Marker.Side;
			}
		}

		return ERigMapperCurveSide::None;
	}

	/**
	 * Reads a spelled-out side marker off the FRONT of the token list, consuming it when found.
	 *
	 * Leading position only, and this is the load-bearing detail: Mixamo, HumanIK, Vicon, Xsense, Rokoko
	 * and Qualisys all prefix the side ("LeftForeArm", "RightUpLeg"), whereas a TRAILING "left" or
	 * "right" in facial vocabulary is a gaze or jaw direction ("look_left_pose", "jaw_right_pose") that
	 * must stay a direction token so the opposed-direction rule can still catch an inverted mapping.
	 *
	 * Requires at least one token to survive, so a name that is nothing but a side marker is left alone.
	 */
	static ERigMapperCurveSide ConsumeLeadingSideWord(TArray<FString>& InOutRawTokens)
	{
		if (InOutRawTokens.Num() < 2)
		{
			return ERigMapperCurveSide::None;
		}

		const ERigMapperCurveSide Side = GetSideFromWord(InOutRawTokens[0].ToLower());
		if (Side != ERigMapperCurveSide::None)
		{
			InOutRawTokens.RemoveAt(0);
		}

		return Side;
	}

	/**
	 * Reads an abbreviated side marker from ANY position in the token list, consuming it when found.
	 *
	 * Position-independent because the surveyed conventions put it everywhere: trailing in MetaHuman
	 * expressions and AdvancedSkeleton ("browDownL", "Shoulder_R", "Head_M"), and mid-name in mGear,
	 * whose module tokens split into a letter and an index ("arm_L0_upperarm_jnt" yields arm, L, 0,
	 * upperarm). Only the first marker found is consumed; a second one would be ambiguous anyway.
	 */
	static ERigMapperCurveSide ConsumeAbbreviatedSide(TArray<FString>& InOutRawTokens)
	{
		for (int32 TokenIndex = 0; TokenIndex < InOutRawTokens.Num(); ++TokenIndex)
		{
			const ERigMapperCurveSide Side = GetSideFromAbbreviation(InOutRawTokens[TokenIndex].ToLower());
			if (Side != ERigMapperCurveSide::None)
			{
				InOutRawTokens.RemoveAt(TokenIndex);
				return Side;
			}
		}

		return ERigMapperCurveSide::None;
	}
}

FRigMapperSemanticMatcher::FRigMapperSemanticMatcher()
{
}

FRigMapperSemanticMatcher::FRigMapperSemanticMatcher(const FRigMapperSemanticMatcherConfig& InConfig)
	: Config(InConfig)
{
}

FString FRigMapperSemanticMatcher::GetProviderName() const
{
	return TEXT("Semantic Name Matcher");
}

ERigMapperCandidateProvider FRigMapperSemanticMatcher::GetProviderType() const
{
	// The set as a whole is semantic. Individual edges are tagged Exact or Alias when they earned it,
	// which is how a reviewer tells a literal name match from a synonym match.
	return ERigMapperCandidateProvider::Semantic;
}

bool FRigMapperSemanticMatcher::SupportsRigPair(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig) const
{
	// Name matching needs nothing but names, so any pair with usable names on both sides is fair game.
	return !SourceRig.GetElementNames(!Config.bIncludeNonDrivableElements).IsEmpty()
		&& !TargetRig.GetElementNames(!Config.bIncludeNonDrivableElements).IsEmpty();
}

FRigMapperCurveTokens FRigMapperSemanticMatcher::Tokenize(const FString& InCurveName) const
{
	using namespace UE::RigMapper::CrossRig::Private;

	FRigMapperCurveTokens Result;
	Result.OriginalName = InCurveName;

	FString Working = InCurveName;

	// Channel first: it sits behind a dot and would otherwise become a token.
	int32 DotIndex = INDEX_NONE;
	if (Working.FindLastChar(TEXT('.'), DotIndex))
	{
		const FString Candidate = Working.RightChop(DotIndex + 1).ToLower();
		if (GetKnownChannels().Contains(Candidate))
		{
			Result.Channel = Candidate;
			Working.LeftInline(DotIndex);
		}
	}

	// Namespaces next. Maya-style names arrive as "mixamorig:LeftForeArm", and the namespace would
	// otherwise become a token that both pads the denominator and hides the leading side marker behind it.
	/**
	 * Note the signature difference from FindLastChar above, which is a genuine trap: FindLastChar takes
	 * an out-index and returns bool, while FindLastCharByPredicate RETURNS the index, and its two-argument
	 * overload's second parameter is a search LENGTH, not an out-index. Passing an index variable there
	 * compiles cleanly and then asserts inside FString.
	 */
	const int32 NamespaceIndex = Working.FindLastCharByPredicate(
		[](TCHAR Char) { return Char == TEXT(':') || Char == TEXT('|'); });

	if (NamespaceIndex != INDEX_NONE)
	{
		Working.RightChopInline(NamespaceIndex + 1);
	}

	// Then boilerplate prefixes, so a side marker hiding behind one becomes visible.
	for (const FString& Prefix : GetStrippablePrefixes())
	{
		if (Working.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			Working.RightChopInline(Prefix.Len());
			break;
		}
	}

	Result.Side = ConsumeLeadingSide(Working);

	TArray<FString> RawTokens;
	SplitIntoRawTokens(Working, RawTokens);

	// Later passes only run when no earlier one already claimed the side. Spelled-out markers are tried
	// before abbreviations because "LeftHandThumb1" contains both a leading "left" and no abbreviation,
	// while "L_BipedHand_A_ThumbBase_Jnt" was already handled by the prefix form above.
	if (Result.Side == ERigMapperCurveSide::None)
	{
		Result.Side = ConsumeLeadingSideWord(RawTokens);
	}

	if (Result.Side == ERigMapperCurveSide::None)
	{
		Result.Side = ConsumeAbbreviatedSide(RawTokens);
	}

	const TMap<FString, TSet<FString>>& CanonicalForms = GetCanonicalForms();

	// Lowercase, normalize chain indices and drop noise before merging compounds, so the compound table
	// can be written in one canonical spelling instead of every case variant.
	TArray<FString> LowerTokens;
	LowerTokens.Reserve(RawTokens.Num());

	for (const FString& RawToken : RawTokens)
	{
		const FString LowerToken = NormalizeNumericToken(RawToken.ToLower());

		if (GetNoiseTokens().Contains(LowerToken) || Config.AdditionalNoiseTokens.Contains(LowerToken))
		{
			continue;
		}

		/**
		 * Drop a leftover single letter that carries no known meaning. Side markers have already been
		 * consumed by this point, so what remains is a module variant or chain letter - the "A" in
		 * Fortnite's "L_BipedLeg_A_Knee_Jnt", the "f" in Rigify's "f_index_01_L". The lookup rather than a
		 * blanket rule is what keeps MetaHuman's meaningful "U" and "D" (upper and lower) alive.
		 */
		if (LowerToken.Len() == 1 && FChar::IsAlpha(LowerToken[0]) && !CanonicalForms.Contains(LowerToken)
			&& !Config.AdditionalAliases.Contains(LowerToken))
		{
			continue;
		}

		LowerTokens.Add(LowerToken);
	}

	MergeCompoundTokens(LowerTokens);

	for (const FString& LowerToken : LowerTokens)
	{
		FRigMapperCurveToken Token;
		Token.Text = LowerToken;
		Token.Weight = IsNumericToken(LowerToken) ? NumericTokenWeight : 1.0;

		// Caller-supplied aliases win, so a rig with unusual vocabulary can be taught without a code change.
		if (const FString* AliasTarget = Config.AdditionalAliases.Find(LowerToken))
		{
			Token.Canonical.Add(AliasTarget->ToLower());
		}
		else if (const TSet<FString>* KnownForms = CanonicalForms.Find(LowerToken))
		{
			Token.Canonical = *KnownForms;
		}
		else
		{
			// Unknown vocabulary still matches itself, so an unrecognized token is neutral rather than fatal.
			Token.Canonical.Add(LowerToken);
		}

		Result.Tokens.Add(MoveTemp(Token));
	}

	return Result;
}

bool FRigMapperSemanticMatcher::AreSidesCompatible(ERigMapperCurveSide InSourceSide, ERigMapperCurveSide InTargetSide)
{
	const bool bSourceIsSided = InSourceSide == ERigMapperCurveSide::Left || InSourceSide == ERigMapperCurveSide::Right;
	const bool bTargetIsSided = InTargetSide == ERigMapperCurveSide::Left || InTargetSide == ERigMapperCurveSide::Right;

	// Two sided names must agree. Everything else is merely weaker evidence, handled by a penalty.
	if (bSourceIsSided && bTargetIsSided)
	{
		return InSourceSide == InTargetSide;
	}

	return true;
}

bool FRigMapperSemanticMatcher::AreDirectionsOpposed(const FString& InCanonicalA, const FString& InCanonicalB)
{
	using namespace UE::RigMapper::CrossRig::Private;

	for (const TPair<FString, FString>& Opposition : GetDirectionOppositions())
	{
		if ((Opposition.Key == InCanonicalA && Opposition.Value == InCanonicalB)
			|| (Opposition.Key == InCanonicalB && Opposition.Value == InCanonicalA))
		{
			return true;
		}
	}

	return false;
}

double FRigMapperSemanticMatcher::ScorePair(
	const FRigMapperCurveTokens& InSource,
	const FRigMapperCurveTokens& InTarget,
	FString& OutEvidenceSummary,
	FString& OutRejectionReason) const
{
	OutEvidenceSummary.Reset();
	OutRejectionReason.Reset();

	if (!InSource.HasTokens() || !InTarget.HasTokens())
	{
		OutRejectionReason = TEXT("One of the names reduced to no meaningful tokens.");
		return 0.0;
	}

	if (!AreSidesCompatible(InSource.Side, InTarget.Side))
	{
		OutRejectionReason = FString::Printf(
			TEXT("Mirrored: source is %s, target is %s."),
			*LexToString(InSource.Side),
			*LexToString(InTarget.Side));
		return 0.0;
	}

	/**
	 * Greedy one-to-one token pairing, preferring the heaviest available match.
	 *
	 * Greedy rather than optimal because these names are only a handful of tokens long. Taking the
	 * heaviest match first is what keeps it honest under unequal weights: a source token that could pair
	 * with either an anatomy word or a chain index must not spend itself on the index.
	 */
	TArray<bool> TargetTokenConsumed;
	TargetTokenConsumed.Init(false, InTarget.Tokens.Num());

	TArray<FString> MatchedDescriptions;
	TArray<const FRigMapperCurveToken*> UnmatchedSourceTokens;
	double MatchedWeight = 0.0;

	for (const FRigMapperCurveToken& SourceToken : InSource.Tokens)
	{
		int32 MatchedTargetIndex = INDEX_NONE;
		double BestTargetWeight = -1.0;

		for (int32 TargetIndex = 0; TargetIndex < InTarget.Tokens.Num(); ++TargetIndex)
		{
			if (TargetTokenConsumed[TargetIndex] || !SourceToken.Matches(InTarget.Tokens[TargetIndex]))
			{
				continue;
			}

			if (InTarget.Tokens[TargetIndex].Weight > BestTargetWeight)
			{
				BestTargetWeight = InTarget.Tokens[TargetIndex].Weight;
				MatchedTargetIndex = TargetIndex;
			}
		}

		if (MatchedTargetIndex != INDEX_NONE)
		{
			TargetTokenConsumed[MatchedTargetIndex] = true;

			const FRigMapperCurveToken& TargetToken = InTarget.Tokens[MatchedTargetIndex];

			// Credit the lighter of the two, so a discounted token cannot be laundered into full credit by
			// pairing it with a full-weight one.
			MatchedWeight += FMath::Min(SourceToken.Weight, TargetToken.Weight);

			MatchedDescriptions.Add(SourceToken.Text == TargetToken.Text
				? SourceToken.Text
				: FString::Printf(TEXT("%s=%s"), *SourceToken.Text, *TargetToken.Text));
		}
		else
		{
			UnmatchedSourceTokens.Add(&SourceToken);
		}
	}

	TArray<const FRigMapperCurveToken*> UnmatchedTargetTokens;
	for (int32 TargetIndex = 0; TargetIndex < InTarget.Tokens.Num(); ++TargetIndex)
	{
		if (!TargetTokenConsumed[TargetIndex])
		{
			UnmatchedTargetTokens.Add(&InTarget.Tokens[TargetIndex]);
		}
	}

	/**
	 * Opposition is only decisive when exactly one token is left over on each side and those two are
	 * opposites - "brow up" against "brow down". With more leftovers than that the disagreement is about
	 * more than direction, and the score already reflects it; claiming inversion there would reject real
	 * matches, since a word like "upper" reads as anatomy in one rig and as direction in another.
	 */
	if (Config.bRejectOpposedDirections && UnmatchedSourceTokens.Num() == 1 && UnmatchedTargetTokens.Num() == 1)
	{
		for (const FString& SourceForm : UnmatchedSourceTokens[0]->Canonical)
		{
			for (const FString& TargetForm : UnmatchedTargetTokens[0]->Canonical)
			{
				if (AreDirectionsOpposed(SourceForm, TargetForm))
				{
					OutRejectionReason = FString::Printf(
						TEXT("Opposed direction: '%s' against '%s'. Names cannot say whether this rig wants a negative gain; the solver measures signs."),
						*UnmatchedSourceTokens[0]->Text,
						*UnmatchedTargetTokens[0]->Text);
					return 0.0;
				}
			}
		}
	}

	/**
	 * Weighted Dice coefficient of the token overlap: symmetric, in [0,1], and penalizing surplus tokens
	 * on either side. A plain intersection count would rank a one-token name against a five-token name too
	 * highly, and unweighted Dice would let a shared chain index alone reach the default threshold.
	 *
	 * With every weight at 1.0 - which is every facial name, since none contain digits - this is exactly
	 * the unweighted Dice coefficient.
	 */
	double TotalWeight = 0.0;
	for (const FRigMapperCurveToken& Token : InSource.Tokens)
	{
		TotalWeight += Token.Weight;
	}
	for (const FRigMapperCurveToken& Token : InTarget.Tokens)
	{
		TotalWeight += Token.Weight;
	}

	const int32 MatchedCount = MatchedDescriptions.Num();
	double Score = TotalWeight > 0.0 ? (2.0 * MatchedWeight / TotalWeight) : 0.0;

	const bool bSidesMatchExactly = InSource.Side == InTarget.Side;
	if (!bSidesMatchExactly)
	{
		Score *= Config.UnmatchedSidePenalty;
	}

	OutEvidenceSummary = FString::Printf(
		TEXT("%d/%d tokens matched (%s); side %s vs %s"),
		MatchedCount,
		InSource.Tokens.Num(),
		MatchedCount > 0 ? *FString::Join(MatchedDescriptions, TEXT(", ")) : TEXT("none"),
		*LexToString(InSource.Side),
		*LexToString(InTarget.Side));

	if (!UnmatchedTargetTokens.IsEmpty())
	{
		TArray<FString> LeftoverTexts;
		for (const FRigMapperCurveToken* Token : UnmatchedTargetTokens)
		{
			LeftoverTexts.Add(Token->Text);
		}
		OutEvidenceSummary += FString::Printf(TEXT("; target has unmatched %s"), *FString::Join(LeftoverTexts, TEXT(", ")));
	}

	// MatchedCount, not Score: UnmatchedSidePenalty 0.0 (ClampMin, unmarked vs sided) zeros an
	// otherwise matching pair. That is a configured soft miss, not "no tokens in common", and
	// GenerateCandidates treats a nonempty RejectionReason as a hard reject.
	if (MatchedCount == 0)
	{
		OutRejectionReason = TEXT("No tokens in common.");
	}

	return Score;
}

FRigMapperCandidateSet FRigMapperSemanticMatcher::GenerateCandidates(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig)
{
	FRigMapperCandidateSet CandidateSet;
	CandidateSet.SourceRig = SourceRig;
	CandidateSet.TargetRig = TargetRig;
	CandidateSet.ProviderName = GetProviderName();
	CandidateSet.ProviderType = GetProviderType();
	CandidateSet.GeneratedAt = FDateTime::UtcNow();

	if (!SupportsRigPair(SourceRig, TargetRig))
	{
		return CandidateSet;
	}

	/**
	 * Bones are excluded by default. A RigMapperDefinition reads and writes float curves, so a bone can
	 * never be an input or an output of one, and proposing an edge that names a bone would produce a
	 * definition that cannot be applied. Enabling bIncludeNonDrivableElements surfaces bone-to-bone
	 * correspondence for reporting - useful alongside the solver, which works in bone space - but such a
	 * set must not be handed to the patch applier.
	 */
	const bool bDrivableOnly = !Config.bIncludeNonDrivableElements;
	const TArray<FString> SourceNames = SourceRig.GetElementNames(bDrivableOnly);
	const TArray<FString> TargetNames = TargetRig.GetElementNames(bDrivableOnly);

	// Tokenize once per name rather than once per pair: this loop is O(sources * targets) and tokenization
	// is by far the expensive half.
	TArray<FRigMapperCurveTokens> SourceTokens;
	SourceTokens.Reserve(SourceNames.Num());
	for (const FString& SourceCurveName : SourceNames)
	{
		SourceTokens.Add(Tokenize(SourceCurveName));
	}

	struct FScoredSource
	{
		int32 SourceIndex = INDEX_NONE;
		double Score = 0.0;
		FString EvidenceSummary;
	};

	// Enumerate targets: a definition's Outputs map is keyed by target curve, so "what drives this target"
	// is the question the rest of the tool asks.
	for (const FString& TargetCurveName : TargetNames)
	{
		const FRigMapperCurveTokens TargetTokens = Tokenize(TargetCurveName);

		TArray<FScoredSource> ScoredSources;

		for (int32 SourceIndex = 0; SourceIndex < SourceTokens.Num(); ++SourceIndex)
		{
			FString EvidenceSummary;
			FString RejectionReason;
			const double Score = ScorePair(SourceTokens[SourceIndex], TargetTokens, EvidenceSummary, RejectionReason);

			// ScorePair uses 0.0 both for "names disagree" and for hard rejections (mirrored side,
			// opposed direction). MinConfidence is ClampMin 0.0, so Score >= MinConfidence would
			// propose those rejections. RejectionReason is the discriminator: ScorePair only sets it
			// when the pair must not be proposed.
			if (RejectionReason.IsEmpty() && Score >= Config.MinConfidence)
			{
				ScoredSources.Add({ SourceIndex, Score, MoveTemp(EvidenceSummary) });
			}
		}

		if (ScoredSources.IsEmpty())
		{
			continue;
		}

		ScoredSources.Sort([](const FScoredSource& InLeft, const FScoredSource& InRight)
		{
			return InLeft.Score > InRight.Score;
		});

		const FScoredSource& Best = ScoredSources[0];
		const FRigMapperCurveTokens& BestSourceTokens = SourceTokens[Best.SourceIndex];

		FRigMapperCandidateEdge Edge;
		Edge.SourceCurveName = BestSourceTokens.OriginalName;
		Edge.TargetCurveName = TargetCurveName;
		Edge.Confidence = Best.Score;

		// Name matching is evidence of correspondence, never of magnitude. Unit gain and no clamp are the
		// only honest defaults; the measurement-based solver is what supplies real gains and signs.
		Edge.Gain = 1.0;

		if (Edge.SourceCurveName.Equals(TargetCurveName, ESearchCase::CaseSensitive))
		{
			Edge.Provider = ERigMapperCandidateProvider::Exact;
		}
		else if (FMath::IsNearlyEqual(Best.Score, 1.0))
		{
			// Every token agreed but the spellings differ, so the synonym table did the work.
			Edge.Provider = ERigMapperCandidateProvider::Alias;
		}
		else
		{
			Edge.Provider = ERigMapperCandidateProvider::Semantic;
		}

		Edge.EvidenceSummary = FString::Printf(TEXT("%s. Gain 1.0 assumed: names carry no magnitude."), *Best.EvidenceSummary);

		const int32 AlternativeCount = FMath::Min(Config.MaxAlternativesPerTarget, ScoredSources.Num() - 1);
		for (int32 AlternativeIndex = 1; AlternativeIndex <= AlternativeCount; ++AlternativeIndex)
		{
			Edge.AlternativeSourceCurveNames.Add(SourceTokens[ScoredSources[AlternativeIndex].SourceIndex].OriginalName);
		}

		CandidateSet.Edges.Add(MoveTemp(Edge));
	}

	return CandidateSet;
}

FString LexToString(ERigMapperCurveSide InSide)
{
	switch (InSide)
	{
	case ERigMapperCurveSide::None:
		return TEXT("None");
	case ERigMapperCurveSide::Left:
		return TEXT("Left");
	case ERigMapperCurveSide::Right:
		return TEXT("Right");
	case ERigMapperCurveSide::Center:
		return TEXT("Center");
	default:
		return TEXT("Unknown");
	}
}
