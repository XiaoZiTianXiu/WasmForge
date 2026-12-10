// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CrossRig/RigMapperSemanticMatcher.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Every curve name in these tests is taken verbatim from a shipping RigMapper definition
 * (Sandbox/Anim/Beehive/RigMapperSourceDefinitions): FNL_FNH.json for the Fortnite Legacy vocabulary,
 * MHH_CDH.json for the MetaHuman control vocabulary, FNL_MHH_inferred.json for the MetaHuman expression
 * vocabulary. Synthetic names would not exercise the three naming conventions that actually collide.
 */
namespace UE::RigMapper::CrossRig::Tests
{
	// Every name is a mesh curve, since none of these tests exercise provenance - see
	// RigMapperSemanticMatcherBodyTests.cpp for descriptors that mix curves, control channels and bones.
	static FRigMapperRigDescriptor MakeDescriptor(const TArray<FString>& InCurveNames)
	{
		FRigMapperRigDescriptor Descriptor;
		Descriptor.SkeletalMesh = FSoftObjectPath(TEXT("/Game/Test/SK_Test.SK_Test"));

		for (const FString& CurveName : InCurveNames)
		{
			Descriptor.Elements.Add(FRigMapperRigElement(CurveName, ERigMapperRigElementSource::MeshCurve));
		}

		Descriptor.RecomputeElementListHash();
		return Descriptor;
	}

	static const FRigMapperCandidateEdge* FindEdgeForTarget(const FRigMapperCandidateSet& InSet, const FString& InTargetCurveName)
	{
		return InSet.Edges.FindByPredicate([&InTargetCurveName](const FRigMapperCandidateEdge& Edge)
		{
			return Edge.TargetCurveName == InTargetCurveName;
		});
	}

	static bool TokensContain(const FRigMapperCurveTokens& InTokens, const FString& InCanonicalForm)
	{
		for (const FRigMapperCurveToken& Token : InTokens.Tokens)
		{
			if (Token.Canonical.Contains(InCanonicalForm))
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherTokenizeTest,
	"RigMapper.CrossRig.SemanticMatcherTokenize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherTokenizeTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	const FRigMapperSemanticMatcher Matcher;

	// Fortnite Legacy: leading side marker, snake_case, universal "_pose" suffix.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("L_brow_up_pose"));
		TestEqual(TEXT("FN legacy name keeps its original spelling"), Tokens.OriginalName, FString(TEXT("L_brow_up_pose")));
		TestEqual(TEXT("FN legacy leading L_ reads as Left"), Tokens.Side, ERigMapperCurveSide::Left);
		TestEqual(TEXT("FN legacy drops the _pose noise token"), Tokens.Tokens.Num(), 2);
		TestTrue(TEXT("FN legacy keeps the brow token"), TokensContain(Tokens, TEXT("brow")));
		TestTrue(TEXT("FN legacy folds 'up' to the up direction"), TokensContain(Tokens, TEXT("up")));
		TestTrue(TEXT("FN legacy name has no channel"), Tokens.Channel.IsEmpty());
	}

	// Centered Fortnite Legacy control, with a synonym that only one rig family uses.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("C_glabella_up_pose"));
		TestEqual(TEXT("Leading C_ reads as Center"), Tokens.Side, ERigMapperCurveSide::Center);
		TestTrue(TEXT("glabella folds to its canonical form"), TokensContain(Tokens, TEXT("glabella")));
	}

