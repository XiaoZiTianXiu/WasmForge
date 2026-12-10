// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigEditor/IKRigController.h"

#include "IKRigAssetReferenceFilter.h"
#include "IKRigAssetVisibility.h"
#include "IKRigEditor.h"
#include "Rig/IKRigDefinition.h"
#include "Rig/IKRigProcessor.h"
#include "Rig/Solvers/IKRigSolverBase.h"

#include "Animation/MirrorDataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectIterator.h"
#include "RigEditor/IKRigAutoCharacterizer.h"
#include "RigEditor/IKRigAutoFBIK.h"
#include "RigEditor/IKRigEditorController.h"
#include "RigEditor/IKRigStructViewer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRigController)

#define LOCTEXT_NAMESPACE "IKRigController"

namespace IKRigControllerPrivate
{
	// A script callable function that refuses a call logs a warning for native callers and raises a script error, which only reaches Python and
	// Blueprint callers (RaiseScriptError does nothing outside a script frame). Getters that the editor polls from its UI pass bLogWarning=false,
	// so that a UI row that outlives its data for a frame does not fill the log.
	static void RefuseScriptCall(const TCHAR* InFunctionName, const FString& InReason, const bool bLogWarning = true)
	{
		if (bLogWarning)
		{
			UE_LOGF(LogIKRigEditor, Warning, "%ls: %ls", InFunctionName, *InReason);
		}
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), InFunctionName, *InReason));
	}

	static FString NoSolverAtIndex(const int32 InSolverIndex)
	{
		return FString::Printf(TEXT("Solver does not exist at index %d."), InSolverIndex);
	}

	static FString UnknownBone(const FName InBoneName)
	{
		return FString::Printf(TEXT("Bone does not exist: %s."), *InBoneName.ToString());
	}

	static FString UnknownGoal(const FName InGoalName)
	{
		return FString::Printf(TEXT("Goal does not exist: %s."), *InGoalName.ToString());
	}

	static FString UnknownChain(const FName InChainName)
	{
		return FString::Printf(TEXT("Chain does not exist: %s."), *InChainName.ToString());
	}

	// The reason a script may not read InMesh, the mesh given or the IK Rig's own preview mesh when none is given (judged by its path, before it
	// is loaded), or an empty string when it may: it is in a folder the project's folder permissions hide (which UEFN restricts).
	static FString GetHiddenMeshReason(const UIKRigDefinition& InIKRig, const USkeletalMesh* InMesh)
	{
		const FSoftObjectPath MeshPath = InMesh ? FSoftObjectPath(InMesh) : InIKRig.PreviewSkeletalMesh.ToSoftObjectPath();
		return UE::IKRigEditor::Private::IsAssetVisible(MeshPath) ? FString() : UE::IKRigEditor::Private::GetHiddenAssetsReason({ MeshPath.ToString() });
	}

	// the global reference pose of a bone in the skeleton, or the identity for a bone it does not have
	static FTransform GetRefPoseGlobal(const FIKRigSkeleton& InSkeleton, const FName InBoneName)
	{
		const int32 BoneIndex = InSkeleton.GetBoneIndexFromName(InBoneName);
		return InSkeleton.RefPoseGlobal.IsValidIndex(BoneIndex) ? InSkeleton.RefPoseGlobal[BoneIndex] : FTransform::Identity;
	}
}

UIKRigController::UIKRigController()
{
	AutoCharacterizer = MakeUnique<FAutoCharacterizer>();
	AutoFBIKCreator = MakeUnique<FAutoFBIKCreator>();
	StructViewerPool.Init(this);
}

UIKRigController* UIKRigController::GetController(const UIKRigDefinition* InIKRigDefinition)
{
	if (!InIKRigDefinition)
	{
		return nullptr;
	}

	if (!InIKRigDefinition->Controller)
	{
		UIKRigController* Controller = NewObject<UIKRigController>();
		Controller->Asset = const_cast<UIKRigDefinition*>(InIKRigDefinition);
		Controller->Asset->Controller = Controller;
	}

	return Cast<UIKRigController>(InIKRigDefinition->Controller);
}

UIKRigDefinition* UIKRigController::GetAsset() const
{
	return Asset;
}

TObjectPtr<UIKRigDefinition>& UIKRigController::GetAssetPtr()
{
	return Asset;
}

bool UIKRigController::AddBoneSetting(const FName BoneName, int32 SolverIndex) const
{
	// NOTE: CanAddBoneSetting also rejects a solver index that does not exist, so the caller gets a warning and false instead of an assert
	FText ErrorMessage;
	if (!CanAddBoneSetting(BoneName, SolverIndex, &ErrorMessage))
	{
		UE_LOGF(LogIKRigEditor, Warning, "Bone settings refused by solver. Reason: %ls", *ErrorMessage.ToString());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddBoneSetting: %s"), *ErrorMessage.ToString()));
		return false; // prerequisites not met
	}
	
	FScopedTransaction Transaction(LOCTEXT("AddBoneSetting_Label", "Add Bone Setting"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	Solver->AddSettingsToBone(BoneName);
	return true;
}

bool UIKRigController::CanAddBoneSetting(const FName BoneName, int32 SolverIndex, FText* OutError) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		if (OutError)
		{
			*OutError = FText::Format(
				NSLOCTEXT("IKRig", "NoSolverAtIndex", "Solver does not exist at index: {0}."),
				FText::AsNumber(SolverIndex));
		}
		return false;
	}

	if (!Asset || Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE)
	{
		if (OutError)
		{
			*OutError = FText::Format(
				NSLOCTEXT("IKRig", "BoneMissing", "Bone does not exist: {0}."),
				FText::FromName(BoneName));
		}
		return false;
	}

	if (!Solver->UsesCustomBoneSettings())
	{
		if (OutError)
		{
			*OutError = NSLOCTEXT("IKRig", "NoCustomBoneSettings", "Solver does not support bone settings.");
		}
		return false;
	}

	if (Solver->HasSettingsOnBone(BoneName))
	{
		if (OutError)
		{
			*OutError = FText::Format(
				NSLOCTEXT("IKRig", "AlreadyHasSettings", "Solver already has settings on bone: {0}."),
				FText::FromName(BoneName));
		}
		return false;
	}

	if (OutError)
	{
		*OutError = FText::GetEmpty(); // no error
	}
	
	return true;
}

bool UIKRigController::RemoveBoneSetting(const FName BoneName, int32 SolverIndex) const
{
	using namespace IKRigControllerPrivate;

	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		RefuseScriptCall(TEXT("RemoveBoneSetting"), NoSolverAtIndex(SolverIndex));
		return false; // solver doesn't exist
	}

	if (Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("RemoveBoneSetting"), UnknownBone(BoneName));
		return false; // bone doesn't exist
	}

	if (!Solver->UsesCustomBoneSettings())
	{
		RefuseScriptCall(TEXT("RemoveBoneSetting"), FString::Printf(TEXT("The solver at index %d (%s) has no bone settings."), SolverIndex, *Solver->GetNiceName().ToString()));
		return false;
	}

	if (!Solver->HasSettingsOnBone(BoneName))
	{
		RefuseScriptCall(TEXT("RemoveBoneSetting"), FString::Printf(TEXT("The solver at index %d has no settings on bone %s."), SolverIndex, *BoneName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveBoneSetting_Label", "Remove Bone Setting"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	
	Solver->RemoveSettingsOnBone(BoneName);

	return true;
}

bool UIKRigController::CanRemoveBoneSetting(const FName BoneName, int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		return false; // solver doesn't exist
	}

	if (!Solver->UsesCustomBoneSettings())
	{
		return false; // solver doesn't use bone settings
	}

	if (Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE)
	{
		return false; // bone doesn't exist
	}

	if (!Solver->HasSettingsOnBone(BoneName))
	{
		return false; // solver doesn't have any settings for this bone
	}

	return true;
}

UObject* UIKRigController::GetBoneSettings(const FName BoneName, int32 SolverIndex) const
{
	const FString Message = TEXT("GetBoneSettings: This function is deprecated and returns nothing. Each solver has its own controller now: call GetSolverController(SolverIndex), then GetBoneSettings(BoneName) on it (in Python, get_solver_controller(solver_index).get_bone_settings(bone_name)).");
	UE_LOGF(LogIKRigEditor, Warning, "%ls", *Message);
	UKismetSystemLibrary::RaiseScriptError(Message);
	return nullptr;
}

FIKRigBoneSettingsBase* UIKRigController::GetSettingsForBone(const FName BoneName, int32 SolverIndex) const
{
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		return nullptr;
	}

	return Solver->GetBoneSettings(BoneName);
}

bool UIKRigController::DoesBoneHaveSettings(const FName BoneName) const
{
	if (Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE)
	{
		return false; // bone doesn't exist (do not spam here)
	}
	
	for (int32 SolverIndex=0; SolverIndex < Asset->SolverStack.Num(); ++SolverIndex)
	{
		const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
		if (Solver->HasSettingsOnBone(BoneName))
		{
			return true;
		}
	}

	return false;
}

