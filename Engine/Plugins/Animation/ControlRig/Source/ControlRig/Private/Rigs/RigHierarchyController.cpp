// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyController.h"
#include "ControlRig.h"
#include "AnimationCoreLibrary.h"
#include "UObject/Package.h"
#include "ModularRig.h"
#include "HelperUtil.h"
#include "Engine/SkeletalMesh.h"
#include "Math/Axis.h"
#include "Misc/ScopeLock.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"
#include "RigVMCore/RigVMScriptErrors.h"

#if WITH_EDITOR
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Styling/AppStyle.h"
#include "ScopedTransaction.h"
#include "RigVMPythonUtils.h"
#include "RigVMPythonUtilsInternal.h"
#endif

#include "Algo/Count.h"
#include "Commands/ElementSelectionCommand.h"
#include "Engine/SkeletalMeshSocket.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigHierarchyController)

////////////////////////////////////////////////////////////////////////////////
// FRigHierarchyImportErrorContext
////////////////////////////////////////////////////////////////////////////////

class FRigHierarchyImportErrorContext : public FOutputDevice
{
public:

	int32 NumErrors;

	FRigHierarchyImportErrorContext()
		: FOutputDevice()
		, NumErrors(0)
	{
	}

	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category) override
	{
		UE_LOGF(LogControlRig, Error, "Error Importing To Hierarchy: %ls", V);
		NumErrors++;
	}
};

////////////////////////////////////////////////////////////////////////////////
// URigHierarchyController
////////////////////////////////////////////////////////////////////////////////

URigHierarchyController::~URigHierarchyController()
{
}

void URigHierarchyController::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	if (Ar.IsLoading())
    {
		URigHierarchy* OuterHierarchy = Cast<URigHierarchy>(GetOuter());
		SetHierarchy(OuterHierarchy);
    }
}

URigHierarchy* URigHierarchyController::GetHierarchy() const
{
	return Cast<URigHierarchy>(GetOuter());
}

void URigHierarchyController::SetHierarchy(URigHierarchy* InHierarchy)
{
	// since we changed the controller to be a property of the hierarchy,
	// controlling a different hierarchy is no longer allowed
	if (InHierarchy == GetOuter())
	{
		InHierarchy->OnModified().RemoveAll(this);
		InHierarchy->OnModified().AddUObject(this, &URigHierarchyController::HandleHierarchyModified);
	}
	else
	{
		ReportError(TEXT("Invalid API Usage, Called URigHierarchyController::SetHierarchy(...) with a Hierarchy that is not the outer of the controller"));
	}
}

bool URigHierarchyController::SelectElement(FRigElementKey InKey, bool bSelect, bool bClearSelection, bool bSetupUndo)
{
	return SelectHierarchyKey(InKey, bSelect, bClearSelection, bSetupUndo);
}

bool URigHierarchyController::SelectComponent(FRigComponentKey InKey, bool bSelect, bool bClearSelection, bool bSetupUndo)
{
	return SelectHierarchyKey(InKey, bSelect, bClearSelection, bSetupUndo);
}

bool URigHierarchyController::SelectHierarchyKey(FRigHierarchyKey InKey, bool bSelect, bool bClearSelection, bool bSetupUndo)
{
	using namespace UE::ControlRig;
	
	if(!IsValid())
	{
		return false;
	}

	if(bClearSelection)
	{
		TArray<FRigHierarchyKey> KeysToSelect;
		KeysToSelect.Add(InKey);
		return SetHierarchySelection(KeysToSelect);
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	if(URigHierarchy* HierarchyForSelection = Hierarchy->HierarchyForSelectionPtr.Get())
	{
		if(URigHierarchyController* ControllerForSelection = HierarchyForSelection->GetController())
		{
			return ControllerForSelection->SelectHierarchyKey(InKey, bSelect, bClearSelection, bSetupUndo);
		}
	}

	FRigHierarchyKey Key = InKey;
	if(Hierarchy->ElementKeyRedirector && Key.IsElement())
	{
		if(const FRigElementKeyRedirector::FCachedKeyArray* Cache = Hierarchy->ElementKeyRedirector->Find(Key.GetElement()))
		{
			if(!Cache->IsEmpty())
			{
				FRigElementKeyRedirector::FKeyArray Keys;
				for(const FCachedRigElement& CachedRigElement : *Cache)
				{
					if(const_cast<FCachedRigElement*>(&CachedRigElement)->UpdateCache(Hierarchy))
					{
						Keys.Add(CachedRigElement.GetKey());
					}
				}

				if(Keys.Num() == 1)
				{
					Key = Keys[0];
				}
				else
				{
					for(const FRigElementKey& RedirectedKey : Keys)
					{
						if(!SelectElement(RedirectedKey, bSelect, false))
						{
							return false;
						}
					}
					return true;
				}
			}
		}
	}

	if(Key.IsElement())
	{
		FRigBaseElement* Element = Hierarchy->Find(Key.GetElement());
		if(Element == nullptr)
		{
			return false;
		}

		const bool bSelectionState = Hierarchy->OrderedSelection.Contains(Element->GetKey());

		ensure(bSelectionState == Hierarchy->IsElementSelected(Element));
		if (Hierarchy->IsElementSelected(Element) == bSelect)
		{
			return false;
		}

		// If recording into transaction buffer, modify the hierarchy so undoing selection works correctly.
		if (bSetupUndo && GUndo)
		{
			FControlRigCommandChange::StoreUndo(
				Hierarchy, MakeUnique<FElementSelectionCommand>(FElementSelectionData(Key, bSelect))
				);
		}
		
		Hierarchy->SetElementSelected(Element, bSelect);

		if(bSelect)
		{
			Hierarchy->OrderedSelection.Add(Element->GetKey());
		}
		else
		{
			Hierarchy->OrderedSelection.Remove(Element->GetKey());
		}

		if(Hierarchy->IsElementSelected(Element))
		{
			Notify(ERigHierarchyNotification::ElementSelected, Element);
		}
		else
		{
			Notify(ERigHierarchyNotification::ElementDeselected, Element);
		}

		Hierarchy->UpdateVisibilityOnProxyControls();
	}
	else if(Key.IsComponent())
	{
		FRigBaseComponent* Component = Hierarchy->FindComponent(Key.GetComponent());
		if(Component == nullptr)
		{
			return false;
		}

		const bool bSelectionState = Hierarchy->OrderedSelection.Contains(Component->GetKey());
		ensure(bSelectionState == Component->bSelected);
		if(Component->bSelected == bSelect)
		{
			return false;
		}

		// If recording into transaction buffer, modify the hierarchy so undoing selection works correctly.
		if (bSetupUndo && GUndo)
		{
			FControlRigCommandChange::StoreUndo(
				Hierarchy, MakeUnique<FElementSelectionCommand>(FElementSelectionData(Key, bSelect))
				);
		}
		
		Component->bSelected = bSelect;
	
		if(bSelect)
		{
			Hierarchy->OrderedSelection.Add(Component->GetKey());
		}
		else
		{
			Hierarchy->OrderedSelection.Remove(Component->GetKey());
		}

		if(Component->bSelected)
		{
			Notify(ERigHierarchyNotification::ComponentSelected, Component);
		}
		else
		{
			Notify(ERigHierarchyNotification::ComponentDeselected, Component);
		}

		Hierarchy->UpdateVisibilityOnProxyControls();
	}

	return true;
}

bool URigHierarchyController::SetSelection(const TArray<FRigElementKey>& InKeys, bool bPrintPythonCommand, bool bSetupUndo)
{
	TArray<FRigHierarchyKey> Keys;
	Keys.Reserve(InKeys.Num());
	for(const FRigElementKey& Key : InKeys)
	{
		Keys.Emplace(Key);
	}
	return SetHierarchySelection(Keys, bPrintPythonCommand, bSetupUndo);
}

bool URigHierarchyController::SetComponentSelection(const TArray<FRigComponentKey>& InKeys, bool bPrintPythonCommand)
{
	TArray<FRigHierarchyKey> Keys;
	Keys.Reserve(InKeys.Num());
	for(const FRigComponentKey& Key : InKeys)
	{
		Keys.Emplace(Key);
	}
	return SetHierarchySelection(Keys);
}

bool URigHierarchyController::SetHierarchySelection(const TArray<FRigHierarchyKey>& InKeys, bool bPrintPythonCommand, bool bSetupUndo)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	if(URigHierarchy* HierarchyForSelection = Hierarchy->HierarchyForSelectionPtr.Get())
	{
		if(URigHierarchyController* ControllerForSelection = HierarchyForSelection->GetController())
		{
			return ControllerForSelection->SetHierarchySelection(InKeys, false, bSetupUndo);
		}
	}

	bool bResult = true;
	
	const bool bShouldUpdateSelection = !(InKeys.IsEmpty() && Hierarchy->OrderedSelection.IsEmpty());
	if (bShouldUpdateSelection)
	{
		// disable python printing here as we only want to print a single command instead of one per selected item
		const TGuardValue<bool> Guard(bSuspendPythonPrinting, true);
		constexpr bool bDoNotClearSelection = false;
		
		const TArray<FRigHierarchyKey> PreviousSelection(Hierarchy->OrderedSelection);

		// unselect all
		if (InKeys.IsEmpty())
		{
			constexpr bool bUnSelect = false;
			for (const FRigHierarchyKey& KeyToDeselect : PreviousSelection)
			{
				if (!SelectHierarchyKey(KeyToDeselect, bUnSelect, bDoNotClearSelection, bSetupUndo))
				{
					bResult = false;
				}
			}			
		}
		else
		{
			// update selection
			{
				constexpr bool bUnSelect = false;
				for (const FRigHierarchyKey& KeyToDeselect : PreviousSelection)
				{
					if (!InKeys.Contains(KeyToDeselect))
					{
						if (!SelectHierarchyKey(KeyToDeselect, bUnSelect, bDoNotClearSelection, bSetupUndo))
						{
							bResult = false;
						}
					}
				}
			}
			
			{
				constexpr bool bSelect = true;
				for(const FRigHierarchyKey& KeyToSelect : InKeys)
				{
					if(!PreviousSelection.Contains(KeyToSelect))
					{
						if (!SelectHierarchyKey(KeyToSelect, bSelect, bDoNotClearSelection, bSetupUndo))
						{
							bResult = false;
						}
					}
				}
			}
		}
	}

#if WITH_EDITOR
	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			const int32 NumElements = Algo::CountIf(InKeys, [](const FRigHierarchyKey& Key) { return Key.IsElement(); });
			const int32 NumComponents = Algo::CountIf(InKeys, [](const FRigHierarchyKey& Key) { return Key.IsComponent(); });
			if(NumComponents == 0)
			{
				const FString Selection = FString::JoinBy( InKeys, TEXT(", "), [](const FRigHierarchyKey& Key)
				{
					return Key.GetElement().ToPythonString();
				});
				
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("hierarchy_controller.set_selection([%s])"),
					*Selection ) );
			}
			else if(NumElements == 0)
			{
				const FString Selection = FString::JoinBy( InKeys, TEXT(", "), [](const FRigHierarchyKey& Key)
				{
					return Key.GetComponent().ToPythonString();
				});
				
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("hierarchy_controller.set_component_selection([%s])"),
					*Selection ) );
			}
		}
	}
#endif

	return bResult;
}

FRigElementKey URigHierarchyController::AddBone(FName InName, FRigElementKey InParent, FTransform InTransform,
                                                bool bTransformInGlobal, ERigBoneType InBoneType, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Bone", "Add Bone"));
        Hierarchy->Modify();
	}
