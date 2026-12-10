// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RetargetEditor/IKRetargeterController.h"

#include "ScopedTransaction.h"
#include "AnimationRuntime.h"
#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "ContentBrowserDataSubsystem.h"
#include "Editor.h"
#include "IContentBrowserDataModule.h"
#include "Misc/PackageName.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "Misc/OutputDeviceNull.h"
#include "Retargeter/IKRetargeter.h"
#include "RigEditor/IKRigController.h"
#include "IKRigAssetReferenceFilter.h"
#include "IKRigAssetVisibility.h"
#include "IKRigEditor.h"
#include "IKRigLogger.h"
#include "PropertyBagDetails.h"
#include "RetargetEditor/IKRetargeterPoseGenerator.h"
#include "Retargeter/IKRetargetChainMapping.h"
#include "Retargeter/IKRetargetOps.h"
#include "Retargeter/IKRetargetOverrides.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Rig/Solvers/IKRigSolverBase.h"
#include "RetargetEditor/IKRetargetScopedEditorInstances.h"
#include "Retargeter/RetargetOps/CurveRemapOp.h"
#include "Retargeter/RetargetOps/FKChainsOp.h"
#include "Retargeter/RetargetOps/IKChainsOp.h"
#include "Retargeter/RetargetOps/PelvisMotionOp.h"
#include "Retargeter/RetargetOps/RootMotionGeneratorOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "RigEditor/IKRigStructViewer.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRetargeterController)

#define LOCTEXT_NAMESPACE "IKRetargeterController"

namespace IKRetargeterControllerPrivate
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

	static FString OpIndexOutOfRange(const int32 InOpIndex, const int32 InNumOps)
	{
		return FString::Printf(TEXT("Op index %d is out of range. The stack has %d ops."), InOpIndex, InNumOps);
	}

	static FString UnknownOp(const FName InOpName)
	{
		return FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString());
	}

	static FString UnknownPose(const FName InPoseName)
	{
		return FString::Printf(TEXT("Retarget pose does not exist: %s."), *InPoseName.ToString());
	}

	static FString UnknownOverrideSet(const FName InOverrideSetName)
	{
		return FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString());
	}

	// Why SetSourceChain and GetSourceChain have nothing to work on for InTargetChainName, in the op named InOpName (any op when it is None),
	// or an empty string when an op maps that target chain.
	static FString GetChainMappingRefusal(const UIKRetargeterController& InController, const FName InTargetChainName, const FName InOpName)
	{
		if (InOpName != NAME_None && !InController.GetRetargetOpByName(InOpName))
		{
			return UnknownOp(InOpName);
		}

		for (int32 OpIndex = 0; OpIndex < InController.GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = InController.GetRetargetOpByIndex(OpIndex);
			if (!Op || (InOpName != NAME_None && Op->GetName() != InOpName))
			{
				continue;
			}
			const FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
			if (ChainMapping && ChainMapping->HasChain(InTargetChainName, ERetargetSourceOrTarget::Target))
			{
				return FString();
			}
		}

		return InOpName != NAME_None
			? FString::Printf(TEXT("Op %s has no chain mapping with the target chain %s."), *InOpName.ToString(), *InTargetChainName.ToString())
			: FString::Printf(TEXT("No op has a chain mapping with the target chain %s."), *InTargetChainName.ToString());
	}

	// False, after refusing the call, when the editor's asset reference filter does not let the retargeter reference InReferencedAsset from a
	// property with the given flags (the pickers in the editor would not offer it). Clearing a reference, and any asset when no filter is made,
	// is allowed.
	static bool CheckAssetReference(const TCHAR* InFunctionName, const UIKRetargeter* InRetargeter, const UObject* InReferencedAsset, const EAssetReferenceFilterProperties InProperties)
	{
		FString Refusal;
		if (UE::IKRigEditor::Private::PassesAssetReferenceFilter(InRetargeter, InReferencedAsset, InProperties, Refusal))
		{
			return true;
		}

		RefuseScriptCall(InFunctionName, Refusal);
		return false;
	}

	// As above, for a reference given by path, which is judged without loading the asset.
	static bool CheckAssetReference(const TCHAR* InFunctionName, const UIKRetargeter* InRetargeter, const FSoftObjectPath& InReferencedAsset, const EAssetReferenceFilterProperties InProperties)
	{
		FString Refusal;
		if (UE::IKRigEditor::Private::PassesAssetReferenceFilter(InRetargeter, InReferencedAsset, InProperties, Refusal))
		{
			return true;
		}

		RefuseScriptCall(InFunctionName, Refusal);
		return false;
	}

	// The flags the editor's pickers give the asset reference filter for one of the retargeter's own properties.
	static EAssetReferenceFilterProperties GetRetargeterPropertyFlags(const FName InPropertyName)
	{
		const FProperty* Property = UIKRetargeter::StaticClass()->FindPropertyByName(InPropertyName);
		return UE::IKRigEditor::Private::GetAssetReferenceFilterProperties(MakeArrayView(&Property, Property ? 1 : 0));
	}

	static EAssetReferenceFilterProperties GetIKRigPropertyFlags(const ERetargetSourceOrTarget InSourceOrTarget)
	{
		// the retargeter's properties are private (its controller is a friend, these helpers are not), so they are found by name
		return GetRetargeterPropertyFlags(InSourceOrTarget == ERetargetSourceOrTarget::Source ? FName(TEXT("SourceIKRigAsset")) : FName(TEXT("TargetIKRigAsset")));
	}

	static EAssetReferenceFilterProperties GetPreviewMeshPropertyFlags(const ERetargetSourceOrTarget InSourceOrTarget)
	{
		return GetRetargeterPropertyFlags(InSourceOrTarget == ERetargetSourceOrTarget::Source ? FName(TEXT("SourcePreviewMesh")) : FName(TEXT("TargetPreviewMesh")));
	}

	// False, after refusing the call, when any of InAssets is in a folder the project's folder permissions hide (which UEFN restricts), so a
	// script may not read it. Judged without loading anything (see UE::IKRigEditor::Private::IsAssetVisible); a null path is visible.
	static bool CheckAssetsVisible(const TCHAR* InFunctionName, TConstArrayView<FSoftObjectPath> InAssets)
	{
		TArray<FString> HiddenAssets;
		for (const FSoftObjectPath& AssetPath : InAssets)
		{
			if (!UE::IKRigEditor::Private::IsAssetVisible(AssetPath))
			{
				HiddenAssets.AddUnique(AssetPath.ToString());
			}
		}
		if (HiddenAssets.IsEmpty())
		{
			return true;
		}

		RefuseScriptCall(InFunctionName, UE::IKRigEditor::Private::GetHiddenAssetsReason(HiddenAssets));
		return false;
	}

	// As above, for an asset the caller holds. A null asset is visible.
	static bool CheckAssetVisible(const TCHAR* InFunctionName, const UObject* InAsset)
	{
		if (!InAsset || UE::IKRigEditor::Private::IsAssetVisible(InAsset))
		{
			return true;
		}

		RefuseScriptCall(InFunctionName, UE::IKRigEditor::Private::GetHiddenAssetsReason({ InAsset->GetPathName() }));
		return false;
	}

	// As above, for the enum, struct or class that completes a variable's type: a native type is in no content folder, so only a type that is an
	// asset (a user defined enum or struct, or a Blueprint class) is checked.
	static bool CheckTypeObjectVisible(const TCHAR* InFunctionName, const UObject* InTypeObject)
	{
		if (!InTypeObject || InTypeObject->GetPackage()->HasAnyPackageFlags(PKG_CompiledIn))
		{
			return true;
		}
		return CheckAssetVisible(InFunctionName, InTypeObject);
	}

	// Whether a value of the property can hold an asset reference: an object, class, interface, soft, weak or lazy reference, a soft object or class
	// path, or an instanced struct (whose type can be an asset), directly or in a struct, array, set or map. InOutVisitedStructs holds the structs already looked into (a struct can hold an array of itself).
	static bool CanHoldAssetReference(const FProperty& InProperty, TArray<const UScriptStruct*>& InOutVisitedStructs)
	{
		if (InProperty.IsA<FObjectPropertyBase>() || InProperty.IsA<FInterfaceProperty>())
		{
			return true;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
		{
			// an instanced struct's text names its struct type, which can be an asset (a user defined struct)
			const UScriptStruct* Struct = StructProperty->Struct;
			if (Struct == TBaseStructure<FSoftObjectPath>::Get() || Struct == TBaseStructure<FSoftClassPath>::Get() || Struct == FInstancedStruct::StaticStruct())
			{
				return true;
			}
			if (!Struct || InOutVisitedStructs.Contains(Struct))
			{
				return false;
			}
			InOutVisitedStructs.Add(Struct);
			for (TFieldIterator<FProperty> FieldIt(Struct); FieldIt; ++FieldIt)
			{
				if (CanHoldAssetReference(**FieldIt, InOutVisitedStructs))
				{
					return true;
				}
			}
			return false;
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty))
		{
			return ArrayProperty->Inner && CanHoldAssetReference(*ArrayProperty->Inner, InOutVisitedStructs);
		}
		if (const FSetProperty* SetProperty = CastField<FSetProperty>(&InProperty))
		{
			return SetProperty->ElementProp && CanHoldAssetReference(*SetProperty->ElementProp, InOutVisitedStructs);
		}
		if (const FMapProperty* MapProperty = CastField<FMapProperty>(&InProperty))
		{
			return (MapProperty->KeyProp && CanHoldAssetReference(*MapProperty->KeyProp, InOutVisitedStructs))
				|| (MapProperty->ValueProp && CanHoldAssetReference(*MapProperty->ValueProp, InOutVisitedStructs));
		}
		return false;
	}

	// The asset paths named in InText, a value of a property written as text: each long package path that starts the text or follows a quote,
	// bracket, comma, equals sign or space, quoted or not, also after a class (/Script/Engine.SkeletalMesh'/Game/Mesh.Mesh'). A package name
	// alone stands for the asset named after it, as the text import reads it. Paths in script packages (types, not assets) are left out.
	static TArray<FSoftObjectPath> GetAssetPathsInText(const FString& InText)
	{
		auto IsDelimiter = [](const TCHAR InChar)
		{
			return FChar::IsWhitespace(InChar) || InChar == TEXT('"') || InChar == TEXT('\'') || InChar == TEXT('(') || InChar == TEXT(')')
				|| InChar == TEXT(',') || InChar == TEXT('=');
		};

		TArray<FSoftObjectPath> Paths;
		int32 Index = 0;
		while (Index < InText.Len())
		{
			if (InText[Index] != TEXT('/') || (Index > 0 && !IsDelimiter(InText[Index - 1])))
			{
				++Index;
				continue;
			}

			int32 End = Index;
			while (End < InText.Len() && !IsDelimiter(InText[End]))
			{
				++End;
			}
			FString Token = InText.Mid(Index, End - Index);
			Index = End;

			if (!Token.Contains(TEXT(".")))
			{
				Token += TEXT(".") + FPackageName::GetShortName(Token);
			}
			const FSoftObjectPath Path(Token);
			if (Path.IsNull() || FPackageName::IsScriptPackage(Path.GetLongPackageName()))
			{
				continue;
			}
			Paths.AddUnique(Path);
		}
		return Paths;
	}

	// False, after refusing the call, when InText, a value of InProperty written as text, names an asset in a folder the project's folder
	// permissions hide. Checked before the text is imported, since importing a reference loads the asset it names.
	static bool CheckAssetPathsInTextVisible(const TCHAR* InFunctionName, const FProperty& InProperty, const FString& InText)
	{
		TArray<const UScriptStruct*> VisitedStructs;
		return !CanHoldAssetReference(InProperty, VisitedStructs) || CheckAssetsVisible(InFunctionName, GetAssetPathsInText(InText));
	}

	// Refuses a call that names a property override that does not exist, saying whether the set or the override is missing.
	static void RefuseMissingPropertyOverride(
		const TCHAR* InFunctionName,
		const bool bSetExists,
		const FName InOverrideSetName,
		const FName InOpName,
		const FString& InPropertyPath,
		const bool bLogWarning = true)
	{
		const FString Reason = bSetExists
			? FString::Printf(TEXT("Override set %s has no override of %s on op %s."), *InOverrideSetName.ToString(), *InPropertyPath, *InOpName.ToString())
			: FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString());
		RefuseScriptCall(InFunctionName, Reason, bLogWarning);
	}

	// Collects the leaf property paths of an op's overridable property tree, in the order the tree lists them.
	static void GatherOverridablePropertyPaths(const FRetargetPropertyOverrideNode& InNode, TArray<FString>& OutPaths)
	{
		for (const FRetargetPropertyOverrideNode::FRetargetPropertyOverrideEntry& Leaf : InNode.LeafProperties)
		{
			OutPaths.Add(Leaf.PropertyPath);
		}
		for (const TTuple<FName, TSharedPtr<FRetargetPropertyOverrideNode>>& SubNode : InNode.SubNodes)
		{
			if (SubNode.Value.IsValid())
			{
				GatherOverridablePropertyPaths(*SubNode.Value, OutPaths);
			}
		}
	}

	// The property paths of the op that the editor offers to override.
	static TArray<FString> GetOverridablePropertyPathsOfOp(const FIKRetargetOpBase& InOp)
	{
		TArray<FString> Paths;
		TSharedPtr<FRetargetPropertyOverrideNode> RootNode;
		InOp.GetOverrideableProperties(RootNode);
		if (RootNode.IsValid())
		{
			GatherOverridablePropertyPaths(*RootNode, Paths);
		}
		return Paths;
	}

	// True if the text is an optional sign and digits with at most one dot, the form ExportText writes numbers in. The engine's number import
	// stops at the first character it does not expect and needs no digit, so without this "-", "." or "f" would read as 0 and "1-2" as 1.
	static bool IsPlainNumber(const FString& InText)
	{
		const FString Text = InText.TrimStartAndEnd();
		bool bHasDigit = false;
		bool bHasDot = false;
		for (int32 Index = (Text.StartsWith(TEXT("-")) || Text.StartsWith(TEXT("+"))) ? 1 : 0; Index < Text.Len(); ++Index)
		{
			const TCHAR Char = Text[Index];
			if (FChar::IsDigit(Char))
			{
				bHasDigit = true;
			}
			else if (Char == TEXT('.') && !bHasDot)
			{
				bHasDot = true;
			}
			else
			{
				return false;
			}
		}
		return bHasDigit;
	}

	// Reads text into a value of the property's type, in the form ExportText writes. Returns false if the text is not a value of that type,
	// including when anything but whitespace follows the value. InOutValue may be partly written on failure, so pass memory that can be thrown away.
	static bool ImportTextIntoValue(const FProperty& InProperty, void* InOutValue, const FString& InText)
	{
		// blank text is an empty string, name or text, but for any other type it would import as nothing and leave the value as it was
		const bool bIsTextType = InProperty.IsA<FStrProperty>() || InProperty.IsA<FNameProperty>() || InProperty.IsA<FTextProperty>();
		if (!bIsTextType && InText.TrimStartAndEnd().IsEmpty())
		{
			return false;
		}

		// a number (but not an enum, which is written by name) must be a plain number, which the number import alone does not check
		const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&InProperty);
		if (NumericProperty && !NumericProperty->IsEnum() && !IsPlainNumber(InText))
		{
			return false;
		}

		FOutputDeviceNull IgnoreErrors;
		const TCHAR* Rest = InProperty.ImportText_Direct(*InText, InOutValue, nullptr, PPF_None, &IgnoreErrors);
		return Rest && FString(Rest).TrimStartAndEnd().IsEmpty();
	}

	// True if the text is a value of the property's type (see ImportTextIntoValue).
	static bool IsTextAValueOfProperty(const FProperty& InProperty, const FString& InText)
	{
		void* Scratch = FMemory::Malloc(InProperty.GetSize(), InProperty.GetMinAlignment());
		InProperty.InitializeValue(Scratch);
		const bool bIsValue = ImportTextIntoValue(InProperty, Scratch, InText);
		InProperty.DestroyValue(Scratch);
		FMemory::Free(Scratch);
		return bIsValue;
	}

	// False, after refusing the call, when InNewText, a value of InProperty, holds an asset reference, directly or nested in structs and
	// containers, that differs from the one in the same place in InCurrentText and that the editor's asset reference filter does not let the
	// retargeter reference (see UE::IKRig::ForEachChangedObjectReference). Soft references are judged by path, without loading the asset.
	// InOuterProperties are the properties that contain InProperty, outermost first, for the flags the editor's pickers would give the filter.
	// InNewText must be a value of the property's type (see IsTextAValueOfProperty).
	static bool CheckAssetReferencesInText(
		const TCHAR* InFunctionName,
		const UIKRetargeter* InRetargeter,
		const FProperty& InProperty,
		TConstArrayView<const FProperty*> InOuterProperties,
		const FString& InNewText,
		const FString& InCurrentText)
	{
		void* NewValue = FMemory::Malloc(InProperty.GetSize(), InProperty.GetMinAlignment());
		void* CurrentValue = FMemory::Malloc(InProperty.GetSize(), InProperty.GetMinAlignment());
		InProperty.InitializeValue(NewValue);
		InProperty.InitializeValue(CurrentValue);

		bool bPasses = true;
		const bool bHasNewValue = ImportTextIntoValue(InProperty, NewValue, InNewText);
		const bool bHasCurrentValue = ImportTextIntoValue(InProperty, CurrentValue, InCurrentText);
		if (bHasNewValue)
		{
			bPasses = UE::IKRig::ForEachChangedObjectReference(InProperty, NewValue, bHasCurrentValue ? CurrentValue : nullptr,
				[InFunctionName, InRetargeter, InOuterProperties](const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain)
				{
					// the import can also find a loaded asset by its name alone, so what it found is checked again
					if (!CheckAssetsVisible(InFunctionName, { InReferencedAsset }))
					{
						return false;
					}
					TArray<const FProperty*, TInlineAllocator<8>> FullChain;
					FullChain.Append(InOuterProperties.GetData(), InOuterProperties.Num());
					FullChain.Append(InPropertyChain.GetData(), InPropertyChain.Num());
					return CheckAssetReference(InFunctionName, InRetargeter, InReferencedAsset, UE::IKRigEditor::Private::GetAssetReferenceFilterProperties(FullChain));
				});
		}

		InProperty.DestroyValue(NewValue);
		InProperty.DestroyValue(CurrentValue);
		FMemory::Free(NewValue);
		FMemory::Free(CurrentValue);
		return bPasses;
	}
}


UIKRetargeterController* UIKRetargeterController::GetController(const UIKRetargeter* InRetargeterAsset)
{
	if (!InRetargeterAsset)
	{
		return nullptr;
	}

	if (!InRetargeterAsset->Controller)
	{
		UIKRetargeterController* Controller = NewObject<UIKRetargeterController>();
		Controller->Asset = const_cast<UIKRetargeter*>(InRetargeterAsset);
		Controller->Asset->Controller = Controller;
	}

	return Cast<UIKRetargeterController>(InRetargeterAsset->Controller);
}

UIKRetargeterController::UIKRetargeterController()
{
	// initialize Op Settings viewer
	UIKRigStructViewer* SettingsViewer = CreateDefaultSubobject<UIKRigStructViewer>(TEXT("RetargetSettingsViewer"));
	SettingsViewer->OnNeedsReinitialized().AddUObject(this, &UIKRetargeterController::OnOpPropertyChanged);
	StructViewers.Add(ERetargetStructViewerMode::Settings, SettingsViewer);

	// initialize Override Sets viewer
	UIKRigStructViewer* OverrideViewer = CreateDefaultSubobject<UIKRigStructViewer>(TEXT("RetargetOverrideSetsViewer"));
	OverrideViewer->OnNeedsReinitialized().AddUObject(this, &UIKRetargeterController::OnOpPropertyChanged);
	StructViewers.Add(ERetargetStructViewerMode::OverrideSets, OverrideViewer);
}

void UIKRetargeterController::PostInitProperties()
{
	Super::PostInitProperties();
	AutoPoseGenerator = MakeUnique<FRetargetAutoPoseGenerator>(this);
}

UIKRetargeter* UIKRetargeterController::GetAsset() const
{
	return Asset;
}

void UIKRetargeterController::CleanAsset() const
{
	FScopeLock Lock(&ControllerLock);

	CleanChainMaps();
	CleanPoseList(ERetargetSourceOrTarget::Source);
	CleanPoseList(ERetargetSourceOrTarget::Target);
}