TArray<FName> UIKRigController::GetBonesWithSettings(int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot list bones with settings. No solver at index %d.", SolverIndex);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetBonesWithSettings: Solver does not exist at index %d."), SolverIndex));
		return TArray<FName>();
	}

	TSet<FName> BonesWithSettings;
	Solver->GetBonesWithSettings(BonesWithSettings);

	// a set has no order, so list the bones in skeleton order
	TArray<FName> Bones = BonesWithSettings.Array();
	Bones.Sort([this](const FName& A, const FName& B)
	{
		return Asset->Skeleton.GetBoneIndexFromName(A) < Asset->Skeleton.GetBoneIndexFromName(B);
	});
	return Bones;
}

FName UIKRigController::AddRetargetChain(const FName ChainName, const FName StartBoneName, const FName EndBoneName, const FName GoalName) const
{
	using namespace IKRigControllerPrivate;

	// only the chain name is required: a chain can be added empty and its bones and goal set later, as the editor does
	for (const FName BoneName : { StartBoneName, EndBoneName })
	{
		if (BoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE)
		{
			RefuseScriptCall(TEXT("AddRetargetChain"), UnknownBone(BoneName));
			return NAME_None;
		}
	}

	if (GoalName != NAME_None && GetGoalIndex(GoalName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("AddRetargetChain"), UnknownGoal(GoalName));
		return NAME_None;
	}

	return AddRetargetChainInternal(FBoneChain(ChainName, StartBoneName, EndBoneName, GoalName));
}

FName UIKRigController::AddRetargetChainInternal(const FBoneChain& BoneChain) const
{
	if (BoneChain.StartBone.BoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(BoneChain.StartBone.BoneName) == INDEX_NONE)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Could not create retarget chain. Start Bone does not exist, %ls.", *BoneChain.StartBone.BoneName.ToString());
		return NAME_None; // start bone doesn't exist
	}

	if (BoneChain.EndBone.BoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(BoneChain.EndBone.BoneName) == INDEX_NONE)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Could not create retarget chain. End Bone does not exist, %ls.", *BoneChain.EndBone.BoneName.ToString());
		return NAME_None; // end bone doesn't exist
	}

	// uniquify the chain name
	FBoneChain ChainToAdd = BoneChain;
	ChainToAdd.ChainName = GetUniqueRetargetChainName(BoneChain.ChainName);
	
	FScopedTransaction Transaction(LOCTEXT("AddRetargetChain_Label", "Add Retarget Chain"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	const int32 NewChainIndex = Asset->RetargetDefinition.BoneChains.Emplace(ChainToAdd);
	RetargetChainAdded.Broadcast(Asset);
	return Asset->RetargetDefinition.BoneChains[NewChainIndex].ChainName;
}

bool UIKRigController::RemoveRetargetChain(const FName ChainName) const
{
	auto Pred = [ChainName](const FBoneChain& Element)
	{
		if (Element.ChainName == ChainName)
		{
			return true;
		}

		return false;
	};

	// refused before the transaction, so a chain that is not there leaves the asset unmodified
	if (!Asset->RetargetDefinition.BoneChains.ContainsByPredicate(Pred))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RemoveRetargetChain"), IKRigControllerPrivate::UnknownChain(ChainName));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveRetargetChain_Label", "Remove Retarget Chain"));
	Asset->Modify();
	Asset->RetargetDefinition.BoneChains.RemoveAll(Pred);
	RetargetChainRemoved.Broadcast(Asset, ChainName);
	FScopedReinitializeIKRig Reinitialize(this);
	return true;
}

FName UIKRigController::RenameRetargetChain(const FName ChainName, const FName NewChainName) const
{
	FBoneChain* Chain = Asset->RetargetDefinition.GetEditableBoneChainByName(ChainName);
	if (!Chain)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetChain"), IKRigControllerPrivate::UnknownChain(ChainName));
		return ChainName; // chain doesn't exist to rename
	}

	// make sure it's unique
	const FName UniqueChainName = GetUniqueRetargetChainName(NewChainName);
	
	FScopedTransaction Transaction(LOCTEXT("RenameRetargetChain_Label", "Rename Retarget Chain"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Chain->ChainName = UniqueChainName;
	RetargetChainRenamed.Broadcast(GetAsset(), ChainName, UniqueChainName);
	
	return UniqueChainName;
}

bool UIKRigController::SetRetargetChainStartBone(const FName ChainName, const FName StartBoneName) const
{
	using namespace IKRigControllerPrivate;

	if (Asset->Skeleton.GetBoneIndexFromName(StartBoneName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("SetRetargetChainStartBone"), UnknownBone(StartBoneName));
		return false; // bone doesn't exist
	}

	if (FBoneChain* BoneChain = Asset->RetargetDefinition.GetEditableBoneChainByName(ChainName))
	{
		FScopedTransaction Transaction(LOCTEXT("SetRetargetChainStartBone_Label", "Set Retarget Chain Start Bone"));
		FScopedReinitializeIKRig Reinitialize(this);
		Asset->Modify();
		BoneChain->StartBone = StartBoneName;
		return true;
	}

	RefuseScriptCall(TEXT("SetRetargetChainStartBone"), UnknownChain(ChainName));
	return false; // no bone chain with that name
}

bool UIKRigController::SetRetargetChainEndBone(const FName ChainName, const FName EndBoneName) const
{
	using namespace IKRigControllerPrivate;

	if (Asset->Skeleton.GetBoneIndexFromName(EndBoneName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("SetRetargetChainEndBone"), UnknownBone(EndBoneName));
		return false; // bone doesn't exist
	}

	if (FBoneChain* BoneChain = Asset->RetargetDefinition.GetEditableBoneChainByName(ChainName))
	{
		FScopedTransaction Transaction(LOCTEXT("SetRetargetChainEndBone_Label", "Set Retarget Chain End Bone"));
		FScopedReinitializeIKRig Reinitialize(this);
		Asset->Modify();
		BoneChain->EndBone = EndBoneName;
		return true;
	}

	RefuseScriptCall(TEXT("SetRetargetChainEndBone"), UnknownChain(ChainName));
	return false; // no bone chain with that name
}

bool UIKRigController::SetRetargetChainGoal(const FName ChainName, const FName GoalName) const
{
	using namespace IKRigControllerPrivate;

	FBoneChain* BoneChain = Asset->RetargetDefinition.GetEditableBoneChainByName(ChainName);
	if (!BoneChain)
	{
		RefuseScriptCall(TEXT("SetRetargetChainGoal"), UnknownChain(ChainName));
		return false; // no bone chain with that name
	}

	// None clears the chain's goal; a goal that is not in the rig is refused rather than quietly clearing it
	if (GoalName != NAME_None && !GetGoal(GoalName))
	{
		RefuseScriptCall(TEXT("SetRetargetChainGoal"), UnknownGoal(GoalName) + TEXT(" Pass None to clear the chain's goal."));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetRetargetChainGoal_Label", "Set Retarget Chain Goal"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	BoneChain->IKGoalName = GoalName;
	return true;
}

FName UIKRigController::GetRetargetChainGoal(const FName ChainName) const
{
	check(Asset)
	const FBoneChain* Chain = GetRetargetChainByName(ChainName);
	if (!Chain)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetRetargetChainGoal"), IKRigControllerPrivate::UnknownChain(ChainName));
		return NAME_None;
	}

	return Chain->IKGoalName;
}

FName UIKRigController::GetRetargetChainStartBone(const FName ChainName) const
{
	check(Asset)
	const FBoneChain* Chain = GetRetargetChainByName(ChainName);
	if (!Chain)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetRetargetChainStartBone"), IKRigControllerPrivate::UnknownChain(ChainName));
		return NAME_None;
	}

	return Chain->StartBone.BoneName;
}

FName UIKRigController::GetRetargetChainEndBone(const FName ChainName) const
{
	check(Asset)
	const FBoneChain* Chain = GetRetargetChainByName(ChainName);
	if (!Chain)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetRetargetChainEndBone"), IKRigControllerPrivate::UnknownChain(ChainName));
		return NAME_None;
	}
	
	return Chain->EndBone.BoneName;
}

const FBoneChain* UIKRigController::GetRetargetChainByName(const FName ChainName) const
{
	for (const FBoneChain& Chain : Asset->RetargetDefinition.BoneChains)
	{
		if (Chain.ChainName == ChainName)
		{
			return &Chain;
		}
	}

	UE_LOGF(LogIKRigEditor, Warning, "Retarget chain not found: %ls.", *ChainName.ToString());
	return nullptr;
}

const TArray<FBoneChain>& UIKRigController::GetRetargetChains() const
{
	check(Asset)
	return Asset->GetRetargetChains();
}

bool UIKRigController::SetRetargetRoot(const FName InPelvisBoneName) const
{
	check(Asset)

	// an unknown bone is an error, it must not silently clear the existing pelvis (NAME_None is how to clear it)
	if (InPelvisBoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(InPelvisBoneName) == INDEX_NONE)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot set the pelvis bone. Bone does not exist: %ls.", *InPelvisBoneName.ToString());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetRetargetRoot: Bone does not exist: %s."), *InPelvisBoneName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPelvisBone_Label", "Set Pelvis Bone"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Asset->RetargetDefinition.PelvisBone = InPelvisBoneName;
	return true;
}