#endif

	FRigBoneElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigBoneElement>(Hierarchy->CreateElement(ERigElementType::Bone, InName, InParent, bUpdateAllElementsStorage));
		NewElement->BoneType = InBoneType;
		Hierarchy->InitializeElement(NewElement, InName, InParent);

		FRigBaseElement* Parent = Hierarchy->Get(Hierarchy->GetIndex(InParent));
		InitializeElementTransforms(Hierarchy, NewElement, Parent, InTransform, bTransformInGlobal, InName);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddBonePythonCommands(NewElement);
			for (const FString& Command : Commands)
			{			
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();
		
	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddNull(FName InName, FRigElementKey InParent, FTransform InTransform,
                                                bool bTransformInGlobal, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Null", "Add Null"));
		Hierarchy->Modify();
	}
#endif

	FRigNullElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigNullElement>(Hierarchy->CreateElement(ERigElementType::Null, InName, InParent, bUpdateAllElementsStorage));
		Hierarchy->InitializeElement(NewElement, InName, InParent);

		FRigBaseElement* Parent = Hierarchy->Get(Hierarchy->GetIndex(InParent));
		InitializeElementTransforms(Hierarchy, NewElement, Parent, InTransform, bTransformInGlobal, InName);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddNullPythonCommands(NewElement);
			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddControl(
	FName InName,
	FRigElementKey InParent,
	FRigControlSettings InSettings,
	FRigControlValue InValue,
	FTransform InOffsetTransform,
	FTransform InShapeTransform,
	bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Control", "Add Control"));
		Hierarchy->Modify();
	}
#endif

	FRigControlElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigControlElement>(Hierarchy->CreateElement(ERigElementType::Control, InName, InParent, bUpdateAllElementsStorage));

		FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

		FControlSettingsTopology& TopologySettings = Hierarchy->GetMutableHierarchyControlSettingsTopology(NewElement);
		FControlSettingsData& DataSettings = Hierarchy->GetControlSettingsData(NewElement);
		TopologySettings.CopyFrom(InSettings);
		DataSettings.CopyFrom(InSettings);

		if (TopologySettings.LimitEnabled.IsEmpty())
		{
			TopologySettings.SetupLimitArrayForType();
		}

		if (!TopologySettings.DisplayName.IsNone())
		{
			// avoid self name collision
			FName DesiredDisplayName = TopologySettings.DisplayName;
			TopologySettings.DisplayName = NAME_None;

			TopologySettings.DisplayName = Hierarchy->GetSafeNewDisplayName(InParent, DesiredDisplayName);
		}
		else if (Hierarchy->HasExecuteContext())
		{
			const FControlRigExecuteContext& CRContext = Hierarchy->ExecuteContext->GetPublicData<FControlRigExecuteContext>();
			if (!CRContext.GetRigModulePrefix().IsEmpty())
			{
				// avoid self name collision
				TopologySettings.DisplayName = NAME_None;
				TopologySettings.DisplayName = Hierarchy->GetSafeNewDisplayName(InParent, NewElement->Key.Name);
			}
		}

		Hierarchy->InitializeElement(NewElement, InName, InParent);

		Hierarchy->GetControlShapeTransform(NewElement, ERigTransformType::CurrentLocal);
		Hierarchy->GetControlShapeTransform(NewElement, ERigTransformType::InitialLocal);
		NewElement->GetShapeDirtyState().MarkDirty(HierarchyStorage, ERigTransformType::CurrentGlobal);
		NewElement->GetShapeDirtyState().MarkDirty(HierarchyStorage, ERigTransformType::InitialGlobal);

		FRigBaseElement* Parent = Hierarchy->Get(Hierarchy->GetIndex(InParent));
		InitializeElementTransforms(Hierarchy, NewElement, Parent, FTransform::Identity, false, InName);

		URigHierarchy::SetElementTransform(HierarchyStorage, NewElement, ERigTransformStorageType::Offset, ERigTransformType::InitialLocal, InOffsetTransform);
		URigHierarchy::MarkElementTransformClean(HierarchyStorage, NewElement, ERigTransformStorageType::Offset, ERigTransformType::InitialLocal);
		URigHierarchy::SetElementTransform(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, ERigTransformType::InitialLocal, InShapeTransform);
		URigHierarchy::MarkElementTransformClean(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, ERigTransformType::InitialLocal);

		Hierarchy->SetControlValue(NewElement, InValue, ERigControlValueType::Initial, false);

		const FTransform LocalTransform = Hierarchy->GetTransform(NewElement, ERigTransformType::InitialLocal);
		static constexpr bool bInitial = true;
		Hierarchy->SetControlPreferredEulerAngles(NewElement, LocalTransform, bInitial);

		URigHierarchy::MarkElementTransformDirty(HierarchyStorage, NewElement, ERigTransformStorageType::Offset, ERigTransformType::InitialGlobal);
		URigHierarchy::MarkElementTransformDirty(HierarchyStorage, NewElement, ERigTransformStorageType::Pose, ERigTransformType::InitialGlobal);
		URigHierarchy::MarkElementTransformDirty(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);

		constexpr bool bUpdateDirtyState = true;
		URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, NewElement, ERigTransformStorageType::Offset, bUpdateDirtyState);
		URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, NewElement, ERigTransformStorageType::Pose, bUpdateDirtyState);
		URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, bUpdateDirtyState);
		NewElement->PreferredEulerAngles.Current = NewElement->PreferredEulerAngles.Initial;

		Hierarchy->GetControlShapeTransform(NewElement, ERigTransformType::CurrentLocal);
		Hierarchy->GetControlShapeTransform(NewElement, ERigTransformType::InitialLocal);
		URigHierarchy::MarkElementTransformDirty(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
		URigHierarchy::MarkElementTransformDirty(HierarchyStorage, NewElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddControlPythonCommands(NewElement);
			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddAnimationChannel(FName InName, FRigElementKey InParentControl,
	FRigControlSettings InSettings, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	if(const FRigControlElement* ParentControl = Hierarchy->Find<FRigControlElement>(InParentControl))
	{
		InSettings.AnimationType = ERigControlAnimationType::AnimationChannel;
		InSettings.bGroupWithParentControl = true;

		return AddControl(InName, ParentControl->GetKey(), InSettings, InSettings.GetIdentityValue(),
			FTransform::Identity, FTransform::Identity, bSetupUndo, bPrintPythonCommand);
	}

	return FRigElementKey();
}

FRigElementKey URigHierarchyController::AddCurve(FName InName, float InValue, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Curve", "Add Curve"));
		Hierarchy->Modify();
	}
#endif

	FRigCurveElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = false;
		NewElement = CastChecked<FRigCurveElement>(Hierarchy->CreateElement(ERigElementType::Curve, InName, FRigElementKey(), bUpdateAllElementsStorage));
		Hierarchy->InitializeElement(NewElement, InName, FRigElementKey());

		FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();
		NewElement->Set(HierarchyStorage, InValue, false);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddCurvePythonCommands(NewElement);
			for (const FString& Command : Commands)
			{
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddReference(FName InName, FRigElementKey InParent,
	FRigReferenceGetWorldTransformDelegate InDelegate, bool bSetupUndo)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Reference", "Add Reference"));
		Hierarchy->Modify();
	}
#endif

	FRigReferenceElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigReferenceElement>(Hierarchy->CreateElement(ERigElementType::Reference, InName, InParent, bUpdateAllElementsStorage));
		
		Hierarchy->SetRigReferenceGetWorldTransformDelegate(NewElement, InDelegate);

		Hierarchy->InitializeElement(NewElement, InName, InParent);

		InitializeElementTransforms(Hierarchy, NewElement, nullptr, FTransform::Identity, false, InName);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();
#endif

	Hierarchy->EnsureCacheValidity();

	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddConnector(FName InName, FRigConnectorSettings InSettings, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	// only allow to add one primary connector
	if(InSettings.Type == EConnectorType::Primary)
	{
		InSettings.bIsArray = false;
		
		const TArray<FRigConnectorElement*>& Connectors = Hierarchy->GetConnectorElements();
		for(const FRigConnectorElement* Connector : Connectors)
		{
			if(Connector->IsPrimary())
			{
				if(Hierarchy->HasExecuteContext())
				{
					const FControlRigExecuteContext& CRContext = Hierarchy->ExecuteContext->GetPublicData<FControlRigExecuteContext>();
					const FString ModulePrefix = CRContext.GetRigModulePrefix();
					if(!ModulePrefix.IsEmpty())
					{
						const FString ConnectorModulePrefix = Hierarchy->GetModulePrefix(Connector->GetKey());
						if(!ConnectorModulePrefix.IsEmpty() && ConnectorModulePrefix.Equals(ModulePrefix, ESearchCase::IgnoreCase))
						{
							static constexpr TCHAR Format[] = TEXT("Cannot add connector '%s' - there already is a primary connector.");
							ReportAndNotifyErrorf(Format, *InName.ToString());
							return FRigElementKey();
						}
					}
				}
			}
		}

		if(InSettings.bOptional)
		{
			static constexpr TCHAR Format[] = TEXT("Cannot add connector '%s' - primary connectors cannot be optional.");
			ReportAndNotifyErrorf(Format, *InName.ToString());
			return FRigElementKey();
		}
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Connector", "Add Connector"));
		Hierarchy->Modify();
	}
#endif

	FRigConnectorElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigConnectorElement>(Hierarchy->CreateElement(ERigElementType::Connector, InName, FRigElementKey(), bUpdateAllElementsStorage));
		NewElement->Settings = InSettings;
		Hierarchy->InitializeElement(NewElement, InName, FRigElementKey());

	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddConnectorPythonCommands(NewElement);
			for (const FString& Command : Commands)
			{			
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();
		
	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddSocket(FName InName, FRigElementKey InParent, FTransform InTransform,
	bool bTransformInGlobal, const FLinearColor& InColor, const FString& InDescription, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Socket", "Add Socket"));
		Hierarchy->Modify();
	}
#endif

	FRigSocketElement* NewElement = nullptr;
	{
		const TGuardValue<bool> DisableCacheValidityChecks(Hierarchy->bEnableCacheValidityCheck, false);

		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		constexpr bool bUpdateAllElementsStorage = true;
		NewElement = CastChecked<FRigSocketElement>(Hierarchy->CreateElement(ERigElementType::Socket, InName, InParent, bUpdateAllElementsStorage));
		Hierarchy->InitializeElement(NewElement, InName, InParent);

		FRigBaseElement* Parent = Hierarchy->Get(Hierarchy->GetIndex(InParent));
		InitializeElementTransforms(Hierarchy, NewElement, Parent, InTransform, bTransformInGlobal, InName);

		NewElement->SetColor(InColor, Hierarchy);
		NewElement->SetDescription(InDescription, Hierarchy);
		Hierarchy->SetRigElementKeyMetadata(NewElement->Key, FRigSocketElement::DesiredParentMetaName, InParent);
	}
	Notify(ERigHierarchyNotification::ElementAdded, NewElement);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddSocketPythonCommands(NewElement);
			for (const FString& Command : Commands)
			{			
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();
		
	return NewElement->Key;
}

FRigElementKey URigHierarchyController::AddDefaultRootSocket()
{
	FRigElementKey SocketKey;
	if(const URigHierarchy* CurrentHierarchy = GetHierarchy())
	{
		static const FRigElementKey RootSocketKey(TEXT("Root"), ERigElementType::Socket);
		if(CurrentHierarchy->Contains(RootSocketKey))
		{
			return RootSocketKey;
		}

		CurrentHierarchy->ForEach<FRigBoneElement>([this, CurrentHierarchy, &SocketKey](const FRigBoneElement* Bone) -> bool
		{
			// find first root bone
			if(CurrentHierarchy->GetNumberOfParents(Bone) == 0)
			{
				SocketKey = AddSocket(RootSocketKey.Name, Bone->GetKey(), FTransform::Identity);

				// stop
				return false;
			}

			// continue with the search
			return true;
		});
	}
	return SocketKey; 
}

FRigControlSettings URigHierarchyController::GetControlSettings(FRigElementKey InKey) const
{
	if(!IsValid())
	{
		return FRigControlSettings();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(InKey);
	if(ControlElement == nullptr)
	{
		return FRigControlSettings();
	}

	return Hierarchy->MakeControlSettings(ControlElement);
}

bool URigHierarchyController::SetControlSettings(FRigElementKey InKey, FRigControlSettings InSettings, bool bSetupUndo) const
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(InKey);
	if(ControlElement == nullptr)
	{
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "SetControlSettings", "Set Control Settings"));
		Hierarchy->Modify();
	}
#endif

	// COW and topology version bump only when topology changed; data and limits are always updated.
	const FControlSettingsTopology NormalizedSettings(InSettings);
	if (NormalizedSettings != Hierarchy->GetControlSettingsTopology(static_cast<const FRigControlElement*>(ControlElement)))
	{
		FRigHierarchyMutationGuard TopologyMutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::Topology);
		if (TopologyMutationGuard.WasTopologyCopied())
		{
			ControlElement = Hierarchy->Find<FRigControlElement>(InKey);
			check(ControlElement != nullptr);
		}

		Hierarchy->GetMutableHierarchyControlSettingsTopology(ControlElement) = NormalizedSettings;
	}

	FControlSettingsData& ControlSettingsData = Hierarchy->GetControlSettingsData(ControlElement);
	ControlSettingsData.CopyFrom(InSettings);

	FRigControlValue InitialValue = Hierarchy->GetControlValue(ControlElement, ERigControlValueType::Initial);
	FRigControlValue CurrentValue = Hierarchy->GetControlValue(ControlElement, ERigControlValueType::Current);

	NormalizedSettings.ApplyLimits(InitialValue);
	NormalizedSettings.ApplyLimits(CurrentValue);

	Hierarchy->Notify(ERigHierarchyNotification::ControlSettingChanged, ControlElement);

	Hierarchy->SetControlValue(ControlElement, InitialValue, ERigControlValueType::Initial, bSetupUndo);
	Hierarchy->SetControlValue(ControlElement, CurrentValue, ERigControlValueType::Current, bSetupUndo);

#if WITH_EDITOR
    TransactionPtr.Reset();
#endif

	Hierarchy->EnsureCacheValidity();

	return true;
}

FControlSettingsData URigHierarchyController::GetControlData(FRigElementKey InKey) const
{
	if (!IsValid())
	{
		return FControlSettingsData();
	}

	const URigHierarchy* Hierarchy = GetHierarchy();

	const FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(InKey);
	if (ControlElement == nullptr)
	{
		ReportWarningf(TEXT("Cannot Get Control Data: '%s' not found or is not a control."), *InKey.ToString());
		return FControlSettingsData();
	}

	return Hierarchy->GetControlSettingsData(ControlElement);
}

bool URigHierarchyController::SetControlData(FRigElementKey InKey, const FControlSettingsData& InData, bool bSetupUndo) const
{
	if (!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(InKey);
	if (ControlElement == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Control Data: '%s' not found or is not a control."), *InKey.ToString());
		return false;
	}

	Hierarchy->SetControlData(ControlElement, InData, bSetupUndo);
	return true;
}

FRigComponentKey URigHierarchyController::AddComponent(UScriptStruct* InComponentStruct, FName InName, FRigElementKey InElement, FString InContent, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Components);
	if(!IsValid())
	{
		return FRigComponentKey();
	}
	
	if(InComponentStruct == nullptr)
	{
		ReportError(TEXT("The passed component struct is nullptr."));
		return FRigComponentKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);

#if WITH_EDITOR
	// Transaction setup stays outside ElementsLock: Hierarchy->Modify() fires UObject delegates
	// that can take other locks, risking a lock-order inversion / deadlock with ElementsLock.
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Component", "Add Component"));
		Hierarchy->Modify();
	}
#endif

	if(InName.IsNone())
	{
		const FStructOnScope StructOnScope(InComponentStruct);
		if(const FRigBaseComponent* StructMemory = reinterpret_cast<const FRigBaseComponent*>(StructOnScope.GetStructMemory()))
		{
			InName = StructMemory->GetDefaultComponentName();
			check(!InName.IsNone());
		}
	}

	FRigBaseComponent* NewComponent = nullptr;
	{
		// Single guard covers Find + CanAddComponent + MakeComponent so the Element pointer
		// stays in the same private topology snapshot for the whole sequence. EBumpFlags::None
		// because the inner MakeComponent has its own Topology-bumping guard.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

		FRigBaseElement* Element = Hierarchy->Find(InElement);
		if(Element == nullptr)
		{
			ReportErrorf(TEXT("The element '%s' could not be found."), *InElement.ToString());
			return FRigComponentKey();
		}

		FString FailureReason;
		if(!Hierarchy->CanAddComponent(InElement, InComponentStruct, &FailureReason))
		{
			ReportError(FailureReason);
			return FRigComponentKey();
		}

		NewComponent = Hierarchy->MakeComponent(InComponentStruct, InName, Element);
		NewComponent->CreatedAtInstructionIndex = CurrentInstructionIndex;
	}
	// Intentionally outside the lock scope: SetComponentContent fires Notify(ComponentContentChanged),
	// which can cause a listening hierarchy to share RigHierarchyTopology (IsUnique() -> false) or
	// deadlock if a listener re-enters a locked method. This is safe because Notify(ComponentAdded)
	// -- the signal that the component exists -- fires only after SetComponentContent returns.
	if (!InContent.IsEmpty())
	{
		SetComponentContent(NewComponent->GetKey(), InContent, false, false);
	}

	Notify(ERigHierarchyNotification::ComponentAdded, NewComponent);

	// allow the component to react to it being spawned
	NewComponent->OnAddedToHierarchy(Hierarchy, this);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			TArray<FString> Commands = GetAddComponentPythonCommands(NewComponent);
			for (const FString& Command : Commands)
			{			
				RigVMPythonUtils::Print(PageTitle,
					FString::Printf(TEXT("%s"), *Command));
			}
		}
	}
#endif

	return NewComponent->GetKey();
}

bool URigHierarchyController::RemoveComponent(FRigComponentKey InComponent, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	if(!InComponent.IsValid())
	{
		ReportError(TEXT("The passed component key is invalid."));
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseComponent* Component = Hierarchy->FindComponent(InComponent);
	if(Component == nullptr)
	{
		ReportErrorf(TEXT("The component '%s' cannot be found."), *InComponent.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Remove Component", "Remove Component"));
		Hierarchy->Modify();
	}
#endif

	Notify(ERigHierarchyNotification::ComponentRemoved, Component);
	Hierarchy->DestroyComponent(Component);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_component(%s)"), *InComponent.ToPythonString()));
		}
	}
#endif

	return true;
}

FRigComponentKey URigHierarchyController::RenameComponent(FRigComponentKey InComponent, FName InName, bool bSetupUndo, bool bPrintPythonCommand,
	bool bClearSelection)
{
	if(!IsValid())
	{
		return FRigComponentKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseComponent* Component = Hierarchy->FindComponent(InComponent);
	if(Component == nullptr)
	{
		ReportWarningf(TEXT("Cannot Rename Component: '%s' not found."), *InComponent.ToString());
		return FRigComponentKey();
	}

	// deselect the key that will no longer exists after rename
	// no need to trigger a reselect since we always clear selection after rename
	const bool bWasSelected = Hierarchy->IsComponentSelected(InComponent); 
	if (bWasSelected)
	{
		DeselectComponent(Component->GetKey());
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Rename Component", "Rename Component"));
		Hierarchy->Modify();
	}
#endif

	const bool bRenamed = Hierarchy->RenameComponent(Component, InName, bClearSelection, bSetupUndo);

#if WITH_EDITOR
	if(!bRenamed && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bRenamed && bClearSelection)
	{
		ClearSelection();
	}

	if (!bClearSelection && bWasSelected)
	{
		SelectComponent(Component->GetKey(), true);
	}

	if (bRenamed && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle, 
				FString::Printf(TEXT("hierarchy_controller.rename_component(%s, %s)"),
				*InComponent.ToPythonString(),
				*RigVMPythonUtils::StringToPythonString(InName.ToString())));
		}
	}
#endif

	return bRenamed ? Component->GetKey() : FRigComponentKey();
}

FRigComponentKey URigHierarchyController::ReparentComponent(FRigComponentKey InComponentKey, FRigElementKey InParentElementKey, bool bSetupUndo,
	bool bPrintPythonCommand, bool bClearSelection)
{
	if(!IsValid())
	{
		return FRigComponentKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseComponent* Component = Hierarchy->FindComponent(InComponentKey);
	if(Component == nullptr)
	{
		ReportWarningf(TEXT("Cannot Reparent Component: '%s' not found."), *InComponentKey.ToString());
		return FRigComponentKey();
	}

	const bool bWasSelected = Hierarchy->IsComponentSelected(Component);
	if (bWasSelected)
	{
		DeselectComponent(Component->GetKey());
	}

	// it's ok if this is nullptr
	FRigBaseElement* ParentElement = Hierarchy->Find(InParentElementKey);

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Reparent Component", "Reparent Component"));
		Hierarchy->Modify();
	}
#endif

	const bool bReparented = Hierarchy->ReparentComponent(Component, ParentElement, bClearSelection, bSetupUndo);

#if WITH_EDITOR
	if(!bReparented && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bReparented && bClearSelection)
	{
		ClearSelection();
	}

	if (!bClearSelection && bWasSelected)
	{
		SelectComponent(Component->GetKey(), true);
	}

	if (bReparented && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle, 
				FString::Printf(TEXT("hierarchy_controller.reparent_component(%s, %s)"),
				*InComponentKey.ToPythonString(),
				*InParentElementKey.ToPythonString()));
		}
	}