void UIKRetargeterController::SetIKRig(const ERetargetSourceOrTarget SourceOrTarget, UIKRigDefinition* IKRig) const
{
	using namespace IKRetargeterControllerPrivate;

	FScopeLock Lock(&ControllerLock);

	// a script may not read an IK Rig in a folder the project's folder permissions hide, nor the preview mesh copied from it, which is judged by
	// its path before anything loads it
	if (!CheckAssetVisible(TEXT("SetIKRig"), IKRig) || (IKRig && !CheckAssetsVisible(TEXT("SetIKRig"), { IKRig->PreviewSkeletalMesh.ToSoftObjectPath() })))
	{
		return;
	}

	// the IK Rig the retargeter already has is not checked again
	if (IKRig != Asset->GetIKRig(SourceOrTarget) && !CheckAssetReference(TEXT("SetIKRig"), Asset, IKRig, GetIKRigPropertyFlags(SourceOrTarget)))
	{
		return;
	}

	// the IK Rig's preview mesh is copied unless the asset reference filter refuses it; then the retargeter keeps showing the preview mesh it
	// showed, stored as its own if it was its IK Rig's, so that it does not fall back to the refused mesh of the new IK Rig
	TSoftObjectPtr<USkeletalMesh>& PreviewMesh = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->SourcePreviewMesh : Asset->TargetPreviewMesh;
	USkeletalMesh* RigPreviewMesh = IKRig ? IKRig->GetPreviewMesh() : nullptr;
	USkeletalMesh* PreviewMeshToStore = RigPreviewMesh;
	bool bStorePreviewMesh = IKRig != nullptr;
	FString PreviewMeshWarning;
	if (RigPreviewMesh && RigPreviewMesh != PreviewMesh.Get())
	{
		const EAssetReferenceFilterProperties PreviewMeshFlags = GetPreviewMeshPropertyFlags(SourceOrTarget);
		FString Refusal;
		if (!UE::IKRigEditor::Private::PassesAssetReferenceFilter(Asset, RigPreviewMesh, PreviewMeshFlags, Refusal))
		{
			// off the game thread the filter cannot be asked, so the whole call is refused
			if (!IsInGameThread())
			{
				RefuseScriptCall(TEXT("SetIKRig"), Refusal);
				return;
			}

			USkeletalMesh* PreviousPreviewMesh = PreviewMesh.IsNull() ? GetPreviewMesh(SourceOrTarget) : nullptr;
			FString PreviousRefusal;
			if (!PreviewMesh.IsNull())
			{
				bStorePreviewMesh = false;
				PreviewMeshWarning = FString::Printf(TEXT("The IK Rig was set, but the retargeter keeps its preview mesh, %s, instead of the IK Rig's. %s"), *PreviewMesh.ToString(), *Refusal);
			}
			else if (PreviousPreviewMesh && PreviousPreviewMesh != RigPreviewMesh
				&& UE::IKRigEditor::Private::PassesAssetReferenceFilter(Asset, PreviousPreviewMesh, PreviewMeshFlags, PreviousRefusal))
			{
				PreviewMeshToStore = PreviousPreviewMesh;
				PreviewMeshWarning = FString::Printf(TEXT("The IK Rig was set, but the retargeter keeps the preview mesh it showed, %s, now stored as its own preview mesh, instead of the IK Rig's. %s"),
					*PreviousPreviewMesh->GetPathName(), *Refusal);
			}
			else
			{
				bStorePreviewMesh = false;
				PreviewMeshWarning = FString::Printf(TEXT("The IK Rig was set, but its preview mesh was not copied and the retargeter had no preview mesh of its own to keep, so no preview mesh is set on the retargeter (set one with SetPreviewMesh). %s"),
					*Refusal);
			}
		}
	}
	if (!PreviewMeshWarning.IsEmpty())
	{
		UE_LOGF(LogIKRigEditor, Warning, "SetIKRig: %ls", *PreviewMeshWarning);
	}

	FScopedTransaction Transaction(LOCTEXT("SetIKRig_Transaction", "Set IK Rig"));
	Asset->Modify();
	FScopedReinitializeIKRetargeter Reinitialize(this);

	if (SourceOrTarget == ERetargetSourceOrTarget::Source)
	{
		Asset->SourceIKRigAsset = IKRig;
	}
	else
	{
		Asset->TargetIKRigAsset = IKRig;
	}
	if (bStorePreviewMesh)
	{
		PreviewMesh = PreviewMeshToStore;
	}
	
	// re-ask to fix root height for this mesh
	if (IKRig)
	{
		SetAskedToFixRootHeightForMesh(GetPreviewMesh(SourceOrTarget), false);
	}

	// update ops with new source
	// NOTE: we do NOT auto-update the target IK rig as this may be overridden
	if (SourceOrTarget == ERetargetSourceOrTarget::Source)
	{
		const int32 NumOps = GetNumRetargetOps();
		for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
		{
			FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
			FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
			if (!ChainMapping)
			{
				continue;
			}

			const UIKRigDefinition* TargetIKRig = GetTargetIKRigForOp(Op->GetName());
			ChainMapping->ReinitializeWithIKRigs(Asset->SourceIKRigAsset, TargetIKRig);
		}
	}

	// update any editors attached to this asset
	IKRigReplaced.Broadcast(SourceOrTarget);
	PreviewMeshReplaced.Broadcast(SourceOrTarget);
}

const UIKRigDefinition* UIKRetargeterController::GetIKRig(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	return Asset->GetIKRig(SourceOrTarget);
}

TArray<UIKRigDefinition*> UIKRetargeterController::GetAllTargetIKRigs() const
{
	TArray<UIKRigDefinition*> AllTargetIKRigs;
	
	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		if (UIKRigDefinition* TargetIKRig = const_cast<UIKRigDefinition*>(Op->GetCustomTargetIKRig()))
		{
			AllTargetIKRigs.AddUnique(TargetIKRig);
		}
	}
	
	return MoveTemp(AllTargetIKRigs);
}

UIKRigDefinition* UIKRetargeterController::GetIKRigWriteable(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	return Asset->GetIKRigWriteable(SourceOrTarget);
}

void UIKRetargeterController::SetPreviewMesh(
	const ERetargetSourceOrTarget SourceOrTarget,
	USkeletalMesh* PreviewMesh) const
{
	FScopeLock Lock(&ControllerLock);

	if (!IKRetargeterControllerPrivate::CheckAssetVisible(TEXT("SetPreviewMesh"), PreviewMesh))
	{
		return;
	}

	// the preview mesh the retargeter already stores is not checked again
	const TSoftObjectPtr<USkeletalMesh>& StoredPreviewMesh = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->SourcePreviewMesh : Asset->TargetPreviewMesh;
	if (PreviewMesh != StoredPreviewMesh.Get()
		&& !IKRetargeterControllerPrivate::CheckAssetReference(TEXT("SetPreviewMesh"), Asset, PreviewMesh, IKRetargeterControllerPrivate::GetPreviewMeshPropertyFlags(SourceOrTarget)))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPreviewMesh_Transaction", "Set Preview Mesh"));
	Asset->Modify();
	FScopedReinitializeIKRetargeter Reinitialize(this);
	
	if (SourceOrTarget == ERetargetSourceOrTarget::Source)
	{
		Asset->SourcePreviewMesh = PreviewMesh;
	}
	else
	{
		Asset->TargetPreviewMesh = PreviewMesh;
	}
	
	// re-ask to fix root height for this mesh
	SetAskedToFixRootHeightForMesh(PreviewMesh, false);
	
	// update any editors attached to this asset
	PreviewMeshReplaced.Broadcast(SourceOrTarget);
}

USkeletalMesh* UIKRetargeterController::GetPreviewMesh(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	
	// return the preview mesh if one is provided
	const TSoftObjectPtr<USkeletalMesh> PreviewMesh = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->SourcePreviewMesh : Asset->TargetPreviewMesh;
	if (!PreviewMesh.IsNull())
	{
		return PreviewMesh.LoadSynchronous();
	}

	// fallback to preview mesh from IK Rig asset
	if (const UIKRigDefinition* IKRig = GetIKRig(SourceOrTarget))
	{
		return IKRig->GetPreviewMesh();
	}

	return nullptr;
}

FIKRetargeterValidationReport UIKRetargeterController::ValidateRetargeter(USkeletalMesh* InSourceMesh, USkeletalMesh* InTargetMesh) const
{
	// a script may not read what the check reads in a folder the project's folder permissions hide: the meshes (the retargeter's own preview
	// meshes are judged by path before they are loaded), the retargeter, its IK Rigs and their preview meshes, and the IK Rigs of its ops
	{
		TArray<FString> HiddenAssets;
		USkeletalMesh* SourceMeshToCheck = InSourceMesh;
		USkeletalMesh* TargetMeshToCheck = InTargetMesh;
		for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
		{
			USkeletalMesh*& MeshToCheck = SourceOrTarget == ERetargetSourceOrTarget::Source ? SourceMeshToCheck : TargetMeshToCheck;
			const TSoftObjectPtr<USkeletalMesh>& StoredPreviewMesh = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->SourcePreviewMesh : Asset->TargetPreviewMesh;
			if (MeshToCheck || StoredPreviewMesh.IsNull())
			{
				continue;
			}
			if (UE::IKRigEditor::Private::IsAssetVisible(StoredPreviewMesh.ToSoftObjectPath()))
			{
				MeshToCheck = GetPreviewMesh(SourceOrTarget);
			}
			else
			{
				HiddenAssets.AddUnique(StoredPreviewMesh.ToString());
			}
		}
		for (const FString& HiddenAsset : UE::IKRigEditor::Private::GetHiddenRetargetAssets(Asset, SourceMeshToCheck, TargetMeshToCheck))
		{
			HiddenAssets.AddUnique(HiddenAsset);
		}
		// each op's own IK Rig, and the one the current profile gives it, which the check below runs the op with (a profile can only be made
		// when every op is valid; the check below reports an invalid op)
		// a hidden retargeter is reported alone (see GetHiddenRetargetAssets), so its ops are not read
		const bool bRetargeterVisible = UE::IKRigEditor::Private::IsAssetVisible(Asset.Get());
		const bool bAllOpsValid = bRetargeterVisible && !Asset->GetRetargetOps().ContainsByPredicate([](const FInstancedStruct& InOp) { return !InOp.GetPtr<FIKRetargetOpBase>(); });
		FRetargetProfile CurrentProfile;
		if (bRetargeterVisible && bAllOpsValid)
		{
			CurrentProfile.FillProfileWithAssetSettings(Asset);
		}
		for (const FInstancedStruct& OpStruct : bRetargeterVisible ? Asset->GetRetargetOps() : TArray<FInstancedStruct>())
		{
			if (!OpStruct.GetPtr<FIKRetargetOpBase>())
			{
				continue;
			}
			FInstancedStruct ProfiledOpStruct = OpStruct;
			if (bAllOpsValid)
			{
				CurrentProfile.ApplyOpProfilesToOpStruct(ProfiledOpStruct, ECopyOpSettingsContext::PreInitialize);
			}
			const FInstancedStruct* OpsToCheck[] = { &OpStruct, &ProfiledOpStruct };
			for (const FInstancedStruct* OpToCheck : OpsToCheck)
			{
				const FIKRetargetOpBase* Op = OpToCheck->GetPtr<FIKRetargetOpBase>();
				const UIKRigDefinition* OpIKRig = Op ? Op->GetCustomTargetIKRig() : nullptr;
				if (OpIKRig && !UE::IKRigEditor::Private::IsAssetVisible(OpIKRig))
				{
					HiddenAssets.AddUnique(OpIKRig->GetPathName());
				}
			}
		}
		if (!HiddenAssets.IsEmpty())
		{
			FIKRetargeterValidationReport Refused;
			Refused.Errors.Add(UE::IKRigEditor::Private::GetHiddenAssetsReason(HiddenAssets));
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("ValidateRetargeter"), Refused.Errors[0]);
			return Refused;
		}
	}

	FIKRetargeterValidationReport Report;
	Report.SourceSkeletalMesh = InSourceMesh ? InSourceMesh : GetPreviewMesh(ERetargetSourceOrTarget::Source);
	Report.TargetSkeletalMesh = InTargetMesh ? InTargetMesh : GetPreviewMesh(ERetargetSourceOrTarget::Target);

	// when nothing can be set up, every enabled op is one that will not run
	const auto ListEnabledOpsAsNotRunning = [&Report](const TArray<FInstancedStruct>& InOps)
	{
		for (const FInstancedStruct& OpStruct : InOps)
		{
			const FIKRetargetOpBase* Op = OpStruct.GetPtr<FIKRetargetOpBase>();
			if (Op && Op->IsEnabled())
			{
				Report.OpsThatCannotRun.Add(Op->GetName());
			}
		}
	};

	// an op whose type no longer exists is an empty entry in the stack, which the processor ensures on and skips; report it instead
	// (the profile below also reads every op, and GetAllTargetIKRigs() does not skip empty entries)
	const TArray<FInstancedStruct>& OpStructs = Asset->GetRetargetOps();
	for (int32 OpIndex = 0; OpIndex < OpStructs.Num(); ++OpIndex)
	{
		if (!OpStructs[OpIndex].GetPtr<FIKRetargetOpBase>())
		{
			Report.Errors.Add(FString::Printf(TEXT("IK Retargeter, '%s' has an op of a type that no longer exists at index %d. Reload the asset to remove it."), *Asset->GetName(), OpIndex));
		}
	}
	if (!Report.Errors.IsEmpty())
	{
		// the profile cannot be built with an empty entry in the stack, so this uses the asset's own enabled flags
		ListEnabledOpsAsNotRunning(OpStructs);
		return Report;
	}

	// the settings the processor will give its ops: the asset's, with the asset's current profile (if it has one) applied over them
	FRetargetProfile Profile;
	Profile.FillProfileWithAssetSettings(Asset);

	// copies of the ops with those settings applied, as the processor makes them, and the IK Rigs they run (only ops such as Run IK Rig
	// set up an IK Rig processor; the retargeter's own source and target IK Rigs are only read for their chains, which reads no solvers)
	TArray<FInstancedStruct> ProfiledOps;
	TArray<const UIKRigDefinition*> IKRigs;
	for (const FInstancedStruct& OpStruct : OpStructs)
	{
		FInstancedStruct& ProfiledOpStruct = ProfiledOps.Add_GetRef(OpStruct);
		Profile.ApplyOpProfilesToOpStruct(ProfiledOpStruct, ECopyOpSettingsContext::PreInitialize);
		// other ops (FK Chains, for example) name an IK Rig only for its chains; only Run IK Rig sets one up to solve
		const FIKRetargetOpBase* ProfiledOp = ProfiledOpStruct.GetPtr<FIKRetargetOpBase>();
		const bool bRunsAnIKRig = ProfiledOpStruct.GetScriptStruct()->IsChildOf(FIKRetargetRunIKRigOp::StaticStruct());
		if (ProfiledOp && bRunsAnIKRig && ProfiledOp->GetCustomTargetIKRig())
		{
			IKRigs.AddUnique(ProfiledOp->GetCustomTargetIKRig());
		}
	}

	// an op that runs an IK Rig sets up an IK Rig processor, which reads every solver of the IK Rig before it gets to skipping a solver whose
	// type no longer exists (an empty entry), and would assert, so report those instead, as ValidateIKRig does
	for (const UIKRigDefinition* IKRig : IKRigs)
	{
		const TArray<FInstancedStruct>* Solvers = IKRig ? &IKRig->GetSolverStructs() : nullptr;
		for (int32 SolverIndex = 0; Solvers && SolverIndex < Solvers->Num(); ++SolverIndex)
		{
			if (!(*Solvers)[SolverIndex].GetPtr<FIKRigSolverBase>())
			{
				Report.Errors.Add(FString::Printf(TEXT("IK Rig, '%s' used by this retargeter has a solver of a type that no longer exists at index %d. Remove it from the IK Rig with RemoveSolver()."), *IKRig->GetName(), SolverIndex));
			}
		}
	}
	if (!Report.Errors.IsEmpty())
	{
		ListEnabledOpsAsNotRunning(ProfiledOps);
		return Report;
	}

	// set up a processor the way the editor, the animation nodes and the batch do. It keeps what it logs, and its log has no target here,
	// so nothing is shown. It also points the asset's ops at its own copies, which the guard puts back when it goes.
	FRetargetInitParameters Params;
	Params.SourceSkeletalMesh = Report.SourceSkeletalMesh.Get();
	Params.TargetSkeletalMesh = Report.TargetSkeletalMesh.Get();
	Params.RetargeterAsset = Asset;
	Params.CustomProfile = &Profile;
	const UE::IKRigEditor::Private::FScopedEditorInstancePointers KeepEditorInstances(*Asset);
	FIKRetargetProcessor Processor;
	Processor.Initialize(Params);
	for (const FText& Error : Processor.Log.GetErrors())
	{
		Report.Errors.Add(Error.ToString());
	}
	for (const FText& Warning : Processor.Log.GetWarnings())
	{
		Report.Warnings.Add(Warning.ToString());
	}

	if (!Processor.IsInitialized())
	{
		ListEnabledOpsAsNotRunning(ProfiledOps);
		return Report;
	}

	// the processor sets itself up even when no op can run, so ask the ops (as the batch does before it duplicates anything).
	// A child op only runs inside its parent, so an op runs only if it and every op above it are enabled and set up.
	const auto FindProcessorOp = [&Processor](const FName InOpName) -> const FIKRetargetOpBase*
	{
		for (const FInstancedStruct& OpStruct : Processor.GetRetargetOps())
		{
			const FIKRetargetOpBase* Op = OpStruct.GetPtr<FIKRetargetOpBase>();
			if (Op && Op->GetName() == InOpName)
			{
				return Op;
			}
		}
		return nullptr;
	};
	const auto WillRun = [&FindProcessorOp](const FIKRetargetOpBase& InOp)
	{
		TSet<FName> Visited;
		for (const FIKRetargetOpBase* Op = &InOp; Op; Op = Op->GetParentOpName() == NAME_None ? nullptr : FindProcessorOp(Op->GetParentOpName()))
		{
			if (!Op->IsEnabled() || !Op->IsInitialized() || Visited.Contains(Op->GetName()))
			{
				return false;
			}
			Visited.Add(Op->GetName());
		}
		return true;
	};

	bool bAnyOpEnabled = false;
	bool bAnyOpReady = false;
	for (const FInstancedStruct& OpStruct : Processor.GetRetargetOps())
	{
		const FIKRetargetOpBase* Op = OpStruct.GetPtr<FIKRetargetOpBase>();
		if (!Op || !Op->IsEnabled())
		{
			continue;
		}

		bAnyOpEnabled = true;
		if (WillRun(*Op))
		{
			bAnyOpReady = true;
		}
		else
		{
			Report.OpsThatCannotRun.Add(Op->GetName());
		}
	}

	if (!bAnyOpEnabled)
	{
		Report.Errors.Add(FString::Printf(TEXT("IK Retargeter, '%s' has no enabled ops, so it does nothing."), *Asset->GetName()));
	}
	else if (!bAnyOpReady)
	{
		Report.Errors.Add(FString::Printf(TEXT("None of the enabled ops of IK Retargeter, '%s' can run with these meshes (ops that retarget chains need source and target IK Rigs that match them)."), *Asset->GetName()));
	}

	// an op that cannot run can log an error of its own while other ops still retarget, so readiness only asks for one op that can run
	Report.bIsReady = bAnyOpReady;
	return Report;
}

int32 UIKRetargeterController::AddRetargetOp(const FString InIKRetargetOpType) const
{
	UScriptStruct* OpType = FindObject<UScriptStruct>(nullptr, *InIKRetargetOpType);
	if (!OpType)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Specified retarget op type was not found, %ls.", *InIKRetargetOpType);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: Specified retarget op type was not found, %s."), *InIKRetargetOpType));
		return INDEX_NONE;
	}

	return AddRetargetOp(OpType);
}

bool UIKRetargeterController::RemoveRetargetOp(const int32 InOpIndex) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex);
	if (!Op)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RemoveRetargetOp"), IKRetargeterControllerPrivate::OpIndexOutOfRange(InOpIndex, Asset->RetargetOps.Num()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveRetargetOp_Label", "Remove Retarget Op"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	// get full list of ops to remove (including children, if any)
	const TArray<int32> ChildrenOpIndices = GetChildOpIndices(InOpIndex);
	TArray<int32> IndicesToRemove = {InOpIndex};
	IndicesToRemove.Append(ChildrenOpIndices);
	TSet<FName> NamesToRemove;
	for (int32 OpIndex : IndicesToRemove)
	{
		const FName OpNameToRemove = GetRetargetOpByIndex(OpIndex)->GetName();
		NamesToRemove.Add(OpNameToRemove);
	}

	// remove any overrides associated with this op
	TMap<FName, FRetargetOverrideSet>& OverrideSets = Asset->GetOverrideSetsWriteable();
	for (TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : OverrideSets)
	{
		FRetargetOverrideSet& OverrideSet = OverrideSetPair.Value;
		OverrideSet.OpOverrides.RemoveAll([&NamesToRemove](const FRetargetOpOverrides& Element)
		{
			return NamesToRemove.Contains(Element.OpName);
		});
	}

	// remove the op itself
	Algo::Sort(IndicesToRemove); 
	Algo::Reverse(IndicesToRemove); // high to low (children are always before parent)
	for (const int32 OpToRemove : IndicesToRemove)
	{
		Asset->RetargetOps.RemoveAt(OpToRemove);
	}

	OverrideSetsModified.Broadcast();
	return true;
}

bool UIKRetargeterController::RemoveAllOps() const
{
	if (Asset->RetargetOps.IsEmpty())
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveAllRetargetOps_Label", "Remove All Retarget Ops"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();
	Asset->RetargetOps.Empty();
	return true;
}

FName UIKRetargeterController::SetOpName(const FName InName, const int32 InOpIndex) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex);
	if (!Op)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetOpName"), IKRetargeterControllerPrivate::OpIndexOutOfRange(InOpIndex, Asset->RetargetOps.Num()));
		return NAME_None;
	}

	FScopedTransaction Transaction(LOCTEXT("SetOpName_Label", "Rename Retarget Op"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	const FName OldOpName = GetOpName(InOpIndex);
	FName UniqueName = GetUniqueOpName(InName, InOpIndex);
	Op->SetName(UniqueName);
	
	// update any children pointing at the old name
	if (OldOpName != NAME_None)
	{
		for (FInstancedStruct& OpStruct : Asset->RetargetOps)
		{
			FIKRetargetOpBase& OtherOp = OpStruct.GetMutable<FIKRetargetOpBase>();
			if (OtherOp.GetParentOpName() == OldOpName)
			{
				OtherOp.SetParentOpName(UniqueName);
			}
		}
	}

	// update any profiles pointing at the old name
	for (TTuple<FName, FRetargetProfile>& ProfilePair : Asset->Profiles)
	{
		if (FRetargetOpProfile* OpProfile = ProfilePair.Value.GetOpProfileByName(OldOpName))
		{
			OpProfile->OpToApplySettingsTo = UniqueName;
		}
	}

	// update any override sets pointing to the old name
	for (TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : Asset->OverrideSets)
	{
		if (FRetargetOpOverrides* OpOverride = OverrideSetPair.Value.FindOpOverrideByOpName(OldOpName))
		{
			OpOverride->OpName = UniqueName;
		}
	}
	
	return UniqueName;
}

FName UIKRetargeterController::GetOpName(const int32 InOpIndex) const
{
	const FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex);
	if (!Op)
	{
		// the editor polls this for its op stack rows, so a row that outlives its op for a frame does not log
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOpName"), IKRetargeterControllerPrivate::OpIndexOutOfRange(InOpIndex, Asset->RetargetOps.Num()), false);
		return NAME_None;
	}

	return Op->GetName();
}