FName UIKRigController::GetRetargetRoot() const
{
	check(Asset)

	return Asset->RetargetDefinition.PelvisBone;
}

bool UIKRigController::SetRootMotionBone(const FName InRootBoneName) const
{
	check(Asset)

	// an unknown bone is an error, it must not silently clear the existing root bone (NAME_None is how to clear it)
	if (InRootBoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(InRootBoneName) == INDEX_NONE)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot set the root motion bone. Bone does not exist: %ls.", *InRootBoneName.ToString());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetRootMotionBone: Bone does not exist: %s."), *InRootBoneName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetRootBone_Label", "Set Root Bone"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Asset->RetargetDefinition.RootBone = InRootBoneName;
	return true;
}

FName UIKRigController::GetRootMotionBone() const
{
	check(Asset);
	return Asset->RetargetDefinition.RootBone;
}

void UIKRigController::SetRetargetDefinition(const FRetargetDefinition& RetargetDefinition) const
{
	check(Asset)
	
	FScopedTransaction Transaction(LOCTEXT("SetRetargetDefinition_Label", "Set Retarget Definition"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();

	Asset->RetargetDefinition = RetargetDefinition;
}

FRetargetDefinition UIKRigController::GetRetargetDefinition() const
{
	check(Asset)
	return Asset->RetargetDefinition;
}

void UIKRigController::ApplyRetargetDefinition(const FRetargetDefinition& RetargetDefinition) const
{
	check(Asset)

	// refuse a definition that points at bones this rig does not have, or names a chain twice, before changing anything
	auto Refuse = [](const FString& Reason)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot apply the retarget definition. %ls", *Reason);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("ApplyRetargetDefinition: %s"), *Reason));
	};
	auto IsMissingFromSkeleton = [this](const FName BoneName)
	{
		return BoneName != NAME_None && Asset->Skeleton.GetBoneIndexFromName(BoneName) == INDEX_NONE;
	};

	if (IsMissingFromSkeleton(RetargetDefinition.RootBone))
	{
		Refuse(FString::Printf(TEXT("Root motion bone does not exist: %s."), *RetargetDefinition.RootBone.ToString()));
		return;
	}

	if (IsMissingFromSkeleton(RetargetDefinition.PelvisBone))
	{
		Refuse(FString::Printf(TEXT("Pelvis bone does not exist: %s."), *RetargetDefinition.PelvisBone.ToString()));
		return;
	}

	TSet<FName> ChainNames;
	for (const FBoneChain& Chain : RetargetDefinition.BoneChains)
	{
		if (IsMissingFromSkeleton(Chain.StartBone.BoneName))
		{
			Refuse(FString::Printf(TEXT("Start bone of chain %s does not exist: %s."), *Chain.ChainName.ToString(), *Chain.StartBone.BoneName.ToString()));
			return;
		}

		if (IsMissingFromSkeleton(Chain.EndBone.BoneName))
		{
			Refuse(FString::Printf(TEXT("End bone of chain %s does not exist: %s."), *Chain.ChainName.ToString(), *Chain.EndBone.BoneName.ToString()));
			return;
		}

		bool bAlreadyHasName = false;
		ChainNames.Add(Chain.ChainName, &bAlreadyHasName);
		if (bAlreadyHasName)
		{
			Refuse(FString::Printf(TEXT("More than one chain is named %s."), *Chain.ChainName.ToString()));
			return;
		}
	}

	// tell an open IK Retargeter which chains went away and whether any were added, as RemoveRetargetChain and AddRetargetChain do,
	// so it cleans its chain maps; the whole replacement is one undo step and one reinitialize
	TArray<FName> OldChainNames;
	for (const FBoneChain& Chain : Asset->RetargetDefinition.BoneChains)
	{
		OldChainNames.Add(Chain.ChainName);
	}

	FScopedTransaction Transaction(LOCTEXT("ApplyRetargetDefinition_Label", "Apply Retarget Definition"));
	FScopedReinitializeIKRig Reinitialize(this);
	SetRetargetDefinition(RetargetDefinition);
	for (const FName OldChainName : OldChainNames)
	{
		if (!ChainNames.Contains(OldChainName))
		{
			RetargetChainRemoved.Broadcast(Asset, OldChainName);
		}
	}
	for (const FName NewChainName : ChainNames)
	{
		if (!OldChainNames.Contains(NewChainName))
		{
			RetargetChainAdded.Broadcast(Asset);
			break;
		}
	}
}

bool UIKRigController::ApplyAutoGeneratedRetargetDefinition()
{
	check(Asset)

	USkeletalMesh* Mesh = GetSkeletalMesh();
	if (!Mesh)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("ApplyAutoGeneratedRetargetDefinition"), TEXT("The IK Rig has no skeletal mesh."));
		return false;
	}

	// generate first, so that a skeleton no template fits leaves the rig untouched (not marked as modified, no undo entry)
	FAutoCharacterizeResults Results;
	AutoCharacterizer.Get()->GenerateRetargetDefinitionFromMesh(Mesh, Results);
	if (!Results.bUsedTemplate)
	{
		return false;
	}

	// apply the auto generated retarget definition
	FScopedTransaction Transaction(LOCTEXT("ApplyAutoCharacterization_Label", "Apply Auto Characterization"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	SetRetargetDefinition(Results.AutoRetargetDefinition.RetargetDefinition);
	return true;
}

bool UIKRigController::ApplyAutoFBIK()
{
	check(Asset)

	USkeletalMesh* Mesh = GetSkeletalMesh();
	if (!Mesh)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("ApplyAutoFBIK"), TEXT("The IK Rig has no skeletal mesh."));
		return false;
	}

	// the FBIK setup comes from the matched template, so a skeleton no template fits leaves the rig untouched (not marked as modified, no undo entry)
	FAutoCharacterizeResults CharacterizeResults;
	AutoCharacterizer.Get()->GenerateRetargetDefinitionFromMesh(Mesh, CharacterizeResults);
	if (!CharacterizeResults.bUsedTemplate)
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ApplyAutoFBIK_Label", "Apply Auto FBIK"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	
	// apply an auto generated FBIK setup
	FAutoFBIKResults Results;
	AutoFBIKCreator.Get()->CreateFBIKSetup(*this, Results);
	return Results.Outcome == EAutoFBIKResult::AllOk;
}

void UIKRigController::AutoGenerateRetargetDefinition(FAutoCharacterizeResults& Results) const
{
	USkeletalMesh* Mesh = GetSkeletalMesh();
	if (!Mesh)
	{
		return;
	}
	
	AutoCharacterizer.Get()->GenerateRetargetDefinitionFromMesh(Mesh, Results);
}

void UIKRigController::AutoGenerateFBIK(FAutoFBIKResults& Results) const
{
	FScopedTransaction Transaction(LOCTEXT("AutoFBIK_Label", "Auto Setup FBIK"));
	FScopedReinitializeIKRig Reinitialize(this);
	AutoFBIKCreator.Get()->CreateFBIKSetup(*this, Results);
}

FIKRigAutoFBIKReport UIKRigController::ApplyAutoFBIKWithReport()
{
	check(Asset)

	FIKRigAutoFBIKReport Report;
	if (!GetSkeletalMesh())
	{
		Report.Outcome = TEXT("MissingMesh");
		UE_LOGF(LogIKRigEditor, Warning, "Cannot set up Full Body IK. The IK Rig has no skeletal mesh.");
		UKismetSystemLibrary::RaiseScriptError(TEXT("ApplyAutoFBIKWithReport: The IK Rig has no skeletal mesh."));
		return Report;
	}

	FAutoFBIKResults Results;
	AutoGenerateFBIK(Results);

	switch (Results.Outcome)
	{
	case EAutoFBIKResult::AllOk:
		Report.Outcome = TEXT("AllOk");
		break;
	case EAutoFBIKResult::MissingMesh:
		Report.Outcome = TEXT("MissingMesh");
		break;
	case EAutoFBIKResult::UnknownSkeletonType:
		Report.Outcome = TEXT("UnknownSkeletonType");
		break;
	case EAutoFBIKResult::MissingChains:
		Report.Outcome = TEXT("MissingChains");
		break;
	case EAutoFBIKResult::MissingPelvisBone:
		Report.Outcome = TEXT("MissingPelvisBone");
		break;
	}
	Report.bSuccess = Results.Outcome == EAutoFBIKResult::AllOk;
	return Report;
}

FIKRigCharacterizationReport UIKRigController::GetCharacterizationReport() const
{
	FIKRigCharacterizationReport Report;
	if (!GetSkeletalMesh())
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot characterize the skeleton. The IK Rig has no skeletal mesh.");
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetCharacterizationReport: The IK Rig has no skeletal mesh."));
		return Report;
	}

	FAutoCharacterizeResults Results;
	AutoGenerateRetargetDefinition(Results);

	Report.bUsedTemplate = Results.bUsedTemplate;
	Report.BestTemplateName = Results.BestTemplateName;
	Report.NumMatchingBones = Results.BestNumMatchingBones;
	Report.TemplateScore = Results.BestPercentageOfTemplateScore;
	Report.MissingBones = Results.MissingBones;
	Report.BonesWithMissingParent = Results.BonesWithMissingParent;
	Report.ExpandedChains = Results.ExpandedChains;
	Report.RetargetDefinition = Results.AutoRetargetDefinition.RetargetDefinition;
	return Report;
}