#endif

	return bReparented ? Component->GetKey() : FRigComponentKey();
}

bool URigHierarchyController::SetComponentContent(FRigComponentKey InComponent, const FString& InContent, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}
	
	if(!InComponent.IsValid())
	{
		ReportError(TEXT("The passed component key is valid."));
		return false;
	}

	if(InContent.IsEmpty())
	{
		ReportError(TEXT("The passed content is empty."));
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);
	
	FRigBaseComponent* Component = Hierarchy->FindComponent(InComponent);
	if(Component == nullptr)
	{
		ReportErrorf(TEXT("The component '%s' cannot be found."), *InComponent.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Set Component Content", "Set Component Content"));
		Hierarchy->Modify();
	}
#endif

	// create a dummy component first to import onto
	FStructOnScope ScopedStruct(Component->GetScriptStruct());
	FRigHierarchyImportErrorContext ErrorPipe;
	Component->GetScriptStruct()->ImportText(*InContent, ScopedStruct.GetStructMemory(), nullptr, EPropertyPortFlags::PPF_None, &ErrorPipe, Component->GetScriptStruct()->GetName(), true);
	if (ErrorPipe.NumErrors > 0)
	{
		return false;;
	}

	// now import onto the actual component
	ErrorPipe.NumErrors = 0;
	Component->GetScriptStruct()->ImportText(*InContent, Component, nullptr, EPropertyPortFlags::PPF_None, &ErrorPipe, Component->GetScriptStruct()->GetName(), true);

	Notify(ERigHierarchyNotification::ComponentContentChanged, Component);

#if WITH_EDITOR
	TransactionPtr.Reset();

	if (bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.set_component_content( %s, %s)"), *InComponent.ToPythonString(), *RigVMPythonUtils::StringToPythonString(InContent)));
		}
	}
#endif

	return true;
}

bool URigHierarchyController::SetComponentState(FRigComponentKey InComponent, const FRigComponentState& InState, bool bSetupUndo)
{
	if(!IsValid())
	{
		return false;
	}
	
	if(!InComponent.IsValid())
	{
		ReportError(TEXT("The passed component key is valid."));
		return false;
	}

	if(!InState.IsValid())
	{
		ReportError(TEXT("The passed content is not valid."));
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);
	
	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseComponent* Component = Hierarchy->FindComponent(InComponent);
	if(Component == nullptr)
	{
		ReportErrorf(TEXT("The component '%s' cannot be found."), *InComponent.ToString());
		return false;
	}

	if(InState.GetComponentStruct() != Component->GetScriptStruct())
	{
		ReportErrorf(TEXT("The passed content(%s) does not match the component(%s)."), *InState.GetComponentStruct()->GetName(), *Component->GetScriptStruct()->GetName());
		return false;
	}

	const FRigComponentState CurrentState = Component->GetState();
	if(CurrentState == InState)
	{
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Set Component State", "Set Component State"));
		Hierarchy->Modify();
	}
#endif

	if(!Component->SetState(InState))
	{
#if WITH_EDITOR
		if(TransactionPtr)
		{
			TransactionPtr->Cancel();
		}
#endif
		return false;
	}
	Notify(ERigHierarchyNotification::ComponentContentChanged, Component);

#if WITH_EDITOR
	TransactionPtr.Reset();
#endif

	return true;
}

