// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rig/Solvers/IKRigSolverBase.h"

#include "IKRigLogger.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Rig/IKRigDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRigSolverBase)

FIKRigSolverBase::~FIKRigSolverBase()
{
#if WITH_EDITOR
	// during the exit purge objects are destroyed in any order, so the controller may already be gone (the strong pointer skips its release then too)
	if (GExitPurge)
	{
		return;
	}

	// the controller is never copied with the solver, so it points here; checked anyway
	if (UIKRigSolverControllerBase* SolverController = Controller.Get())
	{
		if (SolverController->SolverToControl == this)
		{
			SolverController->bSolverDestroyed = true;
		}
	}
#endif
}

void FIKRigSolverBase::UpdateSettingsFromAsset(const FIKRigSolverBase& InAssetSolver)
{
	FIKRigSolverBase& AssetSolver = const_cast<FIKRigSolverBase&>(InAssetSolver);

	// copy enabled flag
	SetEnabled(AssetSolver.IsEnabled());
	
	// copy solver settings
	const UScriptStruct* SolverSettingsType = GetSolverSettingsType();
	const FIKRigSolverSettingsBase* CopyFrom = AssetSolver.GetSolverSettings();
	FIKRigSolverSettingsBase* CopyTo = GetSolverSettings();
	CopyAllEditableProperties(SolverSettingsType, CopyFrom, CopyTo);

	// (optional) copy goal settings
	if (InAssetSolver.UsesCustomGoalSettings())
	{
		const UScriptStruct* GoalSettingsType = GetGoalSettingsType();
		TSet<FName> GoalsWithSettings;
		InAssetSolver.GetGoalsWithSettings(GoalsWithSettings);
		for (FName Goal : GoalsWithSettings)
		{
			const FIKRigGoalSettingsBase* CopyFromGoalSettings = AssetSolver.GetGoalSettings(Goal);
			FIKRigGoalSettingsBase* CopyToGoalSettings = GetGoalSettings(Goal);
			CopyAllEditableProperties(GoalSettingsType, CopyFromGoalSettings, CopyToGoalSettings);	
		}
	}
	
	// (optional) copy bones settings
	if (InAssetSolver.UsesCustomBoneSettings())
	{
		const UScriptStruct* BoneSettingsType = GetBoneSettingsType();
		TSet<FName> BonesWithSettings;
		InAssetSolver.GetBonesWithSettings(BonesWithSettings);
		for (FName Bone : BonesWithSettings)
		{
			const FIKRigBoneSettingsBase* CopyFromBoneSettings = AssetSolver.GetBoneSettings(Bone);
			FIKRigBoneSettingsBase* CopyToBoneSettings = GetBoneSettings(Bone);
			CopyAllEditableProperties(BoneSettingsType, CopyFromBoneSettings, CopyToBoneSettings);	
		}
	}
}

void FIKRigSolverBase::SetSolverSettings(const FIKRigSolverSettingsBase* InSettings)
{
	CopyAllEditableProperties(GetSolverSettingsType(), InSettings, GetSolverSettings());
}

void FIKRigSolverBase::SetGoalSettings(const FName& InGoalName, FIKRigGoalSettingsBase* InSettings)
{
	ensure(UsesCustomGoalSettings());
	CopyAllEditableProperties(GetGoalSettingsType(), InSettings, GetGoalSettings(InGoalName));
}

void FIKRigSolverBase::SetBoneSettings(const FName& InBoneName, FIKRigBoneSettingsBase* InSettings)
{
	ensure(UsesCustomBoneSettings());
	CopyAllEditableProperties(GetBoneSettingsType(), InSettings, GetBoneSettings(InBoneName));
}