const FAutoCharacterizer& UIKRigController::GetAutoCharacterizer() const
{
	return *AutoCharacterizer.Get();
}

void UIKRigController::SortRetargetChains() const
{
	FScopedTransaction Transaction(LOCTEXT("SortRetargetChains_Label", "Sort Retarget Chains"));
	Asset->Modify();
	Asset->RetargetDefinition.BoneChains.Sort([this](const FBoneChain& A, const FBoneChain& B)
	{
		const int32 IndexA = Asset->Skeleton.GetBoneIndexFromName(A.StartBone.BoneName);
		const int32 IndexB = Asset->Skeleton.GetBoneIndexFromName(B.StartBone.BoneName);
		if (IndexA == IndexB)
		{
			// fallback to sorting alphabetically
			return A.ChainName.LexicalLess(B.ChainName);
		}
		return IndexA < IndexB;
	});
}

void UIKRigController::MoveRetargetChain(const FName ChainName, const int32 NewIndex) const
{
	TArray<FBoneChain>& Chains = Asset->RetargetDefinition.BoneChains;
	const int32 OldIndex = Chains.IndexOfByPredicate([ChainName](const FBoneChain& Chain)
	{
		return Chain.ChainName == ChainName;
	});

	if (OldIndex == INDEX_NONE)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot move retarget chain. Chain does not exist: %ls.", *ChainName.ToString());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MoveRetargetChain: Chain does not exist: %s."), *ChainName.ToString()));
		return;
	}

	if (!Chains.IsValidIndex(NewIndex))
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot move retarget chain %ls. %d is not a position in the list of %d chains.", *ChainName.ToString(), NewIndex, Chains.Num());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MoveRetargetChain: %d is not a position in the list of %d chains."), NewIndex, Chains.Num()));
		return;
	}

	if (OldIndex == NewIndex)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("MoveRetargetChain_Label", "Move Retarget Chain"));
	Asset->Modify();
	const FBoneChain ChainToMove = Chains[OldIndex];
	Chains.RemoveAt(OldIndex);
	Chains.Insert(ChainToMove, NewIndex);
}

FName UIKRigController::MirrorRetargetChain(const FName ChainName) const
{
	auto Refuse = [](const FString& Reason)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot mirror retarget chain. %ls", *Reason);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MirrorRetargetChain: %s"), *Reason));
		return NAME_None;
	};

	// copy the chain, because adding the mirrored one can move the chains in memory
	const FBoneChain* ChainToMirror = Asset->RetargetDefinition.BoneChains.FindByPredicate([ChainName](const FBoneChain& Chain)
	{
		return Chain.ChainName == ChainName;
	});
	if (!ChainToMirror)
	{
		return Refuse(FString::Printf(TEXT("Chain does not exist: %s."), *ChainName.ToString()));
	}
	const FBoneChain Chain = *ChainToMirror;

	const FIKRigSkeleton& IKRigSkeleton = Asset->Skeleton;
	TArray<int32> BonesInChainIndices;
	if (!IKRigSkeleton.ValidateChainAndGetBones(Chain, BonesInChainIndices))
	{
		return Refuse(FString::Printf(TEXT("Chain %s is not valid: its end bone must be the start bone or a child of it."), *ChainName.ToString()));
	}

	// chains in the center of the skeleton have no other side to be mirrored to
	const FRetargetChainAnalyzer ChainAnalyzer;
	if (ChainAnalyzer.GetSideOfChain(BonesInChainIndices, IKRigSkeleton) == EChainSide::Center)
	{
		return Refuse(FString::Printf(TEXT("Chain %s is in the center of the skeleton."), *ChainName.ToString()));
	}

	TArray<int32> MirroredIndices;
	if (!IKRigSkeleton.GetMirroredBoneIndices(BonesInChainIndices, MirroredIndices))
	{
		return Refuse(FString::Printf(TEXT("Chain %s has bones with no mirrored equivalent."), *ChainName.ToString()));
	}

	FBoneChain MirroredChain = Chain;
	MirroredChain.ChainName = UMirrorDataTable::GetSettingsMirrorName(Chain.ChainName);
	MirroredChain.StartBone = IKRigSkeleton.BoneNames[MirroredIndices[0]];
	MirroredChain.EndBone = IKRigSkeleton.BoneNames[MirroredIndices.Last()];
	MirroredChain.IKGoalName = GetGoalNameForBone(MirroredChain.EndBone.BoneName);

	// the new chain is added without touching the solvers: connecting its goal to a solver is the caller's choice (ConnectGoalToSolver), because a solver
	// that holds one goal would lose the goal it has, and the mirrored goal may need a solver of its own
	const FName NewChainName = AddRetargetChainInternal(MirroredChain);
	if (!GetRetargetChainByName(NewChainName))
	{
		return Refuse(FString::Printf(TEXT("Could not add a mirrored copy of chain %s."), *ChainName.ToString()));
	}

	return NewChainName;
}

FName UIKRigController::GetUniqueRetargetChainName(FName NameToMakeUnique) const
{
	auto IsNameBeingUsed = [this](const FName NameToTry)->bool
	{
		for (const FBoneChain& Chain : Asset->RetargetDefinition.BoneChains)
		{
			if (Chain.ChainName == NameToTry)
			{
				return true;
			}
		}
		return false;
	};

	// if no name specified, use a default
	if (NameToMakeUnique == NAME_None)
	{
		NameToMakeUnique = FName("DefaultChainName");
	}

	// check if name is already unique
	if (!IsNameBeingUsed(NameToMakeUnique))
	{
		return NameToMakeUnique; 
	}
	
	// keep concatenating an incremented integer suffix until name is unique
	int32 Number = NameToMakeUnique.GetNumber() + 1;
	while(IsNameBeingUsed(FName(NameToMakeUnique, Number)))
	{
		Number++;
	}

	return FName(NameToMakeUnique, Number);
}

bool UIKRigController::ValidateChain(
	const FName ChainName,
	const FIKRigSkeleton* OptionalSkeleton,
	TSet<int32>& OutChainIndices) const
{
	const FBoneChain* Chain = GetRetargetChainByName(ChainName);
	if (!Chain)
	{
		return false; // chain doesn't exist
	}

	const FIKRigSkeleton &Skeleton = OptionalSkeleton ? *OptionalSkeleton : GetIKRigSkeleton();
	const int32 StartBoneIndex = Skeleton.GetBoneIndexFromName(Chain->StartBone.BoneName);
	const int32 EndBoneIndex = Skeleton.GetBoneIndexFromName(Chain->EndBone.BoneName);

	const bool bHasStartBone = StartBoneIndex != INDEX_NONE;
	const bool bHasEndBone = EndBoneIndex != INDEX_NONE;

	// chain has neither start nor end bone
	if (!bHasStartBone && !bHasEndBone)
	{
		return false;
	}

	// has only a start bone, this is a single bone "chain" which is fine
	if (bHasStartBone && !bHasEndBone)
	{
		OutChainIndices.Add(StartBoneIndex);
		return true; 
	}

	// has only a end bone, not valid
	if (!bHasStartBone && bHasEndBone)
	{
		OutChainIndices.Add(EndBoneIndex);
		return false; 
	}
	
	// this chain has a start AND an end bone so we must verify that end bone is child of start bone
	int32 NextBoneIndex = EndBoneIndex;
	while (true)
	{
		OutChainIndices.Add(NextBoneIndex);
		if (StartBoneIndex == NextBoneIndex)
		{
			return true;
		}
		
		NextBoneIndex = Skeleton.GetParentIndex(NextBoneIndex);
		if (NextBoneIndex == INDEX_NONE)
		{
			// oops, we walked all the way past the root without finding the start bone
			OutChainIndices.Reset();
			OutChainIndices.Add(EndBoneIndex);
			OutChainIndices.Add(StartBoneIndex);
			return false;
		}
	}
}

TArray<UIKRigStructWrapperBase*> UIKRigController::GetStructWrappers(const int32 InNum, TSubclassOf<UIKRigStructWrapperBase> InType)
{
	return StructViewerPool.GetStructWrappers(InNum, InType);
}

FName UIKRigController::GetRetargetChainFromBone(const FName BoneName, const FIKRigSkeleton* OptionalSkeleton) const
{
	const FIKRigSkeleton& Skeleton = OptionalSkeleton ? *OptionalSkeleton : GetIKRigSkeleton();
	const int32 BoneIndex = Skeleton.GetBoneIndexFromName(BoneName);

	if (BoneName == GetRetargetRoot())
	{
		return FName("Pelvis");
	}
	
	const TArray<FBoneChain>& Chains = GetRetargetChains();
	TSet<int32> OutBoneIndices;
	for (const FBoneChain& Chain : Chains)
	{
		OutBoneIndices.Reset();
		if (ValidateChain(Chain.ChainName, OptionalSkeleton, OutBoneIndices))
		{
			if (OutBoneIndices.Contains(BoneIndex))
			{
				return Chain.ChainName;
			}
		}
	}

	return NAME_None;
}