TArray<FRigElementKey> URigHierarchyController::ImportBones(
	USkeletalMesh* InSkeletalMesh,
	const FName& InNameSpace,
	bool bReplaceExistingBones,
	bool bRemoveObsoleteBones,
	bool bSelectBones,
	bool bSetupUndo)
{
	if (InSkeletalMesh == nullptr)
	{
		return TArray<FRigElementKey>();
	}

	USkeleton* MeshSkeleton = InSkeletalMesh->GetSkeleton();
	if (MeshSkeleton == nullptr)
	{
		// there is no skeleton to restrict the bone list against, so the mesh's own
		// reference skeleton is the complete list of bones by definition
		return ImportBones(InSkeletalMesh->GetRefSkeleton(), InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
	}

	// walk the skeleton's reference skeleton rather than the mesh's - GetMeshBoneIndexFromSkeletonBoneIndex
	// indexes the skeleton to mesh link up table with the bone index it is given, so passing a mesh bone
	// index reports the wrong bones as excluded (and reads out of bounds once the mesh has more bones
	// than the skeleton).
	const FReferenceSkeleton& RefSkeleton = MeshSkeleton->GetReferenceSkeleton();
	const TArray<FMeshBoneInfo>& RefBoneInfos = RefSkeleton.GetRefBoneInfo();
	const TArray<FTransform>& RefBonePoses = RefSkeleton.GetRefBonePose();

	TArray<FMeshBoneInfo> BoneInfos;
	BoneInfos.Reserve(RefBoneInfos.Num());
	TArray<FTransform> BoneTransforms;
	BoneTransforms.Reserve(RefBonePoses.Num());

	const int32 NumSkeletonBones = RefBoneInfos.Num();
	for (int32 SkeletonBoneIndex = 0; SkeletonBoneIndex < NumSkeletonBones; ++SkeletonBoneIndex)
	{
		if (MeshSkeleton->GetMeshBoneIndexFromSkeletonBoneIndex(InSkeletalMesh, SkeletonBoneIndex) == INDEX_NONE)
		{
			// the bone does not exist in the mesh and has been excluded.
			// add an empty bone info to keep the parent indices below intact
			BoneInfos.Add(FMeshBoneInfo());
			BoneTransforms.Add(FTransform::Identity);
		}
		else
		{
			BoneInfos.Add(RefBoneInfos[SkeletonBoneIndex]);
			BoneTransforms.Add(RefBonePoses[SkeletonBoneIndex]);
		}
	}

	return ImportBones(BoneInfos, BoneTransforms, InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
}

TArray<FRigElementKey> URigHierarchyController::ImportBones(const FReferenceSkeleton& InSkeleton,
	const FName& InNameSpace, bool bReplaceExistingBones, bool bRemoveObsoleteBones, bool bSelectBones,
	bool bSetupUndo)
{
	const TArray<FMeshBoneInfo>& BoneInfos = InSkeleton.GetRefBoneInfo();
	const TArray<FTransform>& BoneTransforms = InSkeleton.GetRefBonePose();

	return ImportBones(BoneInfos, BoneTransforms, InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
}

TArray<FRigElementKey> URigHierarchyController::ImportBones(
	const TArray<FMeshBoneInfo> & BoneInfos,
	const TArray<FTransform>& BoneTransforms,
	const FName& InNameSpace,
	bool bReplaceExistingBones,
	bool bRemoveObsoleteBones,
	bool bSelectBones,
	bool bSetupUndo)
{
	const TGuardValue<bool> CycleCheckGuard(bSuspendParentCycleCheck, true);

	TArray<FRigElementKey> AddedBones;

	if(!IsValid())
	{
		return AddedBones;
	}
	
	TArray<FRigElementKey> BonesToSelect;
	TMap<FName, FName> BoneNameMap;

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	Hierarchy->ResetPoseToInitial();

	struct Local
	{
		static FName DetermineBoneName(const FName& InBoneName, const FName& InLocalNameSpace)
		{
			if (InLocalNameSpace == NAME_None || InBoneName == NAME_None)
			{
				return InBoneName;
			}
			return *FString::Printf(TEXT("%s_%s"), *InLocalNameSpace.ToString(), *InBoneName.ToString());
		}
	};

	if (bReplaceExistingBones)
	{
		const TArray<FRigBoneElement*>& AllBones = GetHierarchy()->GetBoneElements();
		for(const FRigBaseElement* BoneElement : AllBones)
		{
			BoneNameMap.Add(BoneElement->GetFName(), BoneElement->GetFName());
		}

		for (int32 Index = 0; Index < BoneInfos.Num(); ++Index)
		{
			const FName& BoneName = BoneInfos[Index].Name;
			if (BoneName == NAME_None)
			{
				continue;
			}
			const FRigElementKey ExistingBoneKey(BoneName, ERigElementType::Bone);
			const int32 ExistingBoneIndex = Hierarchy->GetIndex(ExistingBoneKey);
			
			const FName DesiredBoneName = Local::DetermineBoneName(BoneName, InNameSpace);
			const int32 ParentBoneIndex = BoneInfos[Index].ParentIndex;
			FName ParentName = (ParentBoneIndex != INDEX_NONE && BoneInfos.IsValidIndex(ParentBoneIndex)) ? BoneInfos[ParentBoneIndex].Name : NAME_None;
			ParentName = Local::DetermineBoneName(ParentName, InNameSpace);

			const FName* MappedParentNamePtr = BoneNameMap.Find(ParentName);
			if (MappedParentNamePtr)
			{
				ParentName = *MappedParentNamePtr;
			}

			const FRigElementKey ParentKey(ParentName, ERigElementType::Bone);

			// if this bone already exists
			if (ExistingBoneIndex != INDEX_NONE)
			{
				const int32 ParentIndex = Hierarchy->GetIndex(ParentKey);
				
				// check it's parent
				if (ParentIndex != INDEX_NONE)
				{
					SetParent(ExistingBoneKey, ParentKey, bSetupUndo);
				}

				Hierarchy->SetInitialLocalTransform(ExistingBoneIndex, BoneTransforms[Index], true, bSetupUndo);
				Hierarchy->SetLocalTransform(ExistingBoneIndex, BoneTransforms[Index], true, bSetupUndo);

				BonesToSelect.Add(ExistingBoneKey);
			}
			else
			{
				const FRigElementKey AddedBoneKey = AddBone(DesiredBoneName, ParentKey, BoneTransforms[Index], false, ERigBoneType::Imported, bSetupUndo);
				BoneNameMap.Add(DesiredBoneName, AddedBoneKey.Name);
				AddedBones.Add(AddedBoneKey);
				BonesToSelect.Add(AddedBoneKey);
			}
		}

	}
	else // import all as new
	{
		for (int32 Index = 0; Index < BoneInfos.Num(); ++Index)
		{
			const FName& BoneName = BoneInfos[Index].Name;
			if (BoneName == NAME_None)
			{
				continue;
			}
			FName DesiredBoneName = Local::DetermineBoneName(BoneName, InNameSpace);
			FName ParentName = (BoneInfos[Index].ParentIndex != INDEX_NONE) ? BoneInfos[BoneInfos[Index].ParentIndex].Name : NAME_None;
			ParentName = Local::DetermineBoneName(ParentName, InNameSpace);

			const FName* MappedParentNamePtr = BoneNameMap.Find(ParentName);
			if (MappedParentNamePtr)
			{
				ParentName = *MappedParentNamePtr;
			}

			const FRigElementKey ParentKey(ParentName, ERigElementType::Bone);
			const FRigElementKey AddedBoneKey = AddBone(DesiredBoneName, ParentKey, BoneTransforms[Index], false, ERigBoneType::Imported, bSetupUndo);
			BoneNameMap.Add(DesiredBoneName, AddedBoneKey.Name);
			AddedBones.Add(AddedBoneKey);
			BonesToSelect.Add(AddedBoneKey);
		}
	}

	if (bReplaceExistingBones && bRemoveObsoleteBones)
	{
		TMap<FName, int32> BoneNameToIndexInSkeleton;
		for (const FMeshBoneInfo& BoneInfo : BoneInfos)
		{
			const FName& BoneName = BoneInfo.Name;
			if (BoneName == NAME_None)
			{
				continue;
			}
			FName DesiredBoneName = Local::DetermineBoneName(BoneName, InNameSpace);
			BoneNameToIndexInSkeleton.Add(DesiredBoneName, BoneNameToIndexInSkeleton.Num());
		}
		
		TArray<FRigElementKey> BonesToDelete;
		const TArray<FRigBoneElement*>& AllBones = GetHierarchy()->GetBoneElements();
		for(FRigBoneElement* BoneElement : AllBones)
		{
			if (BoneElement && !BoneNameToIndexInSkeleton.Contains(BoneElement->GetFName()))
			{
				if (BoneElement->BoneType == ERigBoneType::Imported)
				{
					BonesToDelete.Add(BoneElement->GetKey());
				}
			}
		}

		for (const FRigElementKey& BoneToDelete : BonesToDelete)
		{
			TArray<FRigElementKey> Children = Hierarchy->GetChildren(BoneToDelete);
			Algo::Reverse(Children);
			
			for (const FRigElementKey& Child : Children)
			{
				if(BonesToDelete.Contains(Child))
				{
					continue;
				}
				RemoveAllParents(Child, true, bSetupUndo);
			}
		}

		for (const FRigElementKey& BoneToDelete : BonesToDelete)
		{
			RemoveElement(BoneToDelete);
			BonesToSelect.Remove(BoneToDelete);
		}

		// order the sub indices like the bones in the skeleton. the sub index addresses the element's
		// slot in the per type transform storage, so it has to stay dense - excluded bones must not
		// leave a gap or the trailing bones index past the end of the storage during construction.
		// SubIndex is hashed by ComputeElementHash. Bump Topology so the cached hash invalidates
		// when bones merely shift slots in the skeleton (no add/remove) -- otherwise GetTopologyHash()
		// returns the old value until something else triggers invalidation.
		{
			FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::Topology);
			int32 SubIndex = 0;
			for (int32 Index = 0; Index < BoneInfos.Num(); ++Index)
			{
				const FName& BoneName = BoneInfos[Index].Name;
				if (BoneName == NAME_None)
				{
					continue;
				}
				FName DesiredBoneName = Local::DetermineBoneName(BoneName, InNameSpace);
				const FRigElementKey Key(DesiredBoneName, ERigElementType::Bone);
				if(FRigBoneElement* BoneElement = Hierarchy->Find<FRigBoneElement>(Key))
				{
					BoneElement->SubIndex = SubIndex++;
				}
			}
		}
	}

	if (bSelectBones)
	{
		SetSelection(BonesToSelect);
	}

	Hierarchy->EnsureCacheValidity();

	return AddedBones;
}

TArray<FRigElementKey> URigHierarchyController::ImportBones(USkeleton* InSkeleton, FName InNameSpace,
                                                            bool bReplaceExistingBones, bool bRemoveObsoleteBones,
                                                            bool bSelectBones, bool bSetupUndo,
                                                            bool bPrintPythonCommand)
{
	FReferenceSkeleton EmptySkeleton;
	FReferenceSkeleton& RefSkeleton = EmptySkeleton; 
	if (InSkeleton != nullptr)
	{
		RefSkeleton = InSkeleton->GetReferenceSkeleton();
	}

	const TArray<FRigElementKey> BoneKeys = ImportBones(RefSkeleton, InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones,
	                   bSelectBones, bSetupUndo);

#if WITH_EDITOR
	if (!BoneKeys.IsEmpty() && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.import_bones_from_asset('%s', %s, %s, %s, %s)"),
				(InSkeleton != nullptr) ? *InSkeleton->GetPathName() : TEXT(""),
				*RigVMPythonUtils::StringToPythonString(InNameSpace.ToString()),
				(bReplaceExistingBones) ? TEXT("True") : TEXT("False"),
				(bRemoveObsoleteBones) ? TEXT("True") : TEXT("False"),
				(bSelectBones) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
	return BoneKeys;
}

TArray<FRigElementKey> URigHierarchyController::ImportBonesFromSkeletalMesh(
	USkeletalMesh* InSkeletalMesh,
	const FName& InNameSpace,
	bool bReplaceExistingBones,
	bool bRemoveObsoleteBones,
	bool bSelectBones,
	bool bSetupUndo,
	bool bPrintPythonCommand)
{
	const TArray<FRigElementKey> BoneKeys = ImportBones(InSkeletalMesh, InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);

#if WITH_EDITOR
	if (!BoneKeys.IsEmpty() && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.import_bones_from_skeletal_mesh(unreal.load_object(name=%s, outer=None), %s, %s, %s, %s)"),
					*RigVMPythonUtils::StringToPythonString(InSkeletalMesh->GetPathName()),
					*RigVMPythonUtils::StringToPythonString(InNameSpace.ToString()),
					(bReplaceExistingBones) ? TEXT("True") : TEXT("False"),
					(bRemoveObsoleteBones) ? TEXT("True") : TEXT("False"),
					(bSelectBones) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
	return BoneKeys;
}

TArray<FRigElementKey> URigHierarchyController::ImportSocketsFromSkeletalMesh(USkeletalMesh* InSkeletalMesh, const FName& InNameSpace,
	bool bReplaceExistingSockets, bool bRemoveObsoleteSockets, bool bSelectSockets, bool bSetupUndo, bool bPrintPythonCommand)
{
	if (!::IsValid(InSkeletalMesh))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot import sockets. InSkeletalMesh is invalid."));
		return TArray<FRigElementKey>();
	}

	const TGuardValue<bool> CycleCheckGuard(bSuspendParentCycleCheck, true);
	
	TArray<FRigElementKey> SocketKeys;
	
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		for(int32 SocketIndex = 0; SocketIndex < InSkeletalMesh->NumSockets(); SocketIndex++)
		{
			if(const USkeletalMeshSocket* Socket = InSkeletalMesh->GetSocketByIndex(SocketIndex))
			{
				const FRigElementKey ParentKey(Hierarchy->GetSanitizedName(Socket->BoneName, true).GetFName(), ERigElementType::Bone);
				if(Hierarchy->Contains(ParentKey))
				{
					FRigElementKey SocketKey(Hierarchy->GetSanitizedName(Socket->SocketName, true).GetFName(), ERigElementType::Null);
					const FTransform SocketTransform = Socket->GetSocketLocalTransform();

					if(bReplaceExistingSockets && Hierarchy->Contains(SocketKey))
					{
						// set the parent - doesn't do anything if the parent is already correct
						SetParent(SocketKey, ParentKey, false, bSetupUndo, false);

						// update the transforms
						Hierarchy->SetLocalTransform(SocketKey, SocketTransform, true, true, bSetupUndo, false);
						Hierarchy->SetLocalTransform(SocketKey, SocketTransform, false, true, bSetupUndo, false);
					}
					else
					{
						SocketKey = AddNull(SocketKey.Name, ParentKey, SocketTransform, false, bSetupUndo, false);
					}

					Hierarchy->SetTag(SocketKey, TEXT("MeshSocket"));

					SocketKeys.Add(SocketKey);
				}
			}
		}

		if(bRemoveObsoleteSockets)
		{
			const TArray<FRigElementKey> NullKeys = Hierarchy->GetNullKeys();
			for(const FRigElementKey& NullKey : NullKeys)
			{
				if(Hierarchy->HasTag(NullKey, TEXT("MeshSocket")))
				{
					if(InSkeletalMesh->FindSocket(NullKey.Name) == nullptr)
					{
						RemoveElement(NullKey, bSetupUndo, false);
					}
				}
			}
		}

		if(bSelectSockets)
		{
			SetSelection(SocketKeys, false);
		}
	}
	return SocketKeys;
}

#if WITH_EDITOR

TArray<FRigElementKey> URigHierarchyController::ImportBonesFromAsset(FString InAssetPath, FName InNameSpace,
	bool bReplaceExistingBones, bool bRemoveObsoleteBones, bool bSelectBones, bool bSetupUndo)
{
	if(USkeleton* Skeleton = GetSkeletonFromAssetPath(InAssetPath))
	{
		return ImportBones(Skeleton, InNameSpace, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
	}
	return TArray<FRigElementKey>();
}

TArray<FRigElementKey> URigHierarchyController::ImportCurvesFromAsset(FString InAssetPath, FName InNameSpace,
                                                                      bool bSelectCurves, bool bSetupUndo)
{
	if(USkeletalMesh* SkeletalMesh = GetSkeletalMeshFromAssetPath(InAssetPath))
	{
		return ImportCurvesFromSkeletalMesh(SkeletalMesh, InNameSpace, bSelectCurves, bSetupUndo);
	}
	if(USkeleton* Skeleton = GetSkeletonFromAssetPath(InAssetPath))
	{
		return ImportCurves(Skeleton, InNameSpace, bSelectCurves, bSetupUndo);
	}
	return TArray<FRigElementKey>();
}

#endif

TArray<FRigElementKey> URigHierarchyController::ImportPreviewSkeletalMesh(USkeletalMesh* InSkeletalMesh, bool bReplaceExistingBones,
	bool bRemoveObsoleteBones, bool bSelectBones, bool bSetupUndo)
{
	if (!::IsValid(InSkeletalMesh))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(TEXT("Cannot import the preview skeletal mesh. InSkeletalMesh is invalid."));
		return TArray<FRigElementKey>();
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	check(Hierarchy);
	
	// find the instruction index for the construction event
	int32 InstructionIndex = INDEX_NONE;
	if(UControlRig* ControlRig = Cast<UControlRig>(Hierarchy->GetOuter()))
	{
		if(URigVM* VM = ControlRig->GetVM())
		{
			const int32 EntryIndex = VM->GetByteCode().FindEntryIndex(FRigUnit_PrepareForExecution::EventName);
			if(EntryIndex != INDEX_NONE)
			{
				InstructionIndex = VM->GetByteCode().GetEntry(EntryIndex).InstructionIndex;
			}
		}
	}

	// import the bones for the preview hierarchy
	// use the ref skeleton so we'll only see the bones that are actually part of the mesh
	const TArray<FRigElementKey> Bones = ImportBones(InSkeletalMesh->GetRefSkeleton(), NAME_None, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
	for(const FRigElementKey& Bone : Bones)
	{
		if(FRigBaseElement* Element = Hierarchy->Find(Bone))
		{
			Element->CreatedAtInstructionIndex = InstructionIndex;
		}
	}

	// import the bones for the preview hierarchy
	// use the ref skeleton so we'll only see the bones that are actually part of the mesh
	const TArray<FRigElementKey> MeshSockets = ImportSocketsFromSkeletalMesh(InSkeletalMesh, NAME_None, bReplaceExistingBones, bRemoveObsoleteBones, bSelectBones, bSetupUndo);
	for(const FRigElementKey& MeshSocket : MeshSockets)
	{
		if(FRigBaseElement* Element = Hierarchy->Find(MeshSocket))
		{
			Element->CreatedAtInstructionIndex = InstructionIndex;
		}
	}

	// import the curves for the preview hierarchy
	// use the ref skeleton so we'll only see the curves that are actually part of the mesh
	const TArray<FRigElementKey> Curves = ImportCurvesFromSkeletalMesh(InSkeletalMesh, NAME_None, bSelectBones, bSetupUndo);
	for(const FRigElementKey& Curve : Curves)
	{
		if(FRigBaseElement* Element = Hierarchy->Find(Curve))
		{
			Element->CreatedAtInstructionIndex = InstructionIndex;
		}
	}

	// create a null to store controls under
	static const FRigElementKey ControlParentKey(TEXT("Controls"), ERigElementType::Null);
	if(!Hierarchy->Contains(ControlParentKey))
	{
		const FRigElementKey Null = AddNull(ControlParentKey.Name, FRigElementKey(), FTransform::Identity, true, false, false);
		if(FRigBaseElement* Element = Hierarchy->Find(Null))
		{
			Element->CreatedAtInstructionIndex = InstructionIndex;
		}
	}

	return Bones;
}

#if WITH_EDITOR

USkeletalMesh* URigHierarchyController::GetSkeletalMeshFromAssetPath(const FString& InAssetPath)
{
	UObject* AssetObject = StaticLoadObject(UObject::StaticClass(), NULL, *InAssetPath, NULL, LOAD_None, NULL);
	if(AssetObject == nullptr)
	{
		return nullptr;
	}

	if(USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(AssetObject))
	{
		return SkeletalMesh;
	}

	return nullptr;
}

USkeleton* URigHierarchyController::GetSkeletonFromAssetPath(const FString& InAssetPath)
{
	UObject* AssetObject = StaticLoadObject(UObject::StaticClass(), NULL, *InAssetPath, NULL, LOAD_None, NULL);
	if(AssetObject == nullptr)
	{
		return nullptr;
    }

	if(USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(AssetObject))
	{
		return SkeletalMesh->GetSkeleton();
	}

	if(USkeleton* Skeleton = Cast<USkeleton>(AssetObject))
	{
		return Skeleton;
	}

	return nullptr;
}

#endif // WITH_EDITOR

TArray<FRigElementKey> URigHierarchyController::ImportCurves(UAnimCurveMetaData* InAnimCurvesMetadata, FName InNameSpace, bool bSetupUndo)
{
	TArray<FRigElementKey> Keys;
	if (InAnimCurvesMetadata == nullptr)
	{
		return Keys;
	}

	if(!IsValid())
	{
		return Keys;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

	InAnimCurvesMetadata->ForEachCurveMetaData([this, Hierarchy, InNameSpace, &Keys, bSetupUndo](const FName& InCurveName, const FCurveMetaData& InMetaData)
	{
		FName Name = InCurveName;
		if (!InNameSpace.IsNone())
		{
			Name = *FString::Printf(TEXT("%s::%s"), *InNameSpace.ToString(), *InCurveName.ToString());
		}

		const FRigElementKey ExpectedKey(Name, ERigElementType::Curve);
		if(Hierarchy->Contains(ExpectedKey))
		{
			Keys.Add(ExpectedKey);
			return;
		}
		
		const FRigElementKey CurveKey = AddCurve(Name, 0.f, bSetupUndo);
		Keys.Add(FRigElementKey(Name, ERigElementType::Curve));
	});

	return Keys;
}

TArray<FRigElementKey> URigHierarchyController::ImportCurves(USkeleton* InSkeleton, FName InNameSpace,
                                                             bool bSelectCurves, bool bSetupUndo, bool bPrintPythonCommand)
{
	TArray<FRigElementKey> Keys;
	if (InSkeleton == nullptr)
	{
		return Keys;
	}

	if(!IsValid())
	{
		return Keys;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Import Curves", "Import Curves"));
		Hierarchy->Modify();
	}
#endif

	Keys.Append(ImportCurves(InSkeleton->GetAssetUserData<UAnimCurveMetaData>(), InNameSpace, bSetupUndo));

	if(bSelectCurves)
	{
		SetSelection(Keys);
	}
	
#if WITH_EDITOR
	if (!Keys.IsEmpty() && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.import_curves_from_asset('%s', %s, %s)"),
				*InSkeleton->GetPathName(),
				*RigVMPythonUtils::StringToPythonString(InNameSpace.ToString()),
				(bSelectCurves) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	return Keys;
}

TArray<FRigElementKey> URigHierarchyController::ImportCurvesFromSkeletalMesh(USkeletalMesh* InSkeletalMesh, FName InNameSpace,
	bool bSelectCurves, bool bSetupUndo, bool bPrintPythonCommand)
{
	TArray<FRigElementKey> Keys;
	if(InSkeletalMesh == nullptr)
	{
		return Keys;
	}

	if(!IsValid())
	{
		return Keys;
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Import Curves", "Import Curves"));
		Hierarchy->Modify();
	}
#endif

	Keys.Append(ImportCurves(InSkeletalMesh->GetSkeleton(), InNameSpace, false, bSetupUndo, false));
	Keys.Append(ImportCurves(InSkeletalMesh->GetAssetUserData<UAnimCurveMetaData>(), InNameSpace, bSetupUndo));
	
	if(bSelectCurves)
	{
		SetSelection(Keys);
	}
	
#if WITH_EDITOR
	if (!Keys.IsEmpty() && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.import_curves_from_asset('%s', %s, %s)"),
				*InSkeletalMesh->GetPathName(),
				*RigVMPythonUtils::StringToPythonString(InNameSpace.ToString()),
				(bSelectCurves) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	return Keys;
}

FString URigHierarchyController::ExportSelectionToText() const
{
	if(!IsValid())
	{
		return FString();
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	return ExportToText(Hierarchy->GetSelectedKeys());
}

FString URigHierarchyController::ExportToText(TArray<FRigElementKey> InKeys) const
{
	if(!IsValid() || InKeys.IsEmpty())
	{
		return FString();
	}

	URigHierarchy* Hierarchy = GetHierarchy();
	Hierarchy->ComputeAllTransforms();

	// sort the keys by traversal order
	TArray<FRigElementKey> Keys = Hierarchy->SortKeys(InKeys);

	FRigHierarchyCopyPasteContent Data;
	for (const FRigElementKey& Key : Keys)
	{
		FRigBaseElement* Element = Hierarchy->Find(Key);
		if(Element == nullptr)
		{
			continue;
		}

		FRigHierarchyCopyPasteContentPerElement PerElementData;
		PerElementData.Key = Key;
		const TArray<FRigElementKey> ParentKeys = Hierarchy->GetParents(Key);
		PerElementData.Parents.Reserve(ParentKeys.Num());
		for(const FRigElementKey& ParentKey : ParentKeys)
		{
			PerElementData.Parents.Emplace(ParentKey, Hierarchy->GetDisplayLabelForParent(Key, ParentKey));
		}

		if(FRigMultiParentElement* MultiParentElement = Cast<FRigMultiParentElement>(Element))
		{
			const TArray<FRigElementParentConstraintData>& ParentConstraintsData = Hierarchy->GetRigElementParentConstraintsData(MultiParentElement);
			ensure(PerElementData.Parents.Num() == ParentConstraintsData.Num());

			for(const FRigElementParentConstraintData& ParentConstraint : ParentConstraintsData)
			{
				PerElementData.ParentWeights.Add(ParentConstraint.GetCurrentWeight());
			}
		}
		else
		{
			PerElementData.ParentWeights.SetNumZeroed(PerElementData.Parents.Num());
			if(PerElementData.ParentWeights.Num() > 0)
			{
				PerElementData.ParentWeights[0] = 1.f;
			}
		}

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
		{
			const FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

			PerElementData.Poses.Add(Hierarchy->GetTransform(TransformElement, ERigTransformType::InitialLocal));
			PerElementData.Poses.Add(Hierarchy->GetTransform(TransformElement, ERigTransformType::CurrentLocal));
			PerElementData.Poses.Add(Hierarchy->GetTransform(TransformElement, ERigTransformType::InitialGlobal));
			PerElementData.Poses.Add(Hierarchy->GetTransform(TransformElement, ERigTransformType::CurrentGlobal));
			PerElementData.DirtyStates.Add(TransformElement->GetDirtyState().GetDirtyFlag(HierarchyStorage, ERigTransformType::InitialLocal));
			PerElementData.DirtyStates.Add(TransformElement->GetDirtyState().GetDirtyFlag(HierarchyStorage, ERigTransformType::CurrentLocal));
			PerElementData.DirtyStates.Add(TransformElement->GetDirtyState().GetDirtyFlag(HierarchyStorage, ERigTransformType::InitialGlobal));
			PerElementData.DirtyStates.Add(TransformElement->GetDirtyState().GetDirtyFlag(HierarchyStorage, ERigTransformType::CurrentGlobal));
		}
		
		if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			PerElementData.Poses.Add(Hierarchy->GetControlOffsetTransform(ControlElement, ERigTransformType::InitialLocal));
			PerElementData.Poses.Add(Hierarchy->GetControlOffsetTransform(ControlElement, ERigTransformType::CurrentLocal));
			PerElementData.Poses.Add(Hierarchy->GetControlOffsetTransform(ControlElement, ERigTransformType::InitialGlobal));
			PerElementData.Poses.Add(Hierarchy->GetControlOffsetTransform(ControlElement, ERigTransformType::CurrentGlobal));
			
			PerElementData.Poses.Add(Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::InitialLocal));
			PerElementData.Poses.Add(Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::CurrentLocal));
			PerElementData.Poses.Add(Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::InitialGlobal));
			PerElementData.Poses.Add(Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::CurrentGlobal));
		}

		switch (Key.Type)
		{
			case ERigElementType::Bone:
			{
				FRigBoneElement DefaultElement;
				FRigBoneElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Control:
			{
				FRigControlElement DefaultElement;
				FRigControlElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);

				const FControlSettingsData& ElementData = Hierarchy->GetControlSettingsData(Cast<FRigControlElement>(Element));
				FControlSettingsData DefaultData;
				FControlSettingsData::StaticStruct()->ExportText(PerElementData.ContentData, &ElementData, &DefaultData, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Null:
			{
				FRigNullElement DefaultElement;
				FRigNullElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Curve:
			{
				FRigCurveElement DefaultElement;
				FRigCurveElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Reference:
			{
				FRigReferenceElement DefaultElement;
				FRigReferenceElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Connector:
			{
				FRigConnectorElement DefaultElement;
				FRigConnectorElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			case ERigElementType::Socket:
			{
				FRigSocketElement DefaultElement;
				FRigSocketElement::StaticStruct()->ExportText(PerElementData.Content, Element, &DefaultElement, nullptr, PPF_None, nullptr);
				break;
			}
			default:
			{
				ensure(false);
				break;
			}
		}

		Data.Elements.Add(PerElementData);
	}

	FString ExportedText;
	FRigHierarchyCopyPasteContent DefaultContent;
	FRigHierarchyCopyPasteContent::StaticStruct()->ExportText(ExportedText, &Data, &DefaultContent, nullptr, PPF_None, nullptr);
	return ExportedText;
}

TArray<FRigElementKey> URigHierarchyController::ImportFromText(FString InContent, bool bReplaceExistingElements, bool bSelectNewElements, bool bSetupUndo, bool bPrintPythonCommands)
{
	return ImportFromText(InContent, ERigElementType::All, bReplaceExistingElements, bSelectNewElements, bSetupUndo, bPrintPythonCommands);
}

TArray<FRigElementKey> URigHierarchyController::ImportFromText(FString InContent, ERigElementType InAllowedTypes, bool bReplaceExistingElements, bool bSelectNewElements, bool bSetupUndo, bool bPrintPythonCommands)
{
	const TGuardValue<bool> CycleCheckGuard(bSuspendParentCycleCheck, true);

	TArray<FRigElementKey> PastedKeys;
	if(!IsValid())
	{
		return PastedKeys;
	}

	FRigHierarchyCopyPasteContent Data;
	FRigHierarchyImportErrorContext ErrorPipe;
	FRigHierarchyCopyPasteContent::StaticStruct()->ImportText(*InContent, &Data, nullptr, EPropertyPortFlags::PPF_None, &ErrorPipe, FRigHierarchyCopyPasteContent::StaticStruct()->GetName(), true);
	if (ErrorPipe.NumErrors > 0)
	{
		return PastedKeys;
	}

	if (Data.Elements.Num() == 0)
	{
		// check if this is a copy & paste buffer from pre-5.0
		if(Data.Contents.Num() > 0)
		{
			const int32 OriginalNumElements = Data.Elements.Num();
			for (int32 i=0; i<Data.Types.Num(); )
			{
				if (((uint8)InAllowedTypes & (uint8)Data.Types[i]) == 0)
				{
					Data.Contents.RemoveAt(i);
					Data.Types.RemoveAt(i);
					Data.LocalTransforms.RemoveAt(i);
					Data.GlobalTransforms.RemoveAt(i);
					continue;
				}
				++i;
			}
			if (OriginalNumElements > Data.Types.Num())
			{
				ReportAndNotifyErrorf(TEXT("Some elements were not allowed to be pasted."));
			}
			FRigHierarchyContainer OldHierarchy;
			if(OldHierarchy.ImportFromText(Data).Num() > 0)
			{
				return ImportFromHierarchyContainer(OldHierarchy, true);
			}
		}
		
		return PastedKeys;
	}

	const int32 OriginalNumElements = Data.Elements.Num();
	Data.Elements = Data.Elements.FilterByPredicate([InAllowedTypes](const FRigHierarchyCopyPasteContentPerElement& Element)
	{
		return ((uint8)InAllowedTypes & (uint8)Element.Key.Type) != 0;
	});
	if (OriginalNumElements > Data.Elements.Num())
	{
		ReportAndNotifyErrorf(TEXT("Some elements were not allowed to be pasted."));
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Elements", "Add Elements"));
		Hierarchy->Modify();
	}
#endif
	

	TMap<FRigElementKey, FRigElementKey> KeyMap;
	for(FRigBaseElement* Element : Hierarchy->GetElements())
	{
		KeyMap.Add(Element->GetKey(), Element->GetKey());
	}
	TArray<FRigElementKey> PreviouslyExistingKeys;

	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

	for(const FRigHierarchyCopyPasteContentPerElement& PerElementData : Data.Elements)
	{
		ErrorPipe.NumErrors = 0;

		FRigBaseElement* NewElement = Hierarchy->MakeElement(PerElementData.Key.Type, PerElementData.Key.Name);
		check(NewElement);
		UScriptStruct* ElementStruct = NewElement->GetScriptStruct();
		ElementStruct->ImportText(*PerElementData.Content, NewElement, nullptr, EPropertyPortFlags::PPF_None, &ErrorPipe, ElementStruct->GetName(), true);

		if (ErrorPipe.NumErrors > 0)
		{
#if WITH_EDITOR
			if (bSetupUndo)
			{
				TransactionPtr->Cancel();
			}
#endif
			Hierarchy->DestroyElement_Internal(NewElement);
			return PastedKeys;
		}

		check(NewElement);
		NewElement->Key = PerElementData.Key;

		FRigBaseElement* ExistingElement = bReplaceExistingElements ? Hierarchy->Find(NewElement->GetKey()) : nullptr;

		NewElement->Key.Name = GetSafeNewName(NewElement->Key.Name, NewElement->Key.Type);
		Hierarchy->AddElement(NewElement, FRigElementKey());

		switch (PerElementData.Key.Type)
		{
			case ERigElementType::Bone:
			{
				CastChecked<FRigBoneElement>(NewElement)->BoneType = ERigBoneType::User;
				break;
			}
			case ERigElementType::Control:
			{
				FControlSettingsData& ControlData = Hierarchy->GetControlSettingsData(Cast<FRigControlElement>(NewElement));
				FControlSettingsData::StaticStruct()->ImportText(*PerElementData.ContentData, &ControlData, nullptr, EPropertyPortFlags::PPF_None, &ErrorPipe, FControlSettingsData::StaticStruct()->GetName(), true);
				break;
			}
			case ERigElementType::Null:
			case ERigElementType::Curve:
			case ERigElementType::Connector:
			case ERigElementType::Reference:
			case ERigElementType::Socket:
			{
				break;
			}
			default:
			{
				ensure(false);
				break;
			}
		}

		if (bReplaceExistingElements)
		{
			if (ExistingElement)
			{
				// Cache keys -- RemoveAllParents/AddParent end FRigHierarchyNotifyDeferral scopes
				// that can fire BP-to-instance propagation (CopyTopologyFrom), reseating the
				// topology TSharedPtr and freeing the FLocalBlockAllocator blocks that back
				// ExistingElement and NewElement.
				const FRigElementKey ExistingKey = ExistingElement->GetKey();
				const FRigElementKey AddedNewElementKey = NewElement->GetKey();

				FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

				ExistingElement->CopyPose(HierarchyStorage, HierarchyStorage, NewElement, true, true, true);

				if(FRigControlElement* ControlElement = Cast<FRigControlElement>(ExistingElement))
				{
					Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::CurrentLocal);
					Hierarchy->GetControlShapeTransform(ControlElement, ERigTransformType::InitialLocal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::CurrentGlobal);
					URigHierarchy::MarkElementTransformDirty(HierarchyStorage, ControlElement, ERigTransformStorageType::Shape, ERigTransformType::InitialGlobal);
				}

				TArray<FRigElementKey> CurrentParents = Hierarchy->GetParents(AddedNewElementKey);

				bool bUpdateParents = CurrentParents.Num() != PerElementData.Parents.Num();
				if(!bUpdateParents)
				{
					for(const FRigElementKey& CurrentParent : CurrentParents)
					{
						if(!PerElementData.Parents.Contains(CurrentParent))
						{
							bUpdateParents = true;
							break;
						}
					}
				}

				if(bUpdateParents)
				{
					RemoveAllParents(ExistingKey, true, bSetupUndo);

					for(const FRigElementKeyWithLabel& NewParent : PerElementData.Parents)
					{
						AddParent(ExistingKey, NewParent.Key, 0.f, true, NewParent.Label, bSetupUndo);
					}

					// Re-resolve: BP-to-instance propagation in RemoveAllParents/AddParent may
					// have reseated the topology and freed the blocks backing both pointers.
					ExistingElement = Hierarchy->FindChecked(ExistingKey);
					NewElement = Hierarchy->FindChecked(AddedNewElementKey);
				}

				for(int32 ParentIndex = 0; ParentIndex < PerElementData.ParentWeights.Num(); ParentIndex++)
				{
					Hierarchy->SetParentWeight(ExistingElement, ParentIndex, PerElementData.ParentWeights[ParentIndex], true, true);
					Hierarchy->SetParentWeight(ExistingElement, ParentIndex, PerElementData.ParentWeights[ParentIndex], false, true);
				}

				PastedKeys.Add(ExistingKey);
				PreviouslyExistingKeys.Add(ExistingKey);

				Hierarchy->RemoveElement(NewElement);
				continue;
			}
		}


		KeyMap.FindOrAdd(PerElementData.Key) = NewElement->Key;
	}

	for(const FRigHierarchyCopyPasteContentPerElement& PerElementData : Data.Elements)
	{
		if(PreviouslyExistingKeys.Contains(PerElementData.Key))
		{
			continue;
		}
		
		FRigElementKey MappedKey = KeyMap.FindChecked(PerElementData.Key);
		FRigBaseElement* NewElement = Hierarchy->FindChecked(MappedKey);

		for(const FRigElementKeyWithLabel& OriginalParent : PerElementData.Parents)
		{
			FRigElementKey Parent = OriginalParent.Key;
			if(const FRigElementKey* RemappedParent = KeyMap.Find(Parent))
			{
				Parent = *RemappedParent;
			}

			// AddParent ends a FRigHierarchyNotifyDeferral scope; BP-to-instance propagation
			// (CopyTopologyFrom) can reseat the topology TSharedPtr and free the allocator
			// block that backs NewElement. Pass the cached key -- do not deref NewElement here.
			AddParent(MappedKey, Parent, 0.f, true, OriginalParent.Label, bSetupUndo);
		}

		// Re-resolve: NewElement may point into a freed FLocalBlockAllocator block after AddParent.
		NewElement = Hierarchy->FindChecked(MappedKey);

		for(int32 ParentIndex = 0; ParentIndex < PerElementData.ParentWeights.Num(); ParentIndex++)
		{
			Hierarchy->SetParentWeight(NewElement, ParentIndex, PerElementData.ParentWeights[ParentIndex], true, true);
			Hierarchy->SetParentWeight(NewElement, ParentIndex, PerElementData.ParentWeights[ParentIndex], false, true);
		}

		PastedKeys.AddUnique(MappedKey);
	}

	for(const FRigHierarchyCopyPasteContentPerElement& PerElementData : Data.Elements)
	{
		FRigElementKey MappedKey = KeyMap.FindChecked(PerElementData.Key);
		FRigBaseElement* Element = Hierarchy->FindChecked(MappedKey);

		if(FRigTransformElement* TransformElement = Cast<FRigTransformElement>(Element))
		{
			if(PerElementData.Poses.Num() >= 2)
			{
				Hierarchy->SetTransform(TransformElement, PerElementData.Poses[0], ERigTransformType::InitialLocal, true, true);
				Hierarchy->SetTransform(TransformElement, PerElementData.Poses[1], ERigTransformType::CurrentLocal, true, true);
			}
		}
		
		if (FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			if (PerElementData.Poses.Num() >= 6)
			{
				Hierarchy->SetControlOffsetTransform(ControlElement, PerElementData.Poses[4], ERigTransformType::InitialLocal, true, true);
				Hierarchy->SetControlOffsetTransform(ControlElement, PerElementData.Poses[5], ERigTransformType::CurrentLocal, true, true);
			}
			
			if (PerElementData.Poses.Num() >= 10)
			{
				Hierarchy->SetControlShapeTransform(ControlElement, PerElementData.Poses[8], ERigTransformType::InitialLocal, true, true);
				Hierarchy->SetControlShapeTransform(ControlElement, PerElementData.Poses[9], ERigTransformType::CurrentLocal, true, true);
			}
		}
	}
	
#if WITH_EDITOR
	TransactionPtr.Reset();
#endif

	if(bSelectNewElements)
	{
		SetSelection(PastedKeys);
	}

#if WITH_EDITOR
	if (bPrintPythonCommands && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.import_from_text(%s, %s, %s)"),
				*RigVMPythonUtils::StringToPythonString(InContent),
				(bReplaceExistingElements) ? TEXT("True") : TEXT("False"),
				(bSelectNewElements) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	// Import adds elements one at a time (element-major storage layout). PostConstruction
	// sorts to type-major layout, shrinks freed slots, and COWs if the topology was shared by a
	// callback fired from TransactionPtr.Reset() above.
	Hierarchy->PostConstruction();
	Hierarchy->EnsureCacheValidity();

	// URigHierarchy::AddElement (RigHierarchy.h:6071) doesn't bump versions -- batch the trailing
	// TopologyAndStorageLayout bump so PostConstruction sees bNeedSort=true and runs the type-major
	// sort. Empty scope mirrors the entry dead-guard: nothing runs under the lock, no Notify re-entrancy.
	{
		FRigHierarchyMutationGuard FinalBump(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::TopologyAndStorageLayout);
	}

	return PastedKeys;
}

TArray<FRigElementKey> URigHierarchyController::ImportFromHierarchyContainer(const FRigHierarchyContainer& InContainer, bool bIsCopyAndPaste)
{
	const TGuardValue<bool> CycleCheckGuard(bSuspendParentCycleCheck, true);
	
	URigHierarchy* Hierarchy = GetHierarchy();

	TMap<FRigElementKey, FRigElementKey> KeyMap;;
	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

	for(const FRigBone& Bone : InContainer.BoneHierarchy)
	{
		const FRigElementKey OriginalParentKey = Bone.GetParentElementKey(true);
		const FRigElementKey* ParentKey = nullptr;
		if(OriginalParentKey.IsValid())
		{
			ParentKey = KeyMap.Find(OriginalParentKey);
		}
		if(ParentKey == nullptr)
		{
			ParentKey = &OriginalParentKey;
		}

		const FRigElementKey Key = AddBone(Bone.Name, *ParentKey, Bone.InitialTransform, true, bIsCopyAndPaste ? ERigBoneType::User : Bone.Type, false);
		KeyMap.Add(Bone.GetElementKey(), Key);
	}
	for(const FRigSpace& Space : InContainer.SpaceHierarchy)
	{
		const FRigElementKey Key = AddNull(Space.Name, FRigElementKey(), Space.InitialTransform, false, false);
		KeyMap.Add(Space.GetElementKey(), Key);
	}
	for(const FRigControl& Control : InContainer.ControlHierarchy)
	{
		FRigControlSettings Settings;
		Settings.ControlType = Control.ControlType;
		Settings.DisplayName = Control.DisplayName;
		Settings.PrimaryAxis = Control.PrimaryAxis;
		Settings.bIsCurve = Control.bIsCurve;
		Settings.SetAnimationTypeFromDeprecatedData(Control.bAnimatable, Control.bGizmoEnabled);
		Settings.SetupLimitArrayForType(Control.bLimitTranslation, Control.bLimitRotation, Control.bLimitScale);
		Settings.bDrawLimits = Control.bDrawLimits;
		Settings.MinimumValue = Control.MinimumValue;
		Settings.MaximumValue = Control.MaximumValue;
		Settings.bShapeVisible = Control.bGizmoVisible;
		Settings.ShapeName = Control.GizmoName;
		Settings.ShapeColor = Control.GizmoColor;
		Settings.ControlEnum = Control.ControlEnum;
		Settings.bGroupWithParentControl = Settings.IsAnimatable() && (
			Settings.ControlType == ERigControlType::Bool ||
			Settings.ControlType == ERigControlType::Float ||
			Settings.ControlType == ERigControlType::ScaleFloat ||
			Settings.ControlType == ERigControlType::Integer ||
			Settings.ControlType == ERigControlType::Vector2D
		);

		if(Settings.ShapeName == FRigControl().GizmoName)
		{
			Settings.ShapeName = FControlRigShapeDefinition().ShapeName; 
		}

		FRigControlValue InitialValue = Control.InitialValue;

#if WITH_EDITORONLY_DATA
		if(!InitialValue.IsValid())
		{
			InitialValue.SetFromTransform(InitialValue.Storage_DEPRECATED, Settings.ControlType, Settings.PrimaryAxis);
		}
#endif
		
		const FRigElementKey Key = AddControl(
			Control.Name,
			FRigElementKey(),
			Settings,
			InitialValue,
			Control.OffsetTransform,
			Control.GizmoTransform,
			false);

		KeyMap.Add(Control.GetElementKey(), Key);
	}
	
	for(const FRigCurve& Curve : InContainer.CurveContainer)
	{
		const FRigElementKey Key = AddCurve(Curve.Name, Curve.Value, false);
		KeyMap.Add(Curve.GetElementKey(), Key);
	}

	for(const FRigSpace& Space : InContainer.SpaceHierarchy)
	{
		const FRigElementKey SpaceKey = KeyMap.FindChecked(Space.GetElementKey());
		const FRigElementKey OriginalParentKey = Space.GetParentElementKey();
		if(OriginalParentKey.IsValid())
		{
			FRigElementKey ParentKey;
			if(const FRigElementKey* ParentKeyPtr = KeyMap.Find(OriginalParentKey))
			{
				ParentKey = *ParentKeyPtr;
			}
			SetParent(SpaceKey, ParentKey, false, false);
		}
	}

	for(const FRigControl& Control : InContainer.ControlHierarchy)
	{
		const FRigElementKey ControlKey = KeyMap.FindChecked(Control.GetElementKey());
		FRigElementKey OriginalParentKey = Control.GetParentElementKey();
		const FRigElementKey SpaceKey = Control.GetSpaceElementKey();
		OriginalParentKey = SpaceKey.IsValid() ? SpaceKey : OriginalParentKey;
		if(OriginalParentKey.IsValid())
		{
			FRigElementKey ParentKey;
			if(const FRigElementKey* ParentKeyPtr = KeyMap.Find(OriginalParentKey))
			{
				ParentKey = *ParentKeyPtr;
			}
			SetParent(ControlKey, ParentKey, false, false);
		}
	}

#if WITH_EDITOR
	if(!IsRunningCommandlet()) // don't show warnings like this if we are cooking
	{
		for(const TPair<FRigElementKey, FRigElementKey>& Pair: KeyMap)
		{
			if(Pair.Key != Pair.Value)
			{
				check(Pair.Key.Type == Pair.Value.Type);
				const FText TypeLabel = StaticEnum<ERigElementType>()->GetDisplayNameTextByValue((int64)Pair.Key.Type);
				ReportWarningf(TEXT("%s '%s' was renamed to '%s' during load (fixing invalid name)."), *TypeLabel.ToString(), *Pair.Key.Name.ToString(), *Pair.Value.Name.ToString());
			}
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();

	TArray<FRigElementKey> AddedKeys;
	KeyMap.GenerateValueArray(AddedKeys);
	return AddedKeys;
}

#if WITH_EDITOR
TArray<FString> URigHierarchyController::GeneratePythonCommands()
{
	URigHierarchy* Hierarchy = GetHierarchy();

	TArray<FString> Commands;
	Hierarchy->Traverse([&](FRigBaseElement* Element, bool& bContinue)
	{
		// Write the metadata only after a command adds the element, so every setter finds its element
		const TArray<FString> AddElementCommands = GetAddElementPythonCommands(Element);
		if (!AddElementCommands.IsEmpty())
		{
			Commands.Append(AddElementCommands);
			Commands.Append(GetSetMetadataPythonCommands(Element));
		}

		bContinue = true;
		return;
	});

	// the available spaces of a control can refer to any element in the hierarchy - including
	// elements which are created after the control itself - so they are emitted in a second pass
	// once all of the elements exist.
	Hierarchy->Traverse([&](FRigBaseElement* Element, bool& bContinue)
	{
		if(const FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
		{
			Commands.Append(GetAddAvailableSpacesPythonCommands(ControlElement));
		}

		bContinue = true;
		return;
	});

	return Commands;
}

TArray<FString> URigHierarchyController::GetAddElementPythonCommands(FRigBaseElement* Element) const
{
	if(FRigBoneElement* BoneElement = Cast<FRigBoneElement>(Element))
	{
		return GetAddBonePythonCommands(BoneElement);		
	}
	else if(FRigNullElement* NullElement = Cast<FRigNullElement>(Element))
	{
		return GetAddNullPythonCommands(NullElement);
	}
	else if(FRigControlElement* ControlElement = Cast<FRigControlElement>(Element))
	{
		return GetAddControlPythonCommands(ControlElement);
	}
	else if(FRigCurveElement* CurveElement = Cast<FRigCurveElement>(Element))
	{
		return GetAddCurvePythonCommands(CurveElement);
	}
	else if(FRigReferenceElement* ReferenceElement = Cast<FRigReferenceElement>(Element))
	{
		UE_RIGVM_RAISE_SCRIPT_ERROR_OR_ENSURE(FString::Printf(TEXT("Cannot generate a Python command for the reference '%s'. A reference requires a C++ delegate."), *ReferenceElement->GetKey().ToString()));
	}
	else if(FRigConnectorElement* ConnectorElement = Cast<FRigConnectorElement>(Element))
	{
		return GetAddConnectorPythonCommands(ConnectorElement);
	}
	else if(FRigSocketElement* SocketElement = Cast<FRigSocketElement>(Element))
	{
		return GetAddSocketPythonCommands(SocketElement);
	}
	return TArray<FString>();
}

TArray<FString> URigHierarchyController::GetAddBonePythonCommands(FRigBoneElement* Bone) const
{
	TArray<FString> Commands;
	if (!Bone)
	{
		return Commands;
	}
	
	const FRigHierarchyStorage& HierarchyStorage = GetHierarchy()->GetRigHierarchyStorage();

	FString TransformStr = RigVMPythonUtils::TransformToPythonString(Bone->GetTransform().Initial.Local.Get(HierarchyStorage));
	FString ParentKeyStr = "''";
	if (Bone->HasParent())
	{
		ParentKeyStr = Bone->GetParentKey().ToPythonString();
	}
	
	// AddBone(FName InName, FRigElementKey InParent, FTransform InTransform, bool bTransformInGlobal = true, ERigBoneType InBoneType = ERigBoneType::User, bool bSetupUndo = false);
	Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_bone('%s', %s, %s, False, %s)"),
		*Bone->GetName(),
		*ParentKeyStr,
		*TransformStr,
		*RigVMPythonUtils::EnumValueToPythonString<ERigBoneType>((int64)Bone->BoneType)
	));

	return Commands;
}

TArray<FString> URigHierarchyController::GetAddNullPythonCommands(FRigNullElement* Null) const
{
	const FRigHierarchyStorage& HierarchyStorage = GetHierarchy()->GetRigHierarchyStorage();

	const TArray<FRigElementParentConstraintTopology>& ParentConstraints = GetHierarchy()->GetRigElementParentConstraintsTopology(Null);

	FString TransformStr = RigVMPythonUtils::TransformToPythonString(Null->GetTransform().Initial.Local.Get(HierarchyStorage));

	FString ParentKeyStr = "''";
	if (ParentConstraints.Num() > 0)
	{
		ParentKeyStr = ParentConstraints[0].GetParentElementKey().ToPythonString();
	}
		
	// AddNull(FName InName, FRigElementKey InParent, FTransform InTransform, bool bTransformInGlobal = true, bool bSetupUndo = false);
	return {FString::Printf(TEXT("hierarchy_controller.add_null('%s', %s, %s, False)"),
		*Null->GetName(),
		*ParentKeyStr,
		*TransformStr)};
}

TArray<FString> URigHierarchyController::GetAddControlPythonCommands(FRigControlElement* Control) const
{
	const URigHierarchy* Hierarchy = GetHierarchy();
	const FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

	const TArray<FRigElementParentConstraintTopology>& ParentConstraints = Hierarchy->GetRigElementParentConstraintsTopology(Control);

	TArray<FString> Commands;
	FString TransformStr = RigVMPythonUtils::TransformToPythonString(Control->GetTransform().Initial.Local.Get(HierarchyStorage));

	FString ParentKeyStr = "''";
	if (ParentConstraints.Num() > 0)
	{
		ParentKeyStr = ParentConstraints[0].GetParentElementKey().ToPythonString();
	}

	const FRigControlSettings Settings = Hierarchy->MakeControlSettings(Control);
	const FString SettingsStr = TEXT("control_settings");
	Commands.Append(URigHierarchy::ControlSettingsToPythonCommands(Settings, SettingsStr));

	FRigControlValue Value = Hierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Initial);
	FString ValueStr = Value.ToPythonString(Settings.ControlType);
	
	// AddControl(FName InName, FRigElementKey InParent, FRigControlSettings InSettings, FRigControlValue InValue, bool bSetupUndo = true);
	Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_control('%s', %s, %s, %s)"),
		*Control->GetName(),
		*ParentKeyStr,
		*SettingsStr,
		*ValueStr));

	Commands.Append(GetSetControlShapeTransformPythonCommands(Control, Control->GetShapeTransform().Initial.Local.Get(HierarchyStorage), true));

	Commands.Append(GetSetControlOffsetTransformPythonCommands(Control, Control->GetOffsetTransform().Initial.Local.Get(HierarchyStorage), true, true));
	Commands.Append(GetSetControlValuePythonCommands(Control, Value, ERigControlValueType::Current));

	return Commands;
}

TArray<FString> URigHierarchyController::GetAddAvailableSpacesPythonCommands(const FRigControlElement* Control) const
{
	const URigHierarchy* Hierarchy = GetHierarchy();

	TArray<FString> Commands;
	for(const FRigElementKeyWithLabel& AvailableSpace : Hierarchy->GetControlAvailableSpaces(Control))
	{
		Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_available_space(%s, %s, %s)"),
			*Control->GetKey().ToPythonString(),
			*AvailableSpace.Key.ToPythonString(),
			*RigVMPythonUtils::StringToPythonString(AvailableSpace.Label.ToString())));
	}

	return Commands;
}

TArray<FString> URigHierarchyController::GetAddCurvePythonCommands(FRigCurveElement* Curve) const
{
	URigHierarchy* Hierarchy = GetHierarchy();

	// FRigElementKey AddCurve(FName InName, float InValue = 0.f, bool bSetupUndo = true);
	return {FString::Printf(TEXT("hierarchy_controller.add_curve('%s', %s)"),
		*Curve->GetName(),
		*RigVMPythonUtils::FloatToPythonString(Hierarchy->GetCurveValue(Curve)))};
}

TArray<FString> URigHierarchyController::GetAddConnectorPythonCommands(FRigConnectorElement* Connector) const
{
	TArray<FString> Commands;

	FRigConnectorSettings& Settings = Connector->Settings;
	const FString SettingsStr = TEXT("connector_settings");
	Commands.Append(URigHierarchy::ConnectorSettingsToPythonCommands(Settings, SettingsStr));

	// AddConnector(FName InName, FRigConnectorSettings InSettings = FRigConnectorSettings(), bool bSetupUndo = false);
	Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_connector('%s', %s)"),
		*Connector->GetName(),
		*SettingsStr
	));

	return Commands;
}

TArray<FString> URigHierarchyController::GetAddSocketPythonCommands(FRigSocketElement* Socket) const
{
	const URigHierarchy* Hierarchy = GetHierarchy();
	const FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

	TArray<FString> Commands;
	FString TransformStr = RigVMPythonUtils::TransformToPythonString(Socket->GetTransform().Initial.Local.Get(HierarchyStorage));

	FString ParentKeyStr = "''";
	if (Socket->HasParent())
	{
		ParentKeyStr = Socket->GetParent()->GetKey().ToPythonString();
	}

	// AddSocket(FName InName, FRigElementKey InParent, FTransform InTransform, bool bTransformInGlobal = true, FLinearColor Color, FString Description, bool bSetupUndo = false);
	Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_socket('%s', %s, %s, False, %s, %s)"),
		*Socket->GetName(),
		*ParentKeyStr,
		*TransformStr,
		*RigVMPythonUtils::LinearColorToPythonString(Socket->GetColor(Hierarchy)),
		*RigVMPythonUtils::StringToPythonString(Socket->GetDescription(Hierarchy))
	));

	return Commands;
}

TArray<FString> URigHierarchyController::GetSetControlValuePythonCommands(const FRigControlElement* Control, const FRigControlValue& Value,
                                                                          const ERigControlValueType& Type) const
{
	return {FString::Printf(TEXT("hierarchy.set_control_value(%s, %s, %s)"),
		*Control->GetKey().ToPythonString(),
		*Value.ToPythonString(GetHierarchy()->GetControlType(Control)),
		*RigVMPythonUtils::EnumValueToPythonString<ERigControlValueType>((int64)Type))};
}

TArray<FString> URigHierarchyController::GetSetControlOffsetTransformPythonCommands(const FRigControlElement* Control,
                                                                                    const FTransform& Offset, bool bInitial, bool bAffectChildren) const
{
	//SetControlOffsetTransform(FRigElementKey InKey, FTransform InTransform, bool bInitial = false, bool bAffectChildren = true, bool bSetupUndo = false)
	return {FString::Printf(TEXT("hierarchy.set_control_offset_transform(%s, %s, %s, %s)"),
		*Control->GetKey().ToPythonString(),
		*RigVMPythonUtils::TransformToPythonString(Offset),
		bInitial ? TEXT("True") : TEXT("False"),
		bAffectChildren ? TEXT("True") : TEXT("False"))};
}

TArray<FString> URigHierarchyController::GetSetControlShapeTransformPythonCommands(const FRigControlElement* Control,
	const FTransform& InTransform, bool bInitial) const
{
	//SetControlShapeTransform(FRigElementKey InKey, FTransform InTransform, bool bInitial = false, bool bSetupUndo = false)
	return {FString::Printf(TEXT("hierarchy.set_control_shape_transform(%s, %s, %s)"),
		*Control->GetKey().ToPythonString(),
		*RigVMPythonUtils::TransformToPythonString(InTransform),
		bInitial ? TEXT("True") : TEXT("False"))};
}

TArray<FString> URigHierarchyController::GetAddComponentPythonCommands(const FRigBaseComponent* Component) const
{
	TArray<FString> Commands;

	const FString ElementKeyStr = Component->GetElementKey().ToPythonString();

	FString ContentStr;
	Component->GetScriptStruct()->ExportText(ContentStr, Component, Component, nullptr, PPF_None, nullptr);
	
	// AddComponent(UScriptStruct* InComponentStruct, FName InName, FRigElementKey InElement, FString InContent);
	Commands.Add(FString::Printf(TEXT("hierarchy_controller.add_component(%s, '%s', %s, %s)"),
		*RigVMPythonUtils::StructToPythonName(Component->GetScriptStruct()),
		*Component->GetName(),
		*ElementKeyStr,
		*RigVMPythonUtils::StringToPythonString(ContentStr)
	));

	return Commands;
}

TArray<FString> URigHierarchyController::GetSetMetadataPythonCommands(const FRigBaseElement* Element) const
{
	TArray<FString> Commands;

	const URigHierarchy* Hierarchy = GetHierarchy();
	const FRigElementKey ElementKey = Element->GetKey();
	const FString ElementKeyString = ElementKey.ToPythonString();
	const UEnum* MetadataTypeEnum = StaticEnum<ERigMetadataType>();

	for (const FName& MetadataName : Hierarchy->GetMetadataNames(ElementKey))
	{
		const FRigBaseMetadata* Metadata = Hierarchy->FindMetadataForElement(
			Element,
			MetadataName,
			ERigMetadataType::Invalid);

		const int64 MetadataTypeValue = static_cast<int64>(Metadata->GetType());
		const FString MetadataTypeName = MetadataTypeEnum->GetNameStringByValue(MetadataTypeValue);
		const FName SetterName(FString::Printf(TEXT("Set%sMetadata"), *MetadataTypeName));
		const FString SetterPythonName = RigVMPythonUtils::FunctionToPythonName(
			URigHierarchy::StaticClass(),
			SetterName);
		const FString ValueString = RigVMPythonUtils::PropertyValueToPythonString(
			Metadata->GetValueProperty(),
			Metadata->GetValueData());

		// Leave out an entry the script can't write, so the replay never holds another value
		const bool bCanWriteEntry = !SetterPythonName.IsEmpty() && !ValueString.IsEmpty();
		if (!bCanWriteEntry)
		{
			continue;
		}

		Commands.Add(FString::Printf(
			TEXT("hierarchy.%s(%s, %s, %s)"),
			*SetterPythonName,
			*ElementKeyString,
			*RigVMPythonUtils::StringToPythonString(MetadataName.ToString()),
			*ValueString));
	}

	return Commands;
}
#endif

void URigHierarchyController::Notify(ERigHierarchyNotification InNotifType, const FRigNotificationSubject& InSubject)
{
	if(!IsValid())
	{
		return;
	}
	if(bSuspendAllNotifications)
	{
		return;
	}
	if(bSuspendSelectionNotifications)
	{
		if(InNotifType == ERigHierarchyNotification::ElementSelected ||
			InNotifType == ERigHierarchyNotification::ElementDeselected)
		{
			return;
		}
	}	
	GetHierarchy()->Notify(InNotifType, InSubject);
}

void URigHierarchyController::HandleHierarchyModified(ERigHierarchyNotification InNotifType, URigHierarchy* InHierarchy, const FRigNotificationSubject& InSubject) const
{
	if(bSuspendAllNotifications)
	{
		return;
	}
	ensure(IsValid());
	ensure(InHierarchy == GetHierarchy());
	ModifiedEvent.Broadcast(InNotifType, InHierarchy, InSubject);
}

bool URigHierarchyController::IsValid() const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if(IsThisNotNull(this, "URigHierarchyController::IsValid") && IsValidChecked(this))
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	{
		return ::IsValid(GetHierarchy());
	}
	return false;
}

