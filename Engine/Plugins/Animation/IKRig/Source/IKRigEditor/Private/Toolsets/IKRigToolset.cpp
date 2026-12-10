// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolsets/IKRigToolset.h"
#include "Toolsets/IKRigToolsetUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRigToolset)

namespace Tools = UE::IKRigEditor::Private::Toolsets;

UIKRigDefinition* UIKRigToolset::CreateIKRig(const FString& InPackagePath, const FString& InAssetName)
{
	return UIKRigDefinitionFactory::CreateNewIKRigAsset(InPackagePath, InAssetName);
}

bool UIKRigToolset::SetSkeletalMesh(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMesh)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetSkeletalMesh"), true);
	if (!Controller)
	{
		return {};
	}
	if (!Tools::CheckReadable(SkeletalMesh, TEXT("SetSkeletalMesh")))
	{
		return {};
	}
	return Controller->SetSkeletalMesh(SkeletalMesh);
}

USkeletalMesh* UIKRigToolset::GetSkeletalMesh(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetSkeletalMesh"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSkeletalMesh();
}

bool UIKRigToolset::IsSkeletalMeshCompatible(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMeshToCheck)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("IsSkeletalMeshCompatible"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->IsSkeletalMeshCompatible(SkeletalMeshToCheck);
}

FIKRigValidationReport UIKRigToolset::ValidateIKRig(UIKRigDefinition* IKRig, USkeletalMesh* SkeletalMesh)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ValidateIKRig"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->ValidateIKRig(SkeletalMesh);
}

int32 UIKRigToolset::AddSolver(UIKRigDefinition* IKRig, const FString InIKRigSolverType)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("AddSolver"), true);
	if (!Controller)
	{
		return INDEX_NONE;
	}
	return Controller->AddSolver(InIKRigSolverType);
}

bool UIKRigToolset::RemoveSolver(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RemoveSolver"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveSolver(SolverIndex);
}

int32 UIKRigToolset::GetNumSolvers(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetNumSolvers"), false);
	if (!Controller)
	{
		return INDEX_NONE;
	}
	return Controller->GetNumSolvers();
}

bool UIKRigToolset::MoveSolverInStack(UIKRigDefinition* IKRig, int32 SolverToMoveIndex, int32 TargetSolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("MoveSolverInStack"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->MoveSolverInStack(SolverToMoveIndex, TargetSolverIndex);
}

bool UIKRigToolset::SetSolverEnabled(UIKRigDefinition* IKRig, int32 SolverIndex, bool bIsEnabled)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetSolverEnabled"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetSolverEnabled(SolverIndex, bIsEnabled);
}

bool UIKRigToolset::GetSolverEnabled(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetSolverEnabled"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverEnabled(SolverIndex);
}

bool UIKRigToolset::SetStartBone(UIKRigDefinition* IKRig, const FName RootBoneName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetStartBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetStartBone(RootBoneName, SolverIndex);
}

FName UIKRigToolset::GetStartBone(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetStartBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetStartBone(SolverIndex);
}

bool UIKRigToolset::SetEndBone(UIKRigDefinition* IKRig, const FName EndBoneName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetEndBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetEndBone(EndBoneName, SolverIndex);
}

FName UIKRigToolset::GetEndBone(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetEndBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetEndBone(SolverIndex);
}

TArray<FString> UIKRigToolset::GetSolverTypes(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetSolverTypes"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverTypes();
}

FString UIKRigToolset::GetSolverType(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetSolverType"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverType(SolverIndex);
}

FString UIKRigToolset::GetSolverName(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetSolverName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverName(SolverIndex);
}