FName UIKRigController::GetRetargetChainFromGoal(const FName GoalName) const
{
	if (GoalName == NAME_None)
	{
		return NAME_None;
	}


	
	const TArray<FBoneChain>& Chains = GetRetargetChains();
	for (const FBoneChain& Chain : Chains)
	{
		if (Chain.IKGoalName == GoalName)
		{
			return Chain.ChainName;
		}
	}

	return NAME_None;
}

// -------------------------------------------------------
// SKELETON
//

bool UIKRigController::SetSkeletalMesh(USkeletalMesh* SkeletalMesh) const
{
	// a script may not read a mesh in a folder the project's folder permissions hide
	if (SkeletalMesh)
	{
		const FString HiddenReason = IKRigControllerPrivate::GetHiddenMeshReason(*Asset, SkeletalMesh);
		if (!HiddenReason.IsEmpty())
		{
			IKRigControllerPrivate::RefuseScriptCall(TEXT("SetSkeletalMesh"), HiddenReason);
			return false;
		}
	}

	// a mesh the editor's asset pickers would not offer for this IK Rig is refused before anything changes; the IK Rig's own preview mesh is not
	// checked again, so setting it to rebuild the hierarchy from it (the hierarchy view's Refresh Hierarchy) always works
	const FProperty* PreviewMeshProperty = UIKRigDefinition::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UIKRigDefinition, PreviewSkeletalMesh));
	FString Refusal;
	if (SkeletalMesh != Asset->PreviewSkeletalMesh.Get()
		&& !UE::IKRigEditor::Private::PassesAssetReferenceFilter(Asset, SkeletalMesh,
			UE::IKRigEditor::Private::GetAssetReferenceFilterProperties(MakeArrayView(&PreviewMeshProperty, PreviewMeshProperty ? 1 : 0)), Refusal))
	{
		UE_LOGF(LogIKRigEditor, Warning, "SetSkeletalMesh: %ls", *Refusal);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetSkeletalMesh: %s"), *Refusal));
		return false;
	}

	// first determine runtime compatibility between the IK Rig asset and the skeleton we're trying to run it on
	if (!IsSkeletalMeshCompatible(SkeletalMesh))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("SetSkeletalMesh"), FString::Printf(TEXT("The skeletal mesh, %s, is missing bones this IK Rig needs (the start and end bones of its solvers and the bones of its goals)."),
			*GetNameSafe(SkeletalMesh)));
		FScopedReinitializeIKRig Reinitialize(this);
		return false;
	}

	const bool bShouldActuallyTransact = Asset->PreviewSkeletalMesh != SkeletalMesh;
	FScopedTransaction Transaction(LOCTEXT("SetSkeletalMesh_Label", "Set Skeletal Mesh"), bShouldActuallyTransact);
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	// update stored skeletal mesh used for previewing results
	Asset->PreviewSkeletalMesh = SkeletalMesh;
	// copy skeleton data from the actual skeleton we want to run on
	const FIKRigInputSkeleton InputSkeleton = FIKRigInputSkeleton(SkeletalMesh);
	Asset->Skeleton.SetInputSkeleton(InputSkeleton, GetAsset()->Skeleton.ExcludedBones);
	return true;
}

bool UIKRigController::IsSkeletalMeshCompatible(USkeletalMesh* SkeletalMeshToCheck) const
{
	if (SkeletalMeshToCheck)
	{
		const FString HiddenReason = IKRigControllerPrivate::GetHiddenMeshReason(*Asset, SkeletalMeshToCheck);
		if (!HiddenReason.IsEmpty())
		{
			IKRigControllerPrivate::RefuseScriptCall(TEXT("IsSkeletalMeshCompatible"), HiddenReason);
			return false;
		}
	}

	const FIKRigInputSkeleton InputSkeleton = FIKRigInputSkeleton(SkeletalMeshToCheck);
	return FIKRigProcessor::IsIKRigCompatibleWithSkeleton(Asset, InputSkeleton, nullptr);
}

FIKRigValidationReport UIKRigController::ValidateIKRig(USkeletalMesh* InSkeletalMesh) const
{
	// a script may not read an asset in a folder the project's folder permissions hide: the IK Rig itself (reachable through a visible asset that
	// references it), the mesh given or the IK Rig's own
	const FString HiddenReason = !UE::IKRigEditor::Private::IsAssetVisible(Asset.Get())
		? UE::IKRigEditor::Private::GetHiddenAssetsReason({ Asset->GetPathName() })
		: IKRigControllerPrivate::GetHiddenMeshReason(*Asset, InSkeletalMesh);
	if (!HiddenReason.IsEmpty())
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("ValidateIKRig"), HiddenReason);
		FIKRigValidationReport Refused;
		Refused.Errors.Add(HiddenReason);
		return Refused;
	}

	FIKRigValidationReport Report;
	Report.SkeletalMesh = InSkeletalMesh ? InSkeletalMesh : GetSkeletalMesh();

	// the checks that only read the asset come first, so they are reported even when the IK Rig cannot be set up
	if (!Report.SkeletalMesh)
	{
		Report.Errors.Add(FString::Printf(TEXT("IK Rig, '%s' has no skeletal mesh to run on. Set one with SetSkeletalMesh() or pass one in."), *Asset->GetName()));
	}

	// a solver whose type no longer exists is an empty entry, and setting up a processor reads every solver before it gets to skipping those
	// (IsIKRigCompatibleWithSkeleton), which would assert, so report them instead
	const TArray<FInstancedStruct>& Solvers = Asset->GetSolverStructs();
	for (int32 SolverIndex = 0; SolverIndex < Solvers.Num(); ++SolverIndex)
	{
		if (!Solvers[SolverIndex].GetPtr<FIKRigSolverBase>())
		{
			Report.Errors.Add(FString::Printf(TEXT("IK Rig, '%s' has a solver of a type that no longer exists at index %d. Remove it with RemoveSolver()."), *Asset->GetName(), SolverIndex));
		}
	}

	// the IK Rig runs without a retarget root, but a retargeter that uses its chains needs one to retarget the pelvis
	if (!Asset->RetargetDefinition.BoneChains.IsEmpty() && GetRetargetRoot() == NAME_None)
	{
		Report.Warnings.Add(FString::Printf(TEXT("IK Rig, '%s' has retarget chains but no retarget root, so a retargeter that uses it cannot retarget the pelvis. Set one with SetRetargetRoot()."), *Asset->GetName()));
	}

	if (!Report.Errors.IsEmpty())
	{
		return Report;
	}

	// set up a processor the way the editor and the animation nodes do. It keeps what it logs, and its log has no target here, so nothing is shown.
	FIKRigProcessor Processor;
	Processor.Initialize(Asset, Report.SkeletalMesh.Get(), FIKRigGoalContainer());
	for (const FText& Error : Processor.Log.GetErrors())
	{
		Report.Errors.Add(Error.ToString());
	}
	for (const FText& Warning : Processor.Log.GetWarnings())
	{
		Report.Warnings.Add(Warning.ToString());
	}

	Report.bIsValid = Processor.IsInitialized() && Report.Errors.IsEmpty();
	return Report;
}

USkeletalMesh* UIKRigController::GetSkeletalMesh() const
{
	return Asset->PreviewSkeletalMesh.LoadSynchronous();
}

const FIKRigSkeleton& UIKRigController::GetIKRigSkeleton() const
{
	return Asset->Skeleton;
}

int32 UIKRigController::AddSolver(const FString InIKRigSolverType) const
{
	UScriptStruct* SolverType = FindObject<UScriptStruct>(nullptr, *InIKRigSolverType);
	if (!SolverType)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddSolver"), FString::Printf(TEXT("Solver type was not found: %s. GetSolverTypes() lists the types that can be added."), *InIKRigSolverType));
		return INDEX_NONE;
	}

	return AddSolver(SolverType);
}