bool UIKRetargeterController::SetParentOpByName(
	const FName InChildOpName,
	const FName InParentOpName) const
{
	using namespace IKRetargeterControllerPrivate;

	FIKRetargetOpBase* ChildOp = GetRetargetOpByName(InChildOpName);
	if (!ChildOp)
	{
		RefuseScriptCall(TEXT("SetParentOpByName"), UnknownOp(InChildOpName));
		return false; // child not found
	}

	FIKRetargetOpBase* ParentOp = GetRetargetOpByName(InParentOpName);
	if (!ParentOp)
	{
		RefuseScriptCall(TEXT("SetParentOpByName"), UnknownOp(InParentOpName));
		return false; // parent not found
	}

	const UScriptStruct* ParentOpType = ChildOp->GetParentOpType();
	if (ParentOpType != ParentOp->GetType())
	{
		RefuseScriptCall(TEXT("SetParentOpByName"), ParentOpType
			? FString::Printf(TEXT("%s cannot be a child of %s: it needs a parent op of type %s."), *InChildOpName.ToString(), *InParentOpName.ToString(), *ParentOpType->GetName())
			: FString::Printf(TEXT("%s cannot be a child of %s: it is not an op that runs under a parent op."), *InChildOpName.ToString(), *InParentOpName.ToString()));
		return false; // wrong type of parent
	}

	FScopedTransaction Transaction(LOCTEXT("SetOpParent_Label", "Set Op Parent"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();
	
	ChildOp->SetParentOpName(InParentOpName);
	
	Asset->CleanOpStack();
	
	return true;
}

FName UIKRetargeterController::GetParentOpByName(const FName InOpName) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		// the editor's op details read this for the op they show, so a panel that outlives its op for a frame does not log
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetParentOpByName"), IKRetargeterControllerPrivate::UnknownOp(InOpName), false);
		return NAME_None; // child not found
	}

	return Op->GetParentOpName();
}

int32 UIKRetargeterController::GetIndexOfOpByName(const FName InOpName) const
{
	return Asset->RetargetOps.IndexOfByPredicate([&](const FInstancedStruct& InOpStruct)
	{
		// an entry whose op type is no longer available holds no op
		const FIKRetargetOpBase* Op = InOpStruct.GetPtr<FIKRetargetOpBase>();
		return Op && Op->GetName().IsEqual(InOpName, ENameCase::IgnoreCase);
	});
}

void UIKRetargeterController::AddDefaultOps() const
{
	FScopedTransaction Transaction(LOCTEXT("AddDefaultOps_Label", "Add Default Ops"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	// add set of default ops for basic retargeting
	AddRetargetOp(FIKRetargetPelvisMotionOp::StaticStruct());
	AddRetargetOp(FIKRetargetFKChainsOp::StaticStruct());
	const int32 RunIKIndex = AddRetargetOp(FIKRetargetRunIKRigOp::StaticStruct());
	const FName RunIKOpName = GetOpName(RunIKIndex);
	AddRetargetOp(FIKRetargetRootMotionOp::StaticStruct());
	// the stack holds one Remap Curves op at most (AddRetargetOp refuses a second), so a stack that has one keeps it
	const bool bHasCurveRemapOp = Asset->RetargetOps.ContainsByPredicate([](const FInstancedStruct& InOpStruct)
	{
		return InOpStruct.GetScriptStruct() == FIKRetargetCurveRemapOp::StaticStruct();
	});
	if (!bHasCurveRemapOp)
	{
		AddRetargetOp(FIKRetargetCurveRemapOp::StaticStruct());
	}
}

void UIKRetargeterController::RunOpInitialSetup(const int32 InOpIndex) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex);
	if (!Op)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RunOpInitialSetup"), IKRetargeterControllerPrivate::OpIndexOutOfRange(InOpIndex, Asset->RetargetOps.Num()));
		return;
	}
	
	FScopedTransaction Transaction(LOCTEXT("RunOpInitialSetup_Label", "Run Op Initial Setup"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	FIKRetargetOpBase* ParentOp = GetRetargetOpByIndex(GetParentOpIndex(InOpIndex));
	Op->OnAddedToStack(GetAsset(), ParentOp);
}

void UIKRetargeterController::AssignIKRigToAllOps(const ERetargetSourceOrTarget InSourceOrTarget, const UIKRigDefinition* InIKRig) const
{
	if (!IKRetargeterControllerPrivate::CheckAssetVisible(TEXT("AssignIKRigToAllOps"), InIKRig))
	{
		return;
	}

	// each op decides what assigning the IK Rig changes, so the assignment is first made on a copy of the op stack, and only the references it
	// changes in an op are checked: an op that already has the IK Rig is not checked again
	if (InIKRig && GEditor && GEditor->OnMakeAssetReferenceFilter().IsBound())
	{
		TArray<FInstancedStruct> AssignedOps = Asset->RetargetOps;
		for (int32 OpIndex = AssignedOps.Num() - 1; OpIndex >= 0; --OpIndex)
		{
			FIKRetargetOpBase* Op = AssignedOps[OpIndex].GetMutablePtr<FIKRetargetOpBase>();
			if (!Op)
			{
				continue;
			}
			const FName ParentOpName = Op->GetParentOpName();
			const FInstancedStruct* ParentOpStruct = ParentOpName.IsNone() ? nullptr : AssignedOps.FindByPredicate([ParentOpName](const FInstancedStruct& InOpStruct)
			{
				const FIKRetargetOpBase* CandidateOp = InOpStruct.GetPtr<FIKRetargetOpBase>();
				return CandidateOp && CandidateOp->GetName() == ParentOpName;
			});
			Op->OnAssignIKRig(InSourceOrTarget, InIKRig, ParentOpStruct ? ParentOpStruct->GetPtr<FIKRetargetOpBase>() : nullptr);
		}

		for (int32 OpIndex = 0; OpIndex < AssignedOps.Num(); ++OpIndex)
		{
			const UScriptStruct* OpType = Asset->RetargetOps[OpIndex].GetScriptStruct();
			const void* CurrentOp = Asset->RetargetOps[OpIndex].GetMemory();
			const void* AssignedOp = AssignedOps[OpIndex].GetMemory();
			if (!OpType || !CurrentOp || !AssignedOp)
			{
				continue;
			}
			for (TFieldIterator<FProperty> PropertyIt(OpType); PropertyIt; ++PropertyIt)
			{
				const FProperty* Property = *PropertyIt;
				const bool bPasses = UE::IKRig::ForEachChangedObjectReference(*Property, Property->ContainerPtrToValuePtr<void>(AssignedOp), Property->ContainerPtrToValuePtr<void>(CurrentOp),
					[this](const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain)
					{
						return IKRetargeterControllerPrivate::CheckAssetReference(TEXT("AssignIKRigToAllOps"), Asset, InReferencedAsset,
							UE::IKRigEditor::Private::GetAssetReferenceFilterProperties(InPropertyChain));
					});
				if (!bPasses)
				{
					return;
				}
			}
		}
	}

	FScopedTransaction Transaction(LOCTEXT("RunOpInitialSetup_Label", "Run Op Initial Setup"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	// assign ik rig in reverse order so parent ops consume it before children
	for (int32 OpIndex = Asset->RetargetOps.Num() - 1; OpIndex >= 0; --OpIndex)
	{
		FInstancedStruct& OpStruct = Asset->RetargetOps[OpIndex];
		FIKRetargetOpBase& Op = OpStruct.GetMutable<FIKRetargetOpBase>();
		FIKRetargetOpBase* ParentOp = GetRetargetOpByName(GetParentOpByName(Op.GetName()));
		Op.OnAssignIKRig(InSourceOrTarget, InIKRig, ParentOp);
	}
}

FIKRetargetOpBase* UIKRetargeterController::GetRetargetOpByIndex(const int32 InOpIndex) const
{
	if (Asset->RetargetOps.IsValidIndex(InOpIndex))
	{
		return Asset->RetargetOps[InOpIndex].GetMutablePtr<FIKRetargetOpBase>();
	}
	
	return nullptr;
}

FIKRetargetOpBase* UIKRetargeterController::GetRetargetOpByName(const FName InOpName) const
{
	return GetRetargetOpByIndex(GetIndexOfOpByName(InOpName));
}

TArray<int32> UIKRetargeterController::GetChildOpIndices(const int32 InOpIndex) const
{
	if (!Asset->RetargetOps.IsValidIndex(InOpIndex))
	{
		return TArray<int32>{};
	}

	const FName InOpName = GetOpName(InOpIndex);

	TArray<int32> ChildrenOpIndices;
	for (int32 OtherOpIndex = 0; OtherOpIndex < Asset->RetargetOps.Num(); OtherOpIndex++)
	{
		const FIKRetargetOpBase* OtherOp = Asset->RetargetOps[OtherOpIndex].GetPtr<FIKRetargetOpBase>();
		if (OtherOp->GetParentOpName() == InOpName)
		{
			ChildrenOpIndices.Add(OtherOpIndex);
		}
	}
	
	return MoveTemp(ChildrenOpIndices);
}

bool UIKRetargeterController::GetCanOpHaveChildren(const int32 InOpIndex) const
{
	if (FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex))
	{
		return Op->CanHaveChildOps();
	}
	return false;
}

int32 UIKRetargeterController::GetParentOpIndex(const int32 InOpIndex) const
{
	if (FIKRetargetOpBase* Op = GetRetargetOpByIndex(InOpIndex))
	{
		return GetIndexOfOpByName(Op->GetParentOpName());
	}
	
	return INDEX_NONE;	
}

FName UIKRetargeterController::GetUniqueOpName(const FName InNameToMakeUnique, int32 InOpIndexToIgnore) const
{
	// handle the "None" case by providing a default base name
	const FName BaseName = InNameToMakeUnique.IsNone() ? FName(TEXT("NewOp")) : InNameToMakeUnique;

	// check if any other op using name
	auto OpNameInUse = [this, InOpIndexToIgnore](const FName InOpNameToCheck)
	{
		for (int32 OpIndex=0; OpIndex<Asset->RetargetOps.Num(); ++OpIndex)
		{
			if (OpIndex == InOpIndexToIgnore)
			{
				continue;
			}
   
			const FIKRetargetOpBase* Op = Asset->RetargetOps[OpIndex].GetPtr<FIKRetargetOpBase>();
			if (Op && Op->GetName() == InOpNameToCheck)
			{
				return true;
			}
		}
		return false;
	};

	// check if the (potentially corrected) base name is available
	if (!OpNameInUse(BaseName))
	{
		return BaseName;
	}
    
	// increment the internal FName number suffix until we hit a unique one
	int32 Number = BaseName.GetNumber() + 1;
	while(OpNameInUse(FName(BaseName, Number)))
	{
		Number++;
	}

	return FName(BaseName, Number);
}

int32 UIKRetargeterController::GetIndexOfRetargetOp(FIKRetargetOpBase* RetargetOp) const
{
	if (!RetargetOp)
	{
		return INDEX_NONE;
	}
	
	for (int32 OpIndex=0; OpIndex<Asset->RetargetOps.Num(); ++OpIndex)
	{
		const FIKRetargetOpBase* Op = Asset->RetargetOps[OpIndex].GetPtr<FIKRetargetOpBase>();
		if (Op == RetargetOp)
		{
			return OpIndex;
		}
	}
	
	return INDEX_NONE;
}

void UIKRetargeterController::OnOpPropertyChanged(const FName& InOpName, const FPropertyChangedEvent& InPropertyChangedEvent) const
{
	const int32 OpIndex = GetIndexOfOpByName(InOpName);
	if (!ensure(OpIndex != INDEX_NONE))
	{
		return; // should not get callback for unknown op
	}

	// notify op of property edit
	FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
	Op->OnReinitPropertyEdited(&InPropertyChangedEvent);

	// notify children of parent property edit
	TArray<int32> ChildOps = GetChildOpIndices(OpIndex);
	for (int32 ChildOpIndex : ChildOps)
	{
		if (FIKRetargetOpBase* ChildOp = GetRetargetOpByIndex(ChildOpIndex))
		{
			ChildOp->OnParentReinitPropertyEdited(*Op, &InPropertyChangedEvent);
		}
	}

	// reinitialize
	RetargeterNeedsInitialized.Broadcast();
}

uint8* UIKRetargeterController::GetChainSettingsMemory(const FName& InOpName, const FName InChainName) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		return nullptr;
	}

	return Op->GetChainSettingsMemory(InChainName);
}

FInstancedStruct* UIKRetargeterController::GetRetargetOpStructAtIndex(int32 Index) const
{
	if (Asset->RetargetOps.IsValidIndex(Index))
	{
		return &Asset->RetargetOps[Index];
	}
	
	return nullptr;
}

int32 UIKRetargeterController::GetNumRetargetOps() const
{
	return Asset->RetargetOps.Num();
}

bool UIKRetargeterController::MoveRetargetOpInStack(int32 OpToMoveIndex, int32 TargetIndex) const
{
	const int32 NumOps = Asset->RetargetOps.Num();
	if (!Asset->RetargetOps.IsValidIndex(OpToMoveIndex))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("MoveRetargetOpInStack"),
			FString::Printf(TEXT("Source index %d is out of range. The stack has %d ops."), OpToMoveIndex, NumOps));
		return false;
	}

	if (!Asset->RetargetOps.IsValidIndex(TargetIndex))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("MoveRetargetOpInStack"),
			FString::Printf(TEXT("Target index %d is out of range. The stack has %d ops."), TargetIndex, NumOps));
		return false;
	}

	if (OpToMoveIndex == TargetIndex)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Retarget Op not moved. Source and target index cannot be the same.");
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ReorderRetargetOps_Label", "Reorder Retarget Ops"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	// extract the element to move
	FInstancedStruct MovedOp = MoveTemp(Asset->RetargetOps[OpToMoveIndex]);
	// Remove the element without shrinking the array
	Asset->RetargetOps.RemoveAt(OpToMoveIndex, 1, EAllowShrinking::No);
	// Insert at the corrected TargetIndex
	Asset->RetargetOps.Insert(MoveTemp(MovedOp), TargetIndex);

	// enforce ordering constraints
	Asset->CleanOpStack();
	
	return true;
}

bool UIKRetargeterController::SetRetargetOpEnabled(int32 RetargetOpIndex, bool bIsEnabled) const
{
	if (!Asset->RetargetOps.IsValidIndex(RetargetOpIndex))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetRetargetOpEnabled"), IKRetargeterControllerPrivate::OpIndexOutOfRange(RetargetOpIndex, Asset->RetargetOps.Num()));
		return false;
	}
	
	FScopedTransaction Transaction(LOCTEXT("SetRetargetOpEnabled_Label", "Enable/Disable Op"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();
	GetRetargetOpByIndex(RetargetOpIndex)->SetEnabled(bIsEnabled);
	return true;
}

bool UIKRetargeterController::GetRetargetOpEnabled(int32 RetargetOpIndex) const
{
	if (!Asset->RetargetOps.IsValidIndex(RetargetOpIndex))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetRetargetOpEnabled"), IKRetargeterControllerPrivate::OpIndexOutOfRange(RetargetOpIndex, Asset->RetargetOps.Num()));
		return false;
	}

	return GetRetargetOpByIndex(RetargetOpIndex)->IsEnabled();
}

UIKRetargetOpControllerBase* UIKRetargeterController::GetOpController(int32 OpIndex)
{
	if (FIKRetargetOpBase* OpAtIndex = GetRetargetOpByIndex(OpIndex))
	{
		UIKRetargetOpControllerBase* OpController = OpAtIndex->GetSettings()->GetController(this);
		if (OpController)
		{
			// lets the op controller's setters mark this retargeter as modified
			OpController->OwningRetargeter = Asset;
		}
		return OpController;
	}

	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOpController"), IKRetargeterControllerPrivate::OpIndexOutOfRange(OpIndex, Asset->RetargetOps.Num()));
	return nullptr;
}

TArray<FIKRetargetOpTypeInfo> UIKRetargeterController::GetRetargetOpTypes() const
{
	// the types the editor's add op menu offers (see SRetargetOpList::CacheOpTypeMetaData)
	TArray<FIKRetargetOpTypeInfo> OpTypes;
	const UScriptStruct* BaseStruct = FIKRetargetOpBase::StaticStruct();
	static const FName DeprecatedStruct = TEXT("Deprecated");
	for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
	{
		UScriptStruct* ScriptStruct = *StructIt;
		if (ScriptStruct == BaseStruct || !ScriptStruct->IsChildOf(BaseStruct) || ScriptStruct->HasMetaData(DeprecatedStruct))
		{
			continue;
		}

		// make a temporary op to ask it about its type
		const FInstancedStruct TempOpStruct(ScriptStruct);
		const FIKRetargetOpBase* TempOp = TempOpStruct.GetPtr<FIKRetargetOpBase>();
		if (!TempOp || TempOp->IsAbstract())
		{
			continue;
		}

		FIKRetargetOpTypeInfo& OpType = OpTypes.AddDefaulted_GetRef();
		OpType.OpType = ScriptStruct->GetPathName();
		OpType.DefaultName = TempOp->GetDefaultName();
		const UScriptStruct* ParentOpType = TempOp->GetParentOpType();
		OpType.ParentOpType = ParentOpType ? ParentOpType->GetPathName() : FString();
		OpType.bIsSingleton = TempOp->IsSingleton();
		OpType.bCanHaveChildOps = TempOp->CanHaveChildOps();
	}

	OpTypes.Sort([](const FIKRetargetOpTypeInfo& A, const FIKRetargetOpTypeInfo& B)
	{
		return A.OpType < B.OpType;
	});
	return OpTypes;
}

FString UIKRetargeterController::GetOpTypeByName(const FName InOpName) const
{
	const FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op || !Op->GetType())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOpTypeByName"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
		return FString();
	}

	return Op->GetType()->GetPathName();
}

TArray<FName> UIKRetargeterController::GetChildOpsByName(const FName InOpName) const
{
	if (!GetRetargetOpByName(InOpName))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetChildOpsByName"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
		return TArray<FName>();
	}

	TArray<FName> ChildOpNames;
	for (const FInstancedStruct& OpStruct : Asset->RetargetOps)
	{
		const FIKRetargetOpBase* Op = OpStruct.GetPtr<FIKRetargetOpBase>();
		if (Op && Op->GetParentOpName() == InOpName)
		{
			ChildOpNames.Add(Op->GetName());
		}
	}
	return ChildOpNames;
}

void UIKRetargeterController::ResetChainSettingsInAllOps(const FName InTargetChainName) const
{
	FScopedTransaction Transaction(LOCTEXT("ResetChainSettings_Label", "Reset Settings for Chain"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();
	for (int32 OpIndex=0; OpIndex<Asset->RetargetOps.Num(); ++OpIndex)
	{
		FIKRetargetOpBase& Op = Asset->RetargetOps[OpIndex].GetMutable<FIKRetargetOpBase>();
		Op.ResetChainSettingsToDefault(InTargetChainName);
	}
}

const FRetargetChainMapping& UIKRetargeterController::GetChainMapping() const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return Asset->GetChainMapping();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void UIKRetargeterController::CleanChainMaps(const FName InOpName) const
{
	const UIKRigDefinition* SourceIKRig = GetIKRig(ERetargetSourceOrTarget::Source);
	
	auto CleanChainMapInOp = [SourceIKRig](FIKRetargetOpBase* InOp)
	{
		if (!ensure(InOp))
		{
			return;
		}

		FRetargetChainMapping* ChainMapping = InOp->GetChainMapping();
		if (!ChainMapping)
		{
			return; // not all ops maintain their own chain mapping
		}

		// clean the mapping
		ChainMapping->ReinitializeWithIKRigs(SourceIKRig, InOp->GetCustomTargetIKRig());

		// force the op to regenerate chain settings if needed
		InOp->OnReinitPropertyEdited(nullptr);
	};

	// single op
	if (InOpName != NAME_None)
	{
		CleanChainMapInOp(GetRetargetOpByName(InOpName));
		return;
	}

	// all ops
	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		CleanChainMapInOp(GetRetargetOpByIndex(OpIndex));
	}
}

bool UIKRetargeterController::AreChainSettingsAtDefault(const FName InTargetChainName, const FName InOpName) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		return false;
	}

	return Op->AreChainSettingsAtDefault(InTargetChainName);
}

void UIKRetargeterController::ResetChainSettingsToDefault(const FName InTargetChainName, const FName InOpName) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("ResetChainSettingsToDefault"), IKRetargeterControllerPrivate::UnknownOp(InOpName));
		return;
	}

	FScopeLock Lock(&ControllerLock);
	FScopedTransaction Transaction(LOCTEXT("ResetChainSettings", "Reset Chain Settings"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();
	
	Op->ResetChainSettingsToDefault(InTargetChainName);
}

const UIKRigDefinition* UIKRetargeterController::GetTargetIKRigForOp(const FName InOpName) const
{
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		// the editor's chain map list reads this for its op, so a list that outlives its op for a frame does not log
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetTargetIKRigForOp"), IKRetargeterControllerPrivate::UnknownOp(InOpName), false);
		return nullptr;
	}

	if (const UIKRigDefinition* TargetIKRig = Op->GetCustomTargetIKRig())
	{
		return TargetIKRig;
	}

	if (FIKRetargetOpBase* ParentOp = GetRetargetOpByName(Op->GetParentOpName()))
	{
		return ParentOp->GetCustomTargetIKRig();
	}

	return nullptr;
}

