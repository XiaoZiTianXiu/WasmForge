// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolsets/IKRetargeterToolset.h"
#include "Toolsets/IKRigToolsetUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRetargeterToolset)

namespace Tools = UE::IKRigEditor::Private::Toolsets;

void UIKRetargeterToolset::SetIKRig(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget, UIKRigDefinition* IKRig)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetIKRig"), true);
	if (!Controller)
	{
		return;
	}
	if (!Tools::CheckReadable(IKRig, TEXT("SetIKRig")))
	{
		return;
	}
	Controller->SetIKRig(SourceOrTarget, IKRig);
}

const UIKRigDefinition* UIKRetargeterToolset::GetIKRig(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetIKRig"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetIKRig(SourceOrTarget);
}

TArray<UIKRigDefinition*> UIKRetargeterToolset::GetAllTargetIKRigs(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetAllTargetIKRigs"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetAllTargetIKRigs();
}

void UIKRetargeterToolset::SetPreviewMesh(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget, USkeletalMesh* InPreviewMesh)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetPreviewMesh"), true);
	if (!Controller)
	{
		return;
	}
	if (!Tools::CheckReadable(InPreviewMesh, TEXT("SetPreviewMesh")))
	{
		return;
	}
	Controller->SetPreviewMesh(SourceOrTarget, InPreviewMesh);
}

USkeletalMesh* UIKRetargeterToolset::GetPreviewMesh(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetPreviewMesh"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetPreviewMesh(SourceOrTarget);
}

FIKRetargeterValidationReport UIKRetargeterToolset::ValidateRetargeter(UIKRetargeter* Retargeter, USkeletalMesh* SourceMesh, USkeletalMesh* TargetMesh)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ValidateRetargeter"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->ValidateRetargeter(SourceMesh, TargetMesh);
}

int32 UIKRetargeterToolset::AddRetargetOp(UIKRetargeter* Retargeter, const FString InIKRetargetOpType)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AddRetargetOp"), true);
	if (!Controller)
	{
		return INDEX_NONE;
	}
	return Controller->AddRetargetOp(InIKRetargetOpType);
}

bool UIKRetargeterToolset::RemoveRetargetOp(UIKRetargeter* Retargeter, const int32 InOpIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemoveRetargetOp"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveRetargetOp(InOpIndex);
}

bool UIKRetargeterToolset::RemoveAllOps(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemoveAllOps"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveAllOps();
}

FName UIKRetargeterToolset::SetOpName(UIKRetargeter* Retargeter, const FName InName, const int32 InOpIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetOpName"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetOpName(InName, InOpIndex);
}

FName UIKRetargeterToolset::GetOpName(UIKRetargeter* Retargeter, const int32 InOpIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOpName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOpName(InOpIndex);
}

bool UIKRetargeterToolset::SetParentOpByName(UIKRetargeter* Retargeter, const FName InChildOpName, const FName InParentOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetParentOpByName"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetParentOpByName(InChildOpName, InParentOpName);
}

FName UIKRetargeterToolset::GetParentOpByName(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetParentOpByName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetParentOpByName(InOpName);
}

int32 UIKRetargeterToolset::GetIndexOfOpByName(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetIndexOfOpByName"), false);
	if (!Controller)
	{
		return INDEX_NONE;
	}
	return Controller->GetIndexOfOpByName(InOpName);
}

void UIKRetargeterToolset::AddDefaultOps(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AddDefaultOps"), true);
	if (!Controller)
	{
		return;
	}
	Controller->AddDefaultOps();
}

void UIKRetargeterToolset::RunOpInitialSetup(UIKRetargeter* Retargeter, const int32 InOpIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RunOpInitialSetup"), true);
	if (!Controller)
	{
		return;
	}
	Controller->RunOpInitialSetup(InOpIndex);
}

void UIKRetargeterToolset::AssignIKRigToAllOps(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget InSourceOrTarget, const UIKRigDefinition* InIKRig)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AssignIKRigToAllOps"), true);
	if (!Controller)
	{
		return;
	}
	if (!Tools::CheckReadable(InIKRig, TEXT("AssignIKRigToAllOps")))
	{
		return;
	}
	Controller->AssignIKRigToAllOps(InSourceOrTarget, InIKRig);
}

void UIKRetargeterToolset::ResetChainSettingsInAllOps(UIKRetargeter* Retargeter, const FName InTargetChainName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ResetChainSettingsInAllOps"), true);
	if (!Controller)
	{
		return;
	}
	Controller->ResetChainSettingsInAllOps(InTargetChainName);
}

