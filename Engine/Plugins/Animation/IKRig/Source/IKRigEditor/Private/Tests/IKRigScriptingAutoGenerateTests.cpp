// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "RetargetEditor/IKRetargetBatchOperation.h"
#include "RetargetEditor/IKRetargeterController.h"
#include "RetargetEditor/SRetargetAnimAssetsWindow.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargetOps.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/PinBoneOp.h"
#include "Retargeter/RetargetOps/RootMotionGeneratorOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Rig/Solvers/IKRigFullBodyIK.h"
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigAutoCharacterizer.h"
#include "RigEditor/IKRigController.h"

#include "IKRigScriptingTestUtils.h"

// These tests cover the scripted form of the Retarget Animations window's Auto Generate Retargeter
// (UIKRetargetBatchOperation::AutoGenerateRetargetAssets), which sets up IK Rigs and an IK Retargeter the caller made. The meshes are built in
// memory from the bones of a characterization template, and the assets are made in memory; nothing is written to disk.

// the function is marked UE_EXPERIMENTAL, and these tests call it on purpose
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

namespace UE::IKRigEditor::Tests::AutoGenerate
{
	const FName TemplateName(TEXT("UE4 Mannequin"));

	// Raised errors and the warnings logged next to them, registered as expected so the tests also pass where log warnings are errors.
	inline void ExpectAutoGenerateWarnings(FAutomationTestBase& Test)
	{
		ExpectRefusalWarnings(Test);
		static const TCHAR* const Warnings[] = { TEXT("AutoGenerateRetargetAssets: "), TEXT("Could not auto-generate retarget assets") };
		for (const TCHAR* Warning : Warnings)
		{
			Test.AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
		}
	}

	// A skeletal mesh built from a list of bones and their parent indices, each bone 10 cm above its parent.
	struct FMesh
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;

