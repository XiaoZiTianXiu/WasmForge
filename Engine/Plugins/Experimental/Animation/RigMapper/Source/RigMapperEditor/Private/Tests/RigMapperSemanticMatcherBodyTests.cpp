// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CrossRig/RigMapperSemanticMatcher.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Body-rig coverage for FRigMapperSemanticMatcher.
 *
 * Every bone name below is taken verbatim from the skeleton tables in
 * Engine/Plugins/Animation/IKRig/Source/IKRigEditor/Private/RigEditor/IKRigAutoCharacterizer.cpp, which
 * enumerates real names for 18 conventions. Invented names would not reproduce the disagreements that
 * make this hard - "Shoulder" meaning two different bones, "Leg" meaning the shin, chain indices padded
 * three different ways.
 *
 * SCOPE NOTE: the matcher compares NAMES, so it is indifferent to whether a name came from a curve, a
 * ControlRig control channel or a bone. A RigMapperDefinition can only drive float channels, so mapping a
 * body rig in practice means mapping its control channels (which conventionally mirror bone names) rather
 * than bone transforms directly. The vocabulary is what these tests cover; the plumbing is not.
 */
namespace UE::RigMapper::CrossRig::Tests::Body
{
	static const FRigMapperCurveTokens Tokenize(const FRigMapperSemanticMatcher& InMatcher, const FString& InName)
	{
		return InMatcher.Tokenize(InName);
	}