bool UIKRigController::SetBoneExcluded(const FName BoneName, const bool bExclude) const
{
	// does bone exist?
	const int32 BoneIndex = Asset->Skeleton.GetBoneIndexFromName(BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("SetBoneExcluded"), IKRigControllerPrivate::UnknownBone(BoneName));
		return false;
	}

	// already excluded?
	const bool bIsExcluded = Asset->Skeleton.ExcludedBones.Contains(BoneName);
	if (bIsExcluded == bExclude)
	{
		return false; // (don't spam warning)
	}

	FScopedTransaction Transaction(LOCTEXT("SetBoneExcluded_Label", "Set Bone Excluded"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	if (bExclude)
	{
		Asset->Skeleton.ExcludedBones.Add(BoneName);
	}
	else
	{
		Asset->Skeleton.ExcludedBones.Remove(BoneName);
	}
	return true;
}

bool UIKRigController::GetBoneExcluded(const FName BoneName) const
{
	return Asset->Skeleton.ExcludedBones.Contains(BoneName);
}

FTransform UIKRigController::GetRefPoseTransformOfBone(const FName BoneName) const
{	
	const int32 BoneIndex = Asset->Skeleton.GetBoneIndexFromName(BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetRefPoseTransformOfBone"), IKRigControllerPrivate::UnknownBone(BoneName));
		return FTransform::Identity;
	}

	return Asset->Skeleton.RefPoseGlobal[BoneIndex];
}

// -------------------------------------------------------
// SOLVERS
//

int32 UIKRigController::AddSolver(UScriptStruct* InIKRigSolverType) const
{
	check(Asset)

	if (!InIKRigSolverType)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddSolver"), TEXT("No solver type was given."));
		return INDEX_NONE;
	}

	if (!InIKRigSolverType->IsChildOf(FIKRigSolverBase::StaticStruct()))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddSolver"), FString::Printf(TEXT("%s is not a solver type: it must derive from FIKRigSolverBase."), *InIKRigSolverType->GetPathName()));
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddSolver_Label", "Add Solver"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	const int32 NewSolverIndex = Asset->SolverStack.Emplace(InIKRigSolverType);
	return NewSolverIndex;
}

bool UIKRigController::RemoveSolver(const int32 SolverIndex) const
{
	check(Asset)
	
	if (!Asset->SolverStack.IsValidIndex(SolverIndex))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RemoveSolver"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveSolver_Label", "Remove Solver"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Asset->SolverStack.RemoveAt(SolverIndex);
	return true;
}

bool UIKRigController::MoveSolverInStack(int32 SolverToMoveIndex, int32 TargetSolverIndex) const
{
	if (!Asset->SolverStack.IsValidIndex(SolverToMoveIndex))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("MoveSolverInStack"), IKRigControllerPrivate::NoSolverAtIndex(SolverToMoveIndex));
		return false;
	}

	// allow a target 1 greater than the last element (for dragging below last element of list)
	if (TargetSolverIndex > Asset->SolverStack.Num() || TargetSolverIndex < 0)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("MoveSolverInStack"),
			FString::Printf(TEXT("%d is not a position in the stack of %d solvers."), TargetSolverIndex, Asset->SolverStack.Num()));
		return false;
	}

	if (SolverToMoveIndex == TargetSolverIndex)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Solver not moved. Source and target index cannot be the same.");
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ReorderSolver_Label", "Reorder Solvers"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	
	// extract the element to move
	FInstancedStruct MovedSolver = MoveTemp(Asset->SolverStack[SolverToMoveIndex]);
	// Remove the element without shrinking the array
	Asset->SolverStack.RemoveAt(SolverToMoveIndex, 1, EAllowShrinking::No);
	// Insert at the corrected TargetIndex
	Asset->SolverStack.Insert(MoveTemp(MovedSolver), TargetSolverIndex);
	
	return true;
}

bool UIKRigController::SetSolverEnabled(int32 SolverIndex, bool bIsEnabled) const
{
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("SetSolverEnabled"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return false;
	}
	
	FScopedTransaction Transaction(LOCTEXT("SetSolverEndabled_Label", "Enable/Disable Solver"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Solver->SetEnabled(bIsEnabled);
	return true;
}

bool UIKRigController::GetSolverEnabled(int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetSolverEnabled"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return false;
	}

	return Solver->IsEnabled();
}

bool UIKRigController::SetStartBone(const FName RootBoneName, int32 SolverIndex) const
{
	using namespace IKRigControllerPrivate;

	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		RefuseScriptCall(TEXT("SetStartBone"), NoSolverAtIndex(SolverIndex));
		return false; // solver doesn't exist
	}

	if (Asset->Skeleton.GetBoneIndexFromName(RootBoneName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("SetStartBone"), UnknownBone(RootBoneName));
		return false; // bone doesn't exist
	}

	if (!Solver->UsesStartBone())
	{
		RefuseScriptCall(TEXT("SetStartBone"), FString::Printf(TEXT("The solver at index %d (%s) has no start bone."), SolverIndex, *Solver->GetNiceName().ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetStartBone_Label", "Set Start Bone"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Solver->SetStartBone(RootBoneName);
	return true;
}

FName UIKRigController::GetStartBone(int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetStartBone"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return NAME_None; // solver doesn't exist
	}

	return Solver->GetStartBone();
}

bool UIKRigController::SetEndBone(const FName EndBoneName, int32 SolverIndex) const
{
	using namespace IKRigControllerPrivate;

	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		RefuseScriptCall(TEXT("SetEndBone"), NoSolverAtIndex(SolverIndex));
		return false; // solver doesn't exist
	}

	if (Asset->Skeleton.GetBoneIndexFromName(EndBoneName) == INDEX_NONE)
	{
		RefuseScriptCall(TEXT("SetEndBone"), UnknownBone(EndBoneName));
		return false; // bone doesn't exist
	}

	if (!Solver->UsesEndBone())
	{
		RefuseScriptCall(TEXT("SetEndBone"), FString::Printf(TEXT("The solver at index %d (%s) has no end bone."), SolverIndex, *Solver->GetNiceName().ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetEndBone_Label", "Set End Bone"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	Solver->SetEndBone(EndBoneName);
	return true;
}

FName UIKRigController::GetEndBone(int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetEndBone"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return NAME_None; // solver doesn't exist
	}

	return Solver->GetEndBone();
}

UIKRigSolverControllerBase* UIKRigController::GetSolverController(int32 SolverIndex)
{
	FIKRigSolverBase* SolverAtIndex = GetSolverAtIndex(SolverIndex);
	if (!SolverAtIndex)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("GetSolverController"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return nullptr;
	}

	UIKRigSolverControllerBase* SolverController = SolverAtIndex->GetSolverController(this);
	if (SolverController)
	{
		// so the controller's setters mark this rig as modified and re-initialize it, like the edits made through this controller
		SolverController->OwningIKRig = Asset;
		SolverController->OnSolverEdited = [WeakThis = TWeakObjectPtr<const UIKRigController>(this)]()
		{
			if (const UIKRigController* RigController = WeakThis.Get())
			{
				FScopedReinitializeIKRig Reinitialize(RigController);
			}
		};
	}
	return SolverController;
}

int32 UIKRigController::GetIndexOfSolver(UIKRigSolverControllerBase* InController)
{
	// a controller whose solver is gone could otherwise match a new solver made at the same address
	if (!InController || InController->bSolverDestroyed || InController->OwningIKRig.IsStale(true))
	{
		return INDEX_NONE;
	}
	
	for (int32 SolverIndex = 0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		if (GetSolverAtIndex(SolverIndex) == InController->SolverToControl)
		{
			return SolverIndex;
		}
	}
	
	return INDEX_NONE;
}

const TArray<FIKRigSolverBase*> UIKRigController::GetSolverArray() const
{
	TArray<FIKRigSolverBase*> SolverPointers;
	for (int32 SolverIndex = 0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		SolverPointers.Add(GetSolverAtIndex(SolverIndex));
	}
	return MoveTemp(SolverPointers);
}

FString UIKRigController::GetSolverUniqueName(int32 SolverIndex) const
{
	check(Asset)
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		checkNoEntry()
		return "";
	}

	return FString::FromInt(SolverIndex+1) + " - " + Solver->GetNiceName().ToString();

}

TArray<FString> UIKRigController::GetSolverTypes() const
{
	// the same types the editor offers when adding a solver: native structs derived from the solver base
	TArray<FString> SolverTypes;
	for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
	{
		const UScriptStruct* Struct = *StructIt;
		if (Struct == FIKRigSolverBase::StaticStruct() || !Struct->IsNative() || !Struct->IsChildOf(FIKRigSolverBase::StaticStruct()))
		{
			continue;
		}
		SolverTypes.Add(Struct->GetPathName());
	}
	SolverTypes.Sort();
	return SolverTypes;
}

FString UIKRigController::GetSolverType(int32 SolverIndex) const
{
	const FInstancedStruct* Solver = GetSolverStructAtIndex(SolverIndex);
	if (!Solver || !Solver->GetScriptStruct())
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot get the solver type. No solver at index %d.", SolverIndex);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetSolverType: Solver does not exist at index %d."), SolverIndex));
		return FString();
	}

	return Solver->GetScriptStruct()->GetPathName();
}

FString UIKRigController::GetSolverName(int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot get the solver name. No solver at index %d.", SolverIndex);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetSolverName: Solver does not exist at index %d."), SolverIndex));
		return FString();
	}

	return Solver->GetNiceName().ToString();
}

int32 UIKRigController::GetNumSolvers() const
{
	check(Asset)
	return Asset->SolverStack.Num();
}

FIKRigSolverBase* UIKRigController::GetSolverAtIndex(int32 Index) const
{
	check(Asset)

	if (Asset->SolverStack.IsValidIndex(Index))
	{
		return Asset->SolverStack[Index].GetMutablePtr<FIKRigSolverBase>();
	}
	
	return nullptr;
}