int32 UIKRetargeterController::AddRetargetOp(const UScriptStruct* InRetargetOpType, const FName InParentOpName) const
{
	if (!InRetargetOpType)
	{
		UE_LOGF(LogIKRigEditor, Warning, "Could not add retarget operation. No type specified.");
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddRetargetOp: No op type was given."));
		return INDEX_NONE;
	}

	if (!InRetargetOpType->IsChildOf(FIKRetargetOpBase::StaticStruct()))
	{
		UE_LOGF(LogIKRigEditor, Warning, "Could not add retarget operations. Invalid op-type specified. Must be child of FIKRetargetOpBase.");
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: Invalid op type, %s. It must be a child of FIKRetargetOpBase."), *InRetargetOpType->GetName()));
		return INDEX_NONE;
	}
	
	FInstancedStruct NewOpStruct = FInstancedStruct(InRetargetOpType);

	// the base struct and ops marked abstract have no settings to run (GetSettings() asserts), so they can never live in the stack
	if (InRetargetOpType == FIKRetargetOpBase::StaticStruct() || NewOpStruct.GetPtr<FIKRetargetOpBase>()->IsAbstract())
	{
		UE_LOGF(LogIKRigEditor, Warning, "Could not add retarget operation. %ls is abstract and cannot be added to the stack.", *InRetargetOpType->GetName());
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: %s is abstract and cannot be added to the stack."), *InRetargetOpType->GetName()));
		return INDEX_NONE;
	}

	// an op that runs under a parent op (ie Run IK Rig) cannot live in the stack without one: it never gets its chain settings and its Initialize() reads the parent
	if (const UScriptStruct* ParentOpType = NewOpStruct.GetPtr<FIKRetargetOpBase>()->GetParentOpType())
	{
		if (InParentOpName != NAME_None)
		{
			const FIKRetargetOpBase* ParentOp = GetRetargetOpByName(InParentOpName);
			if (!ParentOp || ParentOp->GetType() != ParentOpType)
			{
				UE_LOGF(LogIKRigEditor, Warning, "Could not add retarget operation. %ls needs a parent op of type %ls, and %ls is not one.", *InRetargetOpType->GetName(), *ParentOpType->GetName(), *InParentOpName.ToString());
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: %s needs a parent op of type %s, and %s is not one."), *InRetargetOpType->GetName(), *ParentOpType->GetName(), *InParentOpName.ToString()));
				return INDEX_NONE;
			}
		}
		else
		{
			// with no parent named, CleanOpStack() parents the op to the first op of the parent type, so there has to be one
			const bool bStackHasParentType = Asset->RetargetOps.ContainsByPredicate([ParentOpType](const FInstancedStruct& Op)
			{
				return Op.GetScriptStruct() == ParentOpType;
			});
			if (!bStackHasParentType)
			{
				UE_LOGF(LogIKRigEditor, Warning, "Could not add retarget operation. %ls needs a parent op of type %ls, and the stack has none.", *InRetargetOpType->GetName(), *ParentOpType->GetName());
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: %s needs a parent op of type %s, and the stack has none. Add one first."), *InRetargetOpType->GetName(), *ParentOpType->GetName()));
				return INDEX_NONE;
			}
		}
	}

	// check if the op is a singleton and the stack already contains an op of that type
	if (NewOpStruct.GetPtr<FIKRetargetOpBase>()->IsSingleton())
	{
		for (int32 OpIndex=0; OpIndex<Asset->RetargetOps.Num(); ++OpIndex)
		{
			const FInstancedStruct& Op = Asset->RetargetOps[OpIndex];
			if (Op.GetScriptStruct() == InRetargetOpType)
			{
				UE_LOGF(LogIKRigEditor, Warning, "Op not added. It is a singleton and the stack already contains an op of that type, %ls.", *InRetargetOpType->GetName());
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AddRetargetOp: %s is a singleton and the stack already has one (at index %d). A stack holds only one op of this type."),
					*InRetargetOpType->GetName(), OpIndex));
				return INDEX_NONE;
			}
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AddRetargetOp_Label", "Add Retarget Op"));
	FScopedReinitializeIKRetargeter Reinitialize(this, ERetargetRefreshMode::ProcessorAndOpStack);
	Asset->Modify();

	// add the op
	int32 NewOpIndex = Asset->RetargetOps.Emplace(MoveTemp(NewOpStruct));

	// give a unique default name
	FIKRetargetOpBase* NewOp = GetRetargetOpByIndex(NewOpIndex);
	const FName NewOpName = GetUniqueOpName(NewOp->GetDefaultName(), NewOpIndex);
	NewOp->SetName(NewOpName);

	// assign to parent
	NewOp->SetParentOpName(InParentOpName);

	// enforce correct execution order
	Asset->CleanOpStack();

	// in the unlikely event that cleaning the op stack reshuffled the indices, get the index again
	NewOpIndex = GetIndexOfOpByName(NewOpName);
	
	// run the initial setup
	FIKRetargetOpBase* ParentOp = GetRetargetOpByIndex(GetParentOpIndex(NewOpIndex));
	NewOp->OnAddedToStack(GetAsset(), ParentOp);
	
	return NewOpIndex;
}

bool UIKRetargeterController::GetAskedToFixRootHeightForMesh(USkeletalMesh* Mesh) const
{
	return GetAsset()->MeshesAskedToFixRootHeightFor.Contains(Mesh);
}

void UIKRetargeterController::SetAskedToFixRootHeightForMesh(USkeletalMesh* Mesh, bool InAsked) const
{
	FScopeLock Lock(&ControllerLock);
	if (InAsked)
	{
		GetAsset()->MeshesAskedToFixRootHeightFor.Add(Mesh);
	}
	else
	{
		GetAsset()->MeshesAskedToFixRootHeightFor.Remove(Mesh);
	}
}

FName UIKRetargeterController::GetPelvisBone(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	const UIKRigDefinition* IKRig = GetIKRig(SourceOrTarget);
	return IKRig ? IKRig->GetPelvis() : FName("None");
}

void UIKRetargeterController::CleanPoseList(const ERetargetSourceOrTarget SourceOrTarget) const
{
	USkeletalMesh* SkeletalMesh = GetPreviewMesh(SourceOrTarget);
	if (!SkeletalMesh)
	{
		return;
	}

	const TWeakPtr<const FIKRigSkeleton> IKRigSkeleton = GetCachedIKRigSkeleton(SkeletalMesh);
	if (!IKRigSkeleton.IsValid())
	{
		return;
	}
	
	// remove all bone offsets that are no longer part of the skeleton
	TMap<FName, FIKRetargetPose>& RetargetPoses = GetRetargetPoses(SourceOrTarget);
	for (TTuple<FName, FIKRetargetPose>& Pose : RetargetPoses)
	{
		// find bone offsets no longer in target skeleton
		TArray<FName> BonesToRemove;
		for (TTuple<FName, FQuat>& BoneOffset : Pose.Value.BoneRotationOffsets)
		{
			if (!IKRigSkeleton.Pin()->BoneNames.Contains(BoneOffset.Key))
			{
				BonesToRemove.Add(BoneOffset.Key);
			}
		}
		
		// remove bone offsets
		for (const FName& BoneToRemove : BonesToRemove)
		{
			Pose.Value.BoneRotationOffsets.Remove(BoneToRemove);
		}

		// sort the pose offset from leaf to root
		Pose.Value.SortHierarchically(*IKRigSkeleton.Pin().Get());
	}
}

UIKRigStructViewer* UIKRetargeterController::GetStructViewer(ERetargetStructViewerMode InMode)
{
	TObjectPtr<UIKRigStructViewer> StructViewer = StructViewers[InMode];
	StructViewer->Reset();
	return StructViewer;
}

void UIKRetargeterController::AutoMapChains(const EAutoMapChainType AutoMapType, const bool bForceRemap, const FName InOpName) const
{
	FScopeLock Lock(&ControllerLock);

	// refuse before the transaction so that a refused call changes nothing
	if (InOpName == NAME_None)
	{
		if (GetOpsWithChainMaps().IsEmpty())
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AutoMapChains"),
				TEXT("No op in the stack has a chain map. Call AddDefaultOps (add_default_ops in Python), or add an op that maps chains, such as FK Chains."));
			return;
		}
	}
	else
	{
		const FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
		if (!Op)
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AutoMapChains"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
			return;
		}

		if (!Op->GetChainMapping())
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AutoMapChains"), FString::Printf(TEXT("Op %s has no chain map."), *InOpName.ToString()));
			return;
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AutoMapRetargetChains", "Auto-Map Retarget Chains"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	auto AutoMapChainsInOp = [AutoMapType, bForceRemap](FIKRetargetOpBase* InRetargetOp)
	{
		if (InRetargetOp)
		{
			if (FRetargetChainMapping* ChainMapping = InRetargetOp->GetChainMapping())
			{
				ChainMapping->AutoMapChains(AutoMapType, bForceRemap);
			}
		}
	};

	// single op
	if (InOpName != NAME_None)
	{
		AutoMapChainsInOp(GetRetargetOpByName(InOpName));
		return;
	}

	// all ops
	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		AutoMapChainsInOp(GetRetargetOpByIndex(OpIndex));
	}
}

void UIKRetargeterController::HandleRetargetChainAdded(UIKRigDefinition* IKRig) const
{
	const bool bIsTargetRig = IKRig == Asset->GetIKRig(ERetargetSourceOrTarget::Target);
	if (!bIsTargetRig)
	{
		// if a source chain is added, it will simply be available as a new option, no need to reinitialize until it's used
		return;
	}

	// record the chain maps in the same undo step as the added chain, and mark the retargeter as modified, as a removed or renamed chain does
	FScopedTransaction Transaction(LOCTEXT("RetargetChainAdded_Label", "Retarget Chain Added"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// clean the chain map (this will add the new chain automatically)
	CleanChainMaps();
}

void UIKRetargeterController::HandleRetargetChainRenamed(UIKRigDefinition* InIKRig, FName OldChainName, FName NewChainName) const
{
	FScopedTransaction Transaction(LOCTEXT("RetargetChainRenamed_Label", "Retarget Chain Renamed"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
		if (!ChainMapping)
		{
			continue;
		}
		
		const bool bIsSourceRig = InIKRig == ChainMapping->GetIKRig(ERetargetSourceOrTarget::Source);
		const bool bIsTargetRig = InIKRig == GetTargetIKRigForOp(Op->GetName());
		if (!(bIsSourceRig || bIsTargetRig))
		{
			continue;
		}

		// maintain mappings to old name with new name
		for (FRetargetChainPair& ChainPair : ChainMapping->GetChainPairs())
		{
			FName& ChainNameToUpdate = bIsSourceRig ? ChainPair.SourceChainName : ChainPair.TargetChainName;
			if (ChainNameToUpdate == OldChainName)
			{
				ChainNameToUpdate = NewChainName;
				break;
			}
		}

		// allow op to retain the old chain settings under the new name
		// NOTE: this is only called for ops that use the target IK rig
		if (bIsTargetRig)
		{
			Op->OnTargetChainRenamed(OldChainName, NewChainName);	
		}
	}
}

void UIKRetargeterController::HandleRetargetChainRemoved(UIKRigDefinition* IKRig, const FName& InChainRemoved) const
{
	FScopedTransaction Transaction(LOCTEXT("RetargetChainRemoved_Label", "Retarget Chain Removed"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
		if (!ChainMapping)
		{
			continue;
		}
		
		const bool bIsSourceRig = IKRig == ChainMapping->GetIKRig(ERetargetSourceOrTarget::Source);
		const bool bIsTargetRig = IKRig == Op->GetCustomTargetIKRig();
		if (!(bIsSourceRig || bIsTargetRig))
		{
			continue;
		}

		TArray<FRetargetChainPair>& ChainPairs = ChainMapping->GetChainPairs();

		// set source chain name to NONE if it has been deleted, in every pair of every op that maps from it
		if (bIsSourceRig)
		{
			for (FRetargetChainPair& ChainPair : ChainPairs)
			{
				if (ChainPair.SourceChainName == InChainRemoved)
				{
					ChainPair.SourceChainName = NAME_None;
				}
			}

			// the rig can also be the target of this op
			if (!bIsTargetRig)
			{
				continue;
			}
		}

		// remove target mapping if the target chain has been removed
		const int32 ChainIndex = ChainPairs.IndexOfByPredicate([&InChainRemoved](const FRetargetChainPair& ChainPair)
		{
			return ChainPair.TargetChainName == InChainRemoved;
		});
	
		if (ChainIndex != INDEX_NONE)
		{
			ChainPairs.RemoveAt(ChainIndex);
		}

		// force regeneration of chain settings
		Op->OnReinitPropertyEdited(nullptr);
	}
}

bool UIKRetargeterController::SetSourceChain(FName SourceChainName, FName TargetChainName, const FName InOpName) const
{
	FScopeLock Lock(&ControllerLock);

	// refused before the transaction, so a call that maps nothing leaves the asset unmodified
	const FString Refusal = IKRetargeterControllerPrivate::GetChainMappingRefusal(*this, TargetChainName, InOpName);
	if (!Refusal.IsEmpty())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetSourceChain"), Refusal);
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetRetargetChainSource", "Set Retarget Chain Source"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	bool bModifiedChainMap = false;
	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		if (InOpName != NAME_None && Op->GetName() != InOpName)
		{
			continue;
		}
		
		FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
		if (!ChainMapping)
		{
			continue;
		}
		
		if (!ChainMapping->HasChain(TargetChainName, ERetargetSourceOrTarget::Target))
		{
			continue;
		}
		
		ChainMapping->SetChainMapping(TargetChainName, SourceChainName);
		bModifiedChainMap = true;
	}
	
	return bModifiedChainMap;
}

FName UIKRetargeterController::GetSourceChain(const FName& TargetChainName, const FName InOpName) const
{
	// the editor's chain map list reads this for its rows, so a row that outlives its chain or op for a frame does not log
	const FString Refusal = IKRetargeterControllerPrivate::GetChainMappingRefusal(*this, TargetChainName, InOpName);
	if (!Refusal.IsEmpty())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetSourceChain"), Refusal, false);
		return NAME_None;
	}

	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		if (InOpName != NAME_None && Op->GetName() != InOpName)
		{
			continue;
		}
		
		FRetargetChainMapping* ChainMapping = Op->GetChainMapping();
		if (!ChainMapping)
		{
			continue;
		}
		
		if (!ChainMapping->HasChain(TargetChainName, ERetargetSourceOrTarget::Target))
		{
			continue;
		}
		
		return ChainMapping->GetChainMappedTo(TargetChainName, ERetargetSourceOrTarget::Target);
	}

	return NAME_None;
}

const FRetargetChainMapping* UIKRetargeterController::GetChainMapping(const FName InOpName) const
{
	const int32 NumOps = GetNumRetargetOps();
	for (int32 OpIndex = 0; OpIndex < NumOps; ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		if (InOpName != NAME_None && Op->GetName() != InOpName)
		{
			continue;
		}
		
		return Op->GetChainMapping();
	}
	
	return nullptr;
}

TArray<FName> UIKRetargeterController::GetOpsWithChainMaps() const
{
	TArray<FName> OpNames;
	for (int32 OpIndex = 0; OpIndex < GetNumRetargetOps(); ++OpIndex)
	{
		FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
		if (Op && Op->GetChainMapping())
		{
			OpNames.Add(Op->GetName());
		}
	}
	return OpNames;
}

TMap<FName, FName> UIKRetargeterController::GetChainMap(const FName InOpName) const
{
	const FRetargetChainMapping* ChainMapping = nullptr;
	if (InOpName == NAME_None)
	{
		for (int32 OpIndex = 0; OpIndex < GetNumRetargetOps() && !ChainMapping; ++OpIndex)
		{
			FIKRetargetOpBase* Op = GetRetargetOpByIndex(OpIndex);
			ChainMapping = Op ? Op->GetChainMapping() : nullptr;
		}

		if (!ChainMapping)
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetChainMap"), TEXT("No op in the stack has a chain map."));
			return TMap<FName, FName>();
		}
	}
	else
	{
		FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
		if (!Op)
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetChainMap"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
			return TMap<FName, FName>();
		}

		ChainMapping = Op->GetChainMapping();
		if (!ChainMapping)
		{
			IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetChainMap"), FString::Printf(TEXT("Op %s has no chain map."), *InOpName.ToString()));
			return TMap<FName, FName>();
		}
	}

	TMap<FName, FName> ChainMap;
	for (const FRetargetChainPair& ChainPair : ChainMapping->GetChainPairs())
	{
		ChainMap.Add(ChainPair.TargetChainName, ChainPair.SourceChainName);
	}
	return ChainMap;
}

bool UIKRetargeterController::IsChainGoalConnectedToASolver(const FName& GoalName) const
{
	TArray<UIKRigDefinition*> AllTargetIKRigs = GetAllTargetIKRigs();
	if (AllTargetIKRigs.IsEmpty())
	{
		return false;
	}

	for (const UIKRigDefinition* TargetIKRig : AllTargetIKRigs)
	{
		const UIKRigController* RigController = UIKRigController::GetController(TargetIKRig);
		if (!RigController)
		{
			continue;
		}
		
		if (RigController->IsGoalConnectedToAnySolver(GoalName))
		{
			return true;
		}
	}
	
	return false; 
}

FName UIKRetargeterController::CreateRetargetPose(const FName& NewPoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	FScopedTransaction Transaction(LOCTEXT("CreateRetargetPose", "Create Retarget Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// create a new pose with a unique name 
	const FName UniqueNewPoseName = MakePoseNameUnique(NewPoseName.ToString(), SourceOrTarget);
	GetRetargetPoses(SourceOrTarget).Add(UniqueNewPoseName);

	// set new pose as the current pose
	FName& CurrentRetargetPoseName = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->CurrentSourceRetargetPose : Asset->CurrentTargetRetargetPose;
	CurrentRetargetPoseName = UniqueNewPoseName;

	return UniqueNewPoseName;
}

bool UIKRetargeterController::RemoveRetargetPose(const FName& PoseToRemove, const ERetargetSourceOrTarget SourceOrTarget) const
{
	if (PoseToRemove == Asset->GetDefaultPoseName())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RemoveRetargetPose"), FString::Printf(TEXT("The default pose, %s, cannot be removed."), *PoseToRemove.ToString()));
		return false; // cannot remove default pose
	}

	TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	if (!Poses.Contains(PoseToRemove))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RemoveRetargetPose"), IKRetargeterControllerPrivate::UnknownPose(PoseToRemove));
		return false; // cannot remove pose that doesn't exist
	}

	FScopeLock Lock(&ControllerLock);
	FScopedTransaction Transaction(LOCTEXT("RemoveRetargetPose", "Remove Retarget Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	Poses.Remove(PoseToRemove);

	// did we remove the currently used pose?
	if (GetCurrentRetargetPoseName(SourceOrTarget) == PoseToRemove)
	{
		SetCurrentRetargetPose(UIKRetargeter::GetDefaultPoseName(), SourceOrTarget);
	}
	
	return true;
}

FName UIKRetargeterController::DuplicateRetargetPose( const FName PoseToDuplicate, const FName NewPoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	if (!Poses.Contains(PoseToDuplicate))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("DuplicateRetargetPose"), IKRetargeterControllerPrivate::UnknownPose(PoseToDuplicate));
		return NAME_None; // cannot duplicate pose that doesn't exist
	}

	FScopeLock Lock(&ControllerLock);
	FScopedTransaction Transaction(LOCTEXT("DuplicateRetargetPose", "Duplicate Retarget Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// create a new pose with a unique name
	const FName UniqueNewPoseName = MakePoseNameUnique(NewPoseName.ToString(), SourceOrTarget);
	FIKRetargetPose& NewPose = Poses.Add(UniqueNewPoseName);
	// duplicate the pose data
	NewPose.RootTranslationOffset = Poses[PoseToDuplicate].RootTranslationOffset;
	NewPose.BoneRotationOffsets = Poses[PoseToDuplicate].BoneRotationOffsets;

	// set duplicate to be the current pose
	FName& CurrentRetargetPoseName = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->CurrentSourceRetargetPose : Asset->CurrentTargetRetargetPose;
	CurrentRetargetPoseName = UniqueNewPoseName;
	return UniqueNewPoseName;
}

bool UIKRetargeterController::RenameRetargetPose(const FName OldPoseName, const FName NewPoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	
	// does the old pose exist?
	if (!GetRetargetPoses(SourceOrTarget).Contains(OldPoseName))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetPose"), IKRetargeterControllerPrivate::UnknownPose(OldPoseName));
		return false;
	}

	// do not allow renaming the default pose (this is disallowed from the UI, but must be done here as well for API usage)
	if (OldPoseName == UIKRetargeter::GetDefaultPoseName())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetPose"), FString::Printf(TEXT("The default pose, %s, cannot be renamed."), *OldPoseName.ToString()));
		return false;
	}

	// check if we're renaming the current pose
	const bool bWasCurrentPose = GetCurrentRetargetPoseName(SourceOrTarget) == OldPoseName;
	
	FScopedTransaction Transaction(LOCTEXT("RenameRetargetPose", "Rename Retarget Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// make sure new name is unique
	const FName UniqueNewPoseName = MakePoseNameUnique(NewPoseName.ToString(), SourceOrTarget);

	// replace key in the map
	TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	const FIKRetargetPose OldPoseData = Poses[OldPoseName];
	Poses.Remove(OldPoseName);
	Poses.Shrink();
	Poses.Add(UniqueNewPoseName, OldPoseData);

	// make this the current retarget pose, iff the old one was
	if (bWasCurrentPose)
	{
		SetCurrentRetargetPose(UniqueNewPoseName, SourceOrTarget);
	}
	return true;
}

void UIKRetargeterController::ResetRetargetPose(
	const FName& PoseToReset,
	const TArray<FName>& BonesToReset,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	
	TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	if (!Poses.Contains(PoseToReset))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("ResetRetargetPose"), IKRetargeterControllerPrivate::UnknownPose(PoseToReset));
		return; // cannot reset pose that doesn't exist
	}
	
	FIKRetargetPose& PoseToEdit = Poses[PoseToReset];

	FScopedReinitializeIKRetargeter Reinitialize(this);
	
	if (BonesToReset.IsEmpty())
	{
		FScopedTransaction Transaction(LOCTEXT("ResetRetargetPose", "Reset Retarget Pose"));
		Asset->Modify();

		PoseToEdit.BoneRotationOffsets.Reset();
		PoseToEdit.RootTranslationOffset = FVector::ZeroVector;
	}
	else
	{
		FScopedTransaction Transaction(LOCTEXT("ResetRetargetBonePose", "Reset Bone Pose"));
		Asset->Modify();
		
		const FName RootBoneName = GetPelvisBone(SourceOrTarget);
		for (const FName& BoneToReset : BonesToReset)
		{
			if (PoseToEdit.BoneRotationOffsets.Contains(BoneToReset))
			{
				PoseToEdit.BoneRotationOffsets.Remove(BoneToReset);
			}

			if (BoneToReset == RootBoneName)
			{
				PoseToEdit.RootTranslationOffset = FVector::ZeroVector;	
			}
		}
	}

	// the offsets were edited directly, so bump the version like the pose's own setters do (anything that loaded the pose only reloads it when the version changes)
	PoseToEdit.IncrementVersion();
}

