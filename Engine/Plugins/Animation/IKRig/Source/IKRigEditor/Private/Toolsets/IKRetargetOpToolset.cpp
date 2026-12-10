// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolsets/IKRetargetOpToolset.h"
#include "Toolsets/IKRigToolsetUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRetargetOpToolset)

namespace Tools = UE::IKRigEditor::Private::Toolsets;

FIKRetargetAdditivePoseOpSettings UIKRetargetOpToolset::GetAdditivePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetAdditivePoseController* Controller = Tools::GetOpController<UIKRetargetAdditivePoseController>(Retargeter, OpName, TEXT("Additive Pose"), TEXT("GetAdditivePoseOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetAdditivePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetAdditivePoseOpSettings InSettings)
{
	UIKRetargetAdditivePoseController* Controller = Tools::GetOpController<UIKRetargetAdditivePoseController>(Retargeter, OpName, TEXT("Additive Pose"), TEXT("SetAdditivePoseOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetAlignPoleVectorOpSettings UIKRetargetOpToolset::GetAlignPoleVectorOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetAlignPoleVectorController* Controller = Tools::GetOpController<UIKRetargetAlignPoleVectorController>(Retargeter, OpName, TEXT("Align Pole Vector"), TEXT("GetAlignPoleVectorOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetAlignPoleVectorOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetAlignPoleVectorOpSettings InSettings)
{
	UIKRetargetAlignPoleVectorController* Controller = Tools::GetOpController<UIKRetargetAlignPoleVectorController>(Retargeter, OpName, TEXT("Align Pole Vector"), TEXT("SetAlignPoleVectorOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetAlignPoleVectorOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig)
{
	UIKRetargetAlignPoleVectorController* Controller = Tools::GetOpController<UIKRetargetAlignPoleVectorController>(Retargeter, OpName, TEXT("Align Pole Vector"), TEXT("SetAlignPoleVectorOpIKRig"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	if (!Tools::CheckReadable(InIKRig, TEXT("SetAlignPoleVectorOpIKRig")))
	{
		return;
	}
	Controller->SetIKRig(InIKRig);
}

FIKRetargetBlendToSourceOpSettings UIKRetargetOpToolset::GetBlendToSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetBlendToSourceController* Controller = Tools::GetOpController<UIKRetargetBlendToSourceController>(Retargeter, OpName, TEXT("Blend To Source"), TEXT("GetBlendToSourceOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetBlendToSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetBlendToSourceOpSettings InSettings)
{
	UIKRetargetBlendToSourceController* Controller = Tools::GetOpController<UIKRetargetBlendToSourceController>(Retargeter, OpName, TEXT("Blend To Source"), TEXT("SetBlendToSourceOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetCopyBasePoseOpSettings UIKRetargetOpToolset::GetCopyBasePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("GetCopyBasePoseOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetCopyBasePoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetCopyBasePoseOpSettings InSettings)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("SetCopyBasePoseOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetCopyBasePoseOpCopyFromStart(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("SetCopyBasePoseOpCopyFromStart"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetCopyFromStart(InBoneName);
}

FName UIKRetargetOpToolset::GetCopyBasePoseOpCopyFromStart(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("GetCopyBasePoseOpCopyFromStart"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetCopyFromStart();
}

void UIKRetargetOpToolset::AddCopyBasePoseOpBoneToExclude(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("AddCopyBasePoseOpBoneToExclude"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->AddBoneToExclude(InBoneName);
}

TArray<FName> UIKRetargetOpToolset::GetCopyBasePoseOpBonesToExclude(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("GetCopyBasePoseOpBonesToExclude"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBonesToExclude();
}

void UIKRetargetOpToolset::ResetCopyBasePoseOpBonesToExclude(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetCopyBasePoseController* Controller = Tools::GetOpController<UIKRetargetCopyBasePoseController>(Retargeter, OpName, TEXT("Copy Base Pose"), TEXT("ResetCopyBasePoseOpBonesToExclude"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->ResetBonesToExclude();
}

FIKRetargetCurveRemapOpSettings UIKRetargetOpToolset::GetCurveRemapOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetCurveRemapController* Controller = Tools::GetOpController<UIKRetargetCurveRemapController>(Retargeter, OpName, TEXT("Curve Remap"), TEXT("GetCurveRemapOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetCurveRemapOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetCurveRemapOpSettings InSettings)
{
	UIKRetargetCurveRemapController* Controller = Tools::GetOpController<UIKRetargetCurveRemapController>(Retargeter, OpName, TEXT("Curve Remap"), TEXT("SetCurveRemapOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetFKChainsOpSettings UIKRetargetOpToolset::GetFKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetFKChainsController* Controller = Tools::GetOpController<UIKRetargetFKChainsController>(Retargeter, OpName, TEXT("FK Chains"), TEXT("GetFKChainsOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetFKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFKChainsOpSettings InSettings)
{
	UIKRetargetFKChainsController* Controller = Tools::GetOpController<UIKRetargetFKChainsController>(Retargeter, OpName, TEXT("FK Chains"), TEXT("SetFKChainsOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetFilterBoneOpSettings UIKRetargetOpToolset::GetFilterBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("GetFilterBoneOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetFilterBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFilterBoneOpSettings InSettings)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("SetFilterBoneOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::ClearFilterBoneOpBonesToFilter(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("ClearFilterBoneOpBonesToFilter"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->ClearBonesToFilter();
}

void UIKRetargetOpToolset::AddFilterBoneOpBoneToFilter(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetBone)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("AddFilterBoneOpBoneToFilter"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->AddBoneToFilter(InTargetBone);
}

void UIKRetargetOpToolset::RemoveFilterBoneOpBoneToFilter(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetBone)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("RemoveFilterBoneOpBoneToFilter"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->RemoveBoneToFilter(InTargetBone);
}

TArray<FName> UIKRetargetOpToolset::GetFilterBoneOpAllBonesToFilter(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetFilterBoneController* Controller = Tools::GetOpController<UIKRetargetFilterBoneController>(Retargeter, OpName, TEXT("Filter Bone"), TEXT("GetFilterBoneOpAllBonesToFilter"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetAllBonesToFilter();
}

FIKRetargetFloorConstraintOpSettings UIKRetargetOpToolset::GetFloorConstraintOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetFloorConstraintController* Controller = Tools::GetOpController<UIKRetargetFloorConstraintController>(Retargeter, OpName, TEXT("Floor Constraint"), TEXT("GetFloorConstraintOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetFloorConstraintOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetFloorConstraintOpSettings InSettings)
{
	UIKRetargetFloorConstraintController* Controller = Tools::GetOpController<UIKRetargetFloorConstraintController>(Retargeter, OpName, TEXT("Floor Constraint"), TEXT("SetFloorConstraintOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetIKChainsOpSettings UIKRetargetOpToolset::GetIKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetIKChainsController* Controller = Tools::GetOpController<UIKRetargetIKChainsController>(Retargeter, OpName, TEXT("IK Chains"), TEXT("GetIKChainsOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetIKChainsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetIKChainsOpSettings InSettings)
{
	UIKRetargetIKChainsController* Controller = Tools::GetOpController<UIKRetargetIKChainsController>(Retargeter, OpName, TEXT("IK Chains"), TEXT("SetIKChainsOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetOffsetGoalsOpSettings UIKRetargetOpToolset::GetOffsetGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetOffsetGoalsController* Controller = Tools::GetOpController<UIKRetargetOffsetGoalsController>(Retargeter, OpName, TEXT("Offset Goals"), TEXT("GetOffsetGoalsOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetOffsetGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetOffsetGoalsOpSettings InSettings)
{
	UIKRetargetOffsetGoalsController* Controller = Tools::GetOpController<UIKRetargetOffsetGoalsController>(Retargeter, OpName, TEXT("Offset Goals"), TEXT("SetOffsetGoalsOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetPelvisMotionOpSettings UIKRetargetOpToolset::GetPelvisMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("GetPelvisMotionOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetPelvisMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPelvisMotionOpSettings InSettings)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("SetPelvisMotionOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetPelvisMotionOpSourcePelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InSourcePelvisBone)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("SetPelvisMotionOpSourcePelvisBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSourcePelvisBone(InSourcePelvisBone);
}

FName UIKRetargetOpToolset::GetPelvisMotionOpSourcePelvisBone(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("GetPelvisMotionOpSourcePelvisBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSourcePelvisBone();
}

void UIKRetargetOpToolset::SetPelvisMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetPelvisBone)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("SetPelvisMotionOpTargetPelvisBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetTargetPelvisBone(InTargetPelvisBone);
}

FName UIKRetargetOpToolset::GetPelvisMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPelvisMotionController* Controller = Tools::GetOpController<UIKRetargetPelvisMotionController>(Retargeter, OpName, TEXT("Pelvis Motion"), TEXT("GetPelvisMotionOpTargetPelvisBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetTargetPelvisBone();
}

FIKRetargetPinBoneOpSettings UIKRetargetOpToolset::GetPinBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("GetPinBoneOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetPinBoneOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPinBoneOpSettings InSettings)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("SetPinBoneOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::ClearPinBoneOpAllBonePairs(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("ClearPinBoneOpAllBonePairs"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->ClearAllBonePairs();
}

void UIKRetargetOpToolset::SetPinBoneOpBonePair(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneToCopyFrom, const FName InBoneToCopyTo)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("SetPinBoneOpBonePair"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetBonePair(InBoneToCopyFrom, InBoneToCopyTo);
}

void UIKRetargetOpToolset::RemovePinBoneOpBonePair(UIKRetargeter* Retargeter, const FName OpName, const FName InBoneToCopyTo)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("RemovePinBoneOpBonePair"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->RemoveBonePair(InBoneToCopyTo);
}

TMap<FName,FName> UIKRetargetOpToolset::GetPinBoneOpAllBonePairs(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPinBoneController* Controller = Tools::GetOpController<UIKRetargetPinBoneController>(Retargeter, OpName, TEXT("Pin Bone"), TEXT("GetPinBoneOpAllBonePairs"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetAllBonePairs();
}

FIKRetargetPoseOpSettings UIKRetargetOpToolset::GetRetargetPoseOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetPoseController* Controller = Tools::GetOpController<UIKRetargetPoseController>(Retargeter, OpName, TEXT("Retarget Pose"), TEXT("GetRetargetPoseOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetRetargetPoseOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetPoseOpSettings InSettings)
{
	UIKRetargetPoseController* Controller = Tools::GetOpController<UIKRetargetPoseController>(Retargeter, OpName, TEXT("Retarget Pose"), TEXT("SetRetargetPoseOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetRootMotionOpSettings UIKRetargetOpToolset::GetRootMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("GetRootMotionOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetRootMotionOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetRootMotionOpSettings InSettings)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("SetRootMotionOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetRootMotionOpSourceRootBone(UIKRetargeter* Retargeter, const FName OpName, const FName InSourceRootBone)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("SetRootMotionOpSourceRootBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSourceRootBone(InSourceRootBone);
}

FName UIKRetargetOpToolset::GetRootMotionOpSourceRootBone(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("GetRootMotionOpSourceRootBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSourceRootBone();
}

void UIKRetargetOpToolset::SetRootMotionOpTargetRootBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetRootBone)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("SetRootMotionOpTargetRootBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetTargetRootBone(InTargetRootBone);
}

FName UIKRetargetOpToolset::GetRootMotionOpTargetRootBone(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("GetRootMotionOpTargetRootBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetTargetRootBone();
}

void UIKRetargetOpToolset::SetRootMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName, const FName InTargetPelvisBone)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("SetRootMotionOpTargetPelvisBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetTargetPelvisBone(InTargetPelvisBone);
}

FName UIKRetargetOpToolset::GetRootMotionOpTargetPelvisBone(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetRootMotionController* Controller = Tools::GetOpController<UIKRetargetRootMotionController>(Retargeter, OpName, TEXT("Root Motion"), TEXT("GetRootMotionOpTargetPelvisBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetTargetPelvisBone();
}

FIKRetargetRunIKRigOpSettings UIKRetargetOpToolset::GetRunIKRigOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetRunIKRigController* Controller = Tools::GetOpController<UIKRetargetRunIKRigController>(Retargeter, OpName, TEXT("Run IK Rig"), TEXT("GetRunIKRigOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetRunIKRigOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetRunIKRigOpSettings InSettings)
{
	UIKRetargetRunIKRigController* Controller = Tools::GetOpController<UIKRetargetRunIKRigController>(Retargeter, OpName, TEXT("Run IK Rig"), TEXT("SetRunIKRigOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetRunIKRigOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig)
{
	UIKRetargetRunIKRigController* Controller = Tools::GetOpController<UIKRetargetRunIKRigController>(Retargeter, OpName, TEXT("Run IK Rig"), TEXT("SetRunIKRigOpIKRig"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	if (!Tools::CheckReadable(InIKRig, TEXT("SetRunIKRigOpIKRig")))
	{
		return;
	}
	Controller->SetIKRig(InIKRig);
}

FIKRetargetScaleGoalsOpSettings UIKRetargetOpToolset::GetScaleGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetScaleGoalsController* Controller = Tools::GetOpController<UIKRetargetScaleGoalsController>(Retargeter, OpName, TEXT("Scale Goals"), TEXT("GetScaleGoalsOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetScaleGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetScaleGoalsOpSettings InSettings)
{
	UIKRetargetScaleGoalsController* Controller = Tools::GetOpController<UIKRetargetScaleGoalsController>(Retargeter, OpName, TEXT("Scale Goals"), TEXT("SetScaleGoalsOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetScaleSourceOpSettings UIKRetargetOpToolset::GetScaleSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetScaleSourceController* Controller = Tools::GetOpController<UIKRetargetScaleSourceController>(Retargeter, OpName, TEXT("Scale Source"), TEXT("GetScaleSourceOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetScaleSourceOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetScaleSourceOpSettings InSettings)
{
	UIKRetargetScaleSourceController* Controller = Tools::GetOpController<UIKRetargetScaleSourceController>(Retargeter, OpName, TEXT("Scale Source"), TEXT("SetScaleSourceOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetSpeedPlantingOpSettings UIKRetargetOpToolset::GetSpeedPlantingOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetSpeedPlantingController* Controller = Tools::GetOpController<UIKRetargetSpeedPlantingController>(Retargeter, OpName, TEXT("Speed Planting"), TEXT("GetSpeedPlantingOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetSpeedPlantingOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetSpeedPlantingOpSettings InSettings)
{
	UIKRetargetSpeedPlantingController* Controller = Tools::GetOpController<UIKRetargetSpeedPlantingController>(Retargeter, OpName, TEXT("Speed Planting"), TEXT("SetSpeedPlantingOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetStretchChainOpSettings UIKRetargetOpToolset::GetStretchChainOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetStretchChainController* Controller = Tools::GetOpController<UIKRetargetStretchChainController>(Retargeter, OpName, TEXT("Stretch Chain"), TEXT("GetStretchChainOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetStretchChainOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetStretchChainOpSettings InSettings)
{
	UIKRetargetStretchChainController* Controller = Tools::GetOpController<UIKRetargetStretchChainController>(Retargeter, OpName, TEXT("Stretch Chain"), TEXT("SetStretchChainOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

void UIKRetargetOpToolset::SetStretchChainOpIKRig(UIKRetargeter* Retargeter, const FName OpName, UIKRigDefinition* InIKRig)
{
	UIKRetargetStretchChainController* Controller = Tools::GetOpController<UIKRetargetStretchChainController>(Retargeter, OpName, TEXT("Stretch Chain"), TEXT("SetStretchChainOpIKRig"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	if (!Tools::CheckReadable(InIKRig, TEXT("SetStretchChainOpIKRig")))
	{
		return;
	}
	Controller->SetIKRig(InIKRig);
}

FIKRetargetStrideWarpingOpSettings UIKRetargetOpToolset::GetStrideWarpingOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetStrideWarpingController* Controller = Tools::GetOpController<UIKRetargetStrideWarpingController>(Retargeter, OpName, TEXT("Stride Warping"), TEXT("GetStrideWarpingOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetStrideWarpingOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetStrideWarpingOpSettings InSettings)
{
	UIKRetargetStrideWarpingController* Controller = Tools::GetOpController<UIKRetargetStrideWarpingController>(Retargeter, OpName, TEXT("Stride Warping"), TEXT("SetStrideWarpingOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FIKRetargetWeaponGoalsOpSettings UIKRetargetOpToolset::GetWeaponGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName)
{
	UIKRetargetWeaponGoalsOpController* Controller = Tools::GetOpController<UIKRetargetWeaponGoalsOpController>(Retargeter, OpName, TEXT("Weapon Goals"), TEXT("GetWeaponGoalsOpSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSettings();
}

void UIKRetargetOpToolset::SetWeaponGoalsOpSettings(UIKRetargeter* Retargeter, const FName OpName, FIKRetargetWeaponGoalsOpSettings InSettings)
{
	UIKRetargetWeaponGoalsOpController* Controller = Tools::GetOpController<UIKRetargetWeaponGoalsOpController>(Retargeter, OpName, TEXT("Weapon Goals"), TEXT("SetWeaponGoalsOpSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetSettings(InSettings);
}

FName UIKRetargetOpToolset::GetWeaponGoalsOpBone(UIKRetargeter* Retargeter, const FName OpName, const ERetargetWeaponBone InWeaponBone)
{
	UIKRetargetWeaponGoalsOpController* Controller = Tools::GetOpController<UIKRetargetWeaponGoalsOpController>(Retargeter, OpName, TEXT("Weapon Goals"), TEXT("GetWeaponGoalsOpBone"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBone(InWeaponBone);
}

void UIKRetargetOpToolset::SetWeaponGoalsOpBone(UIKRetargeter* Retargeter, const FName OpName, const ERetargetWeaponBone InWeaponBone, const FName InBoneName)
{
	UIKRetargetWeaponGoalsOpController* Controller = Tools::GetOpController<UIKRetargetWeaponGoalsOpController>(Retargeter, OpName, TEXT("Weapon Goals"), TEXT("SetWeaponGoalsOpBone"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditRetargetOp", "Edit Retarget Op"), !GIsTransacting);
	Controller->SetBone(InWeaponBone, InBoneName);
}