int32 UIKRetargeterToolset::GetNumRetargetOps(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetNumRetargetOps"), false);
	if (!Controller)
	{
		return INDEX_NONE;
	}
	return Controller->GetNumRetargetOps();
}

bool UIKRetargeterToolset::MoveRetargetOpInStack(UIKRetargeter* Retargeter, int32 InOpToMoveIndex, int32 InTargetIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("MoveRetargetOpInStack"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->MoveRetargetOpInStack(InOpToMoveIndex, InTargetIndex);
}

bool UIKRetargeterToolset::SetRetargetOpEnabled(UIKRetargeter* Retargeter, int32 InRetargetOpIndex, bool bIsEnabled)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetRetargetOpEnabled"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetOpEnabled(InRetargetOpIndex, bIsEnabled);
}

bool UIKRetargeterToolset::GetRetargetOpEnabled(UIKRetargeter* Retargeter, int32 InRetargetOpIndex)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRetargetOpEnabled"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetOpEnabled(InRetargetOpIndex);
}

TArray<FIKRetargetOpTypeInfo> UIKRetargeterToolset::GetRetargetOpTypes(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRetargetOpTypes"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetOpTypes();
}

FString UIKRetargeterToolset::GetOpTypeByName(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOpTypeByName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOpTypeByName(InOpName);
}

TArray<FName> UIKRetargeterToolset::GetChildOpsByName(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetChildOpsByName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetChildOpsByName(InOpName);
}

void UIKRetargeterToolset::AutoMapChains(UIKRetargeter* Retargeter, const EAutoMapChainType AutoMapType, const bool bForceRemap, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AutoMapChains"), true);
	if (!Controller)
	{
		return;
	}
	Controller->AutoMapChains(AutoMapType, bForceRemap, InOpName);
}

bool UIKRetargeterToolset::SetSourceChain(UIKRetargeter* Retargeter, FName InSourceChainName, FName InTargetChainName, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetSourceChain"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetSourceChain(InSourceChainName, InTargetChainName, InOpName);
}

FName UIKRetargeterToolset::GetSourceChain(UIKRetargeter* Retargeter, const FName& InTargetChainName, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetSourceChain"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSourceChain(InTargetChainName, InOpName);
}

void UIKRetargeterToolset::ResetChainSettingsToDefault(UIKRetargeter* Retargeter, const FName InTargetChainName, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ResetChainSettingsToDefault"), true);
	if (!Controller)
	{
		return;
	}
	Controller->ResetChainSettingsToDefault(InTargetChainName, InOpName);
}

const UIKRigDefinition* UIKRetargeterToolset::GetTargetIKRigForOp(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetTargetIKRigForOp"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetTargetIKRigForOp(InOpName);
}

TArray<FName> UIKRetargeterToolset::GetOpsWithChainMaps(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOpsWithChainMaps"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOpsWithChainMaps();
}

TMap<FName, FName> UIKRetargeterToolset::GetChainMap(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetChainMap"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetChainMap(InOpName);
}