void FIKRigSolverBase::CopyAllEditableProperties(
	const UScriptStruct* SettingsType,
	const FIKRigSettingsBase* CopyFrom,
	FIKRigSettingsBase* CopyTo)
{
	// ensure source and destination were provided
	if (!(CopyFrom && CopyTo))
	{
		return;
	}
	
	// ensure the provided SettingsType is an IKRig settings stype
	if (!ensure(SettingsType && SettingsType->IsChildOf(FIKRigSettingsBase::StaticStruct())))
	{
		return;
	}

	// ensure CopyFrom is instance of or derives from SettingsType
	if (!ensure(SettingsType->IsChildOf(CopyFrom->StaticStruct())))
	{
		return;
	}

	// ensure CopyTo is instance of or derives from SettingsType
	if (!ensure(SettingsType->IsChildOf(CopyTo->StaticStruct())))
	{
		return;
	}

	// iterate through all properties of the SettingsType
	for (TFieldIterator<FProperty> It(SettingsType); It; ++It)
	{
		const FProperty* Property = *It;

		// don't copy properties unless they are marked BlueprintReadWrite
		if (Property->HasAnyPropertyFlags(CPF_BlueprintReadOnly | CPF_Transient))
		{
			continue;
		}

		// copy the value from CopyFrom to CopyTo
		const uint8* SrcValuePtr = Property->ContainerPtrToValuePtr<uint8>(CopyFrom);
		uint8* DestValuePtr = Property->ContainerPtrToValuePtr<uint8>(CopyTo);
		if (SrcValuePtr && DestValuePtr)
		{
			Property->CopyCompleteValue(DestValuePtr, SrcValuePtr);
		}
	}
}

void UIKRigSolverControllerBase::SetEnabled(bool bIsEnabled)
{
	if (!HasSolver(TEXT("SetEnabled")))
	{
		return;
	}

	FScopedSolverEdit Edit(*this);
	SolverToControl->SetEnabled(bIsEnabled);
}

bool UIKRigSolverControllerBase::GetEnabled()
{
	if (!HasSolver(TEXT("GetEnabled")))
	{
		return false;
	}

	return SolverToControl->IsEnabled();
}

bool UIKRigSolverControllerBase::HasSolver(const TCHAR* InFunctionName) const
{
#if WITH_EDITOR
	// an IK Rig that was reloaded or deleted is garbage before its solvers are destroyed, so a stale owner also means the solver is gone
	const bool bHasSolver = SolverToControl && !bSolverDestroyed && !OwningIKRig.IsStale(true);
#else
	const bool bHasSolver = SolverToControl != nullptr;
#endif
	if (bHasSolver)
	{
		return true;
	}

	UE_LOGF(LogIKRig, Warning, "%ls: The solver this controller edited is gone (an undo or redo restored the IK Rig, the solver was removed, or the asset was reloaded).", InFunctionName);
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: The solver this controller edited is gone (an undo or redo restored the IK Rig, the solver was removed, or the asset was reloaded). Get the controller again with GetSolverController()."), InFunctionName));
	return false;
}

UIKRigSolverControllerBase::FScopedSolverEdit::FScopedSolverEdit(const UIKRigSolverControllerBase& InController)
	: Controller(InController)
{
#if WITH_EDITOR
	if (UIKRigDefinition* IKRig = Controller.OwningIKRig.Get())
	{
		IKRig->Modify();
	}
#endif
}

UIKRigSolverControllerBase::FScopedSolverEdit::~FScopedSolverEdit()
{
#if WITH_EDITOR
	if (Controller.OwningIKRig.IsValid() && Controller.OnSolverEdited)
	{
		Controller.OnSolverEdited();
	}
#endif
}

#if WITH_EDITOR

UIKRigSolverControllerBase* FIKRigSolverBase::GetSolverController(UObject* Outer)
{
	return CreateControllerIfNeeded(Outer, UIKRigSolverControllerBase::StaticClass());
}

UIKRigSolverControllerBase* FIKRigSolverBase::CreateControllerIfNeeded(UObject* Outer, const UClass* ClassType)
{
	if (!Controller.IsValid())
	{
		if (ensure(ClassType && ClassType->IsChildOf(UIKRigSolverControllerBase::StaticClass())))
		{
			Controller = TStrongObjectPtr(NewObject<UIKRigSolverControllerBase>(Outer, ClassType));
			Controller->SolverToControl = this;
		}
	}
	return Controller.Get();
}

#endif