FInstancedStruct* UIKRigController::GetSolverStructAtIndex(int32 Index) const
{
	check(Asset)

	if (Asset->SolverStack.IsValidIndex(Index))
	{
		return &Asset->SolverStack[Index];
	}
	
	return nullptr;
}

int32 UIKRigController::GetIndexOfSolver(FIKRigSolverBase* Solver) const
{
	for (int32 SolverIndex = 0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		if (GetSolverAtIndex(SolverIndex) == Solver)
		{
			return SolverIndex;
		}
	}
	
	return INDEX_NONE;
}

// -------------------------------------------------------
// GOALS
//

FName UIKRigController::AddNewGoal(const FName GoalName, const FName BoneName) const
{
	// None means "no goal" (chains, solvers), so a goal cannot have it as its name
	if (GoalName.IsNone())
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddNewGoal"), TEXT("A goal needs a name."));
		return NAME_None;
	}

	// does goal already exist?
	if (GetGoalIndex(GoalName) != INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddNewGoal"), FString::Printf(TEXT("A goal named %s already exists."), *GoalName.ToString()));
		return NAME_None;
	}

	// does this bone exist?
	const int32 BoneIndex = Asset->Skeleton.GetBoneIndexFromName(BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("AddNewGoal"), IKRigControllerPrivate::UnknownBone(BoneName));
		return NAME_None;
	}
	
	FScopedTransaction Transaction(LOCTEXT("AddNewGoal_Label", "Add New Goal"));
	FScopedReinitializeIKRig Reinitialize(this, true /*bGoalsChanged*/);
	Asset->Modify();

	// only transact the goal if the asset is transactional, otherwise undo destroys the goal but cannot restore the asset's goal array (ie, transient procedural rigs)
	const EObjectFlags GoalFlags = Asset->HasAnyFlags(RF_Transactional) ? RF_Transactional : RF_NoFlags;
	UIKRigEffectorGoal* NewGoal = NewObject<UIKRigEffectorGoal>(Asset, UIKRigEffectorGoal::StaticClass(), NAME_None, GoalFlags);
	NewGoal->BoneName = BoneName;
	NewGoal->GoalName = GoalName;
	Asset->Goals.Add(NewGoal);

	// set initial transform
	NewGoal->InitialTransform = IKRigControllerPrivate::GetRefPoseGlobal(Asset->Skeleton, NewGoal->BoneName);
	NewGoal->CurrentTransform = NewGoal->InitialTransform;
	
	return NewGoal->GoalName;
}

bool UIKRigController::RemoveGoal(const FName GoalName) const
{
	const int32 GoalIndex = GetGoalIndex(GoalName);
	if (GoalIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RemoveGoal"), IKRigControllerPrivate::UnknownGoal(GoalName));
		return false; // can't remove goal we don't have
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveGoal_Label", "Remove Goal"));
	FScopedReinitializeIKRig Reinitialize(this, true /*bGoalsChanged*/);
	Asset->Modify();
	
	// remove from all the solvers
	const FName GoalToRemove = Asset->Goals[GoalIndex]->GoalName;
	for (int32 SolverIndex=0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
		Solver->OnGoalRemoved(GoalToRemove);
	}

	// remove from core system
	Asset->Goals.RemoveAt(GoalIndex);

	// clean any retarget chains that might reference the missing goal
	for (FBoneChain& BoneChain : Asset->RetargetDefinition.BoneChains)
	{
		if (BoneChain.IKGoalName == GoalName)
		{
			BoneChain.IKGoalName = NAME_None;
		}
	}

	return true;
}

FName UIKRigController::RenameGoal(const FName OldName, const FName PotentialNewName) const
{
	if (OldName == PotentialNewName)
	{
		return OldName; // skipping renaming the same name
	}
	
	const int32 GoalIndex = GetGoalIndex(OldName);
	if (GoalIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RenameGoal"), IKRigControllerPrivate::UnknownGoal(OldName));
		return NAME_None; // can't rename goal we don't have
	}
	
	// sanitize the potential new name
	FString CleanName = PotentialNewName.IsNone() ? FString() : PotentialNewName.ToString();
	SanitizeGoalName(CleanName);
	// None means "no goal" (chains, solvers), so a goal cannot be renamed to it
	if (CleanName.IsEmpty() || FName(CleanName).IsNone())
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("RenameGoal"), TEXT("A goal needs a name."));
		return NAME_None;
	}
	// make the name unique
	const FName NewName = GetUniqueGoalName(FName(CleanName));
	
	FScopedTransaction Transaction(LOCTEXT("RenameGoal_Label", "Rename Goal"));
	FScopedReinitializeIKRig Reinitialize(this, true /*bGoalsChanged*/);
	Asset->Modify();

	// rename in core
	Asset->Goals[GoalIndex]->Modify();
	Asset->Goals[GoalIndex]->GoalName = NewName;

	// update any retarget chains that might reference the goal
	for (FBoneChain& BoneChain : Asset->RetargetDefinition.BoneChains)
	{
		if (BoneChain.IKGoalName == OldName)
		{
			BoneChain.IKGoalName = NewName;
		}
	}

	// rename in solvers
	for (int32 SolverIndex=0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
		Solver->OnGoalRenamed(OldName, NewName);
	}

	return NewName;
}

FName UIKRigController::GetUniqueGoalName(const FName NameToMakeUnique) const
{
	auto IsNameBeingUsed = [this](const FName NameToTry) -> bool
	{
		// check if this goal already exists (case sensitive)
		int32 ExistingGoalIndex = GetGoalIndex(NameToTry, ENameCase::IgnoreCase);
		return ExistingGoalIndex != INDEX_NONE;
	};

	// check if name is already unique
	if (!IsNameBeingUsed(NameToMakeUnique))
	{
		return NameToMakeUnique; 
	}
	
	// keep concatenating an incremented integer suffix until name is unique
	int32 Number = NameToMakeUnique.GetNumber() + 1;
	while(IsNameBeingUsed(FName(NameToMakeUnique, Number)))
	{
		Number++;
	}

	return FName(NameToMakeUnique, Number);
}

bool UIKRigController::ModifyGoal(const FName GoalName) const
{
	if (UIKRigEffectorGoal* Goal = GetGoal(GoalName))
	{
		Goal->Modify();
		return true;
	}
	
	return false;
}

bool UIKRigController::SetGoalBone(const FName GoalName, const FName NewBoneName) const
{
	const int32 GoalIndex = GetGoalIndex(GoalName);
	if (GoalIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("SetGoalBone"), IKRigControllerPrivate::UnknownGoal(GoalName));
		return false; // goal doesn't exist in the rig
	}

	const int32 BoneIndex = GetIKRigSkeleton().GetBoneIndexFromName(NewBoneName);
	if (BoneIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("SetGoalBone"), IKRigControllerPrivate::UnknownBone(NewBoneName));
		return false; // bone does not exist in the skeleton
	}

	if (GetBoneForGoal(GoalName) == NewBoneName)
	{
		return false; // goal is already using this bone
	}
	
	FScopedTransaction Transaction(LOCTEXT("SetGoalBone_Label", "Set Goal Bone"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();

	// update goal's bone name and it's initial transform
	TObjectPtr<UIKRigEffectorGoal> Goal = Asset->Goals[GoalIndex]; 
	Goal->Modify();
	Goal->BoneName = NewBoneName;
	Goal->InitialTransform = IKRigControllerPrivate::GetRefPoseGlobal(Asset->Skeleton, NewBoneName);
	
	// update in solvers
	for (int32 SolverIndex=0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
		Solver->OnGoalMovedToDifferentBone(GoalName, NewBoneName);
	}

	return true;
}

FName UIKRigController::GetBoneForGoal(const FName GoalName) const
{
	for (const UIKRigEffectorGoal* Goal : Asset->Goals)
	{
		if (Goal->GoalName == GoalName)
		{
			return Goal->BoneName;
		}
	}

	IKRigControllerPrivate::RefuseScriptCall(TEXT("GetBoneForGoal"), IKRigControllerPrivate::UnknownGoal(GoalName));
	return NAME_None;
}

FName UIKRigController::GetGoalNameForBone(const FName BoneName) const
{
	const TArray<UIKRigEffectorGoal*>& AllGoals = GetAllGoals();
	for (UIKRigEffectorGoal* Goal : AllGoals)
	{
		if (Goal->BoneName == BoneName)
		{
			return Goal->GoalName;
		}
	}

	return NAME_None;
}

bool UIKRigController::ConnectGoalToSolver(const FName GoalName, int32 SolverIndex) const
{
	// get index of the goal with this name
	const int32 GoalIndex = GetGoalIndex(GoalName);
	
	// can't add goal that is not present
	if (GoalIndex == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("ConnectGoalToSolver"), IKRigControllerPrivate::UnknownGoal(GoalName));
		return false;
	}

	// can't add goal to a solver with an invalid index
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("ConnectGoalToSolver"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ConnectGoalSolver_Label", "Connect Goal to Solver"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	const UIKRigEffectorGoal& Goal = *GetGoal(GoalName);
	Solver->AddGoal(Goal);
	return true;
}

bool UIKRigController::DisconnectGoalFromSolver(const FName GoalToRemove, int32 SolverIndex) const
{
	// can't remove goal that is not present in the core
	if (GetGoalIndex(GoalToRemove) == INDEX_NONE)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("DisconnectGoalFromSolver"), IKRigControllerPrivate::UnknownGoal(GoalToRemove));
		return false;
	}

	// can't remove goal from a solver with an invalid index
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("DisconnectGoalFromSolver"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex));
		return false;
	}

	// a goal that is not connected has nothing to disconnect
	if (!IsGoalConnectedToSolver(GoalToRemove, SolverIndex))
	{
		IKRigControllerPrivate::RefuseScriptCall(TEXT("DisconnectGoalFromSolver"),
			FString::Printf(TEXT("Goal %s is not connected to the solver at index %d."), *GoalToRemove.ToString(), SolverIndex));
		return false;
	}

    FScopedTransaction Transaction(LOCTEXT("DisconnectGoalSolver_Label", "Disconnect Goal from Solver"));
	FScopedReinitializeIKRig Reinitialize(this);
	Asset->Modify();
	
	Solver->OnGoalRemoved(GoalToRemove);
	return true;
}