FName UIKRetargeterController::GetCurrentRetargetPoseName(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	return SourceOrTarget == ERetargetSourceOrTarget::Source ? GetAsset()->CurrentSourceRetargetPose : GetAsset()->CurrentTargetRetargetPose;
}

bool UIKRetargeterController::SetCurrentRetargetPose(FName NewCurrentPose, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	
	const TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	if (!Poses.Contains(NewCurrentPose))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetCurrentRetargetPose"), IKRetargeterControllerPrivate::UnknownPose(NewCurrentPose));
		return false;
	}
	
	FScopedTransaction Transaction(LOCTEXT("SetCurrentPose", "Set Current Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();
	FName& CurrentPose = SourceOrTarget == ERetargetSourceOrTarget::Source ? Asset->CurrentSourceRetargetPose : Asset->CurrentTargetRetargetPose;
	CurrentPose = NewCurrentPose;
	return true;
}

TMap<FName, FIKRetargetPose>& UIKRetargeterController::GetRetargetPoses(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	return SourceOrTarget == ERetargetSourceOrTarget::Source ? GetAsset()->SourceRetargetPoses : GetAsset()->TargetRetargetPoses;
}

FIKRetargetPose& UIKRetargeterController::GetCurrentRetargetPose(const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);

	TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	if (!Poses.Contains(GetCurrentRetargetPoseName(SourceOrTarget)))
	{
		// the stored name no longer matches a pose (the pose was removed, or the name was written straight to the asset)
		// so run the same cleanup as load, which falls back to the default pose, instead of asserting on the lookup
		const FString StalePoseName = GetCurrentRetargetPoseName(SourceOrTarget).ToString();
		UE_LOGF(LogIKRigEditor, Warning, "The current retarget pose, %ls, does not exist. Using the default pose instead.", *StalePoseName);
		// the pose is repaired below so that the reference this returns is valid, but a script is told that its asset was in a bad state
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("GetCurrentRetargetPose: The current retarget pose, %s, does not exist. Using the default pose instead."), *StalePoseName));
		GetAsset()->CleanRetargetPoses();
	}

	return Poses[GetCurrentRetargetPoseName(SourceOrTarget)];
}

void UIKRetargeterController::SetRotationOffsetForRetargetPoseBone(
	const FName& BoneName,
	const FQuat& RotationOffset,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);

	// add bone offset to pose (recorded in the caller's transaction, if there is one, and the retargeter is marked modified)
	GetAsset()->Modify();
	FIKRetargetPose& Pose = GetCurrentRetargetPose(SourceOrTarget);
	Pose.SetDeltaRotationForBone(BoneName, RotationOffset);

	// sort the pose hierarchically based on skeleton
	if (USkeletalMesh* SkeletalMesh = GetAsset()->GetPreviewMesh(SourceOrTarget))
	{
		TWeakPtr<const FIKRigSkeleton> IKRigSkeleton = GetCachedIKRigSkeleton(SkeletalMesh);
		if (IKRigSkeleton.IsValid())
		{
			Pose.SortHierarchically(*IKRigSkeleton.Pin().Get());
		}
	}
}

FQuat UIKRetargeterController::GetRotationOffsetForRetargetPoseBone(
	const FName& BoneName,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	
	TMap<FName, FQuat>& BoneOffsets = GetCurrentRetargetPose(SourceOrTarget).BoneRotationOffsets;
	if (!BoneOffsets.Contains(BoneName))
	{
		return FQuat::Identity;
	}
	
	return BoneOffsets[BoneName];
}

void UIKRetargeterController::SetRootOffsetInRetargetPose(
	const FVector& TranslationOffset,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	// recorded in the caller's transaction, if there is one, and the retargeter is marked modified
	GetAsset()->Modify();
	GetCurrentRetargetPose(SourceOrTarget).SetRootTranslationDelta(TranslationOffset);
}

FVector UIKRetargeterController::GetRootOffsetInRetargetPose(
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);
	return GetCurrentRetargetPose(SourceOrTarget).GetRootTranslationDelta();
}

void UIKRetargeterController::AutoAlignAllBones(ERetargetSourceOrTarget SourceOrTarget, const ERetargetAutoAlignMethod Method) const
{
	// the pose is reset before aligning, so make sure the retargeter can align at least one bone first (otherwise the reset is all that would happen)
	FString CannotAlignReason;
	if (!AutoPoseGenerator.Get()->CanAlignBones(SourceOrTarget, CannotAlignReason))
	{
		const FString Message = FString::Printf(TEXT("%s The retarget pose was left unchanged."), *CannotAlignReason);
		UE_LOGF(LogIKRigEditor, Warning, "Cannot auto align bones. %ls", *Message);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("AutoAlignAllBones: %s"), *Message));

		// also tell the user in the retarget editor's own log, since the button is where most of these calls come from
		FIKRigLogger EditorLog;
		EditorLog.SetLogTarget(Asset);
		EditorLog.LogWarning(FText::Format(LOCTEXT("CannotAutoAlignAllBones", "Cannot auto align bones. {0}"), FText::FromString(Message)));
		return;
	}

	// undo transaction
	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("AutoAlignAllBones", "Auto Align All Bones"), bShouldTransact);
	Asset->Modify();
	
	FScopedReinitializeIKRetargeter Reinitialize(this);

	// first reset the entire retarget pose
	ResetRetargetPose(GetCurrentRetargetPoseName(SourceOrTarget), TArray<FName>(), SourceOrTarget);

	// suppress warnings about bones that cannot be aligned when aligning ALL bones
	constexpr bool bSuppressWarnings = true;
	AutoPoseGenerator.Get()->AlignBones(
		TArray<FName>(), // empty list means "all bones"
		Method,
		SourceOrTarget,
		bSuppressWarnings);
}

void UIKRetargeterController::AutoAlignBones(
	const TArray<FName>& BonesToAlign,
	const ERetargetAutoAlignMethod Method,
	ERetargetSourceOrTarget SourceOrTarget) const
{
	// undo transaction
	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("AutoAlignBones", "Auto Align Bones"), bShouldTransact);
	Asset->Modify();

	FScopedReinitializeIKRetargeter Reinitialize(this);
	
	// allow warnings about bones that cannot be aligned when bones are explicitly specified by user
	constexpr bool bSuppressWarnings = false;
	AutoPoseGenerator.Get()->AlignBones(
		BonesToAlign,
		Method,
		SourceOrTarget,
		bSuppressWarnings);
}

void UIKRetargeterController::SnapBoneToGround(FName ReferenceBone, ERetargetSourceOrTarget SourceOrTarget)
{
	// undo transaction
	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("SnapBoneToGround", "Snap Bone to Ground"), bShouldTransact);
	Asset->Modify();

	AutoPoseGenerator.Get()->SnapToGround(ReferenceBone, SourceOrTarget);
}

TMap<FName, FQuat> UIKRetargeterController::GetRetargetPoseBoneRotationOffsets(const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);

	const FIKRetargetPose* Pose = GetRetargetPoses(SourceOrTarget).Find(PoseName);
	if (!Pose)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetRetargetPoseBoneRotationOffsets"), FString::Printf(TEXT("Retarget pose does not exist: %s."), *PoseName.ToString()));
		return TMap<FName, FQuat>();
	}

	return Pose->GetAllDeltaRotations();
}

FVector UIKRetargeterController::GetRetargetPoseRootOffset(const FName PoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);

	const FIKRetargetPose* Pose = GetRetargetPoses(SourceOrTarget).Find(PoseName);
	if (!Pose)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetRetargetPoseRootOffset"), FString::Printf(TEXT("Retarget pose does not exist: %s."), *PoseName.ToString()));
		return FVector::ZeroVector;
	}

	return Pose->GetRootTranslationDelta();
}

bool UIKRetargeterController::SetRetargetPoseBoneRotationOffset(
	const FName PoseName,
	const FName BoneName,
	const FQuat& RotationOffset,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	using namespace IKRetargeterControllerPrivate;
	static const TCHAR* FunctionName = TEXT("SetRetargetPoseBoneRotationOffset");
	FScopeLock Lock(&ControllerLock);

	if (!GetRetargetPoses(SourceOrTarget).Contains(PoseName))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Retarget pose does not exist: %s."), *PoseName.ToString()));
		return false;
	}
	if (BoneName == NAME_None)
	{
		RefuseScriptCall(FunctionName, TEXT("No bone was given."));
		return false;
	}
	USkeletalMesh* SkeletalMesh = GetAsset()->GetPreviewMesh(SourceOrTarget);
	if (SkeletalMesh && SkeletalMesh->GetRefSkeleton().FindBoneIndex(BoneName) == INDEX_NONE)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("The %s preview mesh, %s, has no bone named %s."),
			SourceOrTarget == ERetargetSourceOrTarget::Source ? TEXT("source") : TEXT("target"), *SkeletalMesh->GetName(), *BoneName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetRetargetPoseBoneRotationOffset", "Set Retarget Pose Bone Rotation"));
	GetAsset()->Modify();
	FIKRetargetPose& Pose = GetRetargetPoses(SourceOrTarget).FindChecked(PoseName);
	Pose.SetDeltaRotationForBone(BoneName, RotationOffset);

	// sort the pose hierarchically based on skeleton, as SetRotationOffsetForRetargetPoseBone does
	if (SkeletalMesh)
	{
		TWeakPtr<const FIKRigSkeleton> IKRigSkeleton = GetCachedIKRigSkeleton(SkeletalMesh);
		if (IKRigSkeleton.IsValid())
		{
			Pose.SortHierarchically(*IKRigSkeleton.Pin().Get());
		}
	}
	return true;
}

bool UIKRetargeterController::SetRetargetPoseRootOffset(
	const FName PoseName,
	const FVector& TranslationOffset,
	const ERetargetSourceOrTarget SourceOrTarget) const
{
	FScopeLock Lock(&ControllerLock);

	FIKRetargetPose* Pose = GetRetargetPoses(SourceOrTarget).Find(PoseName);
	if (!Pose)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetRetargetPoseRootOffset"), FString::Printf(TEXT("Retarget pose does not exist: %s."), *PoseName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetRetargetPoseRootOffset", "Set Retarget Pose Root Offset"));
	GetAsset()->Modify();
	Pose->SetRootTranslationDelta(TranslationOffset);
	return true;
}

FName UIKRetargeterController::ImportRetargetPoseFromPoseAsset(
	UPoseAsset* PoseAsset,
	const FName PoseName,
	const ERetargetSourceOrTarget SourceOrTarget,
	const FName NewRetargetPoseName) const
{
	using namespace IKRetargeterControllerPrivate;
	static const TCHAR* FunctionName = TEXT("ImportRetargetPoseFromPoseAsset");
	FScopeLock Lock(&ControllerLock);

	if (!PoseAsset)
	{
		RefuseScriptCall(FunctionName, TEXT("No Pose Asset was given."));
		return NAME_None;
	}
	if (!CheckAssetVisible(FunctionName, PoseAsset))
	{
		return NAME_None;
	}
	const int32 PoseIndex = PoseAsset->GetPoseIndexByName(PoseName);
	if (PoseIndex == INDEX_NONE)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Pose Asset %s has no pose named %s."), *PoseAsset->GetName(), *PoseName.ToString()));
		return NAME_None;
	}
	USkeletalMesh* Mesh = GetPreviewMesh(SourceOrTarget);
	if (!Mesh || !Mesh->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, TEXT("There is no preview mesh to import the pose onto."));
		return NAME_None;
	}
	const UIKRigDefinition* IKRig = GetIKRig(SourceOrTarget);
	if (!IKRig)
	{
		RefuseScriptCall(FunctionName, TEXT("There is no IK Rig, which names the pelvis bone the pose's translation offset is read from."));
		return NAME_None;
	}
	if (!Mesh->GetSkeleton()->IsCompatibleForEditor(FAssetData(PoseAsset)))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Pose Asset %s uses a skeleton that is not compatible with the preview mesh's skeleton."), *PoseAsset->GetName()));
		return NAME_None;
	}

	TArray<FTransform> LocalBoneTransformFromPose;
	PoseAsset->GetFullPose(PoseIndex, LocalBoneTransformFromPose);

	FScopedTransaction Transaction(LOCTEXT("ImportRetargetPose", "Import Retarget Pose"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// create a new retarget pose to store the data from the selected pose
	const FName NewPoseName = CreateRetargetPose(NewRetargetPoseName.IsNone() ? FName(PoseAsset->GetName()) : NewRetargetPoseName, SourceOrTarget);
	FIKRetargetPose& NewPose = GetRetargetPoses(SourceOrTarget)[NewPoseName];

	// iterate over all bones in the reference skeleton and compare against bone in the pose asset
	// store sparse set of deltas in the new retarget pose
	const FName PelvisBoneName = IKRig->GetPelvis();
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
		const int32 PoseTrackIndex = PoseAsset->GetTrackIndexByName(BoneName);
		if (PoseTrackIndex == INDEX_NONE)
		{
			continue;
		}

		// record a global space translation offset for the root bone
		if (BoneName == PelvisBoneName)
		{
			const FTransform GlobalRefTransform = FAnimationRuntime::GetComponentSpaceTransform(RefSkeleton, RefPose, BoneIndex);
			const FTransform GlobalImportedTransform = PoseAsset->GetComponentSpaceTransform(BoneName, LocalBoneTransformFromPose);
			NewPose.SetRootTranslationDelta(GlobalImportedTransform.GetLocation() - GlobalRefTransform.GetLocation());
		}

		// record a local space delta rotation (if there is one)
		const FTransform& LocalRefTransform = RefPose[BoneIndex];
		const FTransform& LocalImportedTransform = LocalBoneTransformFromPose[PoseTrackIndex];
		const FQuat DeltaRotation = LocalRefTransform.GetRotation().Inverse() * LocalImportedTransform.GetRotation();
		const double DeltaAngle = FMath::RadiansToDegrees(DeltaRotation.GetAngle());
		constexpr double MinAngleThreshold = 0.05;
		if (DeltaAngle >= MinAngleThreshold)
		{
			NewPose.SetDeltaRotationForBone(BoneName, DeltaRotation);
		}
	}

	return NewPoseName;
}

FName UIKRetargeterController::ImportRetargetPoseFromAnimSequence(
	UAnimSequence* Sequence,
	const int32 Frame,
	const ERetargetSourceOrTarget SourceOrTarget,
	const FName NewRetargetPoseName) const
{
	using namespace IKRetargeterControllerPrivate;
	static const TCHAR* FunctionName = TEXT("ImportRetargetPoseFromAnimSequence");
	FScopeLock Lock(&ControllerLock);

	if (!Sequence)
	{
		RefuseScriptCall(FunctionName, TEXT("No animation sequence was given."));
		return NAME_None;
	}
	if (!CheckAssetVisible(FunctionName, Sequence))
	{
		return NAME_None;
	}
	const int32 NumFrames = Sequence->GetNumberOfSampledKeys();
	if (NumFrames <= 0)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Animation sequence %s has no frames."), *Sequence->GetName()));
		return NAME_None;
	}
	if (Frame < 0 || Frame >= NumFrames)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Animation sequence %s has no frame %d. Its frames are 0 to %d."), *Sequence->GetName(), Frame, NumFrames - 1));
		return NAME_None;
	}
	USkeletalMesh* Mesh = GetPreviewMesh(SourceOrTarget);
	if (!Mesh || !Mesh->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, TEXT("There is no preview mesh to import the pose onto."));
		return NAME_None;
	}
	if (!Mesh->GetSkeleton()->IsCompatibleForEditor(FAssetData(Sequence)))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Animation sequence %s uses a skeleton that is not compatible with the preview mesh's skeleton."), *Sequence->GetName()));
		return NAME_None;
	}

	// ensure we evaluate the source animation using the skeletal mesh proportions that were evaluated in the viewport
	FAnimPoseEvaluationOptions EvaluationOptions = FAnimPoseEvaluationOptions();
	EvaluationOptions.OptionalSkeletalMesh = Mesh;

	// evaluate the sequence at the desired frame
	FAnimPose ImportedPose;
	UAnimPoseExtensions::GetAnimPoseAtFrame(Sequence, Frame, EvaluationOptions, ImportedPose);

	FScopedTransaction Transaction(LOCTEXT("ImportRetargetPoseFromSequence", "Import Retarget Pose from Sequence"));
	FScopedReinitializeIKRetargeter Reinitialize(this);
	Asset->Modify();

	// create a new retarget pose to hold imported data
	const FName NewPoseName = CreateRetargetPose(NewRetargetPoseName.IsNone() ? FName(TEXT("ImportedRetargetPose")) : NewRetargetPoseName, SourceOrTarget);
	FIKRetargetPose& ImportedRetargetPose = GetRetargetPoses(SourceOrTarget)[NewPoseName];

	// get all imported bone transforms and record them in the retarget pose
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	const int32 NumBones = RefSkeleton.GetNum();
	const FName PelvisBoneName = GetPelvisBone(SourceOrTarget);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; BoneIndex++)
	{
		const FName& BoneName = RefSkeleton.GetBoneName(BoneIndex);

		// if this is the pelvis, we want to record the translation delta as well
		if (BoneName == PelvisBoneName)
		{
			const FTransform GlobalTransformImported = UAnimPoseExtensions::GetBonePose(ImportedPose, BoneName, EAnimPoseSpaces::World);
			const FTransform GlobalTransformReference = UAnimPoseExtensions::GetRefBonePose(ImportedPose, BoneName, EAnimPoseSpaces::World);
			const FVector TranslationDelta = GlobalTransformImported.GetLocation() - GlobalTransformReference.GetLocation();
			ImportedRetargetPose.SetRootTranslationDelta(TranslationDelta);

			// rotation offsets are interpreted as relative to the parent (local), but in the case of the pelvis bone,
			// when we generate the retarget pose, it's parents will be left at ref pose, so we need to generate a local
			// rotation offset relative to the ref pose parent, NOT the (potentially) posed parent transform from the animation.
			FTransform GlobalParentTransformInRefPose = FTransform::Identity;
			const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
			if (ParentIndex != INDEX_NONE)
			{
				const FName& ParentBoneName = RefSkeleton.GetBoneName(ParentIndex);
				GlobalParentTransformInRefPose = UAnimPoseExtensions::GetRefBonePose(ImportedPose, ParentBoneName, EAnimPoseSpaces::World);
			}

			// this is a bit crazy, but we have to generate a delta rotation in the local space of the pelvis
			// bone while treating the root bone as being in global space since the retarget pose does not consider any
			// bones above it.
			const FQuat GlobalDeltaRotation = GlobalTransformImported.GetRotation() * GlobalTransformReference.GetRotation().Inverse();
			const FQuat BoneGlobalOrig = GlobalTransformReference.GetRotation();
			const FQuat BoneGlobalPlusOffset = GlobalDeltaRotation * BoneGlobalOrig;
			const FQuat ParentInv = GlobalParentTransformInRefPose.GetRotation().Inverse();
			const FQuat BoneLocal = ParentInv * BoneGlobalOrig;
			const FQuat BoneLocalPlusOffset = ParentInv * BoneGlobalPlusOffset;
			const FQuat BoneLocalOffset = BoneLocal * BoneLocalPlusOffset.Inverse();

			ImportedRetargetPose.SetDeltaRotationForBone(BoneName, BoneLocalOffset.Inverse());
		}
		else
		{
			// record the delta rotation
			const FTransform LocalTransformImported = UAnimPoseExtensions::GetBonePose(ImportedPose, BoneName, EAnimPoseSpaces::Local);
			const FTransform LocalTransformReference = RefPose[BoneIndex];
			const FQuat DeltaRotation = LocalTransformReference.GetRotation().Inverse() * LocalTransformImported.GetRotation();
			// only if it's different than the ref pose
			const double DeltaAngle = FMath::RadiansToDegrees(DeltaRotation.GetAngle());
			constexpr double MinAngleThreshold = 0.05;
			if (DeltaAngle >= MinAngleThreshold)
			{
				ImportedRetargetPose.SetDeltaRotationForBone(BoneName, DeltaRotation);
			}
		}
	}

	return NewPoseName;
}