	static double Score(const FRigMapperSemanticMatcher& InMatcher, const FString& InSourceName, const FString& InTargetName)
	{
		FString Evidence;
		FString Rejection;
		return InMatcher.ScorePair(InMatcher.Tokenize(InSourceName), InMatcher.Tokenize(InTargetName), Evidence, Rejection);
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
	FRigMapperSemanticMatcherBodySideTest,
	"RigMapper.CrossRig.SemanticMatcherBodySide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherBodySideTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::Body;

	const FRigMapperSemanticMatcher Matcher;

	// UE4/UE5/Fortnite/Optitrak/Meshcapade: trailing lowercase abbreviation.
	TestEqual(TEXT("UE trailing _l reads as Left"), Tokenize(Matcher, TEXT("upperarm_l")).Side, ERigMapperCurveSide::Left);
	TestEqual(TEXT("UE trailing _r reads as Right"), Tokenize(Matcher, TEXT("thigh_r")).Side, ERigMapperCurveSide::Right);

	// Character Creator 4 and Fortnite rig joints: leading uppercase abbreviation.
	TestEqual(TEXT("CC4 leading L_ reads as Left"), Tokenize(Matcher, TEXT("L_Upperarm")).Side, ERigMapperCurveSide::Left);
	TestEqual(TEXT("Fortnite leading C_ reads as Center"), Tokenize(Matcher, TEXT("C_QuadSpine_A_Pelvis_Jnt")).Side, ERigMapperCurveSide::Center);

	// AdvancedSkeleton: trailing _M means middle, which is the same thing as center here.
	TestEqual(TEXT("AdvancedSkeleton trailing _M reads as Center"), Tokenize(Matcher, TEXT("Head_M")).Side, ERigMapperCurveSide::Center);
	TestEqual(TEXT("AdvancedSkeleton trailing _R reads as Right"), Tokenize(Matcher, TEXT("Shoulder_R")).Side, ERigMapperCurveSide::Right);

	// Mixamo, HumanIK, Vicon, Xsense, Rokoko, Qualisys, MoveOne: spelled-out leading marker.
	TestEqual(TEXT("Mixamo leading Left reads as Left"), Tokenize(Matcher, TEXT("LeftForeArm")).Side, ERigMapperCurveSide::Left);
	TestEqual(TEXT("Mixamo leading Right reads as Right"), Tokenize(Matcher, TEXT("RightUpLeg")).Side, ERigMapperCurveSide::Right);

	// Mocopi: lowercase abbreviation with an underscore.
	TestEqual(TEXT("Mocopi leading l_ reads as Left"), Tokenize(Matcher, TEXT("l_up_arm")).Side, ERigMapperCurveSide::Left);

	// mGear: the side marker is fused to a module index in the MIDDLE of the name, which is why the
	// abbreviated scan is position-independent rather than trailing-only.
	TestEqual(TEXT("mGear mid-name L0 reads as Left"), Tokenize(Matcher, TEXT("arm_L0_upperarm_jnt")).Side, ERigMapperCurveSide::Left);
	TestEqual(TEXT("mGear mid-name C0 reads as Center"), Tokenize(Matcher, TEXT("spine_C0_pelvis_jnt")).Side, ERigMapperCurveSide::Center);

	// Daz3d: a lowercase letter fused to a capitalized part name.
	TestEqual(TEXT("Daz3d leading l reads as Left"), Tokenize(Matcher, TEXT("lThighBend")).Side, ERigMapperCurveSide::Left);

	// The regression that matters most: a spelled-out side word is a side only in leading position. A
	// TRAILING one is a facial gaze direction, and turning it into a side would defeat the
	// opposed-direction rule that stops "look left" mapping to "look right".
	{
		const FRigMapperCurveTokens LookLeft = Tokenize(Matcher, TEXT("look_left_pose"));
		TestEqual(TEXT("Trailing 'left' is not a side marker"), LookLeft.Side, ERigMapperCurveSide::None);
		TestTrue(TEXT("Trailing 'left' survives as a direction token"), TokensContain(LookLeft, TEXT("left")));
		TestEqual(TEXT("look left against look right is still rejected"), Score(Matcher, TEXT("look_left_pose"), TEXT("look_right_pose")), 0.0);
	}

	// "Middle" is a finger, not a Center side word. Leading-position names (UE middle_01_l) must keep
	// both the finger token and the trailing side letter; eating "middle" as Center would drop both.
	{
		const FRigMapperCurveTokens Middle = Tokenize(Matcher, TEXT("LeftHandMiddle1"));
		TestEqual(TEXT("Leading Left still claims the side"), Middle.Side, ERigMapperCurveSide::Left);
		TestTrue(TEXT("'Middle' survives as the middle finger"), TokensContain(Middle, TEXT("middle")));
	}
	{
		const FRigMapperCurveTokens MiddleLeading = Tokenize(Matcher, TEXT("middle_01_l"));
		TestEqual(TEXT("Trailing l still claims the side"), MiddleLeading.Side, ERigMapperCurveSide::Left);
		TestTrue(TEXT("Leading middle survives as the middle finger"), TokensContain(MiddleLeading, TEXT("middle")));
	}

	// Mirroring must still be refused on body names.
	TestEqual(TEXT("Left upper arm against right upper arm is rejected"), Score(Matcher, TEXT("upperarm_l"), TEXT("RightArm")), 0.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherBodyChainIndexTest,
	"RigMapper.CrossRig.SemanticMatcherBodyChainIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherBodyChainIndexTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::Body;

	const FRigMapperSemanticMatcher Matcher;

	// The same spine joint, spelled four ways across UE, Mixamo, CC4 and Rigify. Without digit splitting
	// and zero normalization these are four unrelated tokens that can never match.
	TestTrue(TEXT("UE spine_01 matches Mixamo Spine1"), FMath::IsNearlyEqual(Score(Matcher, TEXT("spine_01"), TEXT("Spine1")), 1.0));
	TestTrue(TEXT("UE spine_01 matches CC4 Spine01"), FMath::IsNearlyEqual(Score(Matcher, TEXT("spine_01"), TEXT("Spine01")), 1.0));
	TestTrue(TEXT("UE spine_01 matches Rigify spine_001"), FMath::IsNearlyEqual(Score(Matcher, TEXT("spine_01"), TEXT("spine_001")), 1.0));

	// Different joints in the same chain must NOT collapse together.
	TestTrue(TEXT("spine_01 does not fully match spine_02"), Score(Matcher, TEXT("spine_01"), TEXT("spine_02")) < 1.0);

	// A digit fused to a name still separates.
	{
		const FRigMapperCurveTokens Tokens = Tokenize(Matcher, TEXT("Spine1"));
		TestEqual(TEXT("Spine1 splits into two tokens"), Tokens.Tokens.Num(), 2);
		TestTrue(TEXT("Spine1 keeps the spine token"), TokensContain(Tokens, TEXT("spine")));
		TestTrue(TEXT("Spine1 keeps a normalized index token"), TokensContain(Tokens, TEXT("1")));
	}

	// Finger joints across conventions, where the index is the only thing distinguishing siblings.
	TestTrue(TEXT("UE thumb_02_l matches CC4 L_Thumb2"), Score(Matcher, TEXT("thumb_02_l"), TEXT("L_Thumb2")) >= 0.5);
	TestTrue(TEXT("UE index_01_l matches Rigify f_index_01_L"), Score(Matcher, TEXT("index_01_l"), TEXT("f_index_01_L")) >= 0.5);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperSemanticMatcherBodyVocabularyTest,
	"RigMapper.CrossRig.SemanticMatcherBodyVocabulary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperSemanticMatcherBodyVocabularyTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::Body;

	const FRigMapperSemanticMatcher Matcher;

	// Compound limb names. Case splitting turns "ForeArm" into fore + arm and "UpLeg" into up + leg, so
	// these only work because of the compound-merge pass.
	TestTrue(TEXT("UE lowerarm_l matches Mixamo LeftForeArm"), FMath::IsNearlyEqual(Score(Matcher, TEXT("lowerarm_l"), TEXT("LeftForeArm")), 1.0));
	TestTrue(TEXT("UE thigh_l matches Mixamo LeftUpLeg"), FMath::IsNearlyEqual(Score(Matcher, TEXT("thigh_l"), TEXT("LeftUpLeg")), 1.0));
	TestTrue(TEXT("UE upperarm_l matches Mocopi l_up_arm"), FMath::IsNearlyEqual(Score(Matcher, TEXT("upperarm_l"), TEXT("l_up_arm")), 1.0));
	TestTrue(TEXT("UE calf_l matches Mocopi l_low_leg"), FMath::IsNearlyEqual(Score(Matcher, TEXT("calf_l"), TEXT("l_low_leg")), 1.0));
	TestTrue(TEXT("UE lowerarm_l matches CC4 L_Forearm"), FMath::IsNearlyEqual(Score(Matcher, TEXT("lowerarm_l"), TEXT("L_Forearm")), 1.0));

	// Cross-convention synonyms for the same joint.
	TestTrue(TEXT("calf matches Rokoko Shin"), Score(Matcher, TEXT("calf_l"), TEXT("LeftShin")) >= 0.5);
	TestTrue(TEXT("calf matches Fortnite Knee"), Score(Matcher, TEXT("calf_l"), TEXT("L_BipedLeg_A_Knee_Jnt")) >= 0.5);
	TestTrue(TEXT("foot matches Fortnite Ankle"), Score(Matcher, TEXT("foot_l"), TEXT("L_BipedLeg_A_Ankle_Jnt")) >= 0.5);
	TestTrue(TEXT("hand matches Fortnite Wrist"), Score(Matcher, TEXT("hand_l"), TEXT("L_BipedArm_A_Wrist_Jnt")) >= 0.5);
	TestTrue(TEXT("clavicle matches Daz3d Collar"), Score(Matcher, TEXT("clavicle_l"), TEXT("lCollar")) >= 0.5);
	TestTrue(TEXT("pelvis matches Mixamo Hips"), Score(Matcher, TEXT("pelvis"), TEXT("Hips")) >= 0.5);
	TestTrue(TEXT("ball matches Mixamo ToeBase"), Score(Matcher, TEXT("ball_l"), TEXT("LeftToeBase")) >= 0.5);
	TestTrue(TEXT("spine matches Mocopi torso"), Score(Matcher, TEXT("spine_01"), TEXT("torso_1")) >= 0.5);

	/**
	 * The genuinely contradictory words. "Shoulder" is the clavicle in Mixamo but the upper arm in
	 * Fortnite and AdvancedSkeleton; keeping both readings means it matches either, which is the honest
	 * outcome when the name alone cannot decide. A reviewer resolves it; the matcher must not guess.
	 */
	TestTrue(TEXT("Mixamo LeftShoulder reaches clavicle"), Score(Matcher, TEXT("clavicle_l"), TEXT("LeftShoulder")) >= 0.5);
	TestTrue(TEXT("Fortnite Shoulder reaches upperarm"), Score(Matcher, TEXT("upperarm_l"), TEXT("L_BipedArm_A_Shoulder_Jnt")) >= 0.5);

	// "Leg" is the shin in Mixamo but a whole-limb prefix elsewhere, so it must reach calf.
	TestTrue(TEXT("Mixamo LeftLeg reaches calf"), Score(Matcher, TEXT("calf_l"), TEXT("LeftLeg")) >= 0.5);

	// "Hip" is the pelvis in Mixamo but the thigh in AdvancedSkeleton.
	TestTrue(TEXT("AdvancedSkeleton Hip_L reaches thigh"), Score(Matcher, TEXT("thigh_l"), TEXT("Hip_L")) >= 0.5);

	// Joint and terminator markers must not count toward the score.
	{
		const FRigMapperCurveTokens Jnt = Tokenize(Matcher, TEXT("L_BipedLeg_A_Thigh_Jnt"));
		TestFalse(TEXT("The _Jnt marker is dropped"), TokensContain(Jnt, TEXT("jnt")));
		TestTrue(TEXT("The thigh token survives"), TokensContain(Jnt, TEXT("thigh")));
	}
	{
		const FRigMapperCurveTokens End = Tokenize(Matcher, TEXT("l_hand_End"));
		TestFalse(TEXT("The _End marker is dropped"), TokensContain(End, TEXT("end")));
		TestTrue(TEXT("The hand token survives"), TokensContain(End, TEXT("hand")));
	}

	// A namespaced name loses its namespace rather than carrying it into the score.
	TestTrue(TEXT("A namespaced Mixamo name still matches"), Score(Matcher, TEXT("lowerarm_l"), TEXT("mixamorig:LeftForeArm")) >= 0.5);

	// Unrelated body parts must stay below the threshold.
	TestTrue(TEXT("head does not match foot"), Score(Matcher, TEXT("head"), TEXT("LeftFoot")) < 0.5);
	TestTrue(TEXT("thumb does not match pinky"), Score(Matcher, TEXT("thumb_01_l"), TEXT("pinky_01_l")) < 0.5);

	// Rokoko names finger joints by chain position, where near and far are as wrong to confuse as up and
	// down.
	TestEqual(
		TEXT("Proximal against distal is rejected"),
		Score(Matcher, TEXT("LeftFinger2Proximal"), TEXT("LeftFinger2Distal")),
		0.0);

	// A body name must not be proposed for a facial curve.
	TestTrue(TEXT("A face curve does not match a body bone"), Score(Matcher, TEXT("L_brow_up_pose"), TEXT("upperarm_l")) < 0.5);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
