// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/Skeleton.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "UObject/StrongObjectPtr.h"

#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigAutoCharacterizer.h"
#include "RigEditor/IKRigController.h"

// These tests cover auto characterization of a skeleton that matches a template only weakly: it shares bones with the template but
// none of the template's retarget chains. Applying the result used to replace the rig's chains and retarget root with an empty definition.
// Each test builds its skeleton in memory, so nothing is written to disk.

namespace UE::IKRigEditor::Tests::AutoCharacterize
{
	const FName TemplateName(TEXT("UE4 Mannequin"));

	// A skeletal mesh and an IK Rig on it, built from a list of bones and their parent indices. With bInPackage, the IK Rig lives in its own
	// in-memory package and is transactional, like an asset in the editor, so a test can see whether an edit dirties it or adds an undo entry.
	struct FCharacter
	{
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UIKRigDefinition> IKRig;
		UIKRigController* Controller = nullptr;

		FCharacter(const TArray<FName>& BoneNames, const TArray<int32>& ParentIndices, const bool bInPackage = false)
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

			if (bInPackage)
			{
				UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/IKRigAutoCharacterizeTest_%s"), *FGuid::NewGuid().ToString()));
				IKRig.Reset(NewObject<UIKRigDefinition>(Package, TEXT("IK_Test"), RF_Public | RF_Transactional));
			}
			else
			{
				IKRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			}
			Controller = UIKRigController::GetController(IKRig.Get());
			if (Controller)
			{
				Controller->SetSkeletalMesh(Mesh.Get());
			}
		}
	};

	// The template's bones, with their parents, so a skeleton built from them matches the template fully.
	inline void GetTemplateBones(const FTemplateHierarchy& Template, TArray<FName>& OutBones, TArray<int32>& OutParents)
	{
		OutBones = Template.Hierarchy.GetBoneNames(ECleanOrFullName::Clean);
		OutParents.Reset();
		for (const FName& Bone : OutBones)
		{
			OutParents.Add(Template.Hierarchy.GetParentIndex(Bone, ECleanOrFullName::Clean));
		}
	}

	// A creature that shares only its root bone's name ("root", no parent) with the template. That one bone is enough to pass the characterizer's
	// minimum score, because bones that are simply missing do not count against the parent half of the score, but none of the template's
	// chains can be found on it. This is how SK_Centaur matched the UE4 Mannequin template at 51% with no chains (UE-407282).
	inline void GetRootOnlyMatchBones(TArray<FName>& OutBones, TArray<int32>& OutParents)
	{
		OutBones = { TEXT("root"), TEXT("Body"), TEXT("Tail_01"), TEXT("Tail_02") };
		OutParents = { INDEX_NONE, 0, 1, 2 };
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAutoCharacterizeWeakMatchTest, "Animation.IKRig.Scripting.AutoCharacterize.WeakMatchWithNoChainsLeavesTheRigAlone", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAutoCharacterizeWeakMatchTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests::AutoCharacterize;

	const FAutoCharacterizer Characterizer;
	const FTemplateHierarchy* Template = Characterizer.GetKnownTemplateHierarchy(TemplateName);
	if (!TestNotNull(TEXT("The UE4 Mannequin template exists"), Template))
	{
		return false;
	}

	TArray<FName> Bones;
	TArray<int32> Parents;
	GetRootOnlyMatchBones(Bones, Parents);
	FCharacter Character(Bones, Parents, /*bInPackage*/ true);
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	// the rig already has a chain and a retarget root of its own
	const FName OwnBone = Bones.Last();
	Controller->SetRetargetRoot(OwnBone);
	Controller->AddRetargetChain(TEXT("OwnChain"), OwnBone, OwnBone, NAME_None);

	// the fixture is what the bug needs: a template that comes close enough by bone names, with none of its chains on this skeleton
	const FIKRigCharacterizationReport Report = Controller->GetCharacterizationReport();
	TestEqual(TEXT("The UE4 Mannequin template comes closest"), Report.BestTemplateName, TemplateName);
	TestTrue(TEXT("The match is above the characterizer's minimum score"), Report.TemplateScore > 0.1f);
	TestEqual(TEXT("None of the template's chains fit this skeleton"), Report.RetargetDefinition.BoneChains.Num(), 0);

	// so the template is not used, and applying it leaves the rig as it was: not even marked as modified, and no undo entry
	TestFalse(TEXT("The report says no template was used"), Report.bUsedTemplate);
	UPackage* Package = Character.IKRig->GetPackage();
	Package->SetDirtyFlag(false);
	const int32 UndoEntriesBefore = GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;
	TestFalse(TEXT("Applying the auto generated definition reports that nothing was applied"), Controller->ApplyAutoGeneratedRetargetDefinition());
	TestFalse(TEXT("A refused apply does not mark the rig as modified"), Package->IsDirty());
	TestEqual(TEXT("A refused apply adds no undo entry"), GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0, UndoEntriesBefore);
	const TArray<FBoneChain>& Chains = Controller->GetRetargetChains();
	if (TestEqual(TEXT("The rig keeps its own chain"), Chains.Num(), 1))
	{
		TestEqual(TEXT("The kept chain is the rig's own"), Chains[0].ChainName, FName(TEXT("OwnChain")));
	}
	TestEqual(TEXT("The rig keeps its own retarget root"), Controller->GetRetargetRoot(), OwnBone);

	// Auto FBIK gives up for the same reason instead of adding a solver, and does not mark the rig as modified either
	const int32 NumSolversBefore = Controller->GetNumSolvers();
	const FIKRigAutoFBIKReport FBIKReport = Controller->ApplyAutoFBIKWithReport();
	TestEqual(TEXT("Auto FBIK reports an unknown skeleton type"), FBIKReport.Outcome, FName(TEXT("UnknownSkeletonType")));
	TestEqual(TEXT("Auto FBIK adds no solver"), Controller->GetNumSolvers(), NumSolversBefore);
	TestFalse(TEXT("ApplyAutoFBIK reports that nothing was applied"), Controller->ApplyAutoFBIK());
	TestFalse(TEXT("A refused Auto FBIK does not mark the rig as modified"), Package->IsDirty());
	TestEqual(TEXT("A refused Auto FBIK adds no undo entry"), GEditor && GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0, UndoEntriesBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIKRigAutoCharacterizeFullMatchTest, "Animation.IKRig.Scripting.AutoCharacterize.FullMatchStillAppliesTheTemplate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FIKRigAutoCharacterizeFullMatchTest::RunTest(const FString& Parameters)
{
	using namespace UE::IKRigEditor::Tests::AutoCharacterize;

	const FAutoCharacterizer Characterizer;
	const FTemplateHierarchy* Template = Characterizer.GetKnownTemplateHierarchy(TemplateName);
	if (!TestNotNull(TEXT("The UE4 Mannequin template exists"), Template))
	{
		return false;
	}

	TArray<FName> Bones;
	TArray<int32> Parents;
	GetTemplateBones(*Template, Bones, Parents);
	FCharacter Character(Bones, Parents);
	UIKRigController* Controller = Character.Controller;
	if (!TestNotNull(TEXT("IK Rig controller"), Controller))
	{
		return false;
	}

	const FIKRigCharacterizationReport Report = Controller->GetCharacterizationReport();
	TestTrue(TEXT("The report says the template was used"), Report.bUsedTemplate);
	TestEqual(TEXT("The template that matched"), Report.BestTemplateName, TemplateName);
	TestTrue(TEXT("Applying the auto generated definition reports that it was applied"), Controller->ApplyAutoGeneratedRetargetDefinition());
	TestEqual(TEXT("The rig gets every chain of the template"), Controller->GetRetargetChains().Num(), Template->AutoRetargetDefinition.RetargetDefinition.BoneChains.Num());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
