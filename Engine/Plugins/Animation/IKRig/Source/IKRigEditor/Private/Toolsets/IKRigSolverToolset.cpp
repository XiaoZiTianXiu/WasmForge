// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Toolsets/IKRigSolverToolset.h"
#include "Toolsets/IKRigToolsetUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ScopedTransaction.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRigSolverToolset)

namespace Tools = UE::IKRigEditor::Private::Toolsets;

FIKRigBodyMoverSettings UIKRigSolverToolset::GetBodyMoverSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigBodyMoverController* Controller = Tools::GetSolverController<UIKRigBodyMoverController>(IKRig, SolverIndex, TEXT("Body Mover"), TEXT("GetBodyMoverSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetBodyMoverSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigBodyMoverSettings InSettings)
{
	UIKRigBodyMoverController* Controller = Tools::GetSolverController<UIKRigBodyMoverController>(IKRig, SolverIndex, TEXT("Body Mover"), TEXT("SetBodyMoverSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigBodyMoverGoalSettings UIKRigSolverToolset::GetBodyMoverGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName)
{
	UIKRigBodyMoverController* Controller = Tools::GetSolverController<UIKRigBodyMoverController>(IKRig, SolverIndex, TEXT("Body Mover"), TEXT("GetBodyMoverGoalSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetGoalSettings(InGoalName);
}

void UIKRigSolverToolset::SetBodyMoverGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName, FIKRigBodyMoverGoalSettings InSettings)
{
	UIKRigBodyMoverController* Controller = Tools::GetSolverController<UIKRigBodyMoverController>(IKRig, SolverIndex, TEXT("Body Mover"), TEXT("SetBodyMoverGoalSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetGoalSettings(InGoalName, InSettings);
}

FIKRigFBIKSettings UIKRigSolverToolset::GetFullBodyIKSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("GetFullBodyIKSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetFullBodyIKSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigFBIKSettings InSettings)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("SetFullBodyIKSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigFBIKGoalSettings UIKRigSolverToolset::GetFullBodyIKGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("GetFullBodyIKGoalSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetGoalSettings(InGoalName);
}

void UIKRigSolverToolset::SetFullBodyIKGoalSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InGoalName, FIKRigFBIKGoalSettings InSettings)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("SetFullBodyIKGoalSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetGoalSettings(InGoalName, InSettings);
}

FIKRigFBIKBoneSettings UIKRigSolverToolset::GetFullBodyIKBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("GetFullBodyIKBoneSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBoneSettings(InBoneName);
}

void UIKRigSolverToolset::SetFullBodyIKBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName, FIKRigFBIKBoneSettings InSettings)
{
	UIKRigFBIKController* Controller = Tools::GetSolverController<UIKRigFBIKController>(IKRig, SolverIndex, TEXT("Full Body IK"), TEXT("SetFullBodyIKBoneSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetBoneSettings(InBoneName, InSettings);
}

FIKRigLimbSolverSettings UIKRigSolverToolset::GetLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigLimbSolverController* Controller = Tools::GetSolverController<UIKRigLimbSolverController>(IKRig, SolverIndex, TEXT("Limb"), TEXT("GetLimbSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigLimbSolverSettings InSettings)
{
	UIKRigLimbSolverController* Controller = Tools::GetSolverController<UIKRigLimbSolverController>(IKRig, SolverIndex, TEXT("Limb"), TEXT("SetLimbSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigPoleSolverSettings UIKRigSolverToolset::GetPoleSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigPoleSolverController* Controller = Tools::GetSolverController<UIKRigPoleSolverController>(IKRig, SolverIndex, TEXT("Pole"), TEXT("GetPoleSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetPoleSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigPoleSolverSettings InSettings)
{
	UIKRigPoleSolverController* Controller = Tools::GetSolverController<UIKRigPoleSolverController>(IKRig, SolverIndex, TEXT("Pole"), TEXT("SetPoleSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigSetTransformSettings UIKRigSolverToolset::GetSetTransformSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigSetTransformController* Controller = Tools::GetSolverController<UIKRigSetTransformController>(IKRig, SolverIndex, TEXT("Set Transform"), TEXT("GetSetTransformSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetSetTransformSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigSetTransformSettings InSettings)
{
	UIKRigSetTransformController* Controller = Tools::GetSolverController<UIKRigSetTransformController>(IKRig, SolverIndex, TEXT("Set Transform"), TEXT("SetSetTransformSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigStretchLimbSettings UIKRigSolverToolset::GetStretchLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex)
{
	UIKRigStretchLimbController* Controller = Tools::GetSolverController<UIKRigStretchLimbController>(IKRig, SolverIndex, TEXT("Stretch Limb"), TEXT("GetStretchLimbSolverSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetSolverSettings();
}

void UIKRigSolverToolset::SetStretchLimbSolverSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, FIKRigStretchLimbSettings InSettings)
{
	UIKRigStretchLimbController* Controller = Tools::GetSolverController<UIKRigStretchLimbController>(IKRig, SolverIndex, TEXT("Stretch Limb"), TEXT("SetStretchLimbSolverSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetSolverSettings(InSettings);
}

FIKRigStretchLimbBoneSettings UIKRigSolverToolset::GetStretchLimbBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName)
{
	UIKRigStretchLimbController* Controller = Tools::GetSolverController<UIKRigStretchLimbController>(IKRig, SolverIndex, TEXT("Stretch Limb"), TEXT("GetStretchLimbBoneSettings"), false);
	if (!Controller)
	{
		return {};
	}
	return Controller->GetBoneSettings(InBoneName);
}

void UIKRigSolverToolset::SetStretchLimbBoneSettings(UIKRigDefinition* IKRig, const int32 SolverIndex, const FName InBoneName, FIKRigStretchLimbBoneSettings InSettings)
{
	UIKRigStretchLimbController* Controller = Tools::GetSolverController<UIKRigStretchLimbController>(IKRig, SolverIndex, TEXT("Stretch Limb"), TEXT("SetStretchLimbBoneSettings"), true);
	if (!Controller)
	{
		return;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("IKRigToolsets", "EditIKRigSolver", "Edit IK Rig Solver"), !GIsTransacting);
	Controller->SetBoneSettings(InBoneName, InSettings);
}