UPoseAsset* UIKRetargeterController::ExportRetargetPoseToPoseAsset(
	const FName RetargetPoseName,
	const ERetargetSourceOrTarget SourceOrTarget,
	const FString& AssetPath) const
{
	using namespace IKRetargeterControllerPrivate;
	static const TCHAR* FunctionName = TEXT("ExportRetargetPoseToPoseAsset");
	FScopeLock Lock(&ControllerLock);

	const FIKRetargetPose* RetargetPose = GetRetargetPoses(SourceOrTarget).Find(RetargetPoseName);
	if (!RetargetPose)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Retarget pose does not exist: %s."), *RetargetPoseName.ToString()));
		return nullptr;
	}
	USkeletalMesh* Mesh = GetPreviewMesh(SourceOrTarget);
	if (!Mesh || !Mesh->GetSkeleton())
	{
		RefuseScriptCall(FunctionName, TEXT("There is no preview mesh to export the pose from."));
		return nullptr;
	}
	// a virtual path, as the Content Browser shows it, is converted to the package path it stands for
	FString InternalAssetPath = AssetPath;
	if (const IContentBrowserDataModule* ContentBrowserDataModule = IContentBrowserDataModule::GetPtr())
	{
		if (const UContentBrowserDataSubsystem* ContentBrowserData = ContentBrowserDataModule->GetSubsystem())
		{
			FString ConvertedPath;
			if (ContentBrowserData->TryConvertVirtualPath(AssetPath, ConvertedPath) == EContentBrowserPathType::Internal)
			{
				InternalAssetPath = ConvertedPath;
			}
		}
	}
	const FString PackageName = FPackageName::ObjectPathToPackageName(InternalAssetPath);
	FText InvalidReason;
	if (!FPackageName::IsValidLongPackageName(PackageName, false, &InvalidReason))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Not a valid asset path: %s (%s). Use a long package path such as /Game/Poses/PA_RetargetPose."), *AssetPath, *InvalidReason.ToString()));
		return nullptr;
	}
	const FString PackagePath = FPackageName::GetLongPackagePath(PackageName);
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	if (!AssetTools.AllPassWritableFolderFilter({ PackagePath }))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Cannot create assets in %s: the folder is not writable."), *PackagePath));
		return nullptr;
	}
	// nor a folder a script may not see, as AssetScriptingUtils refuses a new asset there
	if (!AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(PackagePath))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Cannot create assets in %s: the folder is not available."),
			*PackagePath));
		return nullptr;
	}
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	if (FindObject<UObject>(nullptr, *(PackageName + TEXT(".") + AssetName)) || FPackageName::DoesPackageExist(PackageName))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("An asset already exists at %s."), *PackageName));
		return nullptr;
	}

	// the retarget pose as the retarget processor builds it: the reference pose, the pelvis moved by the translation offset in component space,
	// then each bone's local rotation offset (reference scales are kept, so the pelvis translation reads back the same on scaled bones)
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	TArray<FTransform> LocalPose = RefPose;
	TArray<FTransform> ComponentSpacePose;
	FAnimationRuntime::FillUpComponentSpaceTransforms(RefSkeleton, LocalPose, ComponentSpacePose);
	const int32 PelvisIndex = RefSkeleton.FindBoneIndex(GetPelvisBone(SourceOrTarget));
	if (PelvisIndex != INDEX_NONE)
	{
		FTransform PelvisTransform = ComponentSpacePose[PelvisIndex];
		PelvisTransform.AddToTranslation(RetargetPose->GetRootTranslationDelta());
		const int32 ParentIndex = RefSkeleton.GetParentIndex(PelvisIndex);
		LocalPose[PelvisIndex] = ParentIndex == INDEX_NONE ? PelvisTransform : PelvisTransform.GetRelativeTransform(ComponentSpacePose[ParentIndex]);
	}
	for (const TTuple<FName, FQuat>& BoneDelta : RetargetPose->GetAllDeltaRotations())
	{
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneDelta.Key);
		if (BoneIndex != INDEX_NONE)
		{
			LocalPose[BoneIndex].SetRotation(RefPose[BoneIndex].GetRotation() * BoneDelta.Value);
		}
	}
	FAnimationRuntime::FillUpComponentSpaceTransforms(RefSkeleton, LocalPose, ComponentSpacePose);

	// create new pose asset, as the editor's Export Retarget Pose does
	UPackage* Package = CreatePackage(*PackageName);
	UPoseAsset* NewPoseAsset = NewObject<UPoseAsset>(Package, UPoseAsset::StaticClass(), FName(AssetName), RF_Public | RF_Standalone);
	NewPoseAsset->SetSkeleton(const_cast<USkeleton*>(Mesh->GetSkeleton()));
	NewPoseAsset->SetPreviewMesh(Mesh);

	// fill it through the same Pose Asset function the editor uses, from a mesh component that holds the pose; the component is never
	// registered, so it needs no world, and with double buffering off the pose written here is the one the Pose Asset reads
	USkeletalMeshComponent* PoseComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage(), NAME_None, RF_Transient);
	PoseComponent->SetSkeletalMeshAsset(Mesh);
	PoseComponent->SetComponentSpaceTransformsDoubleBuffering(false);
	PoseComponent->GetEditableComponentSpaceTransforms() = ComponentSpacePose;
	NewPoseAsset->AddPoseWithUniqueName(PoseComponent);
	PoseComponent->MarkAsGarbage();

	// mark asset dirty
	FAssetRegistryModule::AssetCreated(NewPoseAsset);
	NewPoseAsset->MarkPackageDirty();
	return NewPoseAsset;
}

FName UIKRetargeterController::MakePoseNameUnique(const FString& PoseName, const ERetargetSourceOrTarget SourceOrTarget) const
{
	FString UniqueName = PoseName;
	
	if (UniqueName.IsEmpty())
	{
		UniqueName = Asset->GetDefaultPoseName().ToString();
	}
	
	int32 Suffix = 1;
	const TMap<FName, FIKRetargetPose>& Poses = GetRetargetPoses(SourceOrTarget);
	while (Poses.Contains(FName(UniqueName)))
	{
		UniqueName = PoseName + "_" + FString::FromInt(Suffix);
		++Suffix;
	}
	return FName(UniqueName);
}

TWeakPtr<const FIKRigSkeleton> UIKRetargeterController::GetCachedIKRigSkeleton(const USkeletalMesh* InSkeletalMesh) const
{
	if (!InSkeletalMesh)
	{
		return nullptr;
	}

	if (TSharedPtr<FIKRigSkeleton>* IKRigSkeleton = CachedSkeletons.Find(InSkeletalMesh))
	{
		return IKRigSkeleton->ToWeakPtr();
	}

	TSharedPtr<FIKRigSkeleton>& NewIKRigSkeleton = CachedSkeletons.Add(InSkeletalMesh);
	NewIKRigSkeleton = MakeShared<FIKRigSkeleton>();
	NewIKRigSkeleton->SetInputSkeleton(InSkeletalMesh, TArray<FName>() /*ExcludedBones*/);
	return NewIKRigSkeleton.ToWeakPtr();
}

FName UIKRetargeterController::AddNewRetargetOverrideSet(FName InOverrideSetName)
{
    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("AddNewRetargetOverrideSet", "Add New Retarget Override Set"), bShouldTransact);
    Asset->Modify();

    const FName UniqueName = GetUniqueOverrideSetName(InOverrideSetName);
    FRetargetOverrideSet& NewSet = Asset->OverrideSets.Add(UniqueName);
    NewSet.Name = UniqueName;

	// Place at the bottom of root-level sets by assigning the next available display order (the new set itself, still at 0, is not counted).
	int32 MaxDisplayOrder = -1;
	for (const TTuple<FName, FRetargetOverrideSet>& Entry : Asset->GetOverrideSets())
	{
		if (Entry.Key != UniqueName && Entry.Value.ParentName == NAME_None && Entry.Value.DisplayOrder > MaxDisplayOrder)
		{
			MaxDisplayOrder = Entry.Value.DisplayOrder;
		}
	}
	NewSet.DisplayOrder = MaxDisplayOrder + 1;

	PostEditOverrideSets();
	
    return UniqueName;
}

FName UIKRetargeterController::DuplicateRetargetOverrideSet(FName InOverrideSetName)
{
	const FRetargetOverrideSet* SourceSet = FindOverrideSet(InOverrideSetName);
	if (!SourceSet)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("DuplicateRetargetOverrideSet"), IKRetargeterControllerPrivate::UnknownOverrideSet(InOverrideSetName));
		return NAME_None;
	}

	// copy source data before Add() which may rehash the TMap and invalidate SourceSet
	const FName SourceParentName = SourceSet->ParentName;
	const bool bSourceActiveByDefault = SourceSet->bActiveByDefault;
	const TArray<FRetargetOpOverrides> SourceOpOverrides = SourceSet->OpOverrides;

	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("DuplicateRetargetOverrideSet", "Duplicate Retarget Override Set"), bShouldTransact);
	Asset->Modify();

	const FName UniqueName = GetUniqueOverrideSetName(InOverrideSetName);
	FRetargetOverrideSet& NewSet = Asset->OverrideSets.Add(UniqueName);
	NewSet.Name = UniqueName;
	NewSet.ParentName = SourceParentName;
	NewSet.bActiveByDefault = bSourceActiveByDefault;
	NewSet.OpOverrides = SourceOpOverrides;

	// Place the duplicate at the bottom of its sibling group (the duplicate itself, still at 0, is not counted).
	int32 MaxDisplayOrder = -1;
	for (const TTuple<FName, FRetargetOverrideSet>& Entry : Asset->GetOverrideSets())
	{
		if (Entry.Key != UniqueName && Entry.Value.ParentName == SourceParentName && Entry.Value.DisplayOrder > MaxDisplayOrder)
		{
			MaxDisplayOrder = Entry.Value.DisplayOrder;
		}
	}
	NewSet.DisplayOrder = MaxDisplayOrder + 1;

	PostEditOverrideSets();

	return UniqueName;
}

void UIKRetargeterController::ReorderOverrideSet(FName InSetToMove, FName InTargetSet, bool bInsertAfter)
{
	if (InSetToMove == InTargetSet)
	{
		return;
	}

	FRetargetOverrideSet* SetToMove = FindOverrideSet(InSetToMove);
	FRetargetOverrideSet* TargetSet = FindOverrideSet(InTargetSet);
	if (!SetToMove || !TargetSet)
	{
		return;
	}

	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("ReorderOverrideSet", "Reorder Override Set"), bShouldTransact);
	Asset->Modify();

	// make the moved set a sibling of the target (same parent)
	const FName TargetParent = TargetSet->ParentName;
	SetToMove->ParentName = TargetParent;

	// collect all siblings (same parent) sorted by current DisplayOrder, excluding the moved set
	TArray<FName> SiblingOrder;
	for (const TTuple<FName, FRetargetOverrideSet>& Entry : Asset->GetOverrideSets())
	{
		if (Entry.Value.ParentName == TargetParent && Entry.Key != InSetToMove)
		{
			SiblingOrder.Add(Entry.Key);
		}
	}
	SiblingOrder.Sort([this](const FName& A, const FName& B)
	{
		const FRetargetOverrideSet* SetA = FindOverrideSet(A);
		const FRetargetOverrideSet* SetB = FindOverrideSet(B);
		return SetA && SetB && SetA->DisplayOrder < SetB->DisplayOrder;
	});

	// find the target's position in the sorted list and insert the moved set before or after
	const int32 TargetIdx = SiblingOrder.IndexOfByKey(InTargetSet);
	const int32 InsertIdx = bInsertAfter ? TargetIdx + 1 : TargetIdx;
	SiblingOrder.Insert(InSetToMove, FMath::Clamp(InsertIdx, 0, SiblingOrder.Num()));

	// reassign sequential display orders
	for (int32 Index = 0; Index < SiblingOrder.Num(); ++Index)
	{
		if (FRetargetOverrideSet* Set = FindOverrideSet(SiblingOrder[Index]))
		{
			Set->DisplayOrder = Index;
		}
	}

	PostEditOverrideSets();
}

bool UIKRetargeterController::RemoveRetargetOverrideSet(FName InOverrideSetName)
{
    if (!Asset->OverrideSets.Contains(InOverrideSetName))
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RemoveRetargetOverrideSet"), IKRetargeterControllerPrivate::UnknownOverrideSet(InOverrideSetName));
       return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("RemoveRetargetOverrideSet", "Remove Retarget Override Set"), bShouldTransact);
    Asset->Modify();
    
    Asset->OverrideSets.Remove(InOverrideSetName);

	PostEditOverrideSets();
	
    return true;
}

bool UIKRetargeterController::RenameRetargetOverrideSet(FName InOverrideSetName, FName InNewName)
{
    FString CleanString = InNewName.ToString().TrimStartAndEnd();
    CleanString = SlugStringForValidName(CleanString);
    InNewName = FName(CleanString);
    
    FRetargetOverrideSet* SetToRename = Asset->OverrideSets.Find(InOverrideSetName);
    if (!SetToRename)
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetOverrideSet"), IKRetargeterControllerPrivate::UnknownOverrideSet(InOverrideSetName));
       return false;
    }

    // renaming a set to the name it has changes nothing
    if (InOverrideSetName == InNewName)
    {
       return false;
    }

    if (InNewName == NAME_None)
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetOverrideSet"), TEXT("The new name is not a valid name for an override set."));
       return false;
    }

    if (Asset->OverrideSets.Contains(InNewName))
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RenameRetargetOverrideSet"), FString::Printf(TEXT("An override set named %s already exists."), *InNewName.ToString()));
       return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("RenameRetargetOverrideSet", "Rename Retarget Override Set"), bShouldTransact);
    Asset->Modify();

    FRetargetOverrideSet TempValue = MoveTemp(*SetToRename);
    Asset->OverrideSets.Remove(InOverrideSetName);
    
    const FName NewName = GetUniqueOverrideSetName(InNewName);
    TempValue.Name = NewName;
    Asset->OverrideSets.Add(NewName, MoveTemp(TempValue));

    // update parent/child references
	for (TTuple<FName, FRetargetOverrideSet>& It : Asset->OverrideSets)
	{
		if (It.Value.ParentName == InOverrideSetName)
		{
			It.Value.ParentName = NewName;
		}
	}

	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::SetParentOverrideSet(FName InOverrideSetName, FName InParentName)
{
    if (InOverrideSetName == InParentName)
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetParentOverrideSet"), FString::Printf(TEXT("An override set cannot be its own parent: %s."), *InOverrideSetName.ToString()));
       return false;
    }

    FRetargetOverrideSet* SetToReparent = Asset->OverrideSets.Find(InOverrideSetName);
    if (!SetToReparent)
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetParentOverrideSet"), IKRetargeterControllerPrivate::UnknownOverrideSet(InOverrideSetName));
       return false;
    }

    if (InParentName != NAME_None && !Asset->OverrideSets.Contains(InParentName))
    {
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetParentOverrideSet"), FString::Printf(TEXT("Parent override set does not exist: %s."), *InParentName.ToString()));
       return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("ReparentRetargetOverrideSet", "Reparent Retarget Override Set"), bShouldTransact);
    Asset->Modify();

    // prevent circular dependency by moving children of the current set to the current set's parent
    const TArray<FName> AllChildren = GetAllChildrenOverrideSets(InOverrideSetName);
    if (AllChildren.Contains(InParentName))
    {
       const TArray<FName> ChildrenToMove = GetDirectChildrenOverrideSets(InOverrideSetName);
       const FName GrandParent = GetParentOverrideSet(InOverrideSetName);
       for (const FName& ChildName : ChildrenToMove)
       {
          Asset->OverrideSets[ChildName].ParentName = GrandParent;
       }
    }

    SetToReparent->ParentName = InParentName;
	PostEditOverrideSets();
    
    return true;
}

FName UIKRetargeterController::GetParentOverrideSet(FName InOverrideSetName)
{
    const FRetargetOverrideSet* OverrideSet = Asset->OverrideSets.Find(InOverrideSetName);
    if (!OverrideSet)
    {
       // the editor's override set tree reads this for its rows, so a row that outlives its set for a frame does not log
       IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetParentOverrideSet"), IKRetargeterControllerPrivate::UnknownOverrideSet(InOverrideSetName), false);
       return NAME_None;
    }
    return OverrideSet->ParentName;
}

TArray<FName> UIKRetargeterController::GetOverrideSetNames() const
{
	TArray<FName> SetNames;
	Asset->OverrideSets.GenerateKeyArray(SetNames);
	return SetNames;
}

TArray<FString> UIKRetargeterController::GetOverridablePropertyPaths(const FName InOpName) const
{
	const FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOverridablePropertyPaths"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
		return TArray<FString>();
	}

	return IKRetargeterControllerPrivate::GetOverridablePropertyPathsOfOp(*Op);
}

TArray<FName> UIKRetargeterController::GetOpsWithOverrides(const FName InOverrideSetName) const
{
	const FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
	if (!OverrideSet)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOpsWithOverrides"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()));
		return TArray<FName>();
	}

	TArray<FName> OpNames;
	for (const FRetargetOpOverrides& OpOverrides : OverrideSet->OpOverrides)
	{
		if (OpOverrides.GetNumPropertyOverrides() > 0)
		{
			OpNames.Add(OpOverrides.OpName);
		}
	}
	return OpNames;
}

TArray<FString> UIKRetargeterController::GetPropertyOverridePaths(const FName InOverrideSetName, const FName InOpName) const
{
	if (!FindOverrideSet(InOverrideSetName))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetPropertyOverridePaths"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()));
		return TArray<FString>();
	}

	TArray<FString> Paths;
	if (const FRetargetOpOverrides* OpOverrides = FindOpOverrides(InOverrideSetName, InOpName))
	{
		for (const FRetargetOpPropertyOverride& PropertyOverride : OpOverrides->PropertyOverrides)
		{
			Paths.Add(PropertyOverride.GetPropertyPath());
		}
	}
	return Paths;
}

FString UIKRetargeterController::GetPropertyOverrideValue(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const
{
	const FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("GetPropertyOverrideValue"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
		return FString();
	}

	return PropertyOverride->GetValueString();
}

bool UIKRetargeterController::SetPropertyOverrideValue(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath, const FString& InValue) const
{
	using namespace IKRetargeterControllerPrivate;

	const FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		RefuseMissingPropertyOverride(TEXT("SetPropertyOverrideValue"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
		return false;
	}

	// write the value into a copy of the op's settings and store it from there, the way an edit in the details panel is stored
	FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	const UScriptStruct* SettingsStruct = Op ? Op->GetSettingsType() : nullptr;
	TArray<FRetargetOpPropertyOverride::FPropertySegment> Segments;
	if (!SettingsStruct || !FRetargetOpPropertyOverride::GetSegmentsFromProperyPath(InPropertyPath, SettingsStruct, Segments))
	{
		RefuseScriptCall(TEXT("SetPropertyOverrideValue"), FString::Printf(TEXT("Op %s has no property at %s."), *InOpName.ToString(), *InPropertyPath));
		return false;
	}

	FStructOnScope SettingsCopy(SettingsStruct);
	SettingsStruct->CopyScriptStruct(SettingsCopy.GetStructMemory(), Op->GetSettings());
	uint8* ValuePtr = FRetargetOpPropertyOverride::GetDataPointerFromPathSegments(SettingsCopy.GetStructMemory(), Segments);
	const FProperty* LeafProperty = FRetargetOpPropertyOverride::GetLeafProperty(Segments);
	if (!ValuePtr || !LeafProperty)
	{
		RefuseScriptCall(TEXT("SetPropertyOverrideValue"), FString::Printf(TEXT("Op %s has no property at %s."), *InOpName.ToString(), *InPropertyPath));
		return false;
	}

	// before the text is imported, which loads the assets it names
	if (!CheckAssetPathsInTextVisible(TEXT("SetPropertyOverrideValue"), *LeafProperty, InValue))
	{
		return false;
	}

	if (!ImportTextIntoValue(*LeafProperty, ValuePtr, InValue))
	{
		RefuseScriptCall(TEXT("SetPropertyOverrideValue"), FString::Printf(TEXT("\"%s\" is not a value of %s, which is a %s."), *InValue, *InPropertyPath, *LeafProperty->GetCPPType()));
		return false;
	}

	// the properties of the op's settings that lead to the overridden one, for the flags the editor's pickers would give the filter
	TArray<const FProperty*, TInlineAllocator<4>> OuterProperties;
	for (int32 SegmentIndex = 0; SegmentIndex < Segments.Num() - 1; ++SegmentIndex)
	{
		if (const FProperty* SegmentProperty = Segments[SegmentIndex].Property.Get())
		{
			OuterProperties.Add(SegmentProperty);
		}
	}
	if (!CheckAssetReferencesInText(TEXT("SetPropertyOverrideValue"), Asset, *LeafProperty, OuterProperties, InValue, PropertyOverride->GetValueString()))
	{
		return false;
	}

	return UpdateOverrideValue(InOverrideSetName, InOpName, InPropertyPath, SettingsCopy);
}

FName UIKRetargeterController::GetUniqueOverrideSetName(const FName InNameToMakeUnique) const
{
    auto NameInUse = [this](const FName& Name) { return Asset->OverrideSets.Contains(Name); };

    if (!NameInUse(InNameToMakeUnique))
    {
       return InNameToMakeUnique;
    }
    
    int32 Number = InNameToMakeUnique.GetNumber() + 1;
    while(NameInUse(FName(InNameToMakeUnique, Number)))
    {
       Number++;
    }

    return FName(InNameToMakeUnique, Number);
}

const TMap<FName, FRetargetOverrideSet>& UIKRetargeterController::GetAllOverrideSets() const
{
    return Asset->OverrideSets;
}

FRetargetOverrideSet* UIKRetargeterController::FindOverrideSet(const FName InOverrideSetName) const
{
    return Asset->OverrideSets.Find(InOverrideSetName);
}

const TArray<FName> UIKRetargeterController::GetAllChildrenOverrideSets(const FName InOverrideSetName) const
{
    TArray<FName> AllChildren;
	
    TArray<FName> Stack;
    Stack.Push(InOverrideSetName);
    while (!Stack.IsEmpty())
    {
       FName CurrentParent = Stack.Pop(EAllowShrinking::No);
       for (const TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : Asset->OverrideSets)
       {
          if (OverrideSetPair.Value.ParentName == CurrentParent)
          {
             AllChildren.Add(OverrideSetPair.Key);
             Stack.Push(OverrideSetPair.Key);
          }
       }
    }

    return AllChildren;
}

const TArray<FName> UIKRetargeterController::GetDirectChildrenOverrideSets(const FName InOverrideSetName) const
{
    TArray<FName> Children;
    for (const TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : Asset->OverrideSets)
    {
       if (OverrideSetPair.Value.ParentName == InOverrideSetName)
       {
          Children.Add(OverrideSetPair.Key);
       }
    }
    return Children;
}

FRetargetOpOverrides* UIKRetargeterController::FindOpOverrides(const FName InOverrideSetName, const FName InOpName) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
	    return nullptr;
    }

    for (FRetargetOpOverrides& OpOverrides : OverrideSet->OpOverrides)
    {
       if (OpOverrides.OpName == InOpName)
       {
          return &OpOverrides;
       }
    }
    return nullptr;
}