	// MetaHuman control rig: CTRL_ prefix, side behind the prefix, camelCase action, channel suffix.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("CTRL_L_mouth_upperLipRaise.ty"));
		TestEqual(TEXT("Side hiding behind CTRL_ is still found"), Tokens.Side, ERigMapperCurveSide::Left);
		TestEqual(TEXT("Channel is split off the name"), Tokens.Channel, FString(TEXT("ty")));
		TestEqual(TEXT("camelCase splits into mouth/upper/lip/raise"), Tokens.Tokens.Num(), 4);
		TestTrue(TEXT("mouth survives"), TokensContain(Tokens, TEXT("mouth")));
		TestTrue(TEXT("'raise' folds to the up direction"), TokensContain(Tokens, TEXT("up")));
		TestTrue(TEXT("'lip' survives"), TokensContain(Tokens, TEXT("lip")));
	}

	// MetaHuman expression control: CTRL_expressions_ prefix and a TRAILING side marker.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("CTRL_expressions_browDownL"));
		TestEqual(TEXT("Trailing L reads as Left"), Tokens.Side, ERigMapperCurveSide::Left);
		TestEqual(TEXT("Trailing side marker is not left behind as a token"), Tokens.Tokens.Num(), 2);
		TestTrue(TEXT("brow survives the longer prefix"), TokensContain(Tokens, TEXT("brow")));
		TestTrue(TEXT("down survives"), TokensContain(Tokens, TEXT("down")));
	}

	// MetaHuman's trailing U and D mean upper and lower, and must not be mistaken for side markers.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("CTRL_L_mouth_purseD.ty"));
		TestEqual(TEXT("Trailing D does not steal the side from the leading marker"), Tokens.Side, ERigMapperCurveSide::Left);
		TestTrue(TEXT("Trailing D carries the lower reading"), TokensContain(Tokens, TEXT("lower")));
		TestTrue(TEXT("Trailing D also carries the down reading"), TokensContain(Tokens, TEXT("down")));
	}

	// A word with two genuine readings must keep both, or half the real matches disappear.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("L_lower_lip_down_pose"));
		TestTrue(TEXT("'lower' keeps its anatomical reading"), TokensContain(Tokens, TEXT("lower")));
		TestTrue(TEXT("'lower' also keeps its directional reading"), TokensContain(Tokens, TEXT("down")));
	}

	// Unknown vocabulary must stay neutral rather than vanish.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("CTRL_L_mouth_towardsU.ty"));
		TestTrue(TEXT("An unrecognized token still matches itself"), TokensContain(Tokens, TEXT("towards")));
	}

	
	// Dual-meaning "medial": inner (in) AND chain-position. A TMap overwrite would keep only the last.
	{
		const FRigMapperCurveTokens Tokens = Matcher.Tokenize(TEXT("CTRL_L_medial"));
		TestTrue(TEXT("'medial' keeps its inner/in reading"), TokensContain(Tokens, TEXT("in")));
		TestTrue(TEXT("'medial' keeps its chain-position reading"), TokensContain(Tokens, TEXT("medial")));
	}

