// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/RigVMClassSettingsDetailCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "RigVMPythonLogDetails.h"
#include "StructUtils/PropertyBag.h"
#include "Editor/RigVMEditor.h"
#include "Editor/SRigVMDetailsInspector.h"

#define LOCTEXT_NAMESPACE "RigVMClassSettingsDetailCustomization"

TSharedRef<IDetailCustomization> FRigVMClassSettingsDetailCustomization::MakeInstance(TSharedPtr<IRigVMEditor> InEditor)
{
	if (InEditor.IsValid())
	{
		if (FRigVMEditorAssetInterfacePtr Blueprint = InEditor->GetRigVMAssetInterface())
		{
			return MakeShareable(new FRigVMClassSettingsDetailCustomization(InEditor, Blueprint));
		}
	}

	return MakeShareable(new FRigVMClassSettingsDetailCustomization((TSharedPtr<IRigVMEditor>)nullptr, FRigVMEditorAssetInterfacePtr(nullptr)));
}

FRigVMClassSettingsDetailCustomization::FRigVMClassSettingsDetailCustomization(TSharedPtr<IRigVMEditor> InEditor, FRigVMEditorAssetInterfacePtr Asset)
		: EditorPtr(InEditor)
		, AssetPtr(Asset)
{}

void FRigVMClassSettingsDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	TSharedPtr<IRigVMEditor> Editor = EditorPtr.Pin();
	if (!Editor.IsValid())
	{
		return;
	}

	TStrongObjectPtr<UObject> AssetObj = AssetPtr.GetWeakObjectPtr().Pin();
	FRigVMEditorAssetInterfacePtr Asset;
	if (AssetObj.IsValid())
	{
		Asset = AssetObj.Get();
	}
	else
	{
		return;
	}

	if (Editor->IsDetailsPanelEditingClassDefaults())
	{
		CustomizeDefaults(DetailLayout, Editor, Asset);
	}
	else
	{
		CustomizeSettings(DetailLayout, Editor, Asset);
	}

	if (TSharedPtr<class SRigVMDetailsInspector> Inspector = Editor->GetRigVMInspector())
	{
		TSharedPtr<IDetailsView> DetailsView;
		DetailsView = Editor->GetRigVMInspector()->GetPropertyView();

		if (DetailsView.IsValid())
		{
			DetailsView->OnFinishedChangingProperties().AddSP(this, &FRigVMClassSettingsDetailCustomization::OnFinishedChangingSettings);
		}
	}
}

void FRigVMClassSettingsDetailCustomization::CustomizeSettings(IDetailLayoutBuilder& DetailLayout, TSharedPtr<IRigVMEditor> Editor, FRigVMEditorAssetInterfacePtr Asset)
{
	if (Editor->HasClassDefaults())
	{
		DetailLayout.HideCategory(TEXT("Default"));
	}

	// Rig Graph Display Settings
	IDetailCategoryBuilder& UserInterfaceCategory = DetailLayout.EditCategory("User Interface", LOCTEXT("UserInterfaceCategory", "User Interface"));
	{
		FAddPropertyParams AddPropertyParams;
		UserInterfaceCategory.AddExternalObjectProperty({Asset.GetObject()}, GET_MEMBER_NAME_CHECKED(URigVMEditorAsset, GraphDisplaySettings), EPropertyLocation::Default, AddPropertyParams);
	}

	// VM
	IDetailCategoryBuilder& VMCategory = DetailLayout.EditCategory("VM", LOCTEXT("VMCategory", "VM"));
	{
		// VMCompile Settings
		{
			FAddPropertyParams AddPropertyParams;
			VMCategory.AddExternalObjectProperty({Asset.GetObject()}, GET_MEMBER_NAME_CHECKED(URigVMEditorAsset, CompileSettings), EPropertyLocation::Default, AddPropertyParams);
		}
	}

	// Imports (Default Namespaces, Imported Namespaces)
	
	// Python Log Settings (Copy Python Script, Run Python Context)
	IDetailCategoryBuilder& PythonCategory = DetailLayout.EditCategory("Python", LOCTEXT("PythonCategory", "Python"));
	{
		PythonCategory.AddCustomRow(LOCTEXT("PythonButtons", "Python"))
		[
			SNew(SRigVMPythonLogDetails, Asset)
		];
	}
}

void FRigVMClassSettingsDetailCustomization::CustomizeDefaults(IDetailLayoutBuilder& DetailLayout, TSharedPtr<IRigVMEditor> Editor, FRigVMEditorAssetInterfacePtr Asset)
{
	DetailLayout.HideCategory(TEXT("VM"));
	DetailLayout.HideCategory(TEXT("Variant"));
	DetailLayout.HideCategory(TEXT("Dependencies"));

	IDetailCategoryBuilder& VariablesCategory = DetailLayout.EditCategory("Variables", LOCTEXT("VariablesCategory", "Variables"));
	if (FRigVMPropertyBag* InstancedPropertyBag = Asset->GetVariablesPropertyBag())
	{
		FStructView StructView = InstancedPropertyBag->GetMutableValue();
		const UPropertyBag* BagStruct = InstancedPropertyBag->GetPropertyBagStruct();
		if (StructView.IsValid() && BagStruct)
		{
			TSharedRef<FStructOnScope> StructOnScope = MakeShared<FStructOnScope>(
				StructView.GetScriptStruct(),
				StructView.GetMemory()
				);

			for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
			{
				FAddPropertyParams Params;
				Params.HideRootObjectNode(true);
				Params.ForceShowProperty();
				VariablesCategory.AddExternalStructureProperty(StructOnScope, Desc.Name, EPropertyLocation::Default, Params);
			}
		}
	}
}

void FRigVMClassSettingsDetailCustomization::OnFinishedChangingSettings(const FPropertyChangedEvent& PropertyChangedEvent)
{
	TSharedPtr<IRigVMEditor> Editor = EditorPtr.Pin();
	if (!Editor)
	{
		return;
	}

	TStrongObjectPtr<UObject> AssetObj = AssetPtr.GetWeakObjectPtr().Pin();
	if (!AssetObj)
	{
		return;
	}

	if (FRigVMEditorAssetInterfacePtr Asset = AssetObj.Get())
	{
		Asset->MarkAssetAsModified();
		Asset->RecompileVM();
	}
}

#undef LOCTEXT_NAMESPACE