FName URigHierarchyController::GetSafeNewName(const FName& InDesiredName, ERigElementType InElementType, bool bAllowNameSpace) const
{
	return GetHierarchy()->GetSafeNewName(InDesiredName, InElementType, bAllowNameSpace);
}

bool URigHierarchyController::RemoveElement(FRigElementKey InElement, bool bSetupUndo, bool bPrintPythonCommand, bool bReportWarningIfMissing)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Element = Hierarchy->Find(InElement);
	if(Element == nullptr)
	{
		if(bReportWarningIfMissing)
		{
			ReportWarningf(TEXT("Cannot Remove Element: '%s' not found."), *InElement.ToString());
		}
		return false;
	}

	// deselect if needed 
	if (Hierarchy->IsSelected(Element))
	{
		SelectElement(Element->GetKey(), false);
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Remove Element", "Remove Element"));
		Hierarchy->Modify();
	}
#endif

	Hierarchy->EnsureCacheValidity();
	const bool bRemoved = Hierarchy->RemoveElement(Element);
	
#if WITH_EDITOR
	if(!bRemoved && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bRemoved && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_element(%s)"),
				*InElement.ToPythonString()));
		}
	}
#endif

	return bRemoved;
}

bool URigHierarchyController::RemoveElement(FRigBaseElement* InElement)
{
	URigHierarchy* Hierarchy = GetHierarchy();
	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}
	return Hierarchy->RemoveElement(InElement);
}