		FMesh(const TArray<FName>& BoneNames, const TArray<int32>& ParentIndices)
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			Mesh.Reset(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Skeleton.Get());
				for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
				{
					const FTransform Offset = BoneIndex == 0 ? FTransform::Identity : FTransform(FVector(0.0, 0.0, 10.0));
					Modifier.Add(FMeshBoneInfo(BoneNames[BoneIndex], BoneNames[BoneIndex].ToString(), ParentIndices[BoneIndex]), Offset);
				}
			}
			Mesh->SetSkeleton(Skeleton.Get());
			Skeleton->MergeAllBonesToBoneTree(Mesh.Get(), false);
		}
	};

	// a mesh whose skeleton is a template's, so it matches the template fully (but for a bone given a new name); null if the template is missing
	inline TUniquePtr<FMesh> MakeTemplateMesh(const TMap<FName, FName>& BonesToRename, const FName InTemplateName = TemplateName, const TCHAR* Prefix = TEXT(""));

	inline TUniquePtr<FMesh> MakeTemplateMesh(const FName BoneToRename = NAME_None, const FName NewBoneName = NAME_None, const FName InTemplateName = TemplateName, const TCHAR* Prefix = TEXT(""))
	{
		TMap<FName, FName> BonesToRename;
		if (BoneToRename != NAME_None)
		{
			BonesToRename.Add(BoneToRename, NewBoneName);
		}
		return MakeTemplateMesh(BonesToRename, InTemplateName, Prefix);
	}

	inline TUniquePtr<FMesh> MakeTemplateMesh(const TMap<FName, FName>& BonesToRename, const FName InTemplateName, const TCHAR* Prefix)
	{
		const FAutoCharacterizer Characterizer;
		const FTemplateHierarchy* Template = Characterizer.GetKnownTemplateHierarchy(InTemplateName);
		if (!Template)
		{
			return nullptr;
		}
		TArray<FName> Bones = Template->Hierarchy.GetBoneNames(ECleanOrFullName::Clean);
		TArray<int32> Parents;
		for (const FName& Bone : Bones)
		{
			Parents.Add(Template->Hierarchy.GetParentIndex(Bone, ECleanOrFullName::Clean));
		}
		for (const TPair<FName, FName>& Rename : BonesToRename)
		{
			const int32 RenamedIndex = Bones.IndexOfByKey(Rename.Key);
			if (RenamedIndex != INDEX_NONE)
			{
				Bones[RenamedIndex] = Rename.Value;
			}
		}
		// the template hierarchy leaves out the UE4 Mannequin's IK bones, which its retargeter pins; a real mannequin has them
		if (InTemplateName == TemplateName)
		{
			const int32 Root = Bones.IndexOfByKey(FName(TEXT("root")));
			const TPair<const TCHAR*, const TCHAR*> IKBones[] =
			{
				{ TEXT("ik_foot_root"), TEXT("root") }, { TEXT("ik_foot_l"), TEXT("ik_foot_root") }, { TEXT("ik_foot_r"), TEXT("ik_foot_root") },
				{ TEXT("ik_hand_root"), TEXT("root") }, { TEXT("ik_hand_gun"), TEXT("ik_hand_root") }, { TEXT("ik_hand_l"), TEXT("ik_hand_gun") },
				{ TEXT("ik_hand_r"), TEXT("ik_hand_gun") },
			};
			if (Root != INDEX_NONE)
			{
				for (const TPair<const TCHAR*, const TCHAR*>& IKBone : IKBones)
				{
					Parents.Add(Bones.IndexOfByKey(FName(IKBone.Value)));
					Bones.Add(FName(IKBone.Key));
				}
			}
		}
		for (FName& Bone : Bones)
		{
			Bone = FName(FString(Prefix) + Bone.ToString());
		}
		return MakeUnique<FMesh>(Bones, Parents);
	}

	// new, empty assets for the function to set up, as a script makes them (in memory here)
	struct FNewAssets
	{
		TStrongObjectPtr<UIKRigDefinition> SourceIKRig;
		TStrongObjectPtr<UIKRigDefinition> TargetIKRig;
		TStrongObjectPtr<UIKRetargeter> Retargeter;

		FNewAssets()
		{
			SourceIKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			TargetIKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			Retargeter.Reset(NewObject<UIKRetargeter>(GetTransientPackage(), NAME_None, RF_Transient));
		}
	};

	// what an IK Rig holds that the function sets, so a test can tell whether it changed
	inline FString DescribeIKRig(const UIKRigDefinition* IKRig)
	{
		const UIKRigController* Controller = UIKRigController::GetController(IKRig);
		TArray<FString> Chains;
		for (const FBoneChain& Chain : Controller->GetRetargetChains())
		{
			Chains.Add(FString::Printf(TEXT("%s %s-%s goal %s"), *Chain.ChainName.ToString(), *Chain.StartBone.BoneName.ToString(), *Chain.EndBone.BoneName.ToString(), *Chain.IKGoalName.ToString()));
		}
		TArray<FString> Goals;
		for (const UIKRigEffectorGoal* Goal : Controller->GetAllGoals())
		{
			if (Goal)
			{
				TArray<FString> Solvers;
				for (int32 SolverIndex = 0; SolverIndex < Controller->GetNumSolvers(); ++SolverIndex)
				{
					if (Controller->IsGoalConnectedToSolver(Goal->GoalName, SolverIndex))
					{
						Solvers.Add(FString::FromInt(SolverIndex));
					}
				}
				Goals.Add(FString::Printf(TEXT("%s on %s (solvers %s)"), *Goal->GoalName.ToString(), *Goal->BoneName.ToString(), *FString::Join(Solvers, TEXT(","))));
			}
		}
		TArray<FString> SolverStarts;
		for (int32 SolverIndex = 0; SolverIndex < Controller->GetNumSolvers(); ++SolverIndex)
		{
			SolverStarts.Add(FString::Printf(TEXT("%s (%s)"), *Controller->GetStartBone(SolverIndex).ToString(), Controller->GetSolverEnabled(SolverIndex) ? TEXT("on") : TEXT("off")));
		}
		return FString::Printf(TEXT("mesh %s, retarget root %s, root motion bone %s, chains [%s], solvers starting at [%s], goals [%s]"),
			Controller->GetSkeletalMesh() ? *Controller->GetSkeletalMesh()->GetName() : TEXT("none"), *Controller->GetRetargetRoot().ToString(),
			*Controller->GetRootMotionBone().ToString(), *FString::Join(Chains, TEXT("; ")), *FString::Join(SolverStarts, TEXT(", ")), *FString::Join(Goals, TEXT("; ")));
	}

	// what a retargeter holds that the function sets: its IK Rigs, each op's name, whether it is enabled and its chain pairs, the root motion
	// settings and the pinned bones
	inline FString DescribeRetargeter(const UIKRetargeter* Retargeter, const bool bWithIKRigs = true)
	{
		const UIKRetargeterController* Controller = UIKRetargeterController::GetController(Retargeter);
		TArray<FString> Parts;
		if (bWithIKRigs)
		{
			const FRetargetProfile* CurrentProfile = Retargeter->GetCurrentProfile();
			Parts.Add(FString::Printf(TEXT("current profile %s, override sets [%s]"), CurrentProfile ? TEXT("set") : TEXT("none"),
				*FString::JoinBy(Controller->GetOverrideSetNames(), TEXT(", "), [](const FName& Name) { return Name.ToString(); })));
			const UIKRigDefinition* Source = Controller->GetIKRig(ERetargetSourceOrTarget::Source);
			const UIKRigDefinition* Target = Controller->GetIKRig(ERetargetSourceOrTarget::Target);
			Parts.Add(FString::Printf(TEXT("IK Rigs %s -> %s"), Source ? *Source->GetName() : TEXT("none"), Target ? *Target->GetName() : TEXT("none")));
		}
		for (int32 OpIndex = 0; OpIndex < Controller->GetNumRetargetOps(); ++OpIndex)
		{
			FIKRetargetOpBase* Op = Controller->GetRetargetOpByIndex(OpIndex);
			if (!Op)
			{
				Parts.Add(TEXT("(op of an unknown type)"));
				continue;
			}
			Parts.Add(FString::Printf(TEXT("%s (%s)"), *Op->GetName().ToString(), Op->IsEnabled() ? TEXT("on") : TEXT("off")));
			if (FRetargetChainMapping* ChainMapping = Op->GetChainMapping())
			{
				for (const FRetargetChainPair& Pair : ChainMapping->GetChainPairs())
				{
					Parts.Add(FString::Printf(TEXT("  %s <- %s"), *Pair.TargetChainName.ToString(), *Pair.SourceChainName.ToString()));
				}
			}
		}
		if (const FIKRetargetRootMotionOp* RootMotionOp = Controller->GetFirstRetargetOpOfType<FIKRetargetRootMotionOp>())
		{
			Parts.Add(FString::Printf(TEXT("root motion source %d, height %d, rotate with pelvis %d, keep offset from pelvis %d"),
				static_cast<int32>(RootMotionOp->Settings.RootMotionSource), static_cast<int32>(RootMotionOp->Settings.RootHeightSource),
				RootMotionOp->Settings.bRotateWithPelvis ? 1 : 0, RootMotionOp->Settings.bMaintainOffsetFromPelvis ? 1 : 0));
		}
		{
			// the target retarget pose's root translation and rotation offsets, sorted by bone, to a tenth of a unit
			const FName PoseName = Controller->GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Target);
			const FVector RootOffset = Controller->GetRetargetPoseRootOffset(PoseName, ERetargetSourceOrTarget::Target);
			Parts.Add(FString::Printf(TEXT("pose root %.1f %.1f %.1f"), RootOffset.X, RootOffset.Y, RootOffset.Z));
			TMap<FName, FQuat> Offsets = Controller->GetRetargetPoseBoneRotationOffsets(PoseName, ERetargetSourceOrTarget::Target);
			Offsets.KeySort(FNameLexicalLess());
			for (const TPair<FName, FQuat>& Offset : Offsets)
			{
				const FRotator Rotation = Offset.Value.Rotator();
				Parts.Add(FString::Printf(TEXT("pose %s %.1f %.1f %.1f"), *Offset.Key.ToString(), Rotation.Pitch, Rotation.Yaw, Rotation.Roll));
			}
		}
		if (const FIKRetargetPinBoneOp* PinBoneOp = Controller->GetFirstRetargetOpOfType<FIKRetargetPinBoneOp>())
		{
			Parts.Add(FString::Printf(TEXT("pin modes %d %d"), static_cast<int32>(PinBoneOp->Settings.TranslationMode), static_cast<int32>(PinBoneOp->Settings.RotationMode)));
			for (const FPinBoneData& Pin : PinBoneOp->Settings.BonesToPin)
			{
				Parts.Add(FString::Printf(TEXT("pin %s to %s"), *Pin.BoneToCopyTo.BoneName.ToString(), *Pin.BoneToCopyFrom.BoneName.ToString()));
			}
		}
		return FString::Join(Parts, TEXT("\n"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetAutoGenerateTest, "Animation.IKRig.Scripting.AutoGenerate.SetsUpTheAssetsLikeTheWindow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetAutoGenerateTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::AutoGenerate;
	ExpectAutoGenerateWarnings(*this);

	TUniquePtr<FMesh> Source = MakeTemplateMesh();
	TUniquePtr<FMesh> Target = MakeTemplateMesh();
	if (!TestTrue(TEXT("The UE4 Mannequin template exists"), Source.IsValid() && Target.IsValid()))
	{
		return false;
	}

	FNewAssets Assets;
	FIKRetargetAutoGeneratedAssets Generated;
	const FString Raised = CaptureScriptErrors([&]()
	{
		Generated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Target->Mesh.Get(), Assets.SourceIKRig.Get(), Assets.TargetIKRig.Get(), Assets.Retargeter.Get());
	});
	TestRaisedNothing(*this, TEXT("Setting up assets for two meshes the template fits raises nothing"), Raised);
	TestTrue(TEXT("The set-up assets are the ones passed in"),
		Generated.SourceIKRig == Assets.SourceIKRig.Get() && Generated.TargetIKRig == Assets.TargetIKRig.Get() && Generated.Retargeter == Assets.Retargeter.Get());
	TestEqual(TEXT("The source template is reported"), Generated.SourceTemplateName, TemplateName);
	TestEqual(TEXT("The target template is reported"), Generated.TargetTemplateName, TemplateName);

	const UIKRetargeterController* Controller = UIKRetargeterController::GetController(Assets.Retargeter.Get());
	TestTrue(TEXT("The source IK Rig has retarget chains"), !UIKRigController::GetController(Assets.SourceIKRig.Get())->GetRetargetChains().IsEmpty());
	TestTrue(TEXT("The retargeter uses the source IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Source) == Assets.SourceIKRig.Get());
	TestTrue(TEXT("The retargeter uses the target IK Rig"), Controller->GetIKRig(ERetargetSourceOrTarget::Target) == Assets.TargetIKRig.Get());
	TestTrue(TEXT("The retargeter would retarget between the meshes"), Controller->ValidateRetargeter(Source->Mesh.Get(), Target->Mesh.Get()).bIsReady);
	const FIKRetargetRunIKRigOp* RunIKOp = Controller->GetFirstRetargetOpOfType<FIKRetargetRunIKRigOp>();
	TestTrue(TEXT("The IK pass is disabled"), RunIKOp && !RunIKOp->IsEnabled());
	TestTrue(TEXT("A Pin Bone op is added"), Controller->GetFirstRetargetOpOfType<FIKRetargetPinBoneOp>() != nullptr);

	// the same setup the window's Auto Generate Retargeter makes for the same meshes, so the two cannot drift apart
	{
		FProceduralRetargetAssets Window;
		Window.AutoGenerateIKRigAsset(Source->Mesh.Get(), ERetargetSourceOrTarget::Source);
		Window.AutoGenerateIKRigAsset(Target->Mesh.Get(), ERetargetSourceOrTarget::Target);
		Window.AutoGenerateIKRetargetAsset();
		ON_SCOPE_EXIT
		{
			// the window makes its assets standalone; these are only for the comparison
			for (UObject* WindowAsset : TArray<UObject*>{ Window.SourceIKRig, Window.TargetIKRig, Window.Retargeter })
			{
				if (WindowAsset)
				{
					WindowAsset->ClearFlags(RF_Standalone);
				}
			}
		};
		TestEqual(TEXT("The source IK Rig is set up as the window sets it up"), DescribeIKRig(Assets.SourceIKRig.Get()), DescribeIKRig(Window.SourceIKRig));
		TestEqual(TEXT("The target IK Rig is set up as the window sets it up"), DescribeIKRig(Assets.TargetIKRig.Get()), DescribeIKRig(Window.TargetIKRig));
		TestEqual(TEXT("The retargeter has the window's ops, chain mapping, root motion and pinned bones"),
			DescribeRetargeter(Assets.Retargeter.Get(), /*bWithIKRigs*/ false), DescribeRetargeter(Window.Retargeter, /*bWithIKRigs*/ false));
	}

	// a retargeter in a package, as AssetTools.create_asset makes one: set up in place, in a package marked as modified, ready to save
	{
		UPackage* Package = CreatePackage(TEXT("/Temp/IKRigAutoGenerateTest/RTG_InPackage"));
		TStrongObjectPtr<UIKRetargeter> PackagedRetargeter(NewObject<UIKRetargeter>(Package, TEXT("RTG_InPackage"), RF_Public | RF_Transactional));
		ON_SCOPE_EXIT
		{
			PackagedRetargeter->ClearFlags(RF_Public);
			PackagedRetargeter->MarkAsGarbage();
			Package->SetDirtyFlag(false);
		};
		Package->SetDirtyFlag(false);
		FNewAssets Rigs;
		FIKRetargetAutoGeneratedAssets InPackage;
		const FString PackageRaised = CaptureScriptErrors([&]()
		{
			InPackage = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Target->Mesh.Get(), Rigs.SourceIKRig.Get(), Rigs.TargetIKRig.Get(), PackagedRetargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up a retargeter in a package raises nothing"), PackageRaised);
		TestTrue(TEXT("The retargeter stays in its package"), PackagedRetargeter->GetPackage() == Package && InPackage.Retargeter == PackagedRetargeter.Get());
		TestTrue(TEXT("The retargeter's package is marked as modified"), Package->IsDirty());
	}

	// a target skeleton the template fits but for its pelvis: the assets are set up, and warnings say the full body IK could not be set up fully
	// and name the ops that cannot run (Pelvis Motion moves no hips)
	{
		TUniquePtr<FMesh> NoPelvis = MakeTemplateMesh(TEXT("pelvis"), TEXT("hips"));
		AddExpectedMessagePlain(TEXT("IK Rig, for ") + NoPelvis->Mesh->GetName() + TEXT(", could not be set up fully, because its skeleton has no pelvis bone"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("cannot run with the meshes, so they have no effect: Pelvis Motion"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("and ") + NoPelvis->Mesh->GetName() + TEXT(" left part of it without effect"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FNewAssets NoPelvisAssets;
		FIKRetargetAutoGeneratedAssets NoPelvisGenerated;
		const FString NoPelvisRaised = CaptureScriptErrors([&]()
		{
			NoPelvisGenerated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), NoPelvis->Mesh.Get(), NoPelvisAssets.SourceIKRig.Get(), NoPelvisAssets.TargetIKRig.Get(), NoPelvisAssets.Retargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up for a skeleton with no pelvis bone raises nothing"), NoPelvisRaised);
		TestNotNull(TEXT("A retargeter is set up for a skeleton with no pelvis bone"), NoPelvisGenerated.Retargeter.Get());
	}

	// a retargeter that came with an op whose type no longer exists (an empty op entry here): its ops are cleared before the IK Rigs are set
	{
		FNewAssets WithUnknownOp;
		FArrayProperty* OpsProperty = FindFProperty<FArrayProperty>(UIKRetargeter::StaticClass(), TEXT("RetargetOps"));
		if (TestNotNull(TEXT("The retargeter stores its ops"), OpsProperty) && OpsProperty)
		{
			OpsProperty->ContainerPtrToValuePtr<TArray<FInstancedStruct>>(WithUnknownOp.Retargeter.Get())->AddDefaulted();
			FIKRetargetAutoGeneratedAssets UnknownOpGenerated;
			const FString UnknownOpRaised = CaptureScriptErrors([&]()
			{
				UnknownOpGenerated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Target->Mesh.Get(), WithUnknownOp.SourceIKRig.Get(), WithUnknownOp.TargetIKRig.Get(), WithUnknownOp.Retargeter.Get());
			});
			TestRaisedNothing(*this, TEXT("Setting up a retargeter that came with an op of an unknown type raises nothing"), UnknownOpRaised);
			TestTrue(TEXT("A retargeter that came with an op of an unknown type is set up with the default ops only"),
				UnknownOpGenerated.Retargeter && DescribeRetargeter(WithUnknownOp.Retargeter.Get(), false) == DescribeRetargeter(Assets.Retargeter.Get(), false));
		}
	}

	// a retargeter whose current source pose has an offset: the pose is reset, so the target is aligned as for a new retargeter
	{
		FNewAssets WithSourcePose;
		const UIKRetargeterController* PoseController = UIKRetargeterController::GetController(WithSourcePose.Retargeter.Get());
		PoseController->SetRotationOffsetForRetargetPoseBone(TEXT("spine_01"), FQuat(FRotator(0.0, 0.0, 30.0)), ERetargetSourceOrTarget::Source);
		const FString PoseRaised = CaptureScriptErrors([&]()
		{
			UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Target->Mesh.Get(), WithSourcePose.SourceIKRig.Get(), WithSourcePose.TargetIKRig.Get(), WithSourcePose.Retargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up a retargeter with an offset in its source pose raises nothing"), PoseRaised);
		TestTrue(TEXT("A retargeter with an offset in its source pose is set up as a new one is"),
			DescribeRetargeter(WithSourcePose.Retargeter.Get(), false) == DescribeRetargeter(Assets.Retargeter.Get(), false)
			&& PoseController->GetRetargetPoseBoneRotationOffsets(PoseController->GetCurrentRetargetPoseName(ERetargetSourceOrTarget::Source), ERetargetSourceOrTarget::Source).IsEmpty());
	}

	// a target skeleton with no foot_l, but with the ik_foot_l helper: the helper is not pinned to itself in place of the missing foot, and a
	// warning names the pinned bone the skeleton does not have
	{
		TUniquePtr<FMesh> NoLeftFoot = MakeTemplateMesh(TEXT("foot_l"), TEXT("left_foot_renamed"));
		AddExpectedMessagePlain(TEXT("and ") + NoLeftFoot->Mesh->GetName() + TEXT(" left part of it without effect"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FNewAssets NoLeftFootAssets;
		FIKRetargetAutoGeneratedAssets NoLeftFootGenerated;
		const FString NoLeftFootRaised = CaptureScriptErrors([&]()
		{
			NoLeftFootGenerated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), NoLeftFoot->Mesh.Get(), NoLeftFootAssets.SourceIKRig.Get(), NoLeftFootAssets.TargetIKRig.Get(), NoLeftFootAssets.Retargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up for a skeleton with no foot_l raises nothing"), NoLeftFootRaised);
		const FIKRetargetPinBoneOp* NoLeftFootPins = NoLeftFootGenerated.Retargeter ? UIKRetargeterController::GetController(NoLeftFootGenerated.Retargeter)->GetFirstRetargetOpOfType<FIKRetargetPinBoneOp>() : nullptr;
		if (TestNotNull(TEXT("A skeleton with no foot_l gets a Pin Bone op"), NoLeftFootPins) && NoLeftFootPins)
		{
			TestFalse(TEXT("No bone is pinned to itself (ik_foot_l does not stand in for the missing foot_l)"),
				NoLeftFootPins->Settings.BonesToPin.ContainsByPredicate([](const FPinBoneData& Pin) { return Pin.BoneToCopyFrom.BoneName == Pin.BoneToCopyTo.BoneName; }));
		}
	}

	// a target skeleton with no left leg at all: the characterizer leaves the chain out, and a warning names the limb the IK Rig lacks
	{
		const TMap<FName, FName> NoLeftLegBones = { { TEXT("thigh_l"), TEXT("gone_a") }, { TEXT("calf_l"), TEXT("gone_b") }, { TEXT("foot_l"), TEXT("gone_c") } };
		TUniquePtr<FMesh> NoLeftLeg = MakeTemplateMesh(NoLeftLegBones);
		AddExpectedMessagePlain(TEXT("The target mesh, ") + NoLeftLeg->Mesh->GetName() + TEXT(", lacks these limb chains of the UE4 Mannequin template, so its IK Rig has no retarget chain or IK goal for them: LeftLeg"),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessagePlain(TEXT("and ") + NoLeftLeg->Mesh->GetName() + TEXT(" left part of it without effect"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FNewAssets NoLeftLegAssets;
		const FString NoLeftLegRaised = CaptureScriptErrors([&]()
		{
			UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), NoLeftLeg->Mesh.Get(), NoLeftLegAssets.SourceIKRig.Get(), NoLeftLegAssets.TargetIKRig.Get(), NoLeftLegAssets.Retargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up for a skeleton with no left leg raises nothing"), NoLeftLegRaised);
	}

	// a target skeleton whose bone names share a prefix: the template's pinned bones are resolved to the skeleton's own names
	{
		TUniquePtr<FMesh> Prefixed = MakeTemplateMesh(NAME_None, NAME_None, TemplateName, TEXT("Char_"));
		FNewAssets PrefixedAssets;
		FIKRetargetAutoGeneratedAssets PrefixedGenerated;
		const FString PrefixedRaised = CaptureScriptErrors([&]()
		{
			PrefixedGenerated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Prefixed->Mesh.Get(), PrefixedAssets.SourceIKRig.Get(), PrefixedAssets.TargetIKRig.Get(), PrefixedAssets.Retargeter.Get());
		});
		TestRaisedNothing(*this, TEXT("Setting up for a prefixed skeleton raises nothing"), PrefixedRaised);
		const FIKRetargetPinBoneOp* PrefixedPins = PrefixedGenerated.Retargeter ? UIKRetargeterController::GetController(PrefixedGenerated.Retargeter)->GetFirstRetargetOpOfType<FIKRetargetPinBoneOp>() : nullptr;
		if (TestNotNull(TEXT("A prefixed skeleton gets a Pin Bone op"), PrefixedPins) && PrefixedPins)
		{
			TArray<FString> Expected;
			FAutoCharacterizeResults PrefixedResults;
			FAutoCharacterizer().GenerateRetargetDefinitionFromMesh(Prefixed->Mesh.Get(), PrefixedResults);
			for (const FBoneToPin& BoneToPin : PrefixedResults.AutoRetargetDefinition.BonesToPin.GetBonesToPin())
			{
				Expected.Add(FString::Printf(TEXT("Char_%s to Char_%s"), *BoneToPin.BoneToPin.ToString(), *BoneToPin.BoneToPinTo.ToString()));
			}
			TArray<FString> Pinned;
			for (const FPinBoneData& Pin : PrefixedPins->Settings.BonesToPin)
			{
				Pinned.Add(FString::Printf(TEXT("%s to %s"), *Pin.BoneToCopyTo.BoneName.ToString(), *Pin.BoneToCopyFrom.BoneName.ToString()));
			}
			TestTrue(TEXT("The template has bones to pin"), !Expected.IsEmpty());
			TestEqual(TEXT("A prefixed skeleton gets every bone the template pins, each paired as in the template, under the skeleton's own names"),
				FString::Join(Pinned, TEXT("; ")), FString::Join(Expected, TEXT("; ")));
		}
	}

	// meshes of two templates leave the target chains with no source chain of the same name unmapped, as in the window (exact names only)
	{
		TUniquePtr<FMesh> Other = MakeTemplateMesh(NAME_None, NAME_None, TEXT("Fortnite Humanoid"));
		if (TestTrue(TEXT("The Fortnite Humanoid template exists"), Other.IsValid()))
		{
			FNewAssets MixedAssets;
			FIKRetargetAutoGeneratedAssets Mixed;
			const FString MixedRaised = CaptureScriptErrors([&]()
			{
				Mixed = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Source->Mesh.Get(), Other->Mesh.Get(), MixedAssets.SourceIKRig.Get(), MixedAssets.TargetIKRig.Get(), MixedAssets.Retargeter.Get());
			});
			TestRaisedNothing(*this, TEXT("Setting up between two templates raises nothing"), MixedRaised);
			bool bAnyUnmapped = false;
			bool bAnyMappedToAnotherName = false;
			bool bAnySharedNameUnmapped = false;
			TSet<FName> SourceChainNames;
			for (const FBoneChain& Chain : UIKRigController::GetController(MixedAssets.SourceIKRig.Get())->GetRetargetChains())
			{
				SourceChainNames.Add(Chain.ChainName);
			}
			// the FK Chains op, which carries the motion over, is mapped by exact name (the other ops keep their own mapping, as in the window)
			FIKRetargetFKChainsOp* MixedFKChains = UIKRetargeterController::GetController(MixedAssets.Retargeter.Get())->GetFirstRetargetOpOfType<FIKRetargetFKChainsOp>();
			if (TestNotNull(TEXT("Between two templates there is an FK Chains op"), MixedFKChains) && MixedFKChains)
			{
				for (const FRetargetChainPair& Pair : MixedFKChains->Settings.ChainMapping.GetChainPairs())
				{
					bAnyUnmapped |= Pair.SourceChainName == NAME_None;
					bAnyMappedToAnotherName |= Pair.SourceChainName != NAME_None && Pair.SourceChainName != Pair.TargetChainName;
					bAnySharedNameUnmapped |= Pair.SourceChainName == NAME_None && SourceChainNames.Contains(Pair.TargetChainName);
				}
			}
			TestFalse(TEXT("Between two templates every target chain with a source chain of the same name is mapped to it"), bAnySharedNameUnmapped);
			TArray<FName> MappedTargets;
			if (MixedFKChains)
			{
				for (const FRetargetChainPair& Pair : MixedFKChains->Settings.ChainMapping.GetChainPairs())
				{
					MappedTargets.Add(Pair.TargetChainName);
				}
			}
			TArray<FName> TargetChains;
			for (const FBoneChain& Chain : UIKRigController::GetController(MixedAssets.TargetIKRig.Get())->GetRetargetChains())
			{
				TargetChains.Add(Chain.ChainName);
			}
			MappedTargets.Sort(FNameLexicalLess());
			TargetChains.Sort(FNameLexicalLess());
			TestTrue(TEXT("Between two templates the FK Chains op has each target chain exactly once"), MappedTargets == TargetChains);
			TestTrue(TEXT("Between two templates some target chains are left unmapped"), bAnyUnmapped);
			TestFalse(TEXT("Between two templates no target chain is mapped to a chain of another name"), bAnyMappedToAnotherName);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRetargetAutoGenerateRefusalsTest, "Animation.IKRig.Scripting.AutoGenerate.RefusesWithoutChangingTheAssets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRetargetAutoGenerateRefusalsTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests;
	using namespace UE::IKRigEditor::Tests::AutoGenerate;
	ExpectAutoGenerateWarnings(*this);

	TUniquePtr<FMesh> Mannequin = MakeTemplateMesh();
	TUniquePtr<FMesh> OtherMannequin = MakeTemplateMesh();
	if (!TestTrue(TEXT("The UE4 Mannequin template exists"), Mannequin.IsValid() && OtherMannequin.IsValid()))
	{
		return false;
	}

	// a mesh no template fits: a root, a body and a tail
	FMesh Creature({ TEXT("root"), TEXT("Body"), TEXT("Tail_01"), TEXT("Tail_02") }, { INDEX_NONE, 0, 1, 2 });
	TStrongObjectPtr<USkeletalMesh> NoSkeleton(NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient));

	// assets already set up: IK Rigs with a mesh, chains, a solver and goals, and a retargeter with IK Rigs
	FNewAssets SetUp;
	UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), SetUp.SourceIKRig.Get(), SetUp.TargetIKRig.Get(), SetUp.Retargeter.Get());

	// an IK Rig with nothing but a solver
	FNewAssets SolverOnly;
	UIKRigController::GetController(SolverOnly.SourceIKRig.Get())->AddSolver(FIKRigFullBodyIKSolver::StaticStruct());

	// a retargeter with nothing but a current profile, and one with nothing but an override set
	FNewAssets WithProfile;
	{
		FMapProperty* ProfilesProperty = FindFProperty<FMapProperty>(UIKRetargeter::StaticClass(), TEXT("Profiles"));
		FNameProperty* CurrentProfileProperty = FindFProperty<FNameProperty>(UIKRetargeter::StaticClass(), TEXT("CurrentProfile"));
		if (TestTrue(TEXT("The retargeter stores profiles and a current profile"), ProfilesProperty && CurrentProfileProperty))
		{
			ProfilesProperty->ContainerPtrToValuePtr<TMap<FName, FRetargetProfile>>(WithProfile.Retargeter.Get())->Add(TEXT("Existing"));
			*CurrentProfileProperty->ContainerPtrToValuePtr<FName>(WithProfile.Retargeter.Get()) = TEXT("Existing");
		}
	}
	FNewAssets WithOverrideSet;
	UIKRetargeterController::GetController(WithOverrideSet.Retargeter.Get())->AddNewRetargetOverrideSet(TEXT("Existing"));

	enum class EAssets { New, SameIKRigForBoth, NoTargetIKRig, NoRetargeter, SetUpSourceIKRig, SolverOnlySourceIKRig, SetUpRetargeter, ProfileRetargeter, OverrideSetRetargeter };
	struct FCase
	{
		const TCHAR* What;
		USkeletalMesh* SourceMesh;
		USkeletalMesh* TargetMesh;
		EAssets Assets;
		const TCHAR* Reason;
	};
	const FCase Cases[] =
	{
		{ TEXT("No source mesh"), nullptr, Mannequin->Mesh.Get(), EAssets::New, TEXT("no source mesh") },
		{ TEXT("No target mesh"), Mannequin->Mesh.Get(), nullptr, EAssets::New, TEXT("no target mesh") },
		{ TEXT("A mesh with no skeleton"), NoSkeleton.Get(), Mannequin->Mesh.Get(), EAssets::New, TEXT("has no skeleton") },
		{ TEXT("A skeleton no template fits"), Mannequin->Mesh.Get(), Creature.Mesh.Get(), EAssets::New, TEXT("No characterization template fits") },
		{ TEXT("No target IK Rig"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::NoTargetIKRig, TEXT("Pass a new IK Rig for each mesh") },
		{ TEXT("No retargeter"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::NoRetargeter, TEXT("Pass a new IK Rig for each mesh") },
		{ TEXT("The same IK Rig for both meshes"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::SameIKRigForBoth, TEXT("needs its own IK Rig") },
		{ TEXT("An IK Rig already set up"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::SetUpSourceIKRig, TEXT("is already set up") },
		{ TEXT("An IK Rig with only a solver"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::SolverOnlySourceIKRig, TEXT("is already set up") },
		{ TEXT("A retargeter that already has IK Rigs"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::SetUpRetargeter, TEXT("already has IK Rigs") },
		{ TEXT("A retargeter with a current profile"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::ProfileRetargeter, TEXT("current profile or override sets") },
		{ TEXT("A retargeter with an override set"), Mannequin->Mesh.Get(), OtherMannequin->Mesh.Get(), EAssets::OverrideSetRetargeter, TEXT("current profile or override sets") },
	};
	for (const FCase& Case : Cases)
	{
		FNewAssets New;
		UIKRigDefinition* SourceIKRig = Case.Assets == EAssets::SetUpSourceIKRig ? SetUp.SourceIKRig.Get()
			: Case.Assets == EAssets::SolverOnlySourceIKRig ? SolverOnly.SourceIKRig.Get() : New.SourceIKRig.Get();
		UIKRigDefinition* TargetIKRig = Case.Assets == EAssets::NoTargetIKRig ? nullptr : Case.Assets == EAssets::SameIKRigForBoth ? SourceIKRig : New.TargetIKRig.Get();
		UIKRetargeter* Retargeter = Case.Assets == EAssets::NoRetargeter ? nullptr : Case.Assets == EAssets::SetUpRetargeter ? SetUp.Retargeter.Get()
			: Case.Assets == EAssets::ProfileRetargeter ? WithProfile.Retargeter.Get() : Case.Assets == EAssets::OverrideSetRetargeter ? WithOverrideSet.Retargeter.Get() : New.Retargeter.Get();
		const FString SourceBefore = DescribeIKRig(SourceIKRig);
		const FString TargetBefore = TargetIKRig ? DescribeIKRig(TargetIKRig) : FString();
		const FString RetargeterBefore = Retargeter ? DescribeRetargeter(Retargeter) : FString();

		FIKRetargetAutoGeneratedAssets Generated;
		const FString Raised = CaptureScriptErrors([&]() { Generated = UIKRetargetBatchOperation::AutoGenerateRetargetAssets(Case.SourceMesh, Case.TargetMesh, SourceIKRig, TargetIKRig, Retargeter); });
		TestTrue(*FString::Printf(TEXT("%s raises a script error that says why"), Case.What), Raised.Contains(TEXT("AutoGenerateRetargetAssets")) && Raised.Contains(Case.Reason));
		TestTrue(*FString::Printf(TEXT("%s returns no assets"), Case.What), !Generated.Retargeter && !Generated.SourceIKRig && !Generated.TargetIKRig);
		TestEqual(*FString::Printf(TEXT("%s leaves the source IK Rig as it was"), Case.What), DescribeIKRig(SourceIKRig), SourceBefore);
		if (TargetIKRig)
		{
			TestEqual(*FString::Printf(TEXT("%s leaves the target IK Rig as it was"), Case.What), DescribeIKRig(TargetIKRig), TargetBefore);
		}
		if (Retargeter)
		{
			TestEqual(*FString::Printf(TEXT("%s leaves the retargeter as it was"), Case.What), DescribeRetargeter(Retargeter), RetargeterBefore);
		}
	}

	return true;
}

PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

#endif // WITH_DEV_AUTOMATION_TESTS
