// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Count.h"
#include "Algo/IsSorted.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargetOps.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "Rig/Solvers/IKRigLimbSolver.h"
#include "Rig/Solvers/IKRigPoleSolver.h"
#include "Rig/Solvers/IKRigSetTransform.h"
#include "Rig/Solvers/IKRigStretchLimb.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the IK Rig controller functions that let a script read and edit what the editor already could: solver types, the bones and
// goals that have settings, goal transforms, the retarget definition, the order and mirroring of chains, and the auto characterize and
// auto FBIK reports. Each one builds its assets in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests
{
	// Raised errors and the warnings logged next to them, registered as expected so the tests also pass where log warnings are errors.
	// The patterns also apply to the text of a failed assertion, so do not quote a raised message in one (see TestRaisedNothing).
	inline void ExpectControllerWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("GetBonesWithSettings: "), TEXT("GetGoalsWithSettings: "), TEXT("GetSolverType: "), TEXT("GetSolverName: "),
			TEXT("GetGoalCurrentTransform: "), TEXT("SetGoalCurrentTransform: "), TEXT("ApplyRetargetDefinition: "), TEXT("MoveRetargetChain: "),
			TEXT("MirrorRetargetChain: "), TEXT("GetCharacterizationReport: "), TEXT("ApplyAutoFBIKWithReport: "),
			TEXT("Cannot list bones with settings"), TEXT("Cannot list goals with settings"), TEXT("Cannot get the solver type"),
			TEXT("Cannot get the solver name"), TEXT("Cannot set the goal transform"), TEXT("Cannot apply the retarget definition"),
			TEXT("Cannot move retarget chain"), TEXT("Cannot mirror retarget chain"), TEXT("Cannot characterize the skeleton"),
			TEXT("Cannot set up Full Body IK"),
			// the characterizer and the auto FBIK setup log about the template bones the small test skeleton does not have
			TEXT("Auto FBIK using a template with settings for a bone that is not in this skeletal mesh"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// A character with a left and a right leg, mirrored across the YZ plane:
	// Root > Pelvis > (Spine > Head, LeftThigh > LeftFoot, RightThigh > RightFoot)
	struct FSymmetricCharacter
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* Controller = nullptr;

		FSymmetricCharacter()
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			Mesh.Reset(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton.Get());
				Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
				Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(FVector(0.0, 0.0, 100.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Spine"), TEXT("Spine"), 1), FTransform(FVector(0.0, 0.0, 20.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("Head"), TEXT("Head"), 2), FTransform(FVector(0.0, 0.0, 40.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("LeftThigh"), TEXT("LeftThigh"), 1), FTransform(FVector(10.0, 0.0, -5.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("LeftFoot"), TEXT("LeftFoot"), 4), FTransform(FVector(0.0, 0.0, -95.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("RightThigh"), TEXT("RightThigh"), 1), FTransform(FVector(-10.0, 0.0, -5.0)));
				Modifier.Add(FMeshBoneInfo(TEXT("RightFoot"), TEXT("RightFoot"), 6), FTransform(FVector(0.0, 0.0, -95.0)));
			}
			Mesh->SetSkeleton(Skeleton.Get());
			Skeleton->MergeAllBonesToBoneTree(Mesh.Get(), false);

			IKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			Controller = UIKRigController::GetController(IKRig.Get());
			if (Controller)
			{
				Controller->SetSkeletalMesh(Mesh.Get());
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerSolverTypesTest, "Animation.IKRig.Scripting.Controller.SolverTypesAreListed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerSolverTypesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// the list holds the types AddSolver() takes, and every one of them can be added
	const TArray<FString> SolverTypes = Controller->GetSolverTypes();
	const FString FullBodyIKPath = FIKRigFullBodyIKSolver::StaticStruct()->GetPathName();
	TestTrue(TEXT("Full Body IK is a solver type"), SolverTypes.Contains(FullBodyIKPath));
	TestTrue(TEXT("Limb is a solver type"), SolverTypes.Contains(FIKRigLimbSolver::StaticStruct()->GetPathName()));
	TestTrue(TEXT("Stretch Limb is a solver type"), SolverTypes.Contains(FIKRigStretchLimbSolver::StaticStruct()->GetPathName()));
	TestFalse(TEXT("The solver base struct is not a solver type"), SolverTypes.Contains(FIKRigSolverBase::StaticStruct()->GetPathName()));
	TestTrue(TEXT("The list is sorted"), Algo::IsSorted(SolverTypes));
	for (const FString& SolverType : SolverTypes)
	{
		const int32 SolverIndex = Controller->AddSolver(SolverType);
		TestTrue(*FString::Printf(TEXT("AddSolver takes the listed type %s"), *SolverType), SolverIndex != INDEX_NONE);
	}

	// the type and name of each solver in the stack read back, in stack order
	for (int32 SolverIndex = 0; SolverIndex < Controller->GetNumSolvers(); ++SolverIndex)
	{
		TestEqual(*FString::Printf(TEXT("Solver %d reads back the type it was added with"), SolverIndex), Controller->GetSolverType(SolverIndex), SolverTypes[SolverIndex]);
		TestFalse(*FString::Printf(TEXT("Solver %d has a name"), SolverIndex), Controller->GetSolverName(SolverIndex).IsEmpty());
	}

	FString Name;
	FString Raised = CaptureScriptErrors([&]() { Name = Controller->GetSolverName(Controller->GetSolverTypes().Find(FullBodyIKPath)); });
	TestEqual(TEXT("Full Body IK has its display name"), Name, FString(TEXT("Full Body IK")));
	TestRaisedNothing(*this, TEXT("A real solver index raises nothing"), Raised);

	// an index with no solver raises a script error and returns nothing
	for (const int32 BadIndex : { -1, Controller->GetNumSolvers(), 99 })
	{
		FString Type = TEXT("not empty");
		Raised = CaptureScriptErrors([&]() { Type = Controller->GetSolverType(BadIndex); });
		TestTrue(*FString::Printf(TEXT("GetSolverType(%d) returns nothing"), BadIndex), Type.IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetSolverType(%d) raises a script error"), BadIndex), Raised.Contains(TEXT("GetSolverType")) && Raised.Contains(TEXT("does not exist at index")));

		Name = TEXT("not empty");
		Raised = CaptureScriptErrors([&]() { Name = Controller->GetSolverName(BadIndex); });
		TestTrue(*FString::Printf(TEXT("GetSolverName(%d) returns nothing"), BadIndex), Name.IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetSolverName(%d) raises a script error"), BadIndex), Raised.Contains(TEXT("GetSolverName")) && Raised.Contains(TEXT("does not exist at index")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerSettingsListTest, "Animation.IKRig.Scripting.Controller.BonesAndGoalsWithSettingsAreListed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerSettingsListTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 FullBodyIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	const int32 LimbIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());
	Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
	Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));

	// nothing has settings yet
	FString Raised;
	TArray<FName> Bones;
	Raised = CaptureScriptErrors([&]() { Bones = Controller->GetBonesWithSettings(FullBodyIndex); });
	TestTrue(TEXT("No bone has settings at first"), Bones.IsEmpty());
	TestRaisedNothing(*this, TEXT("Listing bones raises nothing"), Raised);
	TestFalse(TEXT("A bone with no settings"), Controller->DoesBoneHaveSettings(TEXT("Spine")));

	// settings added to bones are listed in skeleton order, whatever order they were added in
	TestTrue(TEXT("Settings are added to the Head"), Controller->AddBoneSetting(TEXT("Head"), FullBodyIndex));
	TestTrue(TEXT("Settings are added to the Spine"), Controller->AddBoneSetting(TEXT("Spine"), FullBodyIndex));
	Bones = Controller->GetBonesWithSettings(FullBodyIndex);
	TestEqual(TEXT("Two bones have settings"), Bones.Num(), 2);
	if (Bones.Num() == 2)
	{
		TestEqual(TEXT("The Spine comes first, as it does in the skeleton"), Bones[0], FName(TEXT("Spine")));
		TestEqual(TEXT("The Head comes second"), Bones[1], FName(TEXT("Head")));
	}
	TestTrue(TEXT("A bone with settings"), Controller->DoesBoneHaveSettings(TEXT("Spine")));
	TestFalse(TEXT("A bone without settings"), Controller->DoesBoneHaveSettings(TEXT("Pelvis")));
	TestFalse(TEXT("A bone that is not in the skeleton has none"), Controller->DoesBoneHaveSettings(TEXT("NoSuchBone")));
	TestTrue(TEXT("The other solver has no bone with settings"), Controller->GetBonesWithSettings(LimbIndex).IsEmpty());

	// goals with settings: Full Body IK keeps settings per goal once the goal is connected, the Limb solver keeps none
	TestTrue(TEXT("No goal has settings before it is connected"), Controller->GetGoalsWithSettings(FullBodyIndex).IsEmpty());
	TestTrue(TEXT("The left goal is connected"), Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), FullBodyIndex));
	TestTrue(TEXT("The left goal is connected to the Limb solver"), Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), LimbIndex));
	const TArray<FName> Goals = Controller->GetGoalsWithSettings(FullBodyIndex);
	TestEqual(TEXT("One goal has settings"), Goals.Num(), 1);
	if (Goals.Num() == 1)
	{
		TestEqual(TEXT("It is the connected goal"), Goals[0], FName(TEXT("LeftFootGoal")));
	}
	TestTrue(TEXT("A solver that keeps no settings per goal lists none"), Controller->GetGoalsWithSettings(LimbIndex).IsEmpty());

	// an index with no solver raises a script error and lists nothing
	for (const int32 BadIndex : { -1, 2, 99 })
	{
		TArray<FName> Listed = { TEXT("not empty") };
		Raised = CaptureScriptErrors([&]() { Listed = Controller->GetBonesWithSettings(BadIndex); });
		TestTrue(*FString::Printf(TEXT("GetBonesWithSettings(%d) lists nothing"), BadIndex), Listed.IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetBonesWithSettings(%d) raises a script error"), BadIndex), Raised.Contains(TEXT("GetBonesWithSettings")) && Raised.Contains(TEXT("does not exist at index")));

		Listed = { TEXT("not empty") };
		Raised = CaptureScriptErrors([&]() { Listed = Controller->GetGoalsWithSettings(BadIndex); });
		TestTrue(*FString::Printf(TEXT("GetGoalsWithSettings(%d) lists nothing"), BadIndex), Listed.IsEmpty());
		TestTrue(*FString::Printf(TEXT("GetGoalsWithSettings(%d) raises a script error"), BadIndex), Raised.Contains(TEXT("GetGoalsWithSettings")) && Raised.Contains(TEXT("does not exist at index")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerGoalTransformsTest, "Animation.IKRig.Scripting.Controller.GoalTransformsCanBeReadWrittenAndReset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerGoalTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
	Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));
	const FTransform LeftFootRefPose = Controller->GetRefPoseTransformOfBone(TEXT("LeftFoot"));
	const FTransform RightFootRefPose = Controller->GetRefPoseTransformOfBone(TEXT("RightFoot"));

	// a new goal starts on its bone
	FTransform Transform;
	FString Raised = CaptureScriptErrors([&]() { Transform = Controller->GetGoalCurrentTransform(TEXT("LeftFootGoal")); });
	TestTrue(TEXT("A new goal starts at the transform of its bone"), Transform.Equals(LeftFootRefPose, 0.01f));
	TestRaisedNothing(*this, TEXT("Reading a goal raises nothing"), Raised);

	// a written transform reads back, and only on that goal
	const FTransform Moved(FQuat(FRotator(0.0, 45.0, 0.0)), FVector(15.0, 5.0, 12.0));
	Raised = CaptureScriptErrors([&]() { Controller->SetGoalCurrentTransform(TEXT("LeftFootGoal"), Moved); });
	TestRaisedNothing(*this, TEXT("Writing a goal raises nothing"), Raised);
	TestTrue(TEXT("The written transform reads back"), Controller->GetGoalCurrentTransform(TEXT("LeftFootGoal")).Equals(Moved, 0.01f));
	TestTrue(TEXT("The other goal is unchanged"), Controller->GetGoalCurrentTransform(TEXT("RightFootGoal")).Equals(RightFootRefPose, 0.01f));

	// a goal that does not exist raises a script error: reading returns the identity, and writing used to hit a check() that took the editor down
	Transform = Moved;
	Raised = CaptureScriptErrors([&]() { Transform = Controller->GetGoalCurrentTransform(TEXT("NoSuchGoal")); });
	TestTrue(TEXT("Reading an unknown goal returns the identity"), Transform.Equals(FTransform::Identity));
	TestTrue(TEXT("Reading an unknown goal raises a script error"), Raised.Contains(TEXT("GetGoalCurrentTransform")) && Raised.Contains(TEXT("does not exist")));
	Raised = CaptureScriptErrors([&]() { Controller->SetGoalCurrentTransform(TEXT("NoSuchGoal"), Moved); });
	TestTrue(TEXT("Writing an unknown goal raises a script error"), Raised.Contains(TEXT("SetGoalCurrentTransform")) && Raised.Contains(TEXT("does not exist")));
	TestTrue(TEXT("Writing an unknown goal changes no other goal"), Controller->GetGoalCurrentTransform(TEXT("RightFootGoal")).Equals(RightFootRefPose, 0.01f));

	// reset puts every goal back on its bone
	Controller->SetGoalCurrentTransform(TEXT("RightFootGoal"), Moved);
	Raised = CaptureScriptErrors([&]() { Controller->ResetGoalTransforms(); });
	TestRaisedNothing(*this, TEXT("Resetting raises nothing"), Raised);
	TestTrue(TEXT("The left goal is back on its bone"), Controller->GetGoalCurrentTransform(TEXT("LeftFootGoal")).Equals(LeftFootRefPose, 0.01f));
	TestTrue(TEXT("The right goal is back on its bone"), Controller->GetGoalCurrentTransform(TEXT("RightFootGoal")).Equals(RightFootRefPose, 0.01f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerRetargetDefinitionTest, "Animation.IKRig.Scripting.Controller.RetargetDefinitionCanBeCopiedBetweenRigs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerRetargetDefinitionTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Source;
	FSymmetricCharacter Target;
	if (!TestNotNull(TEXT("Source controller"), Source.Controller) || !TestNotNull(TEXT("Target controller"), Target.Controller))
	{
		return false;
	}

	Source.Controller->SetRetargetRoot(TEXT("Pelvis"));
	Source.Controller->SetRootMotionBone(TEXT("Root"));
	Source.Controller->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
	Source.Controller->AddRetargetChain(TEXT("LeftLeg"), TEXT("LeftThigh"), TEXT("LeftFoot"), NAME_None);

	// the definition reads back whole, and applies to another rig that has the same bones
	FRetargetDefinition Definition;
	FString Raised = CaptureScriptErrors([&]() { Definition = Source.Controller->GetRetargetDefinition(); });
	TestRaisedNothing(*this, TEXT("Reading the definition raises nothing"), Raised);
	TestEqual(TEXT("The definition has the pelvis"), Definition.PelvisBone, FName(TEXT("Pelvis")));
	TestEqual(TEXT("The definition has the root motion bone"), Definition.RootBone, FName(TEXT("Root")));
	TestEqual(TEXT("The definition has both chains"), Definition.BoneChains.Num(), 2);

	// the target is told about the chains it gains and loses, as it is when chains are added or removed one at a time, so an open IK Retargeter
	// cleans its chain maps
	int32 NumChainsAddedEvents = 0;
	TArray<FName> RemovedChains;
	const FDelegateHandle AddedHandle = Target.Controller->OnRetargetChainAdded().AddLambda([&NumChainsAddedEvents](UIKRigDefinition*) { ++NumChainsAddedEvents; });
	const FDelegateHandle RemovedHandle = Target.Controller->OnRetargetChainRemoved().AddLambda([&RemovedChains](UIKRigDefinition*, const FName InChainName) { RemovedChains.Add(InChainName); });
	ON_SCOPE_EXIT
	{
		Target.Controller->OnRetargetChainAdded().Remove(AddedHandle);
		Target.Controller->OnRetargetChainRemoved().Remove(RemovedHandle);
	};

	Raised = CaptureScriptErrors([&]() { Target.Controller->ApplyRetargetDefinition(Definition); });
	TestRaisedNothing(*this, TEXT("Applying a valid definition raises nothing"), Raised);
	TestEqual(TEXT("Applying a definition with new chains says chains were added"), NumChainsAddedEvents, 1);
	TestTrue(TEXT("Applying a definition to a rig with no chains removes none"), RemovedChains.IsEmpty());
	TestEqual(TEXT("The target has the pelvis"), Target.Controller->GetRetargetRoot(), FName(TEXT("Pelvis")));
	TestEqual(TEXT("The target has the root motion bone"), Target.Controller->GetRootMotionBone(), FName(TEXT("Root")));
	TestEqual(TEXT("The target has both chains"), Target.Controller->GetRetargetChains().Num(), 2);
	TestEqual(TEXT("The target's left leg starts at the thigh"), Target.Controller->GetRetargetChainStartBone(TEXT("LeftLeg")), FName(TEXT("LeftThigh")));
	TestEqual(TEXT("The target's left leg ends at the foot"), Target.Controller->GetRetargetChainEndBone(TEXT("LeftLeg")), FName(TEXT("LeftFoot")));

	// a definition that points at a bone the rig does not have, or names a chain twice, is refused and leaves the rig as it was
	auto ExpectRefused = [&](const TCHAR* What, const FRetargetDefinition& Bad, const TCHAR* Reason)
	{
		const FString RaisedForBad = CaptureScriptErrors([&]() { Target.Controller->ApplyRetargetDefinition(Bad); });
		TestTrue(*FString::Printf(TEXT("%s raises a script error"), What), RaisedForBad.Contains(TEXT("ApplyRetargetDefinition")) && RaisedForBad.Contains(Reason));
		TestEqual(*FString::Printf(TEXT("%s keeps the pelvis"), What), Target.Controller->GetRetargetRoot(), FName(TEXT("Pelvis")));
		TestEqual(*FString::Printf(TEXT("%s keeps the chains"), What), Target.Controller->GetRetargetChains().Num(), 2);
	};

	FRetargetDefinition Bad = Definition;
	Bad.PelvisBone = TEXT("NoSuchBone");
	ExpectRefused(TEXT("An unknown pelvis"), Bad, TEXT("Pelvis bone does not exist"));

	Bad = Definition;
	Bad.RootBone = TEXT("NoSuchBone");
	ExpectRefused(TEXT("An unknown root motion bone"), Bad, TEXT("Root motion bone does not exist"));

	Bad = Definition;
	Bad.BoneChains[1].StartBone = FBoneReference(TEXT("NoSuchBone"));
	ExpectRefused(TEXT("An unknown start bone"), Bad, TEXT("Start bone of chain"));

	Bad = Definition;
	Bad.BoneChains[1].EndBone = FBoneReference(TEXT("NoSuchBone"));
	ExpectRefused(TEXT("An unknown end bone"), Bad, TEXT("End bone of chain"));

	Bad = Definition;
	Bad.BoneChains[1].ChainName = Bad.BoneChains[0].ChainName;
	ExpectRefused(TEXT("A repeated chain name"), Bad, TEXT("More than one chain"));

	// None is how a definition says "no bone", so an empty definition clears it
	Raised = CaptureScriptErrors([&]() { Target.Controller->ApplyRetargetDefinition(FRetargetDefinition()); });
	TestRaisedNothing(*this, TEXT("An empty definition raises nothing"), Raised);
	TestTrue(TEXT("An empty definition clears the chains"), Target.Controller->GetRetargetChains().IsEmpty());
	TestEqual(TEXT("Refused and emptying definitions add no chains"), NumChainsAddedEvents, 1);
	TestTrue(TEXT("An empty definition says both chains were removed"), RemovedChains.Num() == 2 && RemovedChains.Contains(FName(TEXT("Spine"))) && RemovedChains.Contains(FName(TEXT("LeftLeg"))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerChainOrderTest, "Animation.IKRig.Scripting.Controller.ChainsCanBeSortedAndMoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerChainOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// added out of skeleton order: head, then foot, then spine
	Controller->AddRetargetChain(TEXT("HeadChain"), TEXT("Head"), TEXT("Head"), NAME_None);
	Controller->AddRetargetChain(TEXT("FootChain"), TEXT("LeftFoot"), TEXT("LeftFoot"), NAME_None);
	Controller->AddRetargetChain(TEXT("SpineChain"), TEXT("Spine"), TEXT("Spine"), NAME_None);

	auto ChainNames = [&]()
	{
		TArray<FName> Names;
		for (const FBoneChain& Chain : Controller->GetRetargetChains())
		{
			Names.Add(Chain.ChainName);
		}
		return Names;
	};
	auto IsOrder = [&](const TArray<FName>& Expected)
	{
		return ChainNames() == Expected;
	};

	// sorting puts the chains in skeleton order: spine, head, left foot
	FString Raised = CaptureScriptErrors([&]() { Controller->SortRetargetChains(); });
	TestRaisedNothing(*this, TEXT("Sorting raises nothing"), Raised);
	TestTrue(TEXT("The chains are in skeleton order"), IsOrder({ TEXT("SpineChain"), TEXT("HeadChain"), TEXT("FootChain") }));

	// moving puts a chain at the given position and shifts the others
	Raised = CaptureScriptErrors([&]() { Controller->MoveRetargetChain(TEXT("FootChain"), 0); });
	TestRaisedNothing(*this, TEXT("Moving raises nothing"), Raised);
	TestTrue(TEXT("The foot chain is first"), IsOrder({ TEXT("FootChain"), TEXT("SpineChain"), TEXT("HeadChain") }));
	Controller->MoveRetargetChain(TEXT("FootChain"), 2);
	TestTrue(TEXT("The foot chain is last"), IsOrder({ TEXT("SpineChain"), TEXT("HeadChain"), TEXT("FootChain") }));
	Controller->MoveRetargetChain(TEXT("HeadChain"), 1);
	TestTrue(TEXT("Moving a chain to where it is changes nothing"), IsOrder({ TEXT("SpineChain"), TEXT("HeadChain"), TEXT("FootChain") }));

	// a chain that does not exist, or a position that is not in the list, raises a script error and leaves the order alone
	Raised = CaptureScriptErrors([&]() { Controller->MoveRetargetChain(TEXT("NoSuchChain"), 0); });
	TestTrue(TEXT("An unknown chain raises a script error"), Raised.Contains(TEXT("MoveRetargetChain")) && Raised.Contains(TEXT("does not exist")));
	for (const int32 BadIndex : { -1, 3, 99 })
	{
		Raised = CaptureScriptErrors([&]() { Controller->MoveRetargetChain(TEXT("HeadChain"), BadIndex); });
		TestTrue(*FString::Printf(TEXT("Position %d raises a script error"), BadIndex), Raised.Contains(TEXT("MoveRetargetChain")) && Raised.Contains(TEXT("not a position")));
	}
	TestTrue(TEXT("Refused moves leave the order alone"), IsOrder({ TEXT("SpineChain"), TEXT("HeadChain"), TEXT("FootChain") }));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerMirrorChainTest, "Animation.IKRig.Scripting.Controller.ChainsCanBeMirrored", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerMirrorChainTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const int32 SolverIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
	Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));
	Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), SolverIndex);
	Controller->AddRetargetChain(TEXT("LeftLeg"), TEXT("LeftThigh"), TEXT("LeftFoot"), TEXT("LeftFootGoal"));
	Controller->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);

	// mirroring a left chain adds a right one, on the mirrored bones, with the goal that is on the mirrored end bone
	FName NewChainName = NAME_None;
	FString Raised = CaptureScriptErrors([&]() { NewChainName = Controller->MirrorRetargetChain(TEXT("LeftLeg")); });
	TestRaisedNothing(*this, TEXT("Mirroring a left chain raises nothing"), Raised);
	TestEqual(TEXT("A chain was added"), Controller->GetRetargetChains().Num(), 3);
	TestTrue(TEXT("The new chain is named"), NewChainName != NAME_None);
	TestEqual(TEXT("The new chain starts at the right thigh"), Controller->GetRetargetChainStartBone(NewChainName), FName(TEXT("RightThigh")));
	TestEqual(TEXT("The new chain ends at the right foot"), Controller->GetRetargetChainEndBone(NewChainName), FName(TEXT("RightFoot")));
	TestEqual(TEXT("The new chain has the right foot's goal"), Controller->GetRetargetChainGoal(NewChainName), FName(TEXT("RightFootGoal")));
	TestEqual(TEXT("The original chain is untouched"), Controller->GetRetargetChainStartBone(TEXT("LeftLeg")), FName(TEXT("LeftThigh")));

	// the solvers are not changed: the new chain's goal is not connected to any of them, and the original goal still is
	TestFalse(TEXT("The right goal is not connected to the solver"), Controller->IsGoalConnectedToSolver(TEXT("RightFootGoal"), SolverIndex));
	TestTrue(TEXT("The left goal is still connected to the solver"), Controller->IsGoalConnectedToSolver(TEXT("LeftFootGoal"), SolverIndex));

	// mirroring the new chain again is allowed too: it makes a second left chain with a unique name
	FName SecondName = NAME_None;
	Raised = CaptureScriptErrors([&]() { SecondName = Controller->MirrorRetargetChain(NewChainName); });
	TestRaisedNothing(*this, TEXT("Mirroring a right chain raises nothing"), Raised);
	TestEqual(TEXT("A fourth chain was added"), Controller->GetRetargetChains().Num(), 4);
	TestTrue(TEXT("Its name is unique"), SecondName != TEXT("LeftLeg") && SecondName != NewChainName);

	// still only the left goal has settings on the solver, however many chains were mirrored
	const FIKRigFullBodyIKSolver* FullBodySolver = static_cast<const FIKRigFullBodyIKSolver*>(Controller->GetSolverAtIndex(SolverIndex));
	TestEqual(TEXT("The solver still has one set of goal settings"), FullBodySolver->AllGoalSettings.Num(), 1);

	// a chain that does not exist, one in the center of the skeleton, and one that is not valid are refused with a script error and add nothing
	const int32 NumChains = Controller->GetRetargetChains().Num();
	Raised = CaptureScriptErrors([&]() { NewChainName = Controller->MirrorRetargetChain(TEXT("NoSuchChain")); });
	TestEqual(TEXT("An unknown chain returns None"), NewChainName, FName(NAME_None));
	TestTrue(TEXT("An unknown chain raises a script error"), Raised.Contains(TEXT("MirrorRetargetChain")) && Raised.Contains(TEXT("does not exist")));

	Raised = CaptureScriptErrors([&]() { NewChainName = Controller->MirrorRetargetChain(TEXT("Spine")); });
	TestEqual(TEXT("A center chain returns None"), NewChainName, FName(NAME_None));
	TestTrue(TEXT("A center chain raises a script error"), Raised.Contains(TEXT("MirrorRetargetChain")) && Raised.Contains(TEXT("center")));

	Controller->AddRetargetChain(TEXT("Backwards"), TEXT("LeftFoot"), TEXT("LeftThigh"), NAME_None);
	Raised = CaptureScriptErrors([&]() { NewChainName = Controller->MirrorRetargetChain(TEXT("Backwards")); });
	TestEqual(TEXT("A chain that is not valid returns None"), NewChainName, FName(NAME_None));
	TestTrue(TEXT("A chain that is not valid raises a script error"), Raised.Contains(TEXT("MirrorRetargetChain")) && Raised.Contains(TEXT("not valid")));
	TestEqual(TEXT("Refused mirrors add nothing"), Controller->GetRetargetChains().Num(), NumChains + 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerMirrorChainSolversTest, "Animation.IKRig.Scripting.Controller.MirroringLeavesTheSolversAlone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerMirrorChainSolversTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// a Limb solver takes one goal, and connecting another replaces the first, so mirroring must leave it with the goal it has
	const int32 FullBodyIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
	const int32 LimbIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct());
	Controller->SetStartBone(TEXT("LeftThigh"), LimbIndex);
	Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
	Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));
	Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), FullBodyIndex);
	Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), LimbIndex);
	Controller->AddRetargetChain(TEXT("LeftLeg"), TEXT("LeftThigh"), TEXT("LeftFoot"), TEXT("LeftFootGoal"));

	FName NewChainName = NAME_None;
	const FString Raised = CaptureScriptErrors([&]() { NewChainName = Controller->MirrorRetargetChain(TEXT("LeftLeg")); });
	TestRaisedNothing(*this, TEXT("Mirroring raises nothing"), Raised);
	TestTrue(TEXT("A chain was added"), NewChainName != NAME_None);

	// no solver is changed: the new goal is connected to none, and the old goal stays where it was
	TestFalse(TEXT("The right goal is not connected to the Full Body IK solver"), Controller->IsGoalConnectedToSolver(TEXT("RightFootGoal"), FullBodyIndex));
	TestTrue(TEXT("The left goal is still connected to the Full Body IK solver"), Controller->IsGoalConnectedToSolver(TEXT("LeftFootGoal"), FullBodyIndex));
	TestTrue(TEXT("The Limb solver keeps the left goal"), Controller->IsGoalConnectedToSolver(TEXT("LeftFootGoal"), LimbIndex));
	TestFalse(TEXT("The Limb solver was not given the right goal"), Controller->IsGoalConnectedToSolver(TEXT("RightFootGoal"), LimbIndex));
	TestEqual(TEXT("The Limb solver was not given a second goal"), Controller->GetNumSolvers(), 2);
	const FIKRigLimbSolver* LimbSolver = static_cast<const FIKRigLimbSolver*>(Controller->GetSolverAtIndex(LimbIndex));
	TestEqual(TEXT("The Limb solver still ends at the left foot"), LimbSolver->Settings.EndBone, FName(TEXT("LeftFoot")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerAutoReportsTest, "Animation.IKRig.Scripting.Controller.AutoSetupReportsWhatItFound", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerAutoReportsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	// the report says what the characterizer found without changing the rig, and the apply calls agree with it
	FSymmetricCharacter Character;
	FSymmetricCharacter AppliedCharacter;
	UIKRigController* Controller = Character.Controller;
	UIKRigController* AppliedController = AppliedCharacter.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller) || !TestNotNull(TEXT("Second IK Rig controller"), AppliedController))
	{
		return false;
	}

	FIKRigCharacterizationReport Report;
	FString Raised = CaptureScriptErrors([&]() { Report = Controller->GetCharacterizationReport(); });
	TestRaisedNothing(*this, TEXT("Characterizing raises nothing"), Raised);
	TestTrue(TEXT("The score is a fraction"), Report.TemplateScore >= 0.0f && Report.TemplateScore <= 1.0f);
	TestTrue(TEXT("The report did not change the rig"), Controller->GetRetargetChains().IsEmpty() && Controller->GetRetargetRoot().IsNone());

	const bool bApplied = AppliedController->ApplyAutoGeneratedRetargetDefinition();
	TestEqual(TEXT("Applying agrees with the report on whether a template matched"), bApplied, Report.bUsedTemplate);
	if (bApplied)
	{
		TestEqual(TEXT("The report holds the pelvis that was applied"), Report.RetargetDefinition.PelvisBone, AppliedController->GetRetargetRoot());
		TestEqual(TEXT("The report holds the chains that were applied"), Report.RetargetDefinition.BoneChains.Num(), AppliedController->GetRetargetChains().Num());
		TestTrue(TEXT("The characterizer made at least one chain"), Report.RetargetDefinition.BoneChains.Num() > 0);
	}

	// the Full Body IK report says what happened, and the plain call agrees on whether it worked
	FSymmetricCharacter PlainCharacter;
	FIKRigAutoFBIKReport FBIKReport;
	Raised = CaptureScriptErrors([&]() { FBIKReport = Controller->ApplyAutoFBIKWithReport(); });
	TestRaisedNothing(*this, TEXT("A report for a rig with a mesh raises nothing"), Raised);
	TestFalse(TEXT("The outcome is named"), FBIKReport.Outcome.IsNone());
	TestEqual(TEXT("The outcome says AllOk exactly when it worked"), FBIKReport.Outcome == FName(TEXT("AllOk")), FBIKReport.bSuccess);
	TestEqual(TEXT("The plain call agrees on whether it worked"), PlainCharacter.Controller->ApplyAutoFBIK(), FBIKReport.bSuccess);

	// a rig with no skeletal mesh cannot be characterized: both raise a script error
	TStrongObjectPtr<UIKRigDefinition> EmptyRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRigController* EmptyController = UIKRigController::GetController(EmptyRig.Get());
	if (!TestNotNull(TEXT("Empty rig controller"), EmptyController))
	{
		return false;
	}

	Raised = CaptureScriptErrors([&]() { Report = EmptyController->GetCharacterizationReport(); });
	TestTrue(TEXT("A rig with no mesh raises a script error"), Raised.Contains(TEXT("GetCharacterizationReport")) && Raised.Contains(TEXT("no skeletal mesh")));
	TestFalse(TEXT("A rig with no mesh matches no template"), Report.bUsedTemplate);

	Raised = CaptureScriptErrors([&]() { FBIKReport = EmptyController->ApplyAutoFBIKWithReport(); });
	TestTrue(TEXT("Full Body IK on a rig with no mesh raises a script error"), Raised.Contains(TEXT("ApplyAutoFBIKWithReport")) && Raised.Contains(TEXT("no skeletal mesh")));
	TestFalse(TEXT("It does not succeed"), FBIKReport.bSuccess);
	TestEqual(TEXT("The outcome is a missing mesh"), FBIKReport.Outcome, FName(TEXT("MissingMesh")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerValidateTest, "Animation.IKRig.Scripting.Controller.ValidateReportsWhatSetupFinds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerValidateTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);

	FSymmetricCharacter Character;
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	auto HasLine = [](const TArray<FString>& Lines, const TCHAR* First, const TCHAR* Second)
	{
		return Lines.ContainsByPredicate([First, Second](const FString& Line) { return Line.Contains(First) && Line.Contains(Second); });
	};

	// a Full Body IK solver rooted at the pelvis, with a goal on the left foot
	const int32 SolverIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct()->GetPathName());
	Controller->SetStartBone(TEXT("Pelvis"), SolverIndex);
	const FName LeftGoal = Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
	Controller->ConnectGoalToSolver(LeftGoal, SolverIndex);

	FIKRigValidationReport Report;
	FString Raised = CaptureScriptErrors([&]() { Report = Controller->ValidateIKRig(); });
	TestRaisedNothing(*this, TEXT("Validating a rig raises nothing"), Raised);
	TestTrue(TEXT("A rig with a connected goal is valid"), Report.bIsValid);
	TestTrue(TEXT("It has no errors"), Report.Errors.IsEmpty());
	TestTrue(TEXT("It has no warnings"), Report.Warnings.IsEmpty());
	TestTrue(TEXT("It was checked against the rig's own mesh"), Report.SkeletalMesh == Character.Mesh.Get());

	// a goal that no solver uses is a warning, and the rig stays valid
	Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));
	Report = Controller->ValidateIKRig();
	TestTrue(TEXT("A disconnected goal leaves the rig valid"), Report.bIsValid);
	TestTrue(TEXT("A disconnected goal is a warning"), HasLine(Report.Warnings, TEXT("RightFootGoal"), TEXT("not connected to any solvers")));

	// a chain whose end bone is not below its start bone is a warning, and so are chains with no retarget root
	Controller->AddRetargetChain(TEXT("Backwards"), TEXT("LeftFoot"), TEXT("LeftThigh"), NAME_None);
	Report = Controller->ValidateIKRig();
	TestTrue(TEXT("An invalid chain leaves the rig valid"), Report.bIsValid);
	TestTrue(TEXT("An invalid chain is a warning"), HasLine(Report.Warnings, TEXT("Invalid Retarget Chain"), TEXT("Backwards")));
	TestTrue(TEXT("Chains with no retarget root are a warning"), HasLine(Report.Warnings, TEXT("no retarget root"), TEXT("SetRetargetRoot")));
	Controller->SetRetargetRoot(TEXT("Pelvis"));
	Report = Controller->ValidateIKRig();
	TestFalse(TEXT("Setting a retarget root clears that warning"), HasLine(Report.Warnings, TEXT("no retarget root"), TEXT("SetRetargetRoot")));

	// a mesh that lacks a bone the rig needs is an error, and the rig is not valid on it
	TStrongObjectPtr<USkeleton> BareSkeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<USkeletalMesh> BareMesh(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
	{
		FReferenceSkeletonModifier Modifier(BareMesh->GetRefSkeleton(), BareSkeleton.Get());
		Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Pelvis"), 0), FTransform(FVector(0.0, 0.0, 100.0)));
	}
	BareMesh->SetSkeleton(BareSkeleton.Get());
	BareSkeleton->MergeAllBonesToBoneTree(BareMesh.Get(), false);

	Raised = CaptureScriptErrors([&]() { Report = Controller->ValidateIKRig(BareMesh.Get()); });
	TestRaisedNothing(*this, TEXT("Validating against a mesh that does not fit raises nothing"), Raised);
	TestFalse(TEXT("The rig is not valid on a mesh without its goal bone"), Report.bIsValid);
	TestTrue(TEXT("The missing bone is an error"), HasLine(Report.Errors, TEXT("missing a required bone"), TEXT("LeftFoot")));
	TestTrue(TEXT("It was checked against the mesh passed in"), Report.SkeletalMesh == BareMesh.Get());
	TestTrue(TEXT("Validating against another mesh leaves the rig's own mesh alone"), Controller->GetSkeletalMesh() == Character.Mesh.Get());
	TestTrue(TEXT("The rig is still valid on its own mesh"), Controller->ValidateIKRig().bIsValid);

	// a solver whose type no longer exists leaves an empty entry in the stack; that is an error in the report, not an assert
	FArrayProperty* StackProperty = CastField<FArrayProperty>(UIKRigDefinition::StaticClass()->FindPropertyByName(TEXT("SolverStack")));
	TestNotNull(TEXT("The IK Rig has a solver stack property"), StackProperty);
	if (StackProperty)
	{
		TArray<FInstancedStruct>* Stack = StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(Character.IKRig.Get());
		Stack->AddDefaulted();
		Raised = CaptureScriptErrors([&]() { Report = Controller->ValidateIKRig(); });
		TestRaisedNothing(*this, TEXT("Validating a rig with an empty solver entry raises nothing"), Raised);
		TestFalse(TEXT("A rig with an empty solver entry is not valid"), Report.bIsValid);
		TestTrue(TEXT("The empty solver entry is an error"), HasLine(Report.Errors, TEXT("no longer exists"), TEXT("index 1")));
		Stack->RemoveAt(Stack->Num() - 1);
		TestTrue(TEXT("The rig is valid again without it"), Controller->ValidateIKRig().bIsValid);
	}

	// a rig with no mesh is not valid, and says so
	TStrongObjectPtr<UIKRigDefinition> EmptyRig(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
	UIKRigController* EmptyController = UIKRigController::GetController(EmptyRig.Get());
	Raised = CaptureScriptErrors([&]() { Report = EmptyController->ValidateIKRig(); });
	TestRaisedNothing(*this, TEXT("Validating a rig with no mesh raises nothing"), Raised);
	TestFalse(TEXT("A rig with no mesh is not valid"), Report.bIsValid);
	TestTrue(TEXT("The missing mesh is an error"), HasLine(Report.Errors, TEXT("no skeletal mesh"), TEXT("SetSkeletalMesh")));
	TestNull(TEXT("No mesh was checked"), Report.SkeletalMesh.Get());

	// the checks that only read the asset are still reported when there is no mesh
	if (StackProperty)
	{
		StackProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(EmptyRig.Get())->AddDefaulted();
		Report = EmptyController->ValidateIKRig();
		TestTrue(TEXT("With no mesh, the missing mesh is still an error"), HasLine(Report.Errors, TEXT("no skeletal mesh"), TEXT("SetSkeletalMesh")));
		TestTrue(TEXT("With no mesh, the empty solver entry is still an error"), HasLine(Report.Errors, TEXT("no longer exists"), TEXT("index 0")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerRemovedSourceChainTest, "Animation.IKRig.Scripting.Controller.RemovingASourceChainUnmapsItInEveryOp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigControllerRemovedSourceChainTest, "Animation.IKRig.Scripting.Controller.RemovingASourceChainUnmapsItInEveryOp", TEXT("[Retargeting]"))

bool FIKRigControllerRemovedSourceChainTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;

	FAlignableRetargeter Fixture;
	if (!TestNotNull(TEXT("Retargeter controller"), Fixture.Controller) || !TestNotNull(TEXT("Source IK Rig controller"), Fixture.Source.RigController))
	{
		return false;
	}

	// the chain pairs, in all the ops, that map from a source chain
	auto CountPairsFrom = [&Fixture](const FName InSourceChain)
	{
		int32 NumPairs = 0;
		for (int32 OpIndex = 0; OpIndex < Fixture.Controller->GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = Fixture.Controller->GetRetargetOpByIndex(OpIndex);
			if (const FRetargetChainMapping* ChainMapping = Op ? Op->GetChainMapping() : nullptr)
			{
				NumPairs += IntCastChecked<int32>(Algo::CountIf(ChainMapping->GetChainPairs(), [InSourceChain](const FRetargetChainPair& InPair) { return InPair.SourceChainName == InSourceChain; }));
			}
		}
		return NumPairs;
	};

	// the default op stack maps the spine in more than one op
	const FName Spine(TEXT("Spine"));
	const FName Leg(TEXT("Leg"));
	const int32 NumLegPairs = CountPairsFrom(Leg);
	if (!TestTrue(TEXT("More than one op maps from the source spine"), CountPairsFrom(Spine) > 1))
	{
		return false;
	}

	// remove the chain from the source IK Rig, and tell the retargeter, as an open IK Retargeter does
	TestTrue(TEXT("The source spine chain was removed"), Fixture.Source.RigController->RemoveRetargetChain(Spine));
	Fixture.Controller->HandleRetargetChainRemoved(Fixture.Source.IKRig.Get(), Spine);

	TestEqual(TEXT("No op still maps from the removed chain"), CountPairsFrom(Spine), 0);
	TestEqual(TEXT("The other chain keeps its mappings"), CountPairsFrom(Leg), NumLegPairs);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerAddedTargetChainUndoTest, "Animation.IKRig.Scripting.Controller.AddingATargetChainIsUndoneInTheRetargeter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
REGISTER_SIMPLE_AUTOMATION_TEST_TAGS(FIKRigControllerAddedTargetChainUndoTest, "Animation.IKRig.Scripting.Controller.AddingATargetChainIsUndoneInTheRetargeter", TEXT("[Retargeting]"))

bool FIKRigControllerAddedTargetChainUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;

	if (!GEditor || !GEditor->Trans)
	{
		AddInfo(TEXT("There is no transaction buffer, so undo cannot be tested."));
		return true;
	}

	// the target IK Rig and the retargeter each in their own package and transactional, like assets, so undo restores them
	// and each one's dirty flag shows whether it was marked as modified
	FTestCharacter Source;
	FTestCharacter Target;
	UPackage* RigPackage = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigAddedChainTest_Rig_%s"), *FGuid::NewGuid().ToString()));
	UPackage* RetargeterPackage = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigAddedChainTest_Retargeter_%s"), *FGuid::NewGuid().ToString()));
	TStrongObjectPtr<UIKRigDefinition> TargetRig(NewObject<UIKRigDefinition>(RigPackage, TEXT("IK_Target"), RF_Public | RF_Transactional));
	TStrongObjectPtr<UIKRetargeter> Retargeter(NewObject<UIKRetargeter>(RetargeterPackage, TEXT("RTG_Test"), RF_Public | RF_Transactional));
	UIKRigController* TargetRigController = UIKRigController::GetController(TargetRig.Get());
	UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter.Get());
	if (!TestNotNull(TEXT("Target IK Rig controller"), TargetRigController) || !TestNotNull(TEXT("Retargeter controller"), Controller) || !TestNotNull(TEXT("Source IK Rig controller"), Source.RigController))
	{
		return false;
	}

	const FName Spine(TEXT("Spine"));
	const FName Leg(TEXT("Leg"));
	Source.RigController->AddRetargetChain(Spine, TEXT("Spine"), TEXT("Head"), NAME_None);
	Source.RigController->AddRetargetChain(Leg, TEXT("Thigh"), TEXT("Foot"), NAME_None);
	TargetRigController->SetSkeletalMesh(Target.Mesh.Get());
	TargetRigController->SetRetargetRoot(TEXT("Pelvis"));
	TargetRigController->AddRetargetChain(Spine, TEXT("Spine"), TEXT("Head"), NAME_None);
	Controller->SetIKRig(ERetargetSourceOrTarget::Source, Source.IKRig.Get());
	Controller->SetIKRig(ERetargetSourceOrTarget::Target, TargetRig.Get());
	Controller->AddDefaultOps();

	// the chain pairs, in all the ops, for a target chain
	auto CountPairsTo = [Controller](const FName InTargetChain)
	{
		int32 NumPairs = 0;
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
			if (const FRetargetChainMapping* ChainMapping = Op ? Op->GetChainMapping() : nullptr)
			{
				NumPairs += IntCastChecked<int32>(Algo::CountIf(ChainMapping->GetChainPairs(), [InTargetChain](const FRetargetChainPair& InPair) { return InPair.TargetChainName == InTargetChain; }));
			}
		}
		return NumPairs;
	};

	if (!TestTrue(TEXT("Some op maps the target spine"), CountPairsTo(Spine) > 0) || !TestEqual(TEXT("No op maps a target leg yet"), CountPairsTo(Leg), 0))
	{
		return false;
	}

	// add a chain to the target IK Rig and tell the retargeter in the same undo step, as an open IK Retargeter does when the rig broadcasts the added chain
	RetargeterPackage->SetDirtyFlag(false);
	{
		FScopedTransaction Transaction(NSLOCTEXT("IKRigControllerTests", "AddTargetChain", "Add Target Chain"));
		TargetRigController->AddRetargetChain(Leg, TEXT("Thigh"), TEXT("Foot"), NAME_None);
		Controller->HandleRetargetChainAdded(TargetRig.Get());
	}
	TestTrue(TEXT("The added chain is mapped in the retargeter's ops"), CountPairsTo(Leg) > 0);
	TestTrue(TEXT("Mapping the added chain marks the retargeter as modified"), RetargeterPackage->IsDirty());

	GEditor->UndoTransaction();
	TestFalse(TEXT("Undo removes the chain from the target IK Rig"), TargetRig->GetRetargetChainNames().Contains(Leg));
	TestEqual(TEXT("Undo removes the added chain from the retargeter's ops"), CountPairsTo(Leg), 0);
	TestTrue(TEXT("Undo keeps the spine mapped"), CountPairsTo(Spine) > 0);

	return true;
}

namespace UE::IKRigEditor::Tests::InvalidInput
{
	// A refusal logs "<Function>: <reason>" for native callers and raises the same text. Registered as expected so the tests also pass where
	// log warnings are errors. The patterns also apply to the text of a failed assertion, so do not quote a raised message in one.
	inline void ExpectInvalidInputWarnings(FAutomationTestBase& Test)
	{
		static const TCHAR* const Warnings[] =
		{
			TEXT("AddSolver: "), TEXT("RemoveSolver: "), TEXT("MoveSolverInStack: "), TEXT("SetSolverEnabled: "), TEXT("GetSolverEnabled: "),
			TEXT("SetStartBone: "), TEXT("GetStartBone: "), TEXT("SetEndBone: "), TEXT("GetEndBone: "), TEXT("GetSolverController: "),
			TEXT("AddNewGoal: "), TEXT("RemoveGoal: "), TEXT("RenameGoal: "), TEXT("SetGoalBone: "), TEXT("GetBoneForGoal: "),
			TEXT("ConnectGoalToSolver: "), TEXT("DisconnectGoalFromSolver: "), TEXT("IsGoalConnectedToSolver: "), TEXT("DoesSolverHaveCustomGoalSettings: "),
			TEXT("SetBoneExcluded: "), TEXT("AddBoneSetting: "), TEXT("RemoveBoneSetting: "), TEXT("GetRefPoseTransformOfBone: "),
			TEXT("AddRetargetChain: "), TEXT("RemoveRetargetChain: "), TEXT("RenameRetargetChain: "), TEXT("SetRetargetChainStartBone: "),
			TEXT("SetRetargetChainEndBone: "), TEXT("SetRetargetChainGoal: "), TEXT("GetRetargetChainGoal: "), TEXT("GetRetargetChainStartBone: "),
			TEXT("GetRetargetChainEndBone: "), TEXT("SetSkeletalMesh: "), TEXT("ApplyAutoGeneratedRetargetDefinition: "), TEXT("ApplyAutoFBIK: "),
			// the chain lookup logs its own warning for a chain that does not exist
			TEXT("Retarget chain not found"),
		};
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	inline int32 GetUndoQueueLength()
	{
		return GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;
	}

	// Every property of the IK Rig and of its goals as text, to tell that a refusal changed nothing. The goals' transforms are left out: the
	// rig re-initializes after some calls and recomputes them from the same bones, which can differ in the last digit.
	inline FString DescribeRig(const UIKRigDefinition& InIKRig)
	{
		FString Description;
		for (TFieldIterator<FProperty> PropertyIt(UIKRigDefinition::StaticClass()); PropertyIt; ++PropertyIt)
		{
			Description += PropertyIt->GetName() + TEXT("=");
			PropertyIt->ExportTextItem_InContainer(Description, &InIKRig, nullptr, nullptr, PPF_None);
			Description += TEXT("\n");
		}
		for (const UIKRigEffectorGoal* Goal : InIKRig.GetGoalArray())
		{
			if (!Goal)
			{
				Description += TEXT("null goal\n");
				continue;
			}
			for (TFieldIterator<FProperty> PropertyIt(UIKRigEffectorGoal::StaticClass()); PropertyIt; ++PropertyIt)
			{
				const FStructProperty* StructProperty = CastField<FStructProperty>(*PropertyIt);
				if (StructProperty && StructProperty->Struct == TBaseStructure<FTransform>::Get())
				{
					continue;
				}
				Description += PropertyIt->GetName() + TEXT("=");
				PropertyIt->ExportTextItem_InContainer(Description, Goal, nullptr, nullptr, PPF_None);
				Description += TEXT("\n");
			}
		}
		return Description;
	}

	// An IK Rig in a package and transactional, like an asset, so a refusal that marked it as modified would dirty the package and leave an undo
	// entry. It is on FSymmetricCharacter's mesh. Solvers: Full Body IK (start bone Pelvis, settings on the Spine, LeftFootGoal connected), Set
	// Transform (no start or end bone, no bone settings) and Pole (start and end bone). Goals: LeftFootGoal on LeftFoot and RightFootGoal on
	// RightFoot. One chain, Spine, from Spine to Head.
	struct FInvalidInputRig
	{
		FSymmetricCharacter Character;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* Controller = nullptr;
		int32 FullBodyIndex = INDEX_NONE;
		int32 SetTransformIndex = INDEX_NONE;
		int32 PoleIndex = INDEX_NONE;

		FInvalidInputRig()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigInvalidInputTest_%s"), *FGuid::NewGuid().ToString()));
			IKRig.Reset(NewObject<UIKRigDefinition>(Package, TEXT("IK_InvalidInput"), RF_Public | RF_Transactional));
			Controller = UIKRigController::GetController(IKRig.Get());
			if (!Controller)
			{
				return;
			}
			Controller->SetSkeletalMesh(Character.Mesh.Get());
			FullBodyIndex = Controller->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());
			SetTransformIndex = Controller->AddSolver(FIKRigSetTransform::StaticStruct());
			PoleIndex = Controller->AddSolver(FIKRigPoleSolver::StaticStruct());
			Controller->SetStartBone(TEXT("Pelvis"), FullBodyIndex);
			Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("LeftFoot"));
			Controller->AddNewGoal(TEXT("RightFootGoal"), TEXT("RightFoot"));
			Controller->ConnectGoalToSolver(TEXT("LeftFootGoal"), FullBodyIndex);
			Controller->AddBoneSetting(TEXT("Spine"), FullBodyIndex);
			Controller->AddRetargetChain(TEXT("Spine"), TEXT("Spine"), TEXT("Head"), NAME_None);
			Package->SetDirtyFlag(false);
		}
	};

	// A call a script makes with bad input. Call returns true if the function returned the value it returns when it refuses.
	struct FRefusedCall
	{
		FString Label;
		const TCHAR* Function;
		FString Reason;
		TFunction<bool()> Call;
	};

	// Each call raises a script error that names the function and the reason, returns what the function returns when it refuses, and leaves
	// the asset as it was: no property changed, not marked as modified, no undo entry.
	inline void TestRefusals(FAutomationTestBase& Test, const UObject& InAsset, TFunctionRef<FString()> InDescribeAsset, const TArray<FRefusedCall>& InCalls)
	{
		UPackage* Package = InAsset.GetPackage();
		for (const FRefusedCall& RefusedCall : InCalls)
		{
			const FString Before = InDescribeAsset();
			const int32 UndoBefore = GetUndoQueueLength();
			if (Package)
			{
				Package->SetDirtyFlag(false);
			}

			bool bReturnedRefusal = false;
			const FString Raised = CaptureScriptErrors([&RefusedCall, &bReturnedRefusal]() { bReturnedRefusal = RefusedCall.Call(); });
			const bool bNamesFunctionAndReason = Raised.Contains(FString(RefusedCall.Function) + TEXT(": ")) && Raised.Contains(RefusedCall.Reason);
			Test.TestTrue(*FString::Printf(TEXT("%s raises a script error that names %s and says why"), *RefusedCall.Label, RefusedCall.Function), bNamesFunctionAndReason);
			if (!bNamesFunctionAndReason)
			{
				Test.AddInfo(FString::Printf(TEXT("%s raised: [%s]"), *RefusedCall.Label, *Raised));
			}
			Test.TestTrue(*FString::Printf(TEXT("%s returns what it returns when it refuses"), *RefusedCall.Label), bReturnedRefusal);
			Test.TestTrue(*FString::Printf(TEXT("%s leaves the asset as it was"), *RefusedCall.Label), InDescribeAsset() == Before);
			Test.TestFalse(*FString::Printf(TEXT("%s does not mark the asset as modified"), *RefusedCall.Label), Package && Package->IsDirty());
			Test.TestEqual(*FString::Printf(TEXT("%s adds no undo entry"), *RefusedCall.Label), GetUndoQueueLength(), UndoBefore);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerInvalidInputRaisesTest, "Animation.IKRig.Scripting.Controller.InvalidInputRaises", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerInvalidInputRaisesTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::InvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);
	ExpectInvalidInputWarnings(*this);

	FInvalidInputRig Rig;
	UIKRigController* Controller = Rig.Controller;
	const UIKRigDefinition* IKRig = Rig.IKRig.Get();
	if (!TestNotNull(TEXT("IK Rig controller"), Controller) || !Controller || !TestNotNull(TEXT("IK Rig"), IKRig) || !IKRig)
	{
		return false;
	}
	const int32 FullBody = Rig.FullBodyIndex;
	const int32 SetTransform = Rig.SetTransformIndex;
	const int32 Pole = Rig.PoleIndex;
	TestTrue(TEXT("The rig has its three solvers"), FullBody == 0 && SetTransform == 1 && Pole == 2);
	TestEqual(TEXT("The Full Body IK solver starts at the Pelvis"), Controller->GetStartBone(FullBody), FName(TEXT("Pelvis")));

	// a mesh that has none of the bones the rig's solvers and goals use
	TStrongObjectPtr<USkeleton> RootOnlySkeleton(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<USkeletalMesh> RootOnlyMesh(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
	{
		FReferenceSkeletonModifier Modifier(RootOnlyMesh->GetRefSkeleton(), RootOnlySkeleton.Get());
		Modifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
	}
	RootOnlyMesh->SetSkeleton(RootOnlySkeleton.Get());
	RootOnlySkeleton->MergeAllBonesToBoneTree(RootOnlyMesh.Get(), false);
	USkeletalMesh* IncompatibleMesh = RootOnlyMesh.Get();

	const FName NoBone = TEXT("NoSuchBone");
	const FName NoGoal = TEXT("NoSuchGoal");
	const FName NoChain = TEXT("NoSuchChain");
	const TCHAR* const NoSolver = TEXT("Solver does not exist at index 99");
	const TCHAR* const UnknownBone = TEXT("Bone does not exist: NoSuchBone");
	const TCHAR* const UnknownGoal = TEXT("Goal does not exist: NoSuchGoal");
	const TCHAR* const UnknownChain = TEXT("Chain does not exist: NoSuchChain");

	const TArray<FRefusedCall> Calls =
	{
		// solvers
		{ TEXT("AddSolver with an unknown type"), TEXT("AddSolver"), TEXT("Solver type was not found: /Script/IKRig.NoSuchSolver"),
			[Controller]() { return Controller->AddSolver(FString(TEXT("/Script/IKRig.NoSuchSolver"))) == INDEX_NONE; } },
		{ TEXT("AddSolver with a type that is not a solver"), TEXT("AddSolver"), TEXT("is not a solver type"),
			[Controller]() { return Controller->AddSolver(TBaseStructure<FVector>::Get()->GetPathName()) == INDEX_NONE; } },
		{ TEXT("RemoveSolver with no solver at the index"), TEXT("RemoveSolver"), NoSolver, [Controller]() { return !Controller->RemoveSolver(99); } },
		{ TEXT("MoveSolverInStack with no solver at the index"), TEXT("MoveSolverInStack"), NoSolver, [Controller]() { return !Controller->MoveSolverInStack(99, 0); } },
		{ TEXT("MoveSolverInStack to a position past the stack"), TEXT("MoveSolverInStack"), TEXT("99 is not a position in the stack of 3 solvers"),
			[Controller]() { return !Controller->MoveSolverInStack(0, 99); } },
		{ TEXT("SetSolverEnabled with no solver at the index"), TEXT("SetSolverEnabled"), NoSolver, [Controller]() { return !Controller->SetSolverEnabled(99, false); } },
		{ TEXT("GetSolverEnabled with no solver at the index"), TEXT("GetSolverEnabled"), NoSolver, [Controller]() { return !Controller->GetSolverEnabled(99); } },
		{ TEXT("SetStartBone with no solver at the index"), TEXT("SetStartBone"), NoSolver, [Controller]() { return !Controller->SetStartBone(TEXT("Spine"), 99); } },
		{ TEXT("SetStartBone with an unknown bone"), TEXT("SetStartBone"), UnknownBone, [Controller, FullBody, NoBone]() { return !Controller->SetStartBone(NoBone, FullBody); } },
		{ TEXT("SetStartBone on a solver that has no start bone"), TEXT("SetStartBone"), TEXT("The solver at index 1 (Set Transform) has no start bone"),
			[Controller, SetTransform]() { return !Controller->SetStartBone(TEXT("Spine"), SetTransform); } },
		{ TEXT("GetStartBone with no solver at the index"), TEXT("GetStartBone"), NoSolver, [Controller]() { return Controller->GetStartBone(99).IsNone(); } },
		{ TEXT("SetEndBone with no solver at the index"), TEXT("SetEndBone"), NoSolver, [Controller]() { return !Controller->SetEndBone(TEXT("Head"), 99); } },
		{ TEXT("SetEndBone with an unknown bone"), TEXT("SetEndBone"), UnknownBone, [Controller, Pole, NoBone]() { return !Controller->SetEndBone(NoBone, Pole); } },
		{ TEXT("SetEndBone on a solver that has no end bone"), TEXT("SetEndBone"), TEXT("The solver at index 0 (Full Body IK) has no end bone"),
			[Controller, FullBody]() { return !Controller->SetEndBone(TEXT("Head"), FullBody); } },
		{ TEXT("GetEndBone with no solver at the index"), TEXT("GetEndBone"), NoSolver, [Controller]() { return Controller->GetEndBone(99).IsNone(); } },
		{ TEXT("GetSolverController with no solver at the index"), TEXT("GetSolverController"), NoSolver, [Controller]() { return Controller->GetSolverController(99) == nullptr; } },

		// goals
		{ TEXT("AddNewGoal with the name of a goal that exists"), TEXT("AddNewGoal"), TEXT("A goal named LeftFootGoal already exists"),
			[Controller]() { return Controller->AddNewGoal(TEXT("LeftFootGoal"), TEXT("Head")).IsNone(); } },
		{ TEXT("AddNewGoal on an unknown bone"), TEXT("AddNewGoal"), UnknownBone, [Controller, NoBone]() { return Controller->AddNewGoal(TEXT("NewGoal"), NoBone).IsNone(); } },
		{ TEXT("RemoveGoal with an unknown goal"), TEXT("RemoveGoal"), UnknownGoal, [Controller, NoGoal]() { return !Controller->RemoveGoal(NoGoal); } },
		{ TEXT("RenameGoal with an unknown goal"), TEXT("RenameGoal"), UnknownGoal, [Controller, NoGoal]() { return Controller->RenameGoal(NoGoal, TEXT("Renamed")).IsNone(); } },
		{ TEXT("AddNewGoal with no name"), TEXT("AddNewGoal"), TEXT("A goal needs a name"), [Controller]() { return Controller->AddNewGoal(NAME_None, TEXT("Head")).IsNone(); } },
		{ TEXT("RenameGoal to no name"), TEXT("RenameGoal"), TEXT("A goal needs a name"), [Controller]() { return Controller->RenameGoal(TEXT("LeftFootGoal"), NAME_None).IsNone(); } },
		{ TEXT("SetGoalBone with an unknown goal"), TEXT("SetGoalBone"), UnknownGoal, [Controller, NoGoal]() { return !Controller->SetGoalBone(NoGoal, TEXT("Head")); } },
		{ TEXT("SetGoalBone with an unknown bone"), TEXT("SetGoalBone"), UnknownBone, [Controller, NoBone]() { return !Controller->SetGoalBone(TEXT("LeftFootGoal"), NoBone); } },
		{ TEXT("GetBoneForGoal with an unknown goal"), TEXT("GetBoneForGoal"), UnknownGoal, [Controller, NoGoal]() { return Controller->GetBoneForGoal(NoGoal).IsNone(); } },
		{ TEXT("ConnectGoalToSolver with an unknown goal"), TEXT("ConnectGoalToSolver"), UnknownGoal, [Controller, FullBody, NoGoal]() { return !Controller->ConnectGoalToSolver(NoGoal, FullBody); } },
		{ TEXT("ConnectGoalToSolver with no solver at the index"), TEXT("ConnectGoalToSolver"), NoSolver, [Controller]() { return !Controller->ConnectGoalToSolver(TEXT("RightFootGoal"), 99); } },
		{ TEXT("DisconnectGoalFromSolver with an unknown goal"), TEXT("DisconnectGoalFromSolver"), UnknownGoal, [Controller, FullBody, NoGoal]() { return !Controller->DisconnectGoalFromSolver(NoGoal, FullBody); } },
		{ TEXT("DisconnectGoalFromSolver with no solver at the index"), TEXT("DisconnectGoalFromSolver"), NoSolver, [Controller]() { return !Controller->DisconnectGoalFromSolver(TEXT("LeftFootGoal"), 99); } },
		{ TEXT("DisconnectGoalFromSolver with a goal that is not connected to the solver"), TEXT("DisconnectGoalFromSolver"), TEXT("Goal RightFootGoal is not connected to the solver at index 0"),
			[Controller, FullBody]() { return !Controller->DisconnectGoalFromSolver(TEXT("RightFootGoal"), FullBody); } },
		{ TEXT("IsGoalConnectedToSolver with no solver at the index"), TEXT("IsGoalConnectedToSolver"), NoSolver, [Controller]() { return !Controller->IsGoalConnectedToSolver(TEXT("LeftFootGoal"), 99); } },
		{ TEXT("DoesSolverHaveCustomGoalSettings with no solver at the index"), TEXT("DoesSolverHaveCustomGoalSettings"), NoSolver,
			[Controller]() { return !Controller->DoesSolverHaveCustomGoalSettings(TEXT("LeftFootGoal"), 99); } },

		// bones
		{ TEXT("SetBoneExcluded with an unknown bone"), TEXT("SetBoneExcluded"), UnknownBone, [Controller, NoBone]() { return !Controller->SetBoneExcluded(NoBone, true); } },
		{ TEXT("AddBoneSetting with an unknown bone"), TEXT("AddBoneSetting"), TEXT("Bone does not exist: NoSuchBone"), [Controller, FullBody, NoBone]() { return !Controller->AddBoneSetting(NoBone, FullBody); } },
		{ TEXT("AddBoneSetting on a bone that already has settings"), TEXT("AddBoneSetting"), TEXT("Solver already has settings on bone: Spine"),
			[Controller, FullBody]() { return !Controller->AddBoneSetting(TEXT("Spine"), FullBody); } },
		{ TEXT("AddBoneSetting on a solver that has no bone settings"), TEXT("AddBoneSetting"), TEXT("Solver does not support bone settings"),
			[Controller, SetTransform]() { return !Controller->AddBoneSetting(TEXT("Spine"), SetTransform); } },
		{ TEXT("RemoveBoneSetting with no solver at the index"), TEXT("RemoveBoneSetting"), NoSolver, [Controller]() { return !Controller->RemoveBoneSetting(TEXT("Spine"), 99); } },
		{ TEXT("RemoveBoneSetting with an unknown bone"), TEXT("RemoveBoneSetting"), UnknownBone, [Controller, FullBody, NoBone]() { return !Controller->RemoveBoneSetting(NoBone, FullBody); } },
		{ TEXT("RemoveBoneSetting on a bone that has no settings"), TEXT("RemoveBoneSetting"), TEXT("The solver at index 0 has no settings on bone Head"),
			[Controller, FullBody]() { return !Controller->RemoveBoneSetting(TEXT("Head"), FullBody); } },
		{ TEXT("RemoveBoneSetting on a solver that has no bone settings"), TEXT("RemoveBoneSetting"), TEXT("The solver at index 1 (Set Transform) has no bone settings"),
			[Controller, SetTransform]() { return !Controller->RemoveBoneSetting(TEXT("Spine"), SetTransform); } },
		{ TEXT("GetRefPoseTransformOfBone with an unknown bone"), TEXT("GetRefPoseTransformOfBone"), UnknownBone,
			[Controller, NoBone]() { return Controller->GetRefPoseTransformOfBone(NoBone).Equals(FTransform::Identity); } },

		// retarget chains
		{ TEXT("AddRetargetChain with an unknown start bone"), TEXT("AddRetargetChain"), UnknownBone, [Controller, NoBone]() { return Controller->AddRetargetChain(TEXT("NewChain"), NoBone, TEXT("Head"), NAME_None).IsNone(); } },
		{ TEXT("AddRetargetChain with an unknown end bone"), TEXT("AddRetargetChain"), UnknownBone, [Controller, NoBone]() { return Controller->AddRetargetChain(TEXT("NewChain"), TEXT("Spine"), NoBone, NAME_None).IsNone(); } },
		{ TEXT("AddRetargetChain with an unknown goal"), TEXT("AddRetargetChain"), UnknownGoal, [Controller, NoGoal]() { return Controller->AddRetargetChain(TEXT("NewChain"), TEXT("Spine"), TEXT("Head"), NoGoal).IsNone(); } },
		{ TEXT("RemoveRetargetChain with an unknown chain"), TEXT("RemoveRetargetChain"), UnknownChain, [Controller, NoChain]() { return !Controller->RemoveRetargetChain(NoChain); } },
		{ TEXT("RenameRetargetChain with an unknown chain"), TEXT("RenameRetargetChain"), UnknownChain, [Controller, NoChain]() { return Controller->RenameRetargetChain(NoChain, TEXT("Renamed")) == NoChain; } },
		{ TEXT("SetRetargetChainStartBone with an unknown chain"), TEXT("SetRetargetChainStartBone"), UnknownChain, [Controller, NoChain]() { return !Controller->SetRetargetChainStartBone(NoChain, TEXT("Spine")); } },
		{ TEXT("SetRetargetChainStartBone with an unknown bone"), TEXT("SetRetargetChainStartBone"), UnknownBone, [Controller, NoBone]() { return !Controller->SetRetargetChainStartBone(TEXT("Spine"), NoBone); } },
		{ TEXT("SetRetargetChainEndBone with an unknown chain"), TEXT("SetRetargetChainEndBone"), UnknownChain, [Controller, NoChain]() { return !Controller->SetRetargetChainEndBone(NoChain, TEXT("Head")); } },
		{ TEXT("SetRetargetChainEndBone with an unknown bone"), TEXT("SetRetargetChainEndBone"), UnknownBone, [Controller, NoBone]() { return !Controller->SetRetargetChainEndBone(TEXT("Spine"), NoBone); } },
		{ TEXT("SetRetargetChainGoal with an unknown chain"), TEXT("SetRetargetChainGoal"), UnknownChain, [Controller, NoChain]() { return !Controller->SetRetargetChainGoal(NoChain, TEXT("LeftFootGoal")); } },
		{ TEXT("SetRetargetChainGoal with an unknown goal"), TEXT("SetRetargetChainGoal"), UnknownGoal, [Controller, NoGoal]() { return !Controller->SetRetargetChainGoal(TEXT("Spine"), NoGoal); } },
		{ TEXT("GetRetargetChainGoal with an unknown chain"), TEXT("GetRetargetChainGoal"), UnknownChain, [Controller, NoChain]() { return Controller->GetRetargetChainGoal(NoChain).IsNone(); } },
		{ TEXT("GetRetargetChainStartBone with an unknown chain"), TEXT("GetRetargetChainStartBone"), UnknownChain, [Controller, NoChain]() { return Controller->GetRetargetChainStartBone(NoChain).IsNone(); } },
		{ TEXT("GetRetargetChainEndBone with an unknown chain"), TEXT("GetRetargetChainEndBone"), UnknownChain, [Controller, NoChain]() { return Controller->GetRetargetChainEndBone(NoChain).IsNone(); } },

		// skeletal mesh
		{ TEXT("SetSkeletalMesh with a mesh that is missing bones the rig needs"), TEXT("SetSkeletalMesh"), TEXT("is missing bones this IK Rig needs"),
			[Controller, IncompatibleMesh]() { return !Controller->SetSkeletalMesh(IncompatibleMesh); } },
	};
	TestRefusals(*this, *IKRig, [IKRig]() { return DescribeRig(*IKRig); }, Calls);

	// the auto setup functions on an IK Rig that has no skeletal mesh
	UPackage* BarePackage = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigInvalidInputBare_%s"), *FGuid::NewGuid().ToString()));
	TStrongObjectPtr<UIKRigDefinition> BareRig(NewObject<UIKRigDefinition>(BarePackage, TEXT("IK_Bare"), RF_Public | RF_Transactional));
	UIKRigController* BareController = UIKRigController::GetController(BareRig.Get());
	const UIKRigDefinition* BareIKRig = BareRig.Get();
	if (!TestNotNull(TEXT("Controller of the IK Rig with no mesh"), BareController) || !BareController || !BareIKRig)
	{
		return false;
	}
	const TArray<FRefusedCall> AutoCalls =
	{
		{ TEXT("ApplyAutoGeneratedRetargetDefinition with no skeletal mesh"), TEXT("ApplyAutoGeneratedRetargetDefinition"), TEXT("The IK Rig has no skeletal mesh"),
			[BareController]() { return !BareController->ApplyAutoGeneratedRetargetDefinition(); } },
		{ TEXT("ApplyAutoFBIK with no skeletal mesh"), TEXT("ApplyAutoFBIK"), TEXT("The IK Rig has no skeletal mesh"), [BareController]() { return !BareController->ApplyAutoFBIK(); } },
	};
	TestRefusals(*this, *BareIKRig, [BareIKRig]() { return DescribeRig(*BareIKRig); }, AutoCalls);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigControllerValidInputSucceedsTest, "Animation.IKRig.Scripting.Controller.ValidInputStillSucceeds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigControllerValidInputSucceedsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::InvalidInput;
	ExpectRefusalWarnings(*this);
	ExpectControllerWarnings(*this);
	ExpectInvalidInputWarnings(*this);

	FInvalidInputRig Rig;
	UIKRigController* Controller = Rig.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller) || !Controller)
	{
		return false;
	}
	const int32 FullBody = Rig.FullBodyIndex;
	const int32 Pole = Rig.PoleIndex;

	// every call below is made the way a script makes it, and none of them raises
	FString Raised;
	auto Call = [&Raised](TFunction<void()>&& InCall)
	{
		Raised += CaptureScriptErrors(MoveTemp(InCall));
	};

	// solvers
	int32 LimbIndex = INDEX_NONE;
	Call([&]() { LimbIndex = Controller->AddSolver(FIKRigLimbSolver::StaticStruct()->GetPathName()); });
	TestEqual(TEXT("AddSolver adds a known type at the bottom of the stack"), LimbIndex, 3);
	bool bResult = false;
	Call([&]() { bResult = Controller->MoveSolverInStack(LimbIndex, 0); });
	TestTrue(TEXT("MoveSolverInStack moves a solver"), bResult);
	TestEqual(TEXT("The moved solver is first"), Controller->GetSolverType(0), FIKRigLimbSolver::StaticStruct()->GetPathName());
	Call([&]() { bResult = Controller->RemoveSolver(0); });
	TestTrue(TEXT("RemoveSolver removes a solver"), bResult);
	TestEqual(TEXT("The rig is back to three solvers"), Controller->GetNumSolvers(), 3);
	Call([&]() { bResult = Controller->SetSolverEnabled(FullBody, false); });
	TestTrue(TEXT("SetSolverEnabled disables a solver"), bResult);
	Call([&]() { bResult = Controller->GetSolverEnabled(FullBody); });
	TestFalse(TEXT("GetSolverEnabled reads it back"), bResult);
	Controller->SetSolverEnabled(FullBody, true);
	Call([&]() { bResult = Controller->SetStartBone(TEXT("Spine"), FullBody); });
	TestTrue(TEXT("SetStartBone sets the start bone of a solver that has one"), bResult);
	FName Name;
	Call([&]() { Name = Controller->GetStartBone(FullBody); });
	TestEqual(TEXT("GetStartBone reads it back"), Name, FName(TEXT("Spine")));
	Call([&]() { bResult = Controller->SetEndBone(TEXT("LeftFoot"), Pole); });
	TestTrue(TEXT("SetEndBone sets the end bone of a solver that has one"), bResult);
	Call([&]() { Name = Controller->GetEndBone(Pole); });
	TestEqual(TEXT("GetEndBone reads it back"), Name, FName(TEXT("LeftFoot")));
	UIKRigSolverControllerBase* SolverController = nullptr;
	Call([&]() { SolverController = Controller->GetSolverController(FullBody); });
	TestNotNull(TEXT("GetSolverController returns the solver's controller"), SolverController);

	// goals
	Call([&]() { Name = Controller->AddNewGoal(TEXT("HeadGoal"), TEXT("Head")); });
	TestEqual(TEXT("AddNewGoal adds a goal"), Name, FName(TEXT("HeadGoal")));
	Call([&]() { Name = Controller->RenameGoal(TEXT("HeadGoal"), TEXT("TopGoal")); });
	TestEqual(TEXT("RenameGoal renames it"), Name, FName(TEXT("TopGoal")));
	Call([&]() { bResult = Controller->SetGoalBone(TEXT("TopGoal"), TEXT("Spine")); });
	TestTrue(TEXT("SetGoalBone moves it to another bone"), bResult);
	Call([&]() { Name = Controller->GetBoneForGoal(TEXT("TopGoal")); });
	TestEqual(TEXT("GetBoneForGoal reads it back"), Name, FName(TEXT("Spine")));
	Call([&]() { bResult = Controller->ConnectGoalToSolver(TEXT("TopGoal"), FullBody); });
	TestTrue(TEXT("ConnectGoalToSolver connects it"), bResult);
	Call([&]() { bResult = Controller->IsGoalConnectedToSolver(TEXT("TopGoal"), FullBody); });
	TestTrue(TEXT("IsGoalConnectedToSolver says it is connected"), bResult);
	Call([&]() { bResult = Controller->DoesSolverHaveCustomGoalSettings(TEXT("TopGoal"), FullBody); });
	TestTrue(TEXT("DoesSolverHaveCustomGoalSettings says Full Body IK has settings for it"), bResult);
	Call([&]() { bResult = Controller->DisconnectGoalFromSolver(TEXT("TopGoal"), FullBody); });
	TestTrue(TEXT("DisconnectGoalFromSolver disconnects it"), bResult);
	TestFalse(TEXT("The goal is no longer connected"), Controller->IsGoalConnectedToSolver(TEXT("TopGoal"), FullBody));
	Call([&]() { bResult = Controller->RemoveGoal(TEXT("TopGoal")); });
	TestTrue(TEXT("RemoveGoal removes it"), bResult);
	TestNull(TEXT("The goal is gone"), Controller->GetGoal(TEXT("TopGoal")));
	// asking about a goal that is not there, and about a bone without a goal, is a question with an answer
	Call([&]() { bResult = Controller->IsGoalConnectedToSolver(TEXT("TopGoal"), FullBody); });
	TestFalse(TEXT("IsGoalConnectedToSolver says a missing goal is not connected"), bResult);
	// a goal may be named Name: the Set Transform solver connects and disconnects it like any other
	const int32 SetTransform = Rig.SetTransformIndex;
	Call([&]() { Name = Controller->AddNewGoal(TEXT("Name"), TEXT("Head")); });
	TestEqual(TEXT("AddNewGoal adds a goal named Name"), Name, FName(TEXT("Name")));
	Call([&]() { bResult = Controller->ConnectGoalToSolver(TEXT("Name"), SetTransform); });
	TestTrue(TEXT("ConnectGoalToSolver connects the goal named Name to Set Transform"), bResult);
	TestTrue(TEXT("Set Transform reports the goal named Name as connected"), Controller->IsGoalConnectedToSolver(TEXT("Name"), SetTransform));
	Call([&]() { bResult = Controller->DisconnectGoalFromSolver(TEXT("Name"), SetTransform); });
	TestTrue(TEXT("DisconnectGoalFromSolver disconnects the goal named Name from Set Transform"), bResult);
	TestFalse(TEXT("The goal named Name is no longer connected"), Controller->IsGoalConnectedToSolver(TEXT("Name"), SetTransform));
	Controller->RemoveGoal(TEXT("Name"));
	Call([&]() { Name = Controller->GetGoalNameForBone(TEXT("Head")); });
	TestTrue(TEXT("GetGoalNameForBone says a bone has no goal"), Name.IsNone());

	// bones
	Call([&]() { bResult = Controller->SetBoneExcluded(TEXT("Head"), true); });
	TestTrue(TEXT("SetBoneExcluded excludes a bone"), bResult);
	TestTrue(TEXT("The bone is excluded"), Controller->GetBoneExcluded(TEXT("Head")));
	Call([&]() { bResult = Controller->SetBoneExcluded(TEXT("Head"), false); });
	TestTrue(TEXT("SetBoneExcluded includes it again"), bResult);
	Call([&]() { bResult = Controller->AddBoneSetting(TEXT("Head"), FullBody); });
	TestTrue(TEXT("AddBoneSetting adds settings to a bone"), bResult);
	Call([&]() { bResult = Controller->RemoveBoneSetting(TEXT("Head"), FullBody); });
	TestTrue(TEXT("RemoveBoneSetting removes them"), bResult);
	TestFalse(TEXT("The bone has no settings left"), Controller->DoesBoneHaveSettings(TEXT("Head")));
	FTransform RefPose = FTransform::Identity;
	Call([&]() { RefPose = Controller->GetRefPoseTransformOfBone(TEXT("Pelvis")); });
	TestTrue(TEXT("GetRefPoseTransformOfBone returns the bone's global reference pose"), RefPose.GetLocation().Equals(FVector(0.0, 0.0, 100.0)));

	// retarget chains
	Call([&]() { Name = Controller->AddRetargetChain(TEXT("LeftLeg"), TEXT("LeftThigh"), TEXT("LeftFoot"), TEXT("LeftFootGoal")); });
	TestEqual(TEXT("AddRetargetChain adds a chain with a goal"), Name, FName(TEXT("LeftLeg")));
	Call([&]() { Name = Controller->AddRetargetChain(TEXT("Neck"), TEXT("Head"), NAME_None, NAME_None); });
	TestEqual(TEXT("AddRetargetChain adds a chain with only a start bone"), Name, FName(TEXT("Neck")));
	Call([&]() { Name = Controller->AddRetargetChain(TEXT("Empty"), NAME_None, NAME_None, NAME_None); });
	TestEqual(TEXT("AddRetargetChain adds a chain with no bones, to set later"), Name, FName(TEXT("Empty")));
	TestTrue(TEXT("The empty chain has no start bone"), Controller->GetRetargetChainStartBone(TEXT("Empty")).IsNone());
	Call([&]() { bResult = Controller->RemoveRetargetChain(TEXT("Empty")); });
	TestTrue(TEXT("RemoveRetargetChain removes the empty chain"), bResult);
	Call([&]() { Name = Controller->RenameRetargetChain(TEXT("Neck"), TEXT("Top")); });
	TestEqual(TEXT("RenameRetargetChain renames it"), Name, FName(TEXT("Top")));
	Call([&]() { bResult = Controller->SetRetargetChainStartBone(TEXT("Top"), TEXT("Spine")); });
	TestTrue(TEXT("SetRetargetChainStartBone sets it"), bResult);
	Call([&]() { bResult = Controller->SetRetargetChainEndBone(TEXT("Top"), TEXT("Head")); });
	TestTrue(TEXT("SetRetargetChainEndBone sets it"), bResult);
	Call([&]() { bResult = Controller->SetRetargetChainGoal(TEXT("Top"), TEXT("RightFootGoal")); });
	TestTrue(TEXT("SetRetargetChainGoal sets it"), bResult);
	Call([&]() { Name = Controller->GetRetargetChainGoal(TEXT("Top")); });
	TestEqual(TEXT("GetRetargetChainGoal reads it back"), Name, FName(TEXT("RightFootGoal")));
	Call([&]() { bResult = Controller->SetRetargetChainGoal(TEXT("Top"), NAME_None); });
	TestTrue(TEXT("SetRetargetChainGoal with None clears it"), bResult);
	TestTrue(TEXT("The chain has no goal"), Controller->GetRetargetChainGoal(TEXT("Top")).IsNone());
	Call([&]() { Name = Controller->GetRetargetChainStartBone(TEXT("Top")); });
	TestEqual(TEXT("GetRetargetChainStartBone reads it back"), Name, FName(TEXT("Spine")));
	Call([&]() { Name = Controller->GetRetargetChainEndBone(TEXT("Top")); });
	TestEqual(TEXT("GetRetargetChainEndBone reads it back"), Name, FName(TEXT("Head")));
	Call([&]() { bResult = Controller->RemoveRetargetChain(TEXT("Top")); });
	TestTrue(TEXT("RemoveRetargetChain removes it"), bResult);

	// skeletal mesh
	Call([&]() { bResult = Controller->SetSkeletalMesh(Rig.Character.Mesh.Get()); });
	TestTrue(TEXT("SetSkeletalMesh takes a mesh that has the bones the rig needs"), bResult);

	TestRaisedNothing(*this, TEXT("Calls with good input raise nothing"), Raised);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