void URigHierarchyController::InitializeElementTransforms(URigHierarchy* Hierarchy,
	FRigTransformElement* InNewElement,
	FRigBaseElement* InParent,
	const FTransform& InInitialTransform,
	const bool bTransformInGlobal,
    const FName InName)
{
	constexpr bool bAffectChildren = true, bNoUndo = false;
	if (bTransformInGlobal)
	{
		Hierarchy->SetTransform(InNewElement, InInitialTransform, ERigTransformType::InitialGlobal, bAffectChildren, bNoUndo);
		Hierarchy->SetTransform(InNewElement, InInitialTransform, ERigTransformType::CurrentGlobal, bAffectChildren, bNoUndo);

		// SetTransform on a Global slot marks the opposed Local dirty. If the parent's Global
		// changes before anything reads this element's Local, the dirty-Local resolver derives
		// Local from our Global divided by the NEW parent Global, baking in a phantom delta
		// rotation that then propagates via any read-modify-write caller (e.g. SetTranslation).
		// Materialize Local now, while parent state is still consistent with the Global we
		// just wrote, so the pair is locked clean and immune to subsequent parent moves.
		Hierarchy->GetTransform(InNewElement, ERigTransformType::InitialLocal);
		Hierarchy->GetTransform(InNewElement, ERigTransformType::CurrentLocal);
	}
	else
	{
		Hierarchy->SetTransform(InNewElement, InInitialTransform, ERigTransformType::InitialLocal, bAffectChildren, bNoUndo);
		Hierarchy->SetTransform(InNewElement, InInitialTransform, ERigTransformType::CurrentLocal, bAffectChildren, bNoUndo);
	}

	FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

	constexpr bool bIncludeDirtyState = true;
	URigHierarchy::SetElementCurrentTransformToInitial(HierarchyStorage, InNewElement, ERigTransformStorageType::Pose, bIncludeDirtyState);
}