FName UIKRetargeterToolset::CreateRetargetPose(UIKRetargeter* Retargeter, const FName& NewPoseName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("CreateRetargetPose"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->CreateRetargetPose(NewPoseName, SourceOrTarget);
}

bool UIKRetargeterToolset::RemoveRetargetPose(UIKRetargeter* Retargeter, const FName& PoseToRemove, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemoveRetargetPose"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveRetargetPose(PoseToRemove, SourceOrTarget);
}

FName UIKRetargeterToolset::DuplicateRetargetPose(UIKRetargeter* Retargeter, const FName PoseToDuplicate, const FName NewName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("DuplicateRetargetPose"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->DuplicateRetargetPose(PoseToDuplicate, NewName, SourceOrTarget);
}

bool UIKRetargeterToolset::RenameRetargetPose(UIKRetargeter* Retargeter, const FName OldPoseName, const FName NewPoseName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RenameRetargetPose"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RenameRetargetPose(OldPoseName, NewPoseName, SourceOrTarget);
}

bool UIKRetargeterToolset::SetCurrentRetargetPose(UIKRetargeter* Retargeter, FName CurrentPose, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetCurrentRetargetPose"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetCurrentRetargetPose(CurrentPose, SourceOrTarget);
}

FName UIKRetargeterToolset::GetCurrentRetargetPoseName(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetCurrentRetargetPoseName"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetCurrentRetargetPoseName(SourceOrTarget);
}

TMap<FName, FIKRetargetPose> UIKRetargeterToolset::GetRetargetPoses(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRetargetPoses"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetPoses(SourceOrTarget);
}

FIKRetargetPose UIKRetargeterToolset::GetCurrentRetargetPose(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetCurrentRetargetPose"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetCurrentRetargetPose(SourceOrTarget);
}

void UIKRetargeterToolset::ResetRetargetPose(UIKRetargeter* Retargeter, const FName& PoseToReset, const TArray<FName>& BonesToReset, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ResetRetargetPose"), true);
	if (!Controller)
	{
		return;
	}
	Controller->ResetRetargetPose(PoseToReset, BonesToReset, SourceOrTarget);
}

void UIKRetargeterToolset::SetRotationOffsetForRetargetPoseBone(UIKRetargeter* Retargeter, const FName& BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SkeletonMode)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetRotationOffsetForRetargetPoseBone"), true);
	if (!Controller)
	{
		return;
	}
	Controller->SetRotationOffsetForRetargetPoseBone(BoneName, RotationOffset, SkeletonMode);
}

FQuat UIKRetargeterToolset::GetRotationOffsetForRetargetPoseBone(UIKRetargeter* Retargeter, const FName& BoneName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRotationOffsetForRetargetPoseBone"), false);
	if (!Controller)
	{
		return FQuat::Identity;
	}
	return Controller->GetRotationOffsetForRetargetPoseBone(BoneName, SourceOrTarget);
}

void UIKRetargeterToolset::SetRootOffsetInRetargetPose(UIKRetargeter* Retargeter, const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetRootOffsetInRetargetPose"), true);
	if (!Controller)
	{
		return;
	}
	Controller->SetRootOffsetInRetargetPose(TranslationOffset, SourceOrTarget);
}

FVector UIKRetargeterToolset::GetRootOffsetInRetargetPose(UIKRetargeter* Retargeter, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRootOffsetInRetargetPose"), false);
	if (!Controller)
	{
		return FVector::ZeroVector;
	}
	return Controller->GetRootOffsetInRetargetPose(SourceOrTarget);
}

void UIKRetargeterToolset::AutoAlignAllBones(UIKRetargeter* Retargeter, ERetargetSourceOrTarget SourceOrTarget, const ERetargetAutoAlignMethod Method)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AutoAlignAllBones"), true);
	if (!Controller)
	{
		return;
	}
	Controller->AutoAlignAllBones(SourceOrTarget, Method);
}

void UIKRetargeterToolset::AutoAlignBones(UIKRetargeter* Retargeter, const TArray<FName>& BonesToAlign, const ERetargetAutoAlignMethod Method, ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AutoAlignBones"), true);
	if (!Controller)
	{
		return;
	}
	Controller->AutoAlignBones(BonesToAlign, Method, SourceOrTarget);
}

void UIKRetargeterToolset::SnapBoneToGround(UIKRetargeter* Retargeter, FName ReferenceBone, ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SnapBoneToGround"), true);
	if (!Controller)
	{
		return;
	}
	Controller->SnapBoneToGround(ReferenceBone, SourceOrTarget);
}

TMap<FName, FQuat> UIKRetargeterToolset::GetRetargetPoseBoneRotationOffsets(UIKRetargeter* Retargeter, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRetargetPoseBoneRotationOffsets"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetRetargetPoseBoneRotationOffsets(PoseName, SourceOrTarget);
}

FVector UIKRetargeterToolset::GetRetargetPoseRootOffset(UIKRetargeter* Retargeter, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetRetargetPoseRootOffset"), false);
	if (!Controller)
	{
		return FVector::ZeroVector;
	}
	return Controller->GetRetargetPoseRootOffset(PoseName, SourceOrTarget);
}

bool UIKRetargeterToolset::SetRetargetPoseBoneRotationOffset(UIKRetargeter* Retargeter, const FName PoseName, const FName BoneName, const FQuat& RotationOffset, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetRetargetPoseBoneRotationOffset"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetPoseBoneRotationOffset(PoseName, BoneName, RotationOffset, SourceOrTarget);
}