FName UIKRigToolset::AddNewGoal(UIKRigDefinition* IKRig, const FName GoalName, const FName BoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("AddNewGoal"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddNewGoal(GoalName, BoneName);
}

bool UIKRigToolset::RemoveGoal(UIKRigDefinition* IKRig, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RemoveGoal"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveGoal(GoalName);
}

FName UIKRigToolset::RenameGoal(UIKRigDefinition* IKRig, const FName OldName, const FName PotentialNewName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RenameGoal"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RenameGoal(OldName, PotentialNewName);
}

bool UIKRigToolset::SetGoalBone(UIKRigDefinition* IKRig, const FName GoalName, const FName NewBoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetGoalBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetGoalBone(GoalName, NewBoneName);
}

FName UIKRigToolset::GetBoneForGoal(UIKRigDefinition* IKRig, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetBoneForGoal"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBoneForGoal(GoalName);
}

FName UIKRigToolset::GetGoalNameForBone(UIKRigDefinition* IKRig, const FName BoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetGoalNameForBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetGoalNameForBone(BoneName);
}

bool UIKRigToolset::ConnectGoalToSolver(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ConnectGoalToSolver"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ConnectGoalToSolver(GoalName, SolverIndex);
}

bool UIKRigToolset::DisconnectGoalFromSolver(UIKRigDefinition* IKRig, const FName GoalToRemove, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("DisconnectGoalFromSolver"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->DisconnectGoalFromSolver(GoalToRemove, SolverIndex);
}

bool UIKRigToolset::IsGoalConnectedToSolver(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("IsGoalConnectedToSolver"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->IsGoalConnectedToSolver(GoalName, SolverIndex);
}

bool UIKRigToolset::IsGoalConnectedToAnySolver(UIKRigDefinition* IKRig, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("IsGoalConnectedToAnySolver"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->IsGoalConnectedToAnySolver(GoalName);
}

bool UIKRigToolset::DoesSolverHaveCustomGoalSettings(UIKRigDefinition* IKRig, const FName GoalName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("DoesSolverHaveCustomGoalSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->DoesSolverHaveCustomGoalSettings(GoalName, SolverIndex);
}

TArray<FName> UIKRigToolset::GetGoalsWithSettings(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetGoalsWithSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetGoalsWithSettings(SolverIndex);
}

FTransform UIKRigToolset::GetGoalCurrentTransform(UIKRigDefinition* IKRig, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetGoalCurrentTransform"), false);
	if (!Controller)
	{
		return FTransform::Identity;
	}
	return Controller->GetGoalCurrentTransform(GoalName);
}

void UIKRigToolset::SetGoalCurrentTransform(UIKRigDefinition* IKRig, const FName GoalName, const FTransform& Transform)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetGoalCurrentTransform"), true);
	if (!Controller)
	{
		return;
	}
	Controller->SetGoalCurrentTransform(GoalName, Transform);
}

void UIKRigToolset::ResetGoalTransforms(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ResetGoalTransforms"), true);
	if (!Controller)
	{
		return;
	}
	Controller->ResetGoalTransforms();
}

bool UIKRigToolset::SetBoneExcluded(UIKRigDefinition* IKRig, const FName BoneName, const bool bExclude)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetBoneExcluded"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetBoneExcluded(BoneName, bExclude);
}

bool UIKRigToolset::GetBoneExcluded(UIKRigDefinition* IKRig, const FName BoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetBoneExcluded"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBoneExcluded(BoneName);
}

bool UIKRigToolset::AddBoneSetting(UIKRigDefinition* IKRig, const FName BoneName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("AddBoneSetting"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddBoneSetting(BoneName, SolverIndex);
}

bool UIKRigToolset::RemoveBoneSetting(UIKRigDefinition* IKRig, const FName BoneName, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RemoveBoneSetting"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveBoneSetting(BoneName, SolverIndex);
}

bool UIKRigToolset::DoesBoneHaveSettings(UIKRigDefinition* IKRig, const FName BoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("DoesBoneHaveSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->DoesBoneHaveSettings(BoneName);
}

TArray<FName> UIKRigToolset::GetBonesWithSettings(UIKRigDefinition* IKRig, int32 SolverIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetBonesWithSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBonesWithSettings(SolverIndex);
}

FTransform UIKRigToolset::GetRefPoseTransformOfBone(UIKRigDefinition* IKRig, const FName BoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRefPoseTransformOfBone"), false);
	if (!Controller)
	{
		return FTransform::Identity;
	}
	return Controller->GetRefPoseTransformOfBone(BoneName);
}

FName UIKRigToolset::AddRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const FName StartBoneName, const FName EndBoneName, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("AddRetargetChain"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddRetargetChain(ChainName, StartBoneName, EndBoneName, GoalName);
}

bool UIKRigToolset::RemoveRetargetChain(UIKRigDefinition* IKRig, const FName ChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RemoveRetargetChain"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveRetargetChain(ChainName);
}

FName UIKRigToolset::RenameRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const FName NewChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("RenameRetargetChain"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RenameRetargetChain(ChainName, NewChainName);
}

bool UIKRigToolset::SetRetargetChainStartBone(UIKRigDefinition* IKRig, const FName ChainName, const FName StartBoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetRetargetChainStartBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetChainStartBone(ChainName, StartBoneName);
}

bool UIKRigToolset::SetRetargetChainEndBone(UIKRigDefinition* IKRig, const FName ChainName, const FName EndBoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetRetargetChainEndBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetChainEndBone(ChainName, EndBoneName);
}

bool UIKRigToolset::SetRetargetChainGoal(UIKRigDefinition* IKRig, const FName ChainName, const FName GoalName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetRetargetChainGoal"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetChainGoal(ChainName, GoalName);
}

FName UIKRigToolset::GetRetargetChainGoal(UIKRigDefinition* IKRig, const FName ChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetChainGoal"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetChainGoal(ChainName);
}

FName UIKRigToolset::GetRetargetChainStartBone(UIKRigDefinition* IKRig, const FName ChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetChainStartBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetChainStartBone(ChainName);
}

FName UIKRigToolset::GetRetargetChainEndBone(UIKRigDefinition* IKRig, const FName ChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetChainEndBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetChainEndBone(ChainName);
}

TArray<FBoneChain> UIKRigToolset::GetRetargetChains(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetChains"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetChains();
}

void UIKRigToolset::SortRetargetChains(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SortRetargetChains"), true);
	if (!Controller)
	{
		return;
	}
	Controller->SortRetargetChains();
}

void UIKRigToolset::MoveRetargetChain(UIKRigDefinition* IKRig, const FName ChainName, const int32 NewIndex)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("MoveRetargetChain"), true);
	if (!Controller)
	{
		return;
	}
	Controller->MoveRetargetChain(ChainName, NewIndex);
}

FName UIKRigToolset::MirrorRetargetChain(UIKRigDefinition* IKRig, const FName ChainName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("MirrorRetargetChain"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->MirrorRetargetChain(ChainName);
}

bool UIKRigToolset::SetRetargetRoot(UIKRigDefinition* IKRig, const FName RootBoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetRetargetRoot"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetRoot(RootBoneName);
}

FName UIKRigToolset::GetRetargetRoot(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetRoot"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetRoot();
}

bool UIKRigToolset::SetRootMotionBone(UIKRigDefinition* IKRig, const FName RootBoneName)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("SetRootMotionBone"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRootMotionBone(RootBoneName);
}

FName UIKRigToolset::GetRootMotionBone(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRootMotionBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRootMotionBone();
}

bool UIKRigToolset::ApplyAutoGeneratedRetargetDefinition(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ApplyAutoGeneratedRetargetDefinition"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ApplyAutoGeneratedRetargetDefinition();
}

bool UIKRigToolset::ApplyAutoFBIK(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ApplyAutoFBIK"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ApplyAutoFBIK();
}

FIKRigAutoFBIKReport UIKRigToolset::ApplyAutoFBIKWithReport(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ApplyAutoFBIKWithReport"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ApplyAutoFBIKWithReport();
}

FIKRigCharacterizationReport UIKRigToolset::GetCharacterizationReport(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetCharacterizationReport"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetCharacterizationReport();
}

FRetargetDefinition UIKRigToolset::GetRetargetDefinition(UIKRigDefinition* IKRig)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("GetRetargetDefinition"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetDefinition();
}

void UIKRigToolset::ApplyRetargetDefinition(UIKRigDefinition* IKRig, const FRetargetDefinition& RetargetDefinition)
{
	UIKRigController* Controller = Tools::GetIKRigController(IKRig, TEXT("ApplyRetargetDefinition"), true);
	if (!Controller)
	{
		return;
	}
	Controller->ApplyRetargetDefinition(RetargetDefinition);
}