FRigElementKey URigHierarchyController::RenameElement(FRigElementKey InElement, FName InName, bool bSetupUndo, bool bPrintPythonCommand, bool bClearSelection)
{
	if(!IsValid())
	{
		return FRigElementKey();
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Element = Hierarchy->Find(InElement);
	if(Element == nullptr)
	{
		ReportWarningf(TEXT("Cannot Rename Element: '%s' not found."), *InElement.ToString());
		return FRigElementKey();
	}

	// deselect the key that no longer exists
	// no need to trigger a reselect since we always clear selection after rename
	const bool bWasSelected = Hierarchy->IsSelected(Element);
	if (bWasSelected)
	{
		DeselectElement(Element->GetKey());
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Rename Element", "Rename Element"));
		Hierarchy->Modify();
	}
#endif

	const bool bRenamed = Hierarchy->RenameElement(Element, InName, bClearSelection, bSetupUndo);

#if WITH_EDITOR
	if(!bRenamed && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bRenamed && bClearSelection)
	{
		ClearSelection();
	}

	if (bRenamed && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle, 
				FString::Printf(TEXT("hierarchy_controller.rename_element(%s, %s)"),
				*InElement.ToPythonString(),
				*RigVMPythonUtils::StringToPythonString(InName.ToString())));
		}
	}

	if (!bClearSelection && bWasSelected)
	{
		SelectElement(Element->GetKey(), true);
	}
#endif

	return bRenamed ? Element->GetKey() : FRigElementKey();
}

bool URigHierarchyController::ReorderElement(FRigElementKey InElement, int32 InIndex, bool bSetupUndo,
	bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Element = Hierarchy->Find(InElement);
	if(Element == nullptr)
	{
		ReportWarningf(TEXT("Cannot Reorder Element: '%s' not found."), *InElement.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Reorder Element", "Reorder Element"));
		Hierarchy->Modify();
	}
#endif

	const bool bReordered = Hierarchy->ReorderElement(Element, InIndex);

#if WITH_EDITOR
	if(!bReordered && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bReordered && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle, 
				FString::Printf(TEXT("hierarchy_controller.reorder_element(%s, %d)"),
				*InElement.ToPythonString(),
				InIndex));
		}
	}
#endif

	return bReordered;
}

FName URigHierarchyController::SetDisplayName(FRigElementKey InControl, FName InDisplayName, bool bRenameElement, bool bSetupUndo,
                                              bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return NAME_None;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(InControl);
	if(ControlElement == nullptr)
	{
		ReportWarningf(TEXT("Cannot Rename Control: '%s' not found."), *InControl.ToString());
		return NAME_None;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Set Display Name on Control", "Set Display Name on Control"));
		Hierarchy->Modify();
	}
#endif

	const FName NewDisplayName = Hierarchy->SetDisplayName(ControlElement, InDisplayName, bRenameElement);
	const bool bDisplayNameChanged = !NewDisplayName.IsNone();

#if WITH_EDITOR
	if(!bDisplayNameChanged && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bDisplayNameChanged && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle, 
				FString::Printf(TEXT("hierarchy_controller.set_display_name(%s, %s, %s)"),
				*InControl.ToPythonString(),
				*RigVMPythonUtils::StringToPythonString(InDisplayName.ToString()),
				(bRenameElement) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	return NewDisplayName;
}

bool URigHierarchyController::AddParent(FRigElementKey InChild, FRigElementKey InParent, float InWeight, bool bMaintainGlobalTransform, FName InDisplayLabel, bool bSetupUndo)
{
	return AddParent(InChild, InParent, InWeight, bMaintainGlobalTransform, ERemoveAllParents::No, InDisplayLabel, bSetupUndo);
}

bool URigHierarchyController::AddParent(FRigElementKey InChild, FRigElementKey InParent, float InWeight, bool bMaintainGlobalTransform, ERemoveAllParents bRemoveAllParents, FName InDisplayLabel, bool bSetupUndo)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return false;
	}

	if(InParent.Type == ERigElementType::Socket)
	{
		ReportWarningf(TEXT("Cannot parent Child '%s' under a Socket parent."), *InChild.ToString());
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Child = Hierarchy->Find(InChild);
	if(Child == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Parent, Child '%s' not found."), *InChild.ToString());
		return false;
	}

	FRigBaseElement* Parent = Hierarchy->Find(InParent);
	if(Parent == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Parent, Parent '%s' not found."), *InParent.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Add Parent", "Add Parent"));
		Hierarchy->Modify();
	}
#endif

	const bool bAdded = Hierarchy->AddParent(Child, Parent, InWeight, bMaintainGlobalTransform, bRemoveAllParents == ERemoveAllParents::Yes, InDisplayLabel, bSuspendParentCycleCheck);

#if WITH_EDITOR
	if(!bAdded && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();
#endif
	
	return bAdded;
}

bool URigHierarchyController::SwitchToParent(FRigElementKey InChildKey, FRigElementKey InParentKey, bool bInitial, bool bAffectChildren, const IRigDependenciesProvider& InDependencyProvider, FString* OutFailureReason)
{
	bool bAdded = false;
	if (URigHierarchy* Hierarchy = GetHierarchy())
	{
		if (Hierarchy->GetRigElementParentConstraintIndexInElement(InChildKey, InParentKey) == INDEX_NONE)
		{
			// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
			FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
		}
		bAdded = Hierarchy->SwitchToParent(Hierarchy->Find(InChildKey), Hierarchy->Find(InParentKey), bInitial, bAffectChildren, InDependencyProvider, OutFailureReason);
	}
	return bAdded;
}

bool URigHierarchyController::SwitchToWorldSpace(FRigElementKey InChild, bool bInitial, bool bAffectChildren)
{
	if (URigHierarchy* Hierarchy = GetHierarchy())
	{
		{
			// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
			FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
		}
		return SwitchToParent(InChild, URigHierarchy::GetWorldSpaceReferenceKey(), bInitial, bAffectChildren);
	}
	return false;
}

bool URigHierarchyController::RemoveParent(FRigElementKey InChild, FRigElementKey InParent, bool bMaintainGlobalTransform, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Child = Hierarchy->Find(InChild);
	if(Child == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Parent, Child '%s' not found."), *InChild.ToString());
		return false;
	}

	FRigBaseElement* Parent = Hierarchy->Find(InParent);
	if(Parent == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Parent, Parent '%s' not found."), *InParent.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Remove Parent", "Remove Parent"));
		Hierarchy->Modify();
	}
#endif

	const bool bRemoved = Hierarchy->RemoveParent(Child, Parent, bMaintainGlobalTransform);

#if WITH_EDITOR
	if(!bRemoved && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bRemoved && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_parent(%s, %s, %s)"),
				*InChild.ToPythonString(),
				*InParent.ToPythonString(),
				(bMaintainGlobalTransform) ? TEXT("True") : TEXT("False")));
		}
	}
#endif
	
	return bRemoved;
}

bool URigHierarchyController::RemoveAllParents(FRigElementKey InChild, bool bMaintainGlobalTransform, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Child = Hierarchy->Find(InChild);
	if(Child == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove All Parents, Child '%s' not found."), *InChild.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Remove Parent", "Remove Parent"));
		Hierarchy->Modify();
	}
#endif

	const bool bRemoved = Hierarchy->RemoveAllParents(Child, bMaintainGlobalTransform);

#if WITH_EDITOR
	if(!bRemoved && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();
	
	if (bRemoved && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_all_parents(%s, %s)"),
				*InChild.ToPythonString(),
				(bMaintainGlobalTransform) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	return bRemoved;
}

bool URigHierarchyController::SetParent(FRigElementKey InChild, FRigElementKey InParent, bool bMaintainGlobalTransform, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* Child = Hierarchy->Find(InChild);
	if(Child == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Parent, Child '%s' not found."), *InChild.ToString());
		return false;
	}

	FRigBaseElement* Parent = Hierarchy->Find(InParent);
	if(Parent == nullptr)
	{
		if(InChild.Type == ERigElementType::Socket)
		{
			Hierarchy->SetRigElementKeyMetadata(InChild, FRigSocketElement::DesiredParentMetaName, InParent);
			Hierarchy->Notify(ERigHierarchyNotification::SocketDesiredParentChanged, Child);
			return true;
		}
		ReportWarningf(TEXT("Cannot Set Parent, Parent '%s' not found."), *InParent.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "Set Parent", "Set Parent"));
		Hierarchy->Modify();
	}
#endif

	const bool bParentSet = Hierarchy->SetParent(Child, Parent, bMaintainGlobalTransform);

#if WITH_EDITOR
	if(!bParentSet && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bParentSet && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.set_parent(%s, %s, %s)"),
				*InChild.ToPythonString(),
				*InParent.ToPythonString(),
				(bMaintainGlobalTransform) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	return bParentSet;
}

bool URigHierarchyController::AddAvailableSpace(FRigElementKey InControl, FRigElementKey InSpace, FName InDisplayLabel, bool bSetupUndo, bool bPrintPythonCommand)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy);
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* ControlBase = Hierarchy->Find(InControl);
	if(ControlBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Available Space, Control '%s' not found."), *InControl.ToString());
		return false;
	}

	FRigControlElement* Control = Cast<FRigControlElement>(ControlBase);
	if(Control == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Available Space, '%s' is not a Control."), *InControl.ToString());
		return false;
	}

	const FRigBaseElement* SpaceBase = Hierarchy->Find(InSpace);
	if(SpaceBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Available Space, Space '%s' not found."), *InSpace.ToString());
		return false;
	}

	const FRigTransformElement* Space = Cast<FRigTransformElement>(SpaceBase);
	if(Space == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Available Space, '%s' is not a Transform."), *InSpace.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "AddAvailableSpace", "Add Available Space"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->AddAvailableSpace(Control, Space, InDisplayLabel);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.add_available_space(%s, %s, %s)"),
				*InControl.ToPythonString(),
				*InSpace.ToPythonString(),
				*RigVMPythonUtils::StringToPythonString(InDisplayLabel.ToString())));
		}
	}
#endif

	return bSuccess;
}

bool URigHierarchyController::RemoveAvailableSpace(FRigElementKey InControl, FRigElementKey InSpace, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* ControlBase = Hierarchy->Find(InControl);
	if(ControlBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Available Space, Control '%s' not found."), *InControl.ToString());
		return false;
	}

	FRigControlElement* Control = Cast<FRigControlElement>(ControlBase);
	if(Control == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Available Space, '%s' is not a Control."), *InControl.ToString());
		return false;
	}

	const FRigBaseElement* SpaceBase = Hierarchy->Find(InSpace);
	if(SpaceBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Available Space, Space '%s' not found."), *InSpace.ToString());
		return false;
	}

	const FRigTransformElement* Space = Cast<FRigTransformElement>(SpaceBase);
	if(Space == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Available Space, '%s' is not a Transform."), *InSpace.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "RemoveAvailableSpace", "Remove Available Space"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->RemoveAvailableSpace(Control, Space);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_available_space(%s, %s)"),
				*InControl.ToPythonString(),
				*InSpace.ToPythonString()));
		}
	}
#endif

	return bSuccess;
}

bool URigHierarchyController::SetAvailableSpaceIndex(FRigElementKey InControl, FRigElementKey InSpace, int32 InIndex, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* ControlBase = Hierarchy->Find(InControl);
	if(ControlBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Index, Control '%s' not found."), *InControl.ToString());
		return false;
	}

	FRigControlElement* Control = Cast<FRigControlElement>(ControlBase);
	if(Control == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Index, '%s' is not a Control."), *InControl.ToString());
		return false;
	}

	const FRigBaseElement* SpaceBase = Hierarchy->Find(InSpace);
	if(SpaceBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Index, Space '%s' not found."), *InSpace.ToString());
		return false;
	}

	const FRigTransformElement* Space = Cast<FRigTransformElement>(SpaceBase);
	if(Space == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Index, '%s' is not a Transform."), *InSpace.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "SetAvailableSpaceIndex", "Reorder Available Space"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->SetAvailableSpaceIndex(Control, Space, InIndex);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.set_available_space_index(%s, %s, %d)"),
				*InControl.ToPythonString(),
				*InSpace.ToPythonString(),
				InIndex));
		}
	}
#endif

	return bSuccess;
}