bool UIKRigController::IsGoalConnectedToSolver(const FName GoalName, int32 SolverIndex) const
{
	const FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		// the editor polls this for its rows, so a row that outlives its solver for a frame does not log
		IKRigControllerPrivate::RefuseScriptCall(TEXT("IsGoalConnectedToSolver"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex), false);
		return false;
	}

	TSet<FName> RequiredGoals;
	Solver->GetRequiredGoals(RequiredGoals);

	return RequiredGoals.Contains(GoalName);
}

bool UIKRigController::IsGoalConnectedToAnySolver(const FName GoalName) const
{
	TSet<FName> RequiredGoals;
	for (int32 SolverIndex=0; SolverIndex<Asset->SolverStack.Num(); SolverIndex++)
	{
		GetSolverAtIndex(SolverIndex)->GetRequiredGoals(RequiredGoals);
	}

	return RequiredGoals.Contains(GoalName);
}

const TArray<UIKRigEffectorGoal*>& UIKRigController::GetAllGoals() const
{
	return Asset->Goals;
}

UIKRigEffectorGoal* UIKRigController::GetGoal(const FName GoalName) const
{
	const int32 GoalIndex = GetGoalIndex(GoalName);
	if (GoalIndex == INDEX_NONE)
	{
		return nullptr;
	}
	
	return Asset->Goals[GoalIndex];
}

UObject* UIKRigController::GetGoalSettingsForSolver(const FName GoalName, int32 SolverIndex) const
{
	const FString Message = TEXT("GetGoalSettingsForSolver: This function is deprecated and returns nothing. Each solver has its own controller now: call GetSolverController(SolverIndex), then GetGoalSettings(GoalName) on it (in Python, get_solver_controller(solver_index).get_goal_settings(goal_name)).");
	UE_LOGF(LogIKRigEditor, Warning, "%ls", *Message);
	UKismetSystemLibrary::RaiseScriptError(Message);
	return nullptr;
}

bool UIKRigController::DoesSolverHaveCustomGoalSettings(const FName GoalName, int32 SolverIndex) const
{
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		// the editor polls this for its rows, so a row that outlives its solver for a frame does not log
		IKRigControllerPrivate::RefuseScriptCall(TEXT("DoesSolverHaveCustomGoalSettings"), IKRigControllerPrivate::NoSolverAtIndex(SolverIndex), false);
		return false;
	}

	return Solver->GetGoalSettings(GoalName) != nullptr;
}

TArray<FName> UIKRigController::GetGoalsWithSettings(int32 SolverIndex) const
{
	FIKRigSolverBase* Solver = GetSolverAtIndex(SolverIndex);
	if (!Solver)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Cannot list goals with settings. No solver at index %d.", SolverIndex);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetGoalsWithSettings: Solver does not exist at index %d."), SolverIndex));
		return TArray<FName>();
	}

	TArray<FName> GoalsWithSettings;
	if (!Solver->UsesCustomGoalSettings())
	{
		return GoalsWithSettings; // this solver keeps no settings per goal
	}

	for (const UIKRigEffectorGoal* Goal : Asset->Goals)
	{
		if (Goal && Solver->GetGoalSettings(Goal->GoalName))
		{
			GoalsWithSettings.Add(Goal->GoalName);
		}
	}
	return GoalsWithSettings;
}

FTransform UIKRigController::GetGoalCurrentTransform(const FName GoalName) const
{
	if(const UIKRigEffectorGoal* Goal = GetGoal(GoalName))
	{
		return Goal->CurrentTransform;
	}

	// no goal with that name
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetGoalCurrentTransform: Goal does not exist: %s."), *GoalName.ToString()));
	return FTransform::Identity;
}

void UIKRigController::SetGoalCurrentTransform(const FName GoalName, const FTransform& Transform) const
{
	UIKRigEffectorGoal* Goal = GetGoal(GoalName);
	if (!Goal)
	{
		// this used to be a check() that took the editor down, so a script is told as well
		UE_LOGF(LogIKRigEditor, Warning, "Cannot set the goal transform. Goal does not exist: %ls.", *GoalName.ToString());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetGoalCurrentTransform: Goal does not exist: %s."), *GoalName.ToString()));
		return;
	}

	Goal->Modify();
	Goal->CurrentTransform = Transform;
}

void UIKRigController::ResetGoalTransforms() const
{
	FScopedTransaction Transaction(LOCTEXT("ResetGoalTransforms", "Reset All Goal Transforms"));
	
	for (UIKRigEffectorGoal* Goal : Asset->Goals)
    {
		Goal->Modify();
    	const FTransform InitialTransform = IKRigControllerPrivate::GetRefPoseGlobal(Asset->Skeleton, Goal->BoneName);
    	Goal->InitialTransform = InitialTransform;
		Goal->CurrentTransform = InitialTransform;
    }
}

void UIKRigController::ResetInitialGoalTransforms() const
{
	for (UIKRigEffectorGoal* Goal : Asset->Goals)
	{
		// an undo can leave a goal entry that garbage collection then nulls (the IK Rig processor skips these too)
		if (!Goal)
		{
			continue;
		}

		// record the current delta relative to the current bone
		FTransform Delta = Goal->CurrentTransform.GetRelativeTransform(Goal->InitialTransform);
		// get the initial transform based on the ref pose of the bone it's attached to
		const FTransform NewInitialTransform = IKRigControllerPrivate::GetRefPoseGlobal(Asset->Skeleton, Goal->BoneName);
		// update the initial transform
		Goal->InitialTransform = NewInitialTransform;
		// reapply the delta
		Goal->CurrentTransform = Delta * NewInitialTransform;
	}
}

void UIKRigController::SanitizeGoalName(FString& InOutName)
{
	for (int32 i = 0; i < InOutName.Len(); ++i)
	{
		TCHAR& C = InOutName[i];

		const bool bGoodChar =
            ((C >= 'A') && (C <= 'Z')) || ((C >= 'a') && (C <= 'z')) ||		// A-Z (upper and lowercase) anytime
            (C == '_') || (C == '-') || (C == '.') ||						// _  - . anytime
            ((i > 0) && (C >= '0') && (C <= '9'));							// 0-9 after the first character

		if (!bGoodChar)
		{
			C = '_';
		}
	}

	// FIXME magic numbers should actually mean something
	static constexpr int32 MaxNameLength = 100;
	if (InOutName.Len() > MaxNameLength)
	{
		InOutName.LeftChopInline(InOutName.Len() - MaxNameLength);
	}
}

int32 UIKRigController::GetGoalIndex(const FName InGoalName, const ENameCase CompareMethod) const
{
	return Asset->Goals.IndexOfByPredicate([&](const TObjectPtr<UIKRigEffectorGoal>& Goal)
	{
		return Goal->GoalName.IsEqual(InGoalName, CompareMethod); 
	});
}

void UIKRigController::BroadcastGoalsChange() const
{
	if(ensure(Asset))
	{
		static const FName GoalsPropName = GET_MEMBER_NAME_CHECKED(UIKRigDefinition, Goals);
		if (FProperty* GoalProperty = UIKRigDefinition::StaticClass()->FindPropertyByName(GoalsPropName) )
		{
			FPropertyChangedEvent GoalPropertyChangedEvent(GoalProperty);
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Asset, GoalPropertyChangedEvent);
		}	
	}
}

void UIKRigController::BroadcastNeedsReinitialized() const
{
	// initialize all solvers
	const FIKRigSkeleton& IKRigSkeleton = GetIKRigSkeleton();
	const TArray<FIKRigSolverBase*> Solvers = GetSolverArray(); 
	for (FIKRigSolverBase* Solver: Solvers)
	{
		// an entry whose solver type is missing (ValidateIKRig reports it) has no solver
		if (Solver)
		{
			Solver->Initialize(IKRigSkeleton);
		}
	}

	// ensure goals are using initial transforms from the current mesh 
	ResetInitialGoalTransforms();

	// inform outside systems
	IKRigNeedsInitialized.Broadcast(GetAsset());
}

#undef LOCTEXT_NAMESPACE