FRetargetOpPropertyOverride* UIKRetargeterController::FindPropertyOverride(
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FRetargetOpOverrides* OpOverrides = FindOpOverrides(InOverrideSetName, InOpName);
	if (!OpOverrides)
	{
		return nullptr;
	}

	return OpOverrides->FindPropertyOverride(InPropertyPath);
}

FRetargetOpOverrides* UIKRetargeterController::AddOpOverrides(const FName InOverrideSetName, const FName InOpName) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
	    return nullptr;
    }

    if (FRetargetOpOverrides* Existing = FindOpOverrides(InOverrideSetName, InOpName))
    {
        return Existing;
    }

    FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
    if (!Op)
    {
	    return nullptr;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("AddOpOverrides", "Added Op Overrides to Set"), bShouldTransact);
    Asset->Modify();

    FRetargetOpOverrides& NewOpOverrides = OverrideSet->OpOverrides.AddDefaulted_GetRef();
    NewOpOverrides.OpName = InOpName;
    NewOpOverrides.ScriptStruct = const_cast<UScriptStruct*>(Op->GetSettingsType());

	PostEditOverrideSets();
    return &NewOpOverrides;
}

bool UIKRetargeterController::RemoveOpOverrides(const FName InOverrideSetName, const FName InOpName) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
	    return false;
    }

    int32 Index = OverrideSet->OpOverrides.IndexOfByPredicate([&](const FRetargetOpOverrides& O) { return O.OpName == InOpName; });
    if (Index == INDEX_NONE)
    {
	    return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("RemoveOpOverrides", "Removed Op Overrides from Set"), bShouldTransact);
    Asset->Modify();
    
    OverrideSet->OpOverrides.RemoveAt(Index);

	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::UpdateOverrideValue(
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath,
	const FStructOnScope& InNewValue,
	const bool bShouldTransact) const
{
	FRetargetOpOverrides* OpOverrides = FindOpOverrides(InOverrideSetName, InOpName);
	if (!OpOverrides)
	{
		return false;
	}

	FRetargetOpPropertyOverride* PropertyOverride = OpOverrides->FindPropertyOverride(InPropertyPath);
	if (!PropertyOverride)
	{
		return false;
	}

	if (bShouldTransact)
	{
		FScopedTransaction Transaction(LOCTEXT("UpdateOverrideValue", "Edit Override Value"), bShouldTransact);
		Asset->Modify();
	}
	
	const UStruct* BaseStruct = InNewValue.GetStruct();
	const UScriptStruct* ScriptStruct = CastChecked<UScriptStruct>(BaseStruct);
	OpOverrides->UpdateOverrideValue(*PropertyOverride, InNewValue.GetStructMemory(), ScriptStruct);

	if (bShouldTransact)
	{
		PostEditOverrideSets();	
	}
	
	return true;
}

bool UIKRetargeterController::BindPropertyOverrideToCurve(
	const FName& InCurveName,
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("BindPropertyOverrideToCurve"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
		return false;
	}
	
	if (!CanPropertyOverrideBindToCurve(InOpName, InPropertyPath))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("BindPropertyOverrideToCurve"), FString::Printf(TEXT("%s on op %s is not a number, so it cannot be bound to a curve."), *InPropertyPath, *InOpName.ToString()));
		return false; // override type not compatible with curves
	}

	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("BindCurveToProperty", "Edited Property Override Curve Binding"), bShouldTransact);
	Asset->Modify();

	PropertyOverride->SetBoundCurveName(InCurveName);
	PropertyOverride->SetBoundVariableName(NAME_None); // mutually exclusive binding

	PostEditOverrideSets();
	return true;
}

bool UIKRetargeterController::BindPropertyOverrideToVariable(
	const FName InVariableName,
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	using namespace IKRetargeterControllerPrivate;

	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		RefuseMissingPropertyOverride(TEXT("BindPropertyOverrideToVariable"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
		return false;
	}

	FProperty* OverrideProperty = GetPropertyForOverride(InOpName, InPropertyPath);
	if (!OverrideProperty)
	{
		RefuseScriptCall(TEXT("BindPropertyOverrideToVariable"), FString::Printf(TEXT("Op %s has no property at %s."), *InOpName.ToString(), *InPropertyPath));
		return false;
	}

	// user can pass in Name_None to "unbind" a property
	// unless we are unbinding, we must validate compatibility between the overridden property type and the variable type
	if (InVariableName != NAME_None)
	{
		const FProperty* VariableProperty = GetVariableProperty(InVariableName);
		if (!VariableProperty)
		{
			RefuseScriptCall(TEXT("BindPropertyOverrideToVariable"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
			return false; // variable not found with that name
		}

		if (!IsPropertyCompatibleForBinding(OverrideProperty, VariableProperty))
		{
			RefuseScriptCall(TEXT("BindPropertyOverrideToVariable"), FString::Printf(TEXT("The variable %s is a %s, which cannot be bound to %s on op %s, a %s."),
				*InVariableName.ToString(), *VariableProperty->GetCPPType(), *InPropertyPath, *InOpName.ToString(), *OverrideProperty->GetCPPType()));
			return false; // variable type not compatible with override property type
		}
	}

	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("BindVariableToProperty", "Edited Property Override Variable Binding"), bShouldTransact);
	Asset->Modify();

	PropertyOverride->SetBoundVariableName(InVariableName);
	PropertyOverride->SetBoundCurveName(NAME_None); // mutually exclusive binding

	PostEditOverrideSets();
	return true;
}

bool UIKRetargeterController::ClearPropertyOverrideBinding(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const
{
	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("ClearPropertyOverrideBinding"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
		return false; // not found
	}

	if (PropertyOverride->GetBoundCurveName() == NAME_None && PropertyOverride->GetBoundVariableName() == NAME_None)
	{
		return false; // not bound
	}
	
	constexpr bool bShouldTransact = true;
	FScopedTransaction Transaction(LOCTEXT("ClearPropertyBinding", "Clear Override Binding"), bShouldTransact);
	Asset->Modify();
	
	PropertyOverride->SetBoundVariableName(NAME_None);
	PropertyOverride->SetBoundCurveName(NAME_None);

	PostEditOverrideSets();
	return true;
}

bool UIKRetargeterController::CanPropertyOverrideBindToCurve(
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FProperty* OverrideProperty = GetPropertyForOverride(InOpName, InPropertyPath);
	if (!OverrideProperty)
	{
		return false;
	}

	return OverrideProperty->IsA<FNumericProperty>(); // can only bind numeric properties to curves
}

bool UIKRetargeterController::AddPropertyOverrideToOp(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const
{
    FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
    if (!Op)
    {
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AddPropertyOverrideToOp"), FString::Printf(TEXT("Op does not exist: %s."), *InOpName.ToString()));
        return false;
    }

    if (!FindOverrideSet(InOverrideSetName))
    {
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AddPropertyOverrideToOp"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()));
        return false;
    }

    // only the properties the editor offers to override (a path that does not resolve would be stored with no value)
    if (!IKRetargeterControllerPrivate::GetOverridablePropertyPathsOfOp(*Op).Contains(InPropertyPath))
    {
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("AddPropertyOverrideToOp"), FString::Printf(TEXT("Op %s has no property at %s that can be overridden."), *InOpName.ToString(), *InPropertyPath));
        return false;
    }
    
    FRetargetOpOverrides* OpOverrides = AddOpOverrides(InOverrideSetName, InOpName);
    if (!OpOverrides)
    {
	    return false;
    }

    const uint8* SettingsPtr = reinterpret_cast<const uint8*>(Op->GetSettings());
    const UScriptStruct* SettingsStruct = Op->GetSettingsType();

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("AddPropertyOverride", "Added Property Override"), bShouldTransact);
    Asset->Modify();
    
    const bool bWasAdded = OpOverrides->AddPropertyOverride(InPropertyPath, SettingsPtr, SettingsStruct, false);

	PostEditOverrideSets();
    return bWasAdded;
}

bool UIKRetargeterController::RemovePropertyOverrideFromOp(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const
{
    FRetargetOpOverrides* OpOverrides = FindOpOverrides(InOverrideSetName, InOpName);
    if (!OpOverrides || !OpOverrides->HasPropertyOverride(InPropertyPath))
    {
        IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("RemovePropertyOverrideFromOp"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath);
        return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("RemovePropertyOverride", "Removed Property Override"), bShouldTransact);
    Asset->Modify();
    
    const bool bWasRemoved = OpOverrides->RemovePropertyOverride(InPropertyPath);

    // clean up Op entry if no overrides remain
    if (OpOverrides->GetNumPropertyOverrides() == 0)
    {
		RemoveOpOverrides(InOverrideSetName, InOpName);
    }

	PostEditOverrideSets();
    return bWasRemoved;
}

bool UIKRetargeterController::RemoveAllPropertyOverridesFromSet(const FName InOverrideSetName) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("RemoveAllPropertyOverridesFromSet"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()));
        return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("ClearOverrideSet", "Clear Override Set"), bShouldTransact);
    Asset->Modify();

    OverrideSet->OpOverrides.Empty();
    
	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::SetOverrideSetActiveByDefault(const FName InOverrideSetName, const bool bActiveByDefault) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetOverrideSetActiveByDefault"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()));
        return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("SetOverrideSetActive", "Set Override Set Active By Default"), bShouldTransact);
    Asset->Modify();

    OverrideSet->bActiveByDefault = bActiveByDefault;
    
	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::GetOverrideSetActiveByDefault(const FName InOverrideSetName) const
{
    FRetargetOverrideSet* OverrideSet = FindOverrideSet(InOverrideSetName);
    if (!OverrideSet)
    {
        // the override manager polls this from its UI, so only raise (see RefuseScriptCall)
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetOverrideSetActiveByDefault"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()), false);
        return false;
    }
    return OverrideSet->bActiveByDefault;
}

bool UIKRetargeterController::OverrideAllProperties(const FName InOverrideSetName, const FName InOpName) const
{
    FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
    if (!Op)
    {
	    return false;
    }

    TSharedPtr<FRetargetPropertyOverrideNode> RootNode;
    Op->GetOverrideableProperties(RootNode);
    if (!RootNode.IsValid())
    {
	    return false;
    }

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("OverrideAllProperties", "Override All Properties"), bShouldTransact);
    Asset->Modify();
    
    TArray<TSharedPtr<FRetargetPropertyOverrideNode>> NodeStack;
    NodeStack.Push(RootNode);
    while (!NodeStack.IsEmpty())
	{
		TSharedPtr<FRetargetPropertyOverrideNode> CurrentNode = NodeStack.Pop();
		for (const FRetargetPropertyOverrideNode::FRetargetPropertyOverrideEntry& Leaf : CurrentNode->LeafProperties)
		{
			AddPropertyOverrideToOp(InOverrideSetName, InOpName, Leaf.PropertyPath);
		}
		for (TTuple<FName, TSharedPtr<FRetargetPropertyOverrideNode>>& It : CurrentNode->SubNodes)
		{
			NodeStack.Push(It.Value);
		}
	}

	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::OverrideAllEditedProperties(const FName InOverrideSetName, const FName InOpName) const
{
    FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
    if (!Op)
    {
	    return false;
    }

    TSharedPtr<FRetargetPropertyOverrideNode> RootNode;
    Op->GetOverrideableProperties(RootNode);
    if (!RootNode.IsValid())
    {
	    return false;
    }

    const UScriptStruct* SettingsStruct = Op->GetSettingsType();
    uint8* SettingsData = reinterpret_cast<uint8*>(Op->GetSettings());

    constexpr bool bShouldTransact = true;
    FScopedTransaction Transaction(LOCTEXT("OverrideAllEditedProperties", "Override All Edited Properties"), bShouldTransact);
    Asset->Modify();
    
    TArray<TSharedPtr<FRetargetPropertyOverrideNode>> NodeStack;
    NodeStack.Push(RootNode);
	while (!NodeStack.IsEmpty())
	{
		TSharedPtr<FRetargetPropertyOverrideNode> CurrentNode = NodeStack.Pop();
		for (const FRetargetPropertyOverrideNode::FRetargetPropertyOverrideEntry& Leaf : CurrentNode->LeafProperties)
		{
			if (!FRetargetOpPropertyOverride::IsStructPropertyAtDefault(SettingsStruct, SettingsData, Leaf.PropertyPath))
			{
				AddPropertyOverrideToOp(InOverrideSetName, InOpName, Leaf.PropertyPath);    
			}
		}
		for (TTuple<FName, TSharedPtr<FRetargetPropertyOverrideNode>>& It : CurrentNode->SubNodes)
		{
			NodeStack.Push(It.Value);
		}
	}

	PostEditOverrideSets();
    return true;
}

bool UIKRetargeterController::HasPropertyOverride(const FName InOverrideSetName, const FName InOpName, const FString& InPropertyPath) const
{
    if (!FindOverrideSet(InOverrideSetName))
    {
        // the op stack polls this from its UI, so only raise (see RefuseScriptCall)
        IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("HasPropertyOverride"), FString::Printf(TEXT("Override set does not exist: %s."), *InOverrideSetName.ToString()), false);
        return false;
    }
    FRetargetOpOverrides* OpOverrides = FindOpOverrides(InOverrideSetName, InOpName);
    return OpOverrides ? OpOverrides->HasPropertyOverride(InPropertyPath) : false;
}

FName UIKRetargeterController::GetOverrideSetName(const FRetargetOverrideSet* InOverrideSet) const
{
    if (!InOverrideSet)
    {
	    return NAME_None;
    }
    
    for (const TTuple<FName, FRetargetOverrideSet>& It : Asset->OverrideSets)
    {
       if (&It.Value == InOverrideSet)
       {
	       return It.Key;
       }
    }
    return NAME_None;
}

FProperty* UIKRetargeterController::GetPropertyForOverride(const FName InOpName, const FString& InPropertyPath) const
{
	const FIKRetargetOpBase* Op = GetRetargetOpByName(InOpName);
	if (!Op)
	{
		return nullptr; // op not found in stack
	}

	// try to parse the path into segments
	const UScriptStruct* SettingsStruct = Op->GetSettingsType();
	TArray<FRetargetOpPropertyOverride::FPropertySegment> Segments;
	if (!FRetargetOpPropertyOverride::GetSegmentsFromProperyPath(InPropertyPath, SettingsStruct, Segments))
	{
		return nullptr; // the path is broken (ie, that property was not found on the given op settings)
	}

	// get the leaf property
	return FRetargetOpPropertyOverride::GetLeafProperty(Segments);
}

const FRetargetVariableContainer& UIKRetargeterController::GetVariables() const
{
	return Asset->GetVariables();
}

const FProperty* UIKRetargeterController::GetVariableProperty(const FName InVariableName) const
{
	const FRetargetVariableContainer& Variables = Asset->GetVariables();
	const FPropertyBagPropertyDesc* PropertyDesc = Variables.Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		return nullptr;
	}
	
	return PropertyDesc->CachedProperty;
}

bool UIKRetargeterController::IsPropertyCompatibleForBinding(const FProperty* Source, const FProperty* Target)
{
	if (!Source || !Target)
	{
		return false;
	}

	// exact match (handles structs, objects, enums)
	if (Source->SameType(Target))
	{
		return true;
	}

	// numeric cross-compatibility (float <-> double)
	if (Source->IsA<FNumericProperty>() && Target->IsA<FNumericProperty>())
	{
		const FNumericProperty* SourceNumeric = CastField<FNumericProperty>(Source);
		const FNumericProperty* TargetNumeric = CastField<FNumericProperty>(Target);

		// allow any float type to any float type
		if (SourceNumeric->IsFloatingPoint() && TargetNumeric->IsFloatingPoint())
		{
			return true;
		}

		// allow any int type to any int type (int, int32, uint32 etc)
		if (SourceNumeric->IsInteger() && TargetNumeric->IsInteger())
		{
			return true;
		}
	}

	return false;
};

FName UIKRetargeterController::GetVariableBoundToPropertyOverride(
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		// the override customization polls this from its UI, so only raise (see RefuseScriptCall)
		IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("GetVariableBoundToPropertyOverride"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath, false);
		return NAME_None; // no override found
	}

	return PropertyOverride->GetBoundVariableName();
}

FName UIKRetargeterController::GetCurveBoundToPropertyOverride(
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		// the override customization polls this from its UI, so only raise (see RefuseScriptCall)
		IKRetargeterControllerPrivate::RefuseMissingPropertyOverride(TEXT("GetCurveBoundToPropertyOverride"), FindOverrideSet(InOverrideSetName) != nullptr, InOverrideSetName, InOpName, InPropertyPath, false);
		return NAME_None; // no override found
	}
	
	return PropertyOverride->GetBoundCurveName();
}

bool UIKRetargeterController::GetPropertyOverrideHasBinding(
	const FName InOverrideSetName,
	const FName InOpName,
	const FString& InPropertyPath) const
{
	FRetargetOpPropertyOverride* PropertyOverride = FindPropertyOverride(InOverrideSetName, InOpName, InPropertyPath);
	if (!PropertyOverride)
	{
		return false; // no override found
	}

	return PropertyOverride->GetBoundVariableName() != NAME_None || PropertyOverride->GetBoundCurveName() != NAME_None;
}

FName UIKRetargeterController::AddNewVariable(const FName InVariableName) const
{
	FRetargetVariableContainer& Container = GetAsset()->GetVariables();
	
	auto GetSafeNewVariableName = [Container, InVariableName]() -> FName
	{
		// sanitize
		FName SanitizedBase = FInstancedPropertyBag::SanitizePropertyName(InVariableName);
		if (SanitizedBase == NAME_None)
		{
			SanitizedBase = TEXT("NewVar");
		}

		// make unique
		FName NewName = SanitizedBase;
		int32 Suffix = 0;
		while (Container.Bag.FindPropertyDescByName(NewName) != nullptr)
		{
			Suffix++;
			NewName = FName(*FString::Printf(TEXT("%s_%d"), *SanitizedBase.ToString(), Suffix));
		}

		return NewName;
	};

	FScopedTransaction Transaction(LOCTEXT("AddVariable", "Add Retarget Variable"));
	Asset->Modify();

	// get a unique and sanitized name
	FName NewName = GetSafeNewVariableName();
	// add as float by default
	Container.Bag.AddProperty(NewName, EPropertyBagPropertyType::Float);

	Asset->OverridesVersion++;
	VariablesModified.Broadcast();
	return NewName;
}

bool UIKRetargeterController::DeleteVariable(const FName InVariableName) const
{
	if (!GetVariableExists(InVariableName))
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("DeleteVariable"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return false;
	}
	
	FScopedTransaction Transaction(LOCTEXT("DeleteVar", "Delete Variable"));
	Asset->Modify();

	EPropertyBagAlterationResult Result = Asset->GetVariables().Bag.RemovePropertyByName(InVariableName);

	// remove any bindings
	IterateAllOverrides([InVariableName](FRetargetOpPropertyOverride& PropertyOverride)
	{
		if (PropertyOverride.GetBoundVariableName() == InVariableName)
		{
			PropertyOverride.SetBoundVariableName(NAME_None);
		}
	});

	Asset->OverridesVersion++;
	VariablesModified.Broadcast();
	return Result == EPropertyBagAlterationResult::Success;
}