return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherRejectionTest,
	"RigMapper.CrossRig.SemanticMatcherRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherRejectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	const FRigMapperSemanticMatcher Matcher;

	// A mirrored mapping is the worst error available here, and it is superficially plausible.
	{
		FString Evidence;
		FString Rejection;
		const double Score = Matcher.ScorePair(
			Matcher.Tokenize(TEXT("L_blink_pose")),
			Matcher.Tokenize(TEXT("CTRL_R_eye_blink.ty")),
			Evidence,
			Rejection);

		TestEqual(TEXT("Left against Right scores zero"), Score, 0.0);
		TestFalse(TEXT("Mirrored rejection explains itself"), Rejection.IsEmpty());
	}

	TestFalse(TEXT("Left and Right are never compatible"),
		FRigMapperSemanticMatcher::AreSidesCompatible(ERigMapperCurveSide::Left, ERigMapperCurveSide::Right));
	TestTrue(TEXT("An unmarked name is compatible with a sided one"),
		FRigMapperSemanticMatcher::AreSidesCompatible(ERigMapperCurveSide::None, ERigMapperCurveSide::Left));
	TestTrue(TEXT("Center is compatible with unmarked"),
		FRigMapperSemanticMatcher::AreSidesCompatible(ERigMapperCurveSide::Center, ERigMapperCurveSide::None));

	// An inverted mapping otherwise scores exactly at the default threshold, which is why it needs its own rule.
	{
		FString Evidence;
		FString Rejection;
		const double Score = Matcher.ScorePair(
			Matcher.Tokenize(TEXT("L_brow_up_pose")),
			Matcher.Tokenize(TEXT("CTRL_expressions_browDownL")),
			Evidence,
			Rejection);

		TestEqual(TEXT("brow up against brow down scores zero"), Score, 0.0);
		TestTrue(TEXT("Opposed-direction rejection names the offending tokens"), Rejection.Contains(TEXT("Opposed direction")));
	}

	// Direction words that are not side markers must still be caught.
	{
		FString Evidence;
		FString Rejection;
		const double Score = Matcher.ScorePair(
			Matcher.Tokenize(TEXT("look_left_pose")),
			Matcher.Tokenize(TEXT("look_right_pose")),
			Evidence,
			Rejection);

		TestEqual(TEXT("look left against look right scores zero"), Score, 0.0);
	}

	TestTrue(TEXT("up opposes down"), FRigMapperSemanticMatcher::AreDirectionsOpposed(TEXT("up"), TEXT("down")));
	TestTrue(TEXT("Opposition is symmetric"), FRigMapperSemanticMatcher::AreDirectionsOpposed(TEXT("down"), TEXT("up")));
	TestFalse(TEXT("Unrelated words are not opposed"), FRigMapperSemanticMatcher::AreDirectionsOpposed(TEXT("brow"), TEXT("jaw")));

	// The rule is a default, not a law: turning it off must actually surface the pair, so a reviewer can
	// decide for themselves on a rig whose conventions this matcher has misread.
	{
		FRigMapperSemanticMatcherConfig PermissiveConfig;
		PermissiveConfig.bRejectOpposedDirections = false;
		const FRigMapperSemanticMatcher PermissiveMatcher(PermissiveConfig);

		FString Evidence;
		FString Rejection;
		const double Score = PermissiveMatcher.ScorePair(
			PermissiveMatcher.Tokenize(TEXT("L_brow_up_pose")),
			PermissiveMatcher.Tokenize(TEXT("CTRL_expressions_browDownL")),
			Evidence,
			Rejection);

		TestTrue(TEXT("Disabling the opposition rule surfaces the pair"), Score > 0.0);
	}

	// A name that reduces to nothing must not match everything.
	{
		FString Evidence;
		FString Rejection;
		const double Score = Matcher.ScorePair(
			Matcher.Tokenize(TEXT("CTRL_expressions_")),
			Matcher.Tokenize(TEXT("L_brow_up_pose")),
			Evidence,
			Rejection);

		TestEqual(TEXT("A name with no meaningful tokens scores zero"), Score, 0.0);
	}

	// UnmatchedSidePenalty 0.0 zeros the score of an unmarked-vs-sided pair that DID match tokens.
	// That is a configured miss, not a hard reject: RejectionReason must stay empty so
	// GenerateCandidates can still surface it at MinConfidence 0.0.
	{
		FRigMapperSemanticMatcherConfig ZeroPenaltyConfig;
		ZeroPenaltyConfig.UnmatchedSidePenalty = 0.0;
		const FRigMapperSemanticMatcher ZeroPenaltyMatcher(ZeroPenaltyConfig);

		FString Evidence;
		FString Rejection;
		const double Score = ZeroPenaltyMatcher.ScorePair(
			ZeroPenaltyMatcher.Tokenize(TEXT("jaw_open_pose")),
			ZeroPenaltyMatcher.Tokenize(TEXT("CTRL_C_jaw_openExtreme.ty")),
			Evidence,
			Rejection);

		TestEqual(TEXT("A zeroed side penalty scores zero"), Score, 0.0);
		TestTrue(TEXT("A zeroed side penalty is not a hard rejection"), Rejection.IsEmpty());
		TestFalse(TEXT("Token overlap is still reported"), Evidence.IsEmpty());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherScoringTest,
	"RigMapper.CrossRig.SemanticMatcherScoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherScoringTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	const FRigMapperSemanticMatcher Matcher;

	FString Evidence;
	FString Rejection;

	// Same concept, three different naming conventions: this must score at the very top.
	const double AliasScore = Matcher.ScorePair(
		Matcher.Tokenize(TEXT("L_brow_down_pose")),
		Matcher.Tokenize(TEXT("CTRL_expressions_browDownL")),
		Evidence,
		Rejection);
	TestTrue(TEXT("Fully-agreeing names score 1.0"), FMath::IsNearlyEqual(AliasScore, 1.0));
	TestFalse(TEXT("A scored pair reports its evidence"), Evidence.IsEmpty());

	// Same concept with an extra qualifier on the target: strong, but it must rank below a clean agreement.
	const double PartialScore = Matcher.ScorePair(
		Matcher.Tokenize(TEXT("L_brow_up_pose")),
		Matcher.Tokenize(TEXT("CTRL_expressions_browRaiseOuterL")),
		Evidence,
		Rejection);
	TestTrue(TEXT("A synonym plus a surplus qualifier still scores well"), PartialScore > 0.5);
	TestTrue(TEXT("A surplus qualifier ranks below a clean agreement"), PartialScore < AliasScore);

	// MetaHuman's trailing D against Fortnite's spelled-out direction, across differing region vocabulary.
	const double LidScore = Matcher.ScorePair(
		Matcher.Tokenize(TEXT("L_upperLidDown_pose")),
		Matcher.Tokenize(TEXT("CTRL_L_eye_eyelidD.ty")),
		Evidence,
		Rejection);
	TestTrue(TEXT("eyelid folds to lid and trailing D folds to down"), LidScore > 0.5);

	// An unmarked source against a centered target is plausible but weaker, and the penalty must show.
	const double CenterScore = Matcher.ScorePair(
		Matcher.Tokenize(TEXT("jaw_open_pose")),
		Matcher.Tokenize(TEXT("CTRL_C_jaw_openExtreme.ty")),
		Evidence,
		Rejection);
	TestTrue(TEXT("Unmarked against centered still passes the default threshold"), CenterScore >= 0.5);
	TestTrue(TEXT("The unmatched-side penalty keeps it below a clean agreement"), CenterScore < AliasScore);

	// Unrelated anatomy must not sneak past the threshold.
	const double UnrelatedScore = Matcher.ScorePair(
		Matcher.Tokenize(TEXT("tongue_forward_pose")),
		Matcher.Tokenize(TEXT("CTRL_expressions_browRaiseOuterL")),
		Evidence,
		Rejection);
	TestTrue(TEXT("Unrelated anatomy scores below the default threshold"), UnrelatedScore < 0.5);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherGenerateTest,
	"RigMapper.CrossRig.SemanticMatcherGenerate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherGenerateTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests;

	// A left/right pair on both sides, so a mirrored proposal would have somewhere to go.
	const FRigMapperRigDescriptor SourceRig = MakeDescriptor(
	{
		TEXT("L_brow_down_pose"),
		TEXT("R_brow_down_pose"),
		TEXT("L_brow_up_pose"),
		TEXT("L_blink_pose"),
		TEXT("jaw_open_pose"),
		TEXT("tongue_forward_pose")
	});

	const FRigMapperRigDescriptor TargetRig = MakeDescriptor(
	{
		TEXT("CTRL_expressions_browDownL"),
		TEXT("CTRL_expressions_browDownR"),
		TEXT("CTRL_L_eye_blink.ty"),
		TEXT("CTRL_C_jaw_openExtreme.ty"),
		TEXT("CTRL_R_mouth_lipBiteU.ty")
	});

	FRigMapperSemanticMatcher Matcher;
	TestTrue(TEXT("Any pair with curves on both sides is supported"), Matcher.SupportsRigPair(SourceRig, TargetRig));

	const FRigMapperCandidateSet CandidateSet = Matcher.GenerateCandidates(SourceRig, TargetRig);

	TestEqual(TEXT("The set records which provider produced it"), CandidateSet.ProviderType, ERigMapperCandidateProvider::Semantic);
	TestTrue(TEXT("The set carries both rig descriptors"), CandidateSet.SourceRig.MatchesRig(SourceRig) && CandidateSet.TargetRig.MatchesRig(TargetRig));
	TestTrue(TEXT("Something was proposed"), CandidateSet.Edges.Num() > 0);

	// The load-bearing guarantee: no proposal may cross sides, and no target may be proposed twice.
	TSet<FString> SeenTargets;
	for (const FRigMapperCandidateEdge& Edge : CandidateSet.Edges)
	{
		const ERigMapperCurveSide SourceSide = Matcher.Tokenize(Edge.SourceCurveName).Side;
		const ERigMapperCurveSide TargetSide = Matcher.Tokenize(Edge.TargetCurveName).Side;
		TestTrue(
			FString::Printf(TEXT("Edge %s -> %s does not cross sides"), *Edge.SourceCurveName, *Edge.TargetCurveName),
			FRigMapperSemanticMatcher::AreSidesCompatible(SourceSide, TargetSide));

		TestFalse(FString::Printf(TEXT("Target %s proposed only once"), *Edge.TargetCurveName), SeenTargets.Contains(Edge.TargetCurveName));
		SeenTargets.Add(Edge.TargetCurveName);

		TestTrue(TEXT("Every edge clears the configured threshold"), Edge.Confidence >= Matcher.GetConfig().MinConfidence);
		TestTrue(TEXT("Every edge explains itself"), !Edge.EvidenceSummary.IsEmpty());
		TestEqual(TEXT("Name matching never claims a gain it cannot measure"), Edge.Gain, 1.0);
		TestFalse(TEXT("Name matching never invents a clamp"), Edge.HasRange());
		TestEqual(TEXT("Edges start unreviewed"), Edge.ReviewState, ERigMapperCandidateReviewState::Pending);
	}

	// The left brow target must be driven by the left brow source, not the right one.
	if (const FRigMapperCandidateEdge* LeftBrowEdge = FindEdgeForTarget(CandidateSet, TEXT("CTRL_expressions_browDownL")))
	{
		TestEqual(TEXT("Left brow down comes from the left source"), LeftBrowEdge->SourceCurveName, FString(TEXT("L_brow_down_pose")));
		TestEqual(TEXT("A pure synonym match is reported as Alias"), LeftBrowEdge->Provider, ERigMapperCandidateProvider::Alias);
	}
	else
	{
		AddError(TEXT("Expected a candidate for CTRL_expressions_browDownL"));
	}

	if (const FRigMapperCandidateEdge* RightBrowEdge = FindEdgeForTarget(CandidateSet, TEXT("CTRL_expressions_browDownR")))
	{
		TestEqual(TEXT("Right brow down comes from the right source"), RightBrowEdge->SourceCurveName, FString(TEXT("R_brow_down_pose")));
	}
	else
	{
		AddError(TEXT("Expected a candidate for CTRL_expressions_browDownR"));
	}

	// Nothing on the source side resembles a right-sided lip bite.
	TestNull(TEXT("An unrelated target draws no proposal"), FindEdgeForTarget(CandidateSet, TEXT("CTRL_R_mouth_lipBiteU.ty")));

	// Identical names on both sides must be reported as an exact match, not merely a good one.
	{
		const FRigMapperRigDescriptor IdenticalRig = MakeDescriptor({ TEXT("L_brow_down_pose") });
		const FRigMapperCandidateSet IdenticalSet = Matcher.GenerateCandidates(IdenticalRig, IdenticalRig);

		TestEqual(TEXT("An identical rig pair yields one edge"), IdenticalSet.Edges.Num(), 1);
		if (!IdenticalSet.Edges.IsEmpty())
		{
			TestEqual(TEXT("Identical names are reported as Exact"), IdenticalSet.Edges[0].Provider, ERigMapperCandidateProvider::Exact);
		}
	}

	// An empty rig is a no-op, not a crash.
	{
		const FRigMapperRigDescriptor EmptyRig = MakeDescriptor({});
		TestFalse(TEXT("An empty rig pair is unsupported"), Matcher.SupportsRigPair(EmptyRig, TargetRig));

		const FRigMapperCandidateSet EmptySet = Matcher.GenerateCandidates(EmptyRig, TargetRig);
		TestEqual(TEXT("An unsupported pair yields no edges"), EmptySet.Edges.Num(), 0);
	}

	
	// MinConfidence 0.0 must still refuse hard rejections. ScorePair returns 0.0 for those,
	// and Score >= 0.0 would otherwise promote a mirrored pair to a proposal.
	{
		FRigMapperSemanticMatcherConfig ZeroConfig;
		ZeroConfig.MinConfidence = 0.0;
		FRigMapperSemanticMatcher ZeroMatcher(ZeroConfig);
		const FRigMapperCandidateSet ZeroSet = ZeroMatcher.GenerateCandidates(SourceRig, TargetRig);
		for (const FRigMapperCandidateEdge& Edge : ZeroSet.Edges)
		{
			const ERigMapperCurveSide SourceSide = ZeroMatcher.Tokenize(Edge.SourceCurveName).Side;
			const ERigMapperCurveSide TargetSide = ZeroMatcher.Tokenize(Edge.TargetCurveName).Side;
			TestTrue(
				FString::Printf(TEXT("MinConfidence 0.0 still does not cross sides on %s -> %s"), *Edge.SourceCurveName, *Edge.TargetCurveName),
				FRigMapperSemanticMatcher::AreSidesCompatible(SourceSide, TargetSide));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