bool UIKRetargeterToolset::SetRetargetPoseRootOffset(UIKRetargeter* Retargeter, const FName PoseName, const FVector& TranslationOffset, const ERetargetSourceOrTarget SourceOrTarget)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetRetargetPoseRootOffset"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetRetargetPoseRootOffset(PoseName, TranslationOffset, SourceOrTarget);
}

FName UIKRetargeterToolset::ImportRetargetPoseFromPoseAsset(UIKRetargeter* Retargeter, UPoseAsset* PoseAsset, const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ImportRetargetPoseFromPoseAsset"), true);
	if (!Controller)
	{
		return {};
	}
	if (!Tools::CheckReadable(PoseAsset, TEXT("ImportRetargetPoseFromPoseAsset")))
	{
		return {};
	}
	return Controller->ImportRetargetPoseFromPoseAsset(PoseAsset, PoseName, SourceOrTarget, NewRetargetPoseName);
}

FName UIKRetargeterToolset::ImportRetargetPoseFromAnimSequence(UIKRetargeter* Retargeter, UAnimSequence* Sequence, const int32 Frame, const ERetargetSourceOrTarget SourceOrTarget, const FName NewRetargetPoseName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ImportRetargetPoseFromAnimSequence"), true);
	if (!Controller)
	{
		return {};
	}
	if (!Tools::CheckReadable(Sequence, TEXT("ImportRetargetPoseFromAnimSequence")))
	{
		return {};
	}
	return Controller->ImportRetargetPoseFromAnimSequence(Sequence, Frame, SourceOrTarget, NewRetargetPoseName);
}

UPoseAsset* UIKRetargeterToolset::ExportRetargetPoseToPoseAsset(UIKRetargeter* Retargeter, const FName RetargetPoseName, const ERetargetSourceOrTarget SourceOrTarget, const FString& AssetPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ExportRetargetPoseToPoseAsset"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ExportRetargetPoseToPoseAsset(RetargetPoseName, SourceOrTarget, AssetPath);
}

FName UIKRetargeterToolset::AddNewRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AddNewRetargetOverrideSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddNewRetargetOverrideSet(InOverrideSetName);
}

bool UIKRetargeterToolset::RemoveRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemoveRetargetOverrideSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveRetargetOverrideSet(InOverrideSetName);
}

bool UIKRetargeterToolset::RenameRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName, FName InNewName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RenameRetargetOverrideSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RenameRetargetOverrideSet(InOverrideSetName, InNewName);
}

FName UIKRetargeterToolset::DuplicateRetargetOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("DuplicateRetargetOverrideSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->DuplicateRetargetOverrideSet(InOverrideSetName);
}

bool UIKRetargeterToolset::SetParentOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName, FName InParentName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetParentOverrideSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetParentOverrideSet(InOverrideSetName, InParentName);
}

FName UIKRetargeterToolset::GetParentOverrideSet(UIKRetargeter* Retargeter, FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetParentOverrideSet"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetParentOverrideSet(InOverrideSetName);
}

TArray<FName> UIKRetargeterToolset::GetOverrideSetNames(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOverrideSetNames"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOverrideSetNames();
}

bool UIKRetargeterToolset::SetOverrideSetActiveByDefault(UIKRetargeter* Retargeter, const FName InOverrideSetName, const bool bActiveByDefault)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetOverrideSetActiveByDefault"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetOverrideSetActiveByDefault(InOverrideSetName, bActiveByDefault);
}

bool UIKRetargeterToolset::GetOverrideSetActiveByDefault(UIKRetargeter* Retargeter, const FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOverrideSetActiveByDefault"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOverrideSetActiveByDefault(InOverrideSetName);
}

TArray<FString> UIKRetargeterToolset::GetOverridablePropertyPaths(UIKRetargeter* Retargeter, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOverridablePropertyPaths"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOverridablePropertyPaths(InOpName);
}

TArray<FName> UIKRetargeterToolset::GetOpsWithOverrides(UIKRetargeter* Retargeter, const FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetOpsWithOverrides"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetOpsWithOverrides(InOverrideSetName);
}

TArray<FString> UIKRetargeterToolset::GetPropertyOverridePaths(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetPropertyOverridePaths"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetPropertyOverridePaths(InOverrideSetName, InOpName);
}

bool UIKRetargeterToolset::AddPropertyOverrideToOp(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AddPropertyOverrideToOp"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddPropertyOverrideToOp(InOverrideSetName, InOpName, InPropertyPath);
}