bool URigHierarchyController::SetAvailableSpaceLabel(FRigElementKey InControl, FRigElementKey InSpace, FName InDisplayLabel, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* ControlBase = Hierarchy->Find(InControl);
	if(ControlBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Label, Control '%s' not found."), *InControl.ToString());
		return false;
	}

	FRigControlElement* Control = Cast<FRigControlElement>(ControlBase);
	if(Control == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Label, '%s' is not a Control."), *InControl.ToString());
		return false;
	}

	const FRigBaseElement* SpaceBase = Hierarchy->Find(InSpace);
	if(SpaceBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Label, Space '%s' not found."), *InSpace.ToString());
		return false;
	}

	const FRigTransformElement* Space = Cast<FRigTransformElement>(SpaceBase);
	if(Space == nullptr)
	{
		ReportWarningf(TEXT("Cannot Set Available Space Label, '%s' is not a Transform."), *InSpace.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "SetAvailableSpaceLabel", "Set Available Space Label"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->SetAvailableSpaceLabel(Control, Space, InDisplayLabel);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.set_available_space_label(%s, %s, %s)"),
				*InControl.ToPythonString(),
				*InSpace.ToPythonString(),
				*RigVMPythonUtils::StringToPythonString(InDisplayLabel.ToString())));
		}
	}
#endif

	return bSuccess;
}

bool URigHierarchyController::AddChannelHost(FRigElementKey InChannel, FRigElementKey InHost, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	{
		// EBumpFlags::None: lock+COW only. Version bumps come from inner mutators (CreateElement/RemoveElement/etc.) via their own guards.
		FRigHierarchyMutationGuard MutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);
	}

	FRigBaseElement* ChannelBase = Hierarchy->Find(InChannel);
	if(ChannelBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, Channel '%s' not found."), *InChannel.ToString());
		return false;
	}

	FRigControlElement* Channel = Cast<FRigControlElement>(ChannelBase);
	if(Channel == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is not a Control."), *InChannel.ToString());
		return false;
	}

	if(!Channel->IsAnimationChannel())
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is not an animation channel."), *InChannel.ToString());
		return false;
	}

	const FRigBaseElement* HostBase = Hierarchy->Find(InHost);
	if(HostBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, Host '%s' not found."), *InHost.ToString());
		return false;
	}

	const FRigControlElement* Host = Cast<FRigControlElement>(HostBase);
	if(Host == nullptr)
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is not a Control."), *InHost.ToString());
		return false;
	}

	if(Host->IsAnimationChannel())
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is also an animation channel."), *InHost.ToString());
		return false;
	}

	// the default parent cannot be added to the channel host list
	if(Hierarchy->GetParents(InChannel).Contains(InHost))
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is the parent of channel '%s'."), *InHost.ToString(), *InChannel.ToString());
		return false;
	}

	if(Hierarchy->GetControlAvailableSpaces(Channel).FindByKey(Host->GetKey()))
	{
		ReportWarningf(TEXT("Cannot Add Channel Host, '%s' is already a host for channel '%s'."), *InHost.ToString(), *InChannel.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "AddChannelHost", "Add Channel Host"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->AddAvailableSpace(Channel, Host);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.add_channel_host(%s, %s)"),
				*InChannel.ToPythonString(),
				*InHost.ToPythonString()));
		}
	}
#endif

	return bSuccess;
}

bool URigHierarchyController::RemoveChannelHost(FRigElementKey InChannel, FRigElementKey InHost, bool bSetupUndo, bool bPrintPythonCommand)
{
	if(!IsValid())
	{
		return false;
	}

	URigHierarchy* Hierarchy = GetHierarchy();

	// If available spaces are data rather than topology, this is not needed
	//{
	//	UE::TScopeLock Lock(Hierarchy->ElementsLock);
	//	Hierarchy->CopyTopologyOnWriteIfRequired();
	//}

	FRigBaseElement* ChannelBase = Hierarchy->Find(InChannel);
	if(ChannelBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, Channel '%s' not found."), *InChannel.ToString());
		return false;
	}

	FRigControlElement* Channel = Cast<FRigControlElement>(ChannelBase);
	if(Channel == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, '%s' is not a Control."), *InChannel.ToString());
		return false;
	}

	if(!Channel->IsAnimationChannel())
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, '%s' is not an animation channel."), *InChannel.ToString());
		return false;
	}

	const FRigBaseElement* HostBase = Hierarchy->Find(InHost);
	if(HostBase == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, Host '%s' not found."), *InHost.ToString());
		return false;
	}

	const FRigControlElement* Host = Cast<FRigControlElement>(HostBase);
	if(Host == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, '%s' is not a Control."), *InHost.ToString());
		return false;
	}

	if(Host->IsAnimationChannel())
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, '%s' is also an animation channel."), *InHost.ToString());
		return false;
	}

	if (Hierarchy->GetControlSettingsData(Channel).Customization.AvailableSpaces.FindByKey(Host->GetKey()) == nullptr)
	{
		ReportWarningf(TEXT("Cannot Remove Channel Host, '%s' is not a host for channel '%s'."), *InHost.ToString(), *InChannel.ToString());
		return false;
	}

#if WITH_EDITOR
	TSharedPtr<FScopedTransaction> TransactionPtr;
	if(bSetupUndo)
	{
		TransactionPtr = MakeShared<FScopedTransaction>(NSLOCTEXT("RigHierarchyController", "RemoveChannelHost", "Remove Channel Host"));
		Hierarchy->Modify();
	}
#endif

	const bool bSuccess = Hierarchy->RemoveAvailableSpace(Channel, Host);

#if WITH_EDITOR
	if(!bSuccess && TransactionPtr.IsValid())
	{
		TransactionPtr->Cancel();
	}
	TransactionPtr.Reset();

	if (bSuccess && bPrintPythonCommand && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.remove_channel_host(%s, %s)"),
				*InChannel.ToPythonString(),
				*InHost.ToPythonString()));
		}
	}
#endif

	return bSuccess;
}

TArray<FRigElementKey> URigHierarchyController::DuplicateElements(TArray<FRigElementKey> InKeys, bool bSelectNewElements, bool bSetupUndo, bool bPrintPythonCommands)
{
	const FString Content = ExportToText(InKeys);
	TArray<FRigElementKey> Result = ImportFromText(Content, false, bSelectNewElements, bSetupUndo);

#if WITH_EDITOR
	if (!Result.IsEmpty() && bPrintPythonCommands && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			FString ArrayStr = TEXT("[");
			for (auto It = InKeys.CreateConstIterator(); It; ++It)
			{
				ArrayStr += It->ToPythonString();
				if (It.GetIndex() < InKeys.Num() - 1)
				{
					ArrayStr += TEXT(", ");
				}
			}
			ArrayStr += TEXT("]");		
		
			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.duplicate_elements(%s, %s)"),
				*ArrayStr,
				(bSelectNewElements) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	GetHierarchy()->EnsureCacheValidity();
	
	return Result;
}

TArray<FRigElementKey> URigHierarchyController::MirrorElements(TArray<FRigElementKey> InKeys, FRigVMMirrorSettings InSettings, bool bSelectNewElements, bool bSetupUndo, bool bPrintPythonCommands)
{
	URigHierarchy* Hierarchy = GetHierarchy();
	FRigHierarchyInteractionBracket InteractionBracket(Hierarchy);

	TArray<FRigElementKey> OriginalKeys = Hierarchy->SortKeys(InKeys);
	TArray<FRigElementKey> DuplicatedKeys = DuplicateElements(OriginalKeys, bSelectNewElements, bSetupUndo);

	if (DuplicatedKeys.Num() != OriginalKeys.Num())
	{
		return DuplicatedKeys;
	}

	for (int32 Index = 0; Index < OriginalKeys.Num(); Index++)
	{
		if (DuplicatedKeys[Index].Type != OriginalKeys[Index].Type)
		{
			return DuplicatedKeys;
		}
	}

	// mirror the transforms
	for (int32 Index = 0; Index < OriginalKeys.Num(); Index++)
	{
		FTransform GlobalTransform = Hierarchy->GetGlobalTransform(OriginalKeys[Index]);
		FTransform InitialTransform = Hierarchy->GetInitialGlobalTransform(OriginalKeys[Index]);

		// also mirror the offset, limits and shape transform
		if (OriginalKeys[Index].Type == ERigElementType::Control)
		{
			if(FRigControlElement* DuplicatedControlElement = Hierarchy->Find<FRigControlElement>(DuplicatedKeys[Index]))
			{
				// Lock-only guard: TGuardValue below temporarily swaps LimitEnabled (a topology-hashed
				// field) and restores it at scope end. Hold the write lock so MT readers cannot observe
				// the empty intermediate state. No version bump because content nets to zero.
				FRigHierarchyMutationGuard MirrorMutationGuard(Hierarchy, FRigHierarchyMutationGuard::EBumpFlags::None);

				FControlSettingsTopology& DuplicatedControlSettings = Hierarchy->GetMutableHierarchyControlSettingsTopology(DuplicatedControlElement);

				TGuardValue<TArray<FRigControlLimitEnabled>> DisableLimits(DuplicatedControlSettings.LimitEnabled, TArray<FRigControlLimitEnabled>());

				// mirror offset
				FTransform OriginalGlobalOffsetTransform = Hierarchy->GetGlobalControlOffsetTransform(OriginalKeys[Index]);
				FTransform ParentTransform = Hierarchy->GetParentTransform(DuplicatedKeys[Index]);
				FTransform OffsetTransform = InSettings.MirrorTransform(OriginalGlobalOffsetTransform).GetRelativeTransform(ParentTransform);
				Hierarchy->SetControlOffsetTransform(DuplicatedKeys[Index], OffsetTransform, true, false, true);
				Hierarchy->SetControlOffsetTransform(DuplicatedKeys[Index], OffsetTransform, false, false, true);

				// mirror limits
				FTransform DuplicatedGlobalOffsetTransform = Hierarchy->GetGlobalControlOffsetTransform(DuplicatedKeys[Index]);

				for (ERigControlValueType ValueType = ERigControlValueType::Minimum;
                    ValueType <= ERigControlValueType::Maximum;
                    ValueType = (ERigControlValueType)(uint8(ValueType) + 1)
                    )
				{
					const FRigControlValue LimitValue = Hierarchy->GetControlValue(DuplicatedKeys[Index], ValueType);
					
					const FTransform LocalLimitTransform = LimitValue.GetAsTransform(DuplicatedControlSettings.ControlType, DuplicatedControlSettings.PrimaryAxis);
					FTransform GlobalLimitTransform = LocalLimitTransform * OriginalGlobalOffsetTransform;
					FTransform DuplicatedLimitTransform = InSettings.MirrorTransform(GlobalLimitTransform).GetRelativeTransform(DuplicatedGlobalOffsetTransform);
					FRigControlValue DuplicatedValue;
					DuplicatedValue.SetFromTransform(DuplicatedLimitTransform, DuplicatedControlSettings.ControlType, DuplicatedControlSettings.PrimaryAxis);
					Hierarchy->SetControlValue(DuplicatedControlElement, DuplicatedValue, ValueType, false);
				}

				// we need to do this here to make sure that the limits don't apply ( the tguardvalue is still active within here )
				Hierarchy->SetGlobalTransform(DuplicatedKeys[Index], InSettings.MirrorTransform(GlobalTransform), true, false, true);
				Hierarchy->SetGlobalTransform(DuplicatedKeys[Index], InSettings.MirrorTransform(GlobalTransform), false, false, true);

				// mirror shape transform
				FTransform GlobalShapeTransform = Hierarchy->GetControlShapeTransform(DuplicatedControlElement, ERigTransformType::InitialLocal) * OriginalGlobalOffsetTransform;
				Hierarchy->SetControlShapeTransform(DuplicatedControlElement, InSettings.MirrorTransform(GlobalShapeTransform).GetRelativeTransform(DuplicatedGlobalOffsetTransform), ERigTransformType::InitialLocal, true);
				Hierarchy->SetControlShapeTransform(DuplicatedControlElement, InSettings.MirrorTransform(GlobalShapeTransform).GetRelativeTransform(DuplicatedGlobalOffsetTransform), ERigTransformType::CurrentLocal, true);
			}
		}
		else
		{
			Hierarchy->SetGlobalTransform(DuplicatedKeys[Index], InSettings.MirrorTransform(GlobalTransform), true, false, true);
			Hierarchy->SetGlobalTransform(DuplicatedKeys[Index], InSettings.MirrorTransform(GlobalTransform), false, false, true);
		}
	}

	// correct the names
	if (!InSettings.SearchString.IsEmpty() && !InSettings.ReplaceString.IsEmpty())
	{
		URigHierarchyController* Controller = Hierarchy->GetController(true);
		check(Controller);
		
		for (int32 Index = 0; Index < DuplicatedKeys.Num(); Index++)
		{
			FName OldName = OriginalKeys[Index].Name;
			FString OldNameStr = OldName.ToString();
			FString NewNameStr = OldNameStr.Replace(*InSettings.SearchString, *InSettings.ReplaceString, ESearchCase::CaseSensitive);
			if (NewNameStr != OldNameStr)
			{
				Controller->RenameElement(DuplicatedKeys[Index], *NewNameStr, true);
			}
		}
	}

#if WITH_EDITOR
	if (!DuplicatedKeys.IsEmpty() && bPrintPythonCommands && !bSuspendPythonPrinting)
	{
		const FString PageTitle = GetHierarchy()->GetAssetPythonLogPageTitle();

		if (!PageTitle.IsEmpty())
		{
			FString ArrayStr = TEXT("[");
			for (auto It = InKeys.CreateConstIterator(); It; ++It)
			{
				ArrayStr += It->ToPythonString();
				if (It.GetIndex() < InKeys.Num() - 1)
				{
					ArrayStr += TEXT(", ");
				}
			}
			ArrayStr += TEXT("]");

			RigVMPythonUtils::Print(PageTitle,
				FString::Printf(TEXT("hierarchy_controller.mirror_elements(%s, %s(%s, %s, %s, %s), %s)"),
				*ArrayStr,
				*RigVMPythonUtils::StructToPythonName(FRigVMMirrorSettings::StaticStruct()),
				*RigVMPythonUtils::EnumValueToPythonString<EAxis::Type>((int64)InSettings.MirrorAxis.GetValue()),
				*RigVMPythonUtils::EnumValueToPythonString<EAxis::Type>((int64)InSettings.AxisToFlip.GetValue()),
				*RigVMPythonUtils::StringToPythonString(InSettings.SearchString),
				*RigVMPythonUtils::StringToPythonString(InSettings.ReplaceString),
				(bSelectNewElements) ? TEXT("True") : TEXT("False")));
		}
	}
#endif

	Hierarchy->EnsureCacheValidity();
	
	return DuplicatedKeys;
}

void URigHierarchyController::ReportWarning(const FString& InMessage) const
{
	if(!bReportWarningsAndErrors)
	{
		return;
	}

	if(LogFunction)
	{
		LogFunction(EMessageSeverity::Warning, InMessage);
		return;
	}

	FString Message = InMessage;
	if (const URigHierarchy* Hierarchy = GetHierarchy())
	{
		if (const UPackage* Package = Cast<UPackage>(Hierarchy->GetOutermost()))
		{
			Message = FString::Printf(TEXT("%s : %s"), *Package->GetPathName(), *InMessage);
		}
	}

	FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Warning, *Message, *FString());
}

void URigHierarchyController::ReportError(const FString& InMessage) const
{
	if(!bReportWarningsAndErrors)
	{
		return;
	}

	if(LogFunction)
	{
		LogFunction(EMessageSeverity::Error, InMessage);
		return;
	}

	FString Message = InMessage;
	if (const URigHierarchy* Hierarchy = GetHierarchy())
	{
		if (const UPackage* Package = Cast<UPackage>(Hierarchy->GetOutermost()))
		{
			Message = FString::Printf(TEXT("%s : %s"), *Package->GetPathName(), *InMessage);
		}
	}

	FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, *Message, *FString());
}

void URigHierarchyController::ReportAndNotifyError(const FString& InMessage) const
{
	if (!bReportWarningsAndErrors)
	{
		return;
	}

	ReportError(InMessage);

#if WITH_EDITOR
	FNotificationInfo Info(FText::FromString(InMessage));
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(TEXT("MessageLog.Warning"));
	Info.bFireAndForget = true;
	Info.bUseThrobber = true;
	// longer message needs more time to read
	Info.FadeOutDuration = FMath::Clamp(0.1f * InMessage.Len(), 5.0f, 20.0f);
	Info.ExpireDuration = Info.FadeOutDuration;
	TSharedPtr<SNotificationItem> NotificationPtr = FSlateNotificationManager::Get().AddNotification(Info);
	if (NotificationPtr)
	{
		NotificationPtr->SetCompletionState(SNotificationItem::CS_Fail);
	}
#endif
}