bool UIKRetargeterController::RenameVariable(const FName InVariableName, const FName InNewName) const
{
	using namespace IKRetargeterControllerPrivate;

	if (!GetVariableExists(InVariableName))
	{
		RefuseScriptCall(TEXT("RenameVariable"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return false;
	}

	if (InNewName.IsNone())
	{
		RefuseScriptCall(TEXT("RenameVariable"), TEXT("None is not a valid variable name."));
		return false;
	}

	// clean up the name the way the property bag does (spaces and other invalid characters become underscores, as typing in the Variables
	// tab always did), and use the cleaned name for both the rename and the bindings
	const FName NewName = FInstancedPropertyBag::SanitizePropertyName(InNewName);
	if (NewName.IsEqual(InVariableName, ENameCase::CaseSensitive))
	{
		return true; // already has that name
	}

	// the property bag compares names without case, so it cannot rename a variable to a change of case only
	if (NewName.IsEqual(InVariableName))
	{
		RefuseScriptCall(TEXT("RenameVariable"), FString::Printf(TEXT("%s only changes the case of %s, and variable names ignore case."), *NewName.ToString(), *InVariableName.ToString()));
		return false;
	}

	// check the new name before changing anything, so that a refused rename leaves the bindings alone
	if (GetVariableExists(NewName))
	{
		RefuseScriptCall(TEXT("RenameVariable"), FString::Printf(TEXT("There is already a variable named %s."), *NewName.ToString()));
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RenameVar", "Rename Variable"));
	Asset->Modify();

	EPropertyBagAlterationResult Result = Asset->GetVariables().Bag.RenameProperty(InVariableName, NewName);
	if (Result != EPropertyBagAlterationResult::Success)
	{
		RefuseScriptCall(TEXT("RenameVariable"), FString::Printf(TEXT("The variable %s could not be renamed to %s."), *InVariableName.ToString(), *NewName.ToString()));
		return false;
	}

	// update any bindings using the old name
	IterateAllOverrides([InVariableName, NewName](FRetargetOpPropertyOverride& PropertyOverride)
	{
		if (PropertyOverride.GetBoundVariableName() == InVariableName)
		{
			PropertyOverride.SetBoundVariableName(NewName);
		}
	});

	Asset->OverridesVersion++;
	VariablesModified.Broadcast();
	return true;
}

bool UIKRetargeterController::SetVariableType(const FName InVariableName, const FEdGraphPinType& InNewPinType) const
{
	const FPropertyBagPropertyDesc* PropertyDesc = Asset->GetVariables().Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		return false;
	}

	FPropertyBagPropertyDesc NewDesc = *PropertyDesc;
	UE::StructUtils::SetPropertyDescFromPin(NewDesc, InNewPinType);
	return ApplyVariablePropertyDesc(InVariableName, NewDesc);
}

bool UIKRetargeterController::ApplyVariablePropertyDesc(const FName InVariableName, const FPropertyBagPropertyDesc& InNewDesc) const
{
	FScopedTransaction Transaction(LOCTEXT("ChangeType", "Change Variable Type"));
	Asset->Modify();

	// modify the type for this variable
	FRetargetVariableContainer& Container = Asset->GetVariables();
	Container.Bag.AddProperties({ InNewDesc });

	// changing the variable type potentially makes it's bindings incompatible
	const FProperty* NewVariableProperty = GetVariableProperty(InVariableName);
	for (TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : Asset->OverrideSets)
	{
		for (FRetargetOpOverrides& OpOverrides : OverrideSetPair.Value.OpOverrides)
		{
			for (FRetargetOpPropertyOverride& PropertyOverride : OpOverrides.PropertyOverrides)
			{
				if (PropertyOverride.GetBoundVariableName() != InVariableName)
				{
					continue;
				}

				FProperty* OverrideProperty = GetPropertyForOverride(OpOverrides.OpName, PropertyOverride.GetPropertyPath());
				if (!IsPropertyCompatibleForBinding(NewVariableProperty, OverrideProperty))
				{
					// variable type no longer compatible with override property type
					PropertyOverride.SetBoundVariableName(NAME_None);
				}
			}
		}
	}

	Asset->OverridesVersion++;
	VariablesModified.Broadcast();
	return true;
}

TArray<FName> UIKRetargeterController::GetVariableNames() const
{
	TArray<FName> VariableNames;
	if (const UPropertyBag* BagStruct = Asset->GetVariables().Bag.GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
		{
			VariableNames.Add(Desc.Name);
		}
	}
	return VariableNames;
}

EPropertyBagPropertyType UIKRetargeterController::GetVariableValueType(const FName InVariableName) const
{
	const FPropertyBagPropertyDesc* PropertyDesc = Asset->GetVariables().Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetVariableValueType"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return EPropertyBagPropertyType::None;
	}

	return PropertyDesc->ValueType;
}

UObject* UIKRetargeterController::GetVariableValueTypeObject(const FName InVariableName) const
{
	const FPropertyBagPropertyDesc* PropertyDesc = Asset->GetVariables().Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetVariableValueTypeObject"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return nullptr;
	}

	return const_cast<UObject*>(PropertyDesc->ValueTypeObject.Get());
}

bool UIKRetargeterController::SetVariableValueType(const FName InVariableName, const EPropertyBagPropertyType InValueType, UObject* InValueTypeObject) const
{
	using namespace IKRetargeterControllerPrivate;

	const FPropertyBagPropertyDesc* PropertyDesc = Asset->GetVariables().Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		RefuseScriptCall(TEXT("SetVariableValueType"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return false;
	}

	// enum, struct and class types need the object that completes them, and the other types take none
	const FString TypeName = StaticEnum<EPropertyBagPropertyType>()->GetNameStringByValue(static_cast<int64>(InValueType));
	const UClass* TypeObjectClass = nullptr;
	switch (InValueType)
	{
	case EPropertyBagPropertyType::None:
	case EPropertyBagPropertyType::Count:
		RefuseScriptCall(TEXT("SetVariableValueType"), FString::Printf(TEXT("%s is not a variable type."), *TypeName));
		return false;
	case EPropertyBagPropertyType::Enum:
		TypeObjectClass = UEnum::StaticClass();
		break;
	case EPropertyBagPropertyType::Struct:
		TypeObjectClass = UScriptStruct::StaticClass();
		break;
	case EPropertyBagPropertyType::Object:
	case EPropertyBagPropertyType::SoftObject:
	case EPropertyBagPropertyType::Class:
	case EPropertyBagPropertyType::SoftClass:
		TypeObjectClass = UClass::StaticClass();
		break;
	default:
		break;
	}

	if (TypeObjectClass && !(InValueTypeObject && InValueTypeObject->IsA(TypeObjectClass)))
	{
		RefuseScriptCall(TEXT("SetVariableValueType"), FString::Printf(TEXT("A variable of type %s needs a %s to complete its type."), *TypeName, *TypeObjectClass->GetName()));
		return false;
	}

	if (!TypeObjectClass && InValueTypeObject)
	{
		RefuseScriptCall(TEXT("SetVariableValueType"), FString::Printf(TEXT("A variable of type %s takes no type object, and %s was given."), *TypeName, *InValueTypeObject->GetName()));
		return false;
	}

	if (!CheckTypeObjectVisible(TEXT("SetVariableValueType"), InValueTypeObject))
	{
		return false;
	}

	// the editor's variable type picker only offers the types the asset reference filter allows; the type object the variable already has is
	// not checked again (the type object is not held by a property, so the filter is asked with no property flags)
	if (InValueTypeObject != PropertyDesc->ValueTypeObject
		&& !CheckAssetReference(TEXT("SetVariableValueType"), Asset, InValueTypeObject, EAssetReferenceFilterProperties::None))
	{
		return false;
	}

	FPropertyBagPropertyDesc NewDesc = *PropertyDesc;
	NewDesc.ValueType = InValueType;
	NewDesc.ValueTypeObject = InValueTypeObject;
	NewDesc.ContainerTypes = FPropertyBagContainerTypes();
	return ApplyVariablePropertyDesc(InVariableName, NewDesc);
}

bool UIKRetargeterController::SetVariableContainerType(
	const FName InVariableName,
	const EPropertyBagContainerType InContainerType,
	const EPropertyBagPropertyType InMapKeyType,
	UObject* InMapKeyTypeObject) const
{
	using namespace IKRetargeterControllerPrivate;
	static const TCHAR* FunctionName = TEXT("SetVariableContainerType");

	const FPropertyBagPropertyDesc* PropertyDesc = Asset->GetVariables().Bag.FindPropertyDescByName(InVariableName);
	if (!PropertyDesc)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return false;
	}

	const UEnum* TypeEnum = StaticEnum<EPropertyBagPropertyType>();
	if (InContainerType >= EPropertyBagContainerType::Count)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("%s is not a container type."), *StaticEnum<EPropertyBagContainerType>()->GetNameStringByValue(static_cast<int64>(InContainerType))));
		return false;
	}

	// only a map has keys
	const bool bIsMap = InContainerType == EPropertyBagContainerType::Map;
	if (!bIsMap && InMapKeyTypeObject)
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("Only a Map takes a key type object, and %s was given."), *InMapKeyTypeObject->GetName()));
		return false;
	}

	// a set's values and a map's keys are hashed, as the property bag requires
	auto CanBeHashed = [](const EPropertyBagPropertyType InType, const UObject* InTypeObject)
	{
		if (InType == EPropertyBagPropertyType::Bool || InType == EPropertyBagPropertyType::Text)
		{
			return false;
		}
		if (InType == EPropertyBagPropertyType::Struct)
		{
			const UScriptStruct* Struct = Cast<UScriptStruct>(InTypeObject);
			return Struct && Struct->GetCppStructOps() && Struct->GetCppStructOps()->HasGetTypeHash();
		}
		return true;
	};
	if (InContainerType == EPropertyBagContainerType::Set && !CanBeHashed(PropertyDesc->ValueType, PropertyDesc->ValueTypeObject))
	{
		RefuseScriptCall(FunctionName, FString::Printf(TEXT("The variable %s cannot be a Set: a Set needs values that can be hashed, and %s values cannot be (change its type with SetVariableValueType first)."),
			*InVariableName.ToString(), *TypeEnum->GetNameStringByValue(static_cast<int64>(PropertyDesc->ValueType))));
		return false;
	}

	if (bIsMap)
	{
		const FString KeyTypeName = TypeEnum->GetNameStringByValue(static_cast<int64>(InMapKeyType));
		if (InMapKeyType == EPropertyBagPropertyType::None || InMapKeyType >= EPropertyBagPropertyType::Count)
		{
			RefuseScriptCall(FunctionName, FString::Printf(TEXT("A Map needs a key type, and %s is not a type."), *KeyTypeName));
			return false;
		}

		// enum, struct and class key types need the object that completes them, and the other types take none
		const UClass* KeyTypeObjectClass = nullptr;
		switch (InMapKeyType)
		{
		case EPropertyBagPropertyType::Enum:
			KeyTypeObjectClass = UEnum::StaticClass();
			break;
		case EPropertyBagPropertyType::Struct:
			KeyTypeObjectClass = UScriptStruct::StaticClass();
			break;
		case EPropertyBagPropertyType::Object:
		case EPropertyBagPropertyType::SoftObject:
		case EPropertyBagPropertyType::Class:
		case EPropertyBagPropertyType::SoftClass:
			KeyTypeObjectClass = UClass::StaticClass();
			break;
		default:
			break;
		}
		if (KeyTypeObjectClass && !(InMapKeyTypeObject && InMapKeyTypeObject->IsA(KeyTypeObjectClass)))
		{
			RefuseScriptCall(FunctionName, FString::Printf(TEXT("A key of type %s needs a %s to complete its type."), *KeyTypeName, *KeyTypeObjectClass->GetName()));
			return false;
		}
		if (!KeyTypeObjectClass && InMapKeyTypeObject)
		{
			RefuseScriptCall(FunctionName, FString::Printf(TEXT("A key of type %s takes no type object, and %s was given."), *KeyTypeName, *InMapKeyTypeObject->GetName()));
			return false;
		}
		if (!CanBeHashed(InMapKeyType, InMapKeyTypeObject))
		{
			RefuseScriptCall(FunctionName, FString::Printf(TEXT("%s cannot be the key type of a Map: a Map needs keys that can be hashed."), *KeyTypeName));
			return false;
		}

		// as for the variable's own type object (see SetVariableValueType)
		if (!CheckTypeObjectVisible(FunctionName, InMapKeyTypeObject))
		{
			return false;
		}
		if (InMapKeyTypeObject != PropertyDesc->KeyTypeObject
			&& !CheckAssetReference(FunctionName, Asset, InMapKeyTypeObject, EAssetReferenceFilterProperties::None))
		{
			return false;
		}
	}

	FPropertyBagPropertyDesc NewDesc = *PropertyDesc;
	NewDesc.ContainerTypes = InContainerType == EPropertyBagContainerType::None ? FPropertyBagContainerTypes() : FPropertyBagContainerTypes(InContainerType);
	NewDesc.KeyType = bIsMap ? InMapKeyType : EPropertyBagPropertyType::None;
	NewDesc.KeyTypeObject = bIsMap ? InMapKeyTypeObject : nullptr;
	if (NewDesc.ContainerTypes == PropertyDesc->ContainerTypes && NewDesc.KeyType == PropertyDesc->KeyType && NewDesc.KeyTypeObject == PropertyDesc->KeyTypeObject)
	{
		return true; // already holds that container
	}
	return ApplyVariablePropertyDesc(InVariableName, NewDesc);
}

FString UIKRetargeterController::GetVariableDefaultValue(const FName InVariableName) const
{
	const TValueOrError<FString, EPropertyBagResult> Value = Asset->GetVariables().Bag.GetValueSerializedString(InVariableName);
	if (!Value.HasValue())
	{
		IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetVariableDefaultValue"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return FString();
	}

	return Value.GetValue();
}

bool UIKRetargeterController::SetVariableDefaultValue(const FName InVariableName, const FString& InValue) const
{
	using namespace IKRetargeterControllerPrivate;

	const FProperty* VariableProperty = GetVariableProperty(InVariableName);
	if (!VariableProperty)
	{
		RefuseScriptCall(TEXT("SetVariableDefaultValue"), FString::Printf(TEXT("Variable does not exist: %s."), *InVariableName.ToString()));
		return false;
	}

	// before the text is imported, which loads the assets it names
	if (!CheckAssetPathsInTextVisible(TEXT("SetVariableDefaultValue"), *VariableProperty, InValue))
	{
		return false;
	}

	if (!IsTextAValueOfProperty(*VariableProperty, InValue))
	{
		RefuseScriptCall(TEXT("SetVariableDefaultValue"), FString::Printf(TEXT("\"%s\" is not a value of the variable %s, which is a %s."), *InValue, *InVariableName.ToString(), *VariableProperty->GetCPPType()));
		return false;
	}

	const TValueOrError<FString, EPropertyBagResult> CurrentValue = Asset->GetVariables().Bag.GetValueSerializedString(InVariableName);
	const FProperty* VariablesProperty = UIKRetargeter::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UIKRetargeter, Variables));
	if (!CheckAssetReferencesInText(TEXT("SetVariableDefaultValue"), Asset, *VariableProperty, MakeArrayView(&VariablesProperty, VariablesProperty ? 1 : 0),
		InValue, CurrentValue.HasValue() ? CurrentValue.GetValue() : FString()))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetVariableDefault", "Set Variable Default Value"));
	Asset->Modify();

	if (Asset->GetVariables().Bag.SetValueSerializedString(InVariableName, InValue) != EPropertyBagResult::Success)
	{
		RefuseScriptCall(TEXT("SetVariableDefaultValue"), FString::Printf(TEXT("The variable %s could not be set to \"%s\"."), *InVariableName.ToString(), *InValue));
		return false;
	}

	Asset->OverridesVersion++;
	VariablesModified.Broadcast();
	return true;
}

bool UIKRetargeterController::GetVariableExists(const FName InVariableName) const
{
	const FRetargetVariableContainer& Variables = Asset->GetVariables();
	const FPropertyBagPropertyDesc* PropertyDesc = Variables.Bag.FindPropertyDescByName(InVariableName);
	return PropertyDesc != nullptr;
}

void UIKRetargeterController::IterateAllOverrides(const TFunctionRef<void(FRetargetOpPropertyOverride&)>& InVisitor) const
{
	for (TTuple<FName, FRetargetOverrideSet>& OverrideSetPair : Asset->OverrideSets)
	{
		for (FRetargetOpOverrides& OpOverrides : OverrideSetPair.Value.OpOverrides)
		{
			for (FRetargetOpPropertyOverride& PropertyOverride : OpOverrides.PropertyOverrides)
			{
				InVisitor(PropertyOverride);
			}
		}
	}
}

void UIKRetargeterController::PostEditOverrideSets() const
{
	// Ensure all sets have unique DisplayOrders. Sets from assets created before this fix
	// will all have DisplayOrder=0 (the default), which causes an unstable sort and
	// effectively alphabetical ordering. Normalize them now, grouped by parent.
	{
		TMap<FName, TArray<FName>> SiblingGroups;
		for (const TTuple<FName, FRetargetOverrideSet>& Entry : Asset->GetOverrideSets())
		{
			SiblingGroups.FindOrAdd(Entry.Value.ParentName).Add(Entry.Key);
		}

		for (TTuple<FName, TArray<FName>>& Group : SiblingGroups)
		{
			TSet<int32> SeenOrders;
			bool bHasDuplicates = false;
			for (const FName& SetName : Group.Value)
			{
				if (const FRetargetOverrideSet* Set = FindOverrideSet(SetName))
				{
					if (SeenOrders.Contains(Set->DisplayOrder))
					{
						bHasDuplicates = true;
						break;
					}
					SeenOrders.Add(Set->DisplayOrder);
				}
			}

			if (bHasDuplicates)
			{
				// Sort by DisplayOrder first, then name as a stable tiebreaker,
				// then reassign sequential values.
				Group.Value.Sort([this](const FName& A, const FName& B)
				{
					const FRetargetOverrideSet* SetA = FindOverrideSet(A);
					const FRetargetOverrideSet* SetB = FindOverrideSet(B);
					if (SetA && SetB && SetA->DisplayOrder != SetB->DisplayOrder)
					{
						return SetA->DisplayOrder < SetB->DisplayOrder;
					}
					return A.LexicalLess(B);
				});

				for (int32 Index = 0; Index < Group.Value.Num(); ++Index)
				{
					if (FRetargetOverrideSet* Set = const_cast<FRetargetOverrideSet*>(FindOverrideSet(Group.Value[Index])))
					{
						Set->DisplayOrder = Index;
					}
				}
			}
		}
	}

	// informs any attached runtime processors to rebuild their override cache
	Asset->OverridesVersion++;
	// informs editor to refresh the override UI
	OverrideSetsModified.Broadcast();
}

//
// BEGIN DEPRECATED API
//
PRAGMA_DISABLE_DEPRECATION_WARNINGS

namespace IKRetargeterControllerPrivate
{
	// The deprecated root settings were replaced by the Pelvis Motion op, which has more settings (and separate local and global offsets),
	// so a deprecated call is refused with a reason that names the op controller call to use instead, and the Pelvis Motion op if there is one.
	static FString GetRootSettingsRefusal(const UIKRetargeterController* InController, const bool bIsSetter)
	{
		FString Reason = FString::Printf(
			TEXT("Root settings are deprecated and have no effect on the retargeter; the Pelvis Motion op replaced them. Call GetOpController(OpIndex) for the Pelvis Motion op, then %s on the controller it returns (in Python, get_op_controller(op_index).%s)."),
			bIsSetter ? TEXT("SetSettings(Settings)") : TEXT("GetSettings()"),
			bIsSetter ? TEXT("set_settings(settings)") : TEXT("get_settings()"));

		for (int32 OpIndex = 0; OpIndex < InController->GetNumRetargetOps(); ++OpIndex)
		{
			const FIKRetargetOpBase* Op = InController->GetRetargetOpByIndex(OpIndex);
			if (Op && Op->GetType() == FIKRetargetPelvisMotionOp::StaticStruct())
			{
				Reason += FString::Printf(TEXT(" This retargeter's Pelvis Motion op is %s, at index %d."), *Op->GetName().ToString(), OpIndex);
				return Reason;
			}
		}

		Reason += FString::Printf(TEXT(" This retargeter has no Pelvis Motion op; add one with AddRetargetOp(\"%s\") (in Python, add_retarget_op)."), *FIKRetargetPelvisMotionOp::StaticStruct()->GetPathName());
		return Reason;
	}

	static const TCHAR* GlobalSettingsRefusal = TEXT("Global settings are deprecated and have no effect on the retargeter; the Pelvis Motion, FK Chains, IK Chains, Stride Warping and Scale Source ops replaced them. Call SetRetargetOpEnabled(OpIndex, bIsEnabled) to turn an op on or off, and GetOpController(OpIndex) to edit its settings (in Python, set_retarget_op_enabled(op_index, is_enabled) and get_op_controller(op_index)).");

	static const TCHAR* ChainSettingsRefusal = TEXT("Retarget chain settings are deprecated and have no effect on the retargeter; each op that works on chains (FK Chains, IK Chains, Speed Planting, Stride Warping, Align Pole Vector) has its own. Call GetOpController(OpIndex) for the op, then edit its chain settings on the controller it returns (in Python, get_op_controller(op_index)).");
}

FTargetRootSettings UIKRetargeterController::GetRootSettings() const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetRootSettings"), IKRetargeterControllerPrivate::GetRootSettingsRefusal(this, false));
	return GetAsset()->GetRootSettingsUObject()->Settings;
}

void UIKRetargeterController::SetRootSettings(const FTargetRootSettings& RootSettings) const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetRootSettings"), IKRetargeterControllerPrivate::GetRootSettingsRefusal(this, true));
}

FRetargetGlobalSettings UIKRetargeterController::GetGlobalSettings() const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetGlobalSettings"), IKRetargeterControllerPrivate::GlobalSettingsRefusal);
	return GetAsset()->GetGlobalSettingsUObject()->Settings;
}

void UIKRetargeterController::SetGlobalSettings(const FRetargetGlobalSettings& GlobalSettings) const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetGlobalSettings"), IKRetargeterControllerPrivate::GlobalSettingsRefusal);
}

FTargetChainSettings UIKRetargeterController::GetRetargetChainSettings(const FName& TargetChainName) const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetRetargetChainSettings"), IKRetargeterControllerPrivate::ChainSettingsRefusal);

	const URetargetChainSettings* ChainSettings = GetChainSettings(TargetChainName);
	if (!ChainSettings)
	{
		return FTargetChainSettings();
	}

	return ChainSettings->Settings;
}

bool UIKRetargeterController::SetRetargetChainSettings(const FName& TargetChainName, const FTargetChainSettings& Settings) const
{
	FScopeLock Lock(&ControllerLock);
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("SetRetargetChainSettings"), IKRetargeterControllerPrivate::ChainSettingsRefusal);
	return false;
}

const TArray<URetargetChainSettings*>& UIKRetargeterController::GetAllChainSettings() const
{
	IKRetargeterControllerPrivate::RefuseScriptCall(TEXT("GetAllChainSettings"), IKRetargeterControllerPrivate::ChainSettingsRefusal);
	return Asset->ChainSettings_DEPRECATED;
}

URetargetChainSettings* UIKRetargeterController::GetChainSettings(const FName& TargetChainName) const
{
	for (URetargetChainSettings* ChainMap : Asset->ChainSettings_DEPRECATED)
	{
		if (ChainMap->TargetChain == TargetChainName)
		{
			return ChainMap;
		}
	}

	return nullptr;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
//
// END DEPRECATED API
//

#undef LOCTEXT_NAMESPACE