bool UIKRetargeterToolset::RemovePropertyOverrideFromOp(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemovePropertyOverrideFromOp"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemovePropertyOverrideFromOp(InOverrideSetName, InOpName, InPropertyPath);
}

bool UIKRetargeterToolset::RemoveAllPropertyOverridesFromSet(UIKRetargeter* Retargeter, const FName InOverrideSetName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RemoveAllPropertyOverridesFromSet"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RemoveAllPropertyOverridesFromSet(InOverrideSetName);
}

bool UIKRetargeterToolset::HasPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("HasPropertyOverride"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->HasPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
}

FString UIKRetargeterToolset::GetPropertyOverrideValue(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetPropertyOverrideValue"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetPropertyOverrideValue(InOverrideSetName, InOpName, InPropertyPath);
}

bool UIKRetargeterToolset::SetPropertyOverrideValue(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath, const FString& InValue)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetPropertyOverrideValue"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetPropertyOverrideValue(InOverrideSetName, InOpName, InPropertyPath, InValue);
}

bool UIKRetargeterToolset::BindPropertyOverrideToCurve(UIKRetargeter* Retargeter, const FName& InCurveName, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("BindPropertyOverrideToCurve"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->BindPropertyOverrideToCurve(InCurveName, InOverrideSetName, InOpName, InPropertyPath);
}

bool UIKRetargeterToolset::BindPropertyOverrideToVariable(UIKRetargeter* Retargeter, const FName InVariableName, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("BindPropertyOverrideToVariable"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->BindPropertyOverrideToVariable(InVariableName, InOverrideSetName, InOpName, InPropertyPath);
}

bool UIKRetargeterToolset::ClearPropertyOverrideBinding(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("ClearPropertyOverrideBinding"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->ClearPropertyOverrideBinding(InOverrideSetName, InOpName, InPropertyPath);
}

FName UIKRetargeterToolset::GetCurveBoundToPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetCurveBoundToPropertyOverride"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetCurveBoundToPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
}

FName UIKRetargeterToolset::GetVariableBoundToPropertyOverride(UIKRetargeter* Retargeter, const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableBoundToPropertyOverride"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableBoundToPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
}

TArray<FName> UIKRetargeterToolset::GetVariableNames(UIKRetargeter* Retargeter)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableNames"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableNames();
}

FName UIKRetargeterToolset::AddNewVariable(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("AddNewVariable"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->AddNewVariable(InVariableName);
}

bool UIKRetargeterToolset::DeleteVariable(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("DeleteVariable"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->DeleteVariable(InVariableName);
}

bool UIKRetargeterToolset::RenameVariable(UIKRetargeter* Retargeter, const FName InVariableName, const FName InNewName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("RenameVariable"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->RenameVariable(InVariableName, InNewName);
}

bool UIKRetargeterToolset::GetVariableExists(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableExists"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableExists(InVariableName);
}

EPropertyBagPropertyType UIKRetargeterToolset::GetVariableValueType(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableValueType"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableValueType(InVariableName);
}

UObject* UIKRetargeterToolset::GetVariableValueTypeObject(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableValueTypeObject"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableValueTypeObject(InVariableName);
}

bool UIKRetargeterToolset::SetVariableValueType(UIKRetargeter* Retargeter, const FName InVariableName, const EPropertyBagPropertyType InValueType, UObject* InValueTypeObject)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetVariableValueType"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetVariableValueType(InVariableName, InValueType, InValueTypeObject);
}

bool UIKRetargeterToolset::SetVariableContainerType(UIKRetargeter* Retargeter, const FName InVariableName, const EPropertyBagContainerType InContainerType, const EPropertyBagPropertyType InMapKeyType, UObject* InMapKeyTypeObject)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetVariableContainerType"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetVariableContainerType(InVariableName, InContainerType, InMapKeyType, InMapKeyTypeObject);
}

FString UIKRetargeterToolset::GetVariableDefaultValue(UIKRetargeter* Retargeter, const FName InVariableName)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("GetVariableDefaultValue"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetVariableDefaultValue(InVariableName);
}

bool UIKRetargeterToolset::SetVariableDefaultValue(UIKRetargeter* Retargeter, const FName InVariableName, const FString& InValue)
{
	UIKRetargeterController* Controller = Tools::GetRetargeterController(Retargeter, TEXT("SetVariableDefaultValue"), true);
	if (!Controller)
	{
		return {};
	}
	return Controller->SetVariableDefaultValue(InVariableName, InValue);
}
