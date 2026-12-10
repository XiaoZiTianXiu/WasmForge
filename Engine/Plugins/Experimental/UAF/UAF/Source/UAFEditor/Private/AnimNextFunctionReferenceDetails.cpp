// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextFunctionReferenceDetails.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Common/SRigVMFunctionPicker.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Modules/ModuleManager.h"
#include "PropertyHandle.h"
#include "RigVMModel/RigVMController.h"
#include "ScopedTransaction.h"
#include "UAFCompilationScope.h"
#include "UncookedOnlyUtils.h"
#include "Widgets/Text/STextBlock.h"
#include "Workspace/AnimNextWorkspaceFactory.h"

#define LOCTEXT_NAMESPACE "AnimNextFunctionReferenceDetails"

namespace UE::UAF::Editor
{

void FAnimNextFunctionReferenceDetails::CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	using namespace UE::UAF::UncookedOnly;

	PropertyHandle = InPropertyHandle;

	TArray<TWeakObjectPtr<UObject>> Objects = InCustomizationUtils.GetPropertyUtilities()->GetSelectedObjects();
	UObject* SelectedObject = Objects.Num() ? Objects[0].Get() : nullptr;
	UUAFRigVMAsset* CurrentAsset = SelectedObject ? SelectedObject->GetTypedOuter<UUAFRigVMAsset>() : nullptr;

	// FilterAssets only populated when we have a UAF outer; otherwise the picker shows all public exports across the registry.
	FilterAssets.Reset();
	if (CurrentAsset)
	{
		FilterAssets.Add(CurrentAsset);
		for (const UUAFRigVMAsset* Referenced : CurrentAsset->GetReferencedVariableAssets())
		{
			FilterAssets.AddUnique(Referenced);
		}
	}

	const bool bHasContext = (CurrentAsset != nullptr);

	auto OnFunctionPicked = [this, WeakCurrentAsset = TWeakObjectPtr<UUAFRigVMAsset>(CurrentAsset)](const FRigVMGraphFunctionHeader& InFunctionHeader)
	{
		UUAFRigVMAsset* CurrentAsset = WeakCurrentAsset.Get();
		FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_FunctionPicked", "Modified Asset Function Reference"), CurrentAsset ? MakeConstArrayView({ CurrentAsset }) : TConstArrayView<UUAFRigVMAsset*>());

		FScopedTransaction Transaction(LOCTEXT("SetFunctionTransaction", "Set Function"));

		PropertyHandle->NotifyPreChange();
		PropertyHandle->EnumerateRawData([&InFunctionHeader](void* InRawData, const int32 InDataIndex, const int32 InNumDatas)
		{
			FAnimNextFunctionReference* Ref = static_cast<FAnimNextFunctionReference*>(InRawData);
			if (InFunctionHeader.IsValid())
			{
				const UObject* HostAsset = InFunctionHeader.GetFunctionHostObject().GetObject();
				UUAFRigVMAsset* RigVMAsset = HostAsset ? HostAsset->GetTypedOuter<UUAFRigVMAsset>() : nullptr;
				*Ref = RigVMAsset ? FAnimNextFunctionReference::FromHeader(InFunctionHeader, RigVMAsset) : FAnimNextFunctionReference();
			}
			else
			{
				Ref->Reset();
			}
			return true;
		});
		PropertyHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
		PropertyHandle->NotifyFinishedChangingProperties();
	};

	auto OnNewFunction = [this, WeakCurrentAsset = TWeakObjectPtr<UUAFRigVMAsset>(CurrentAsset), OnFunctionPicked]()
	{
		UUAFRigVMAsset* CurrentAsset = WeakCurrentAsset.Get();
		if (CurrentAsset == nullptr)
		{
			return;
		}

		UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(CurrentAsset);
		URigVMLibraryNode* NewFunction = nullptr;
		{
			FCompilationScope CompilerResults(LOCTEXT("ModifiedAssets_FunctionAdded", "Modified Asset Added Function"), MakeConstArrayView({ CurrentAsset }));
			FScopedTransaction Transaction(LOCTEXT("AddFunctionTransaction", "Add Function"));
			NewFunction = EditorData->AddFunction(TEXT("NewFunction"), true, true, true);

			if (NewFunction == nullptr)
			{
				return;
			}

			const FRigVMGraphFunctionData* FunctionData = EditorData->GraphFunctionStore.FindFunction(NewFunction->GetFunctionIdentifier());
			if (FunctionData == nullptr)
			{
				return;
			}

			OnFunctionPicked(FunctionData->Header);
		}

		UE::Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::LoadModuleChecked<UE::Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
		if (UE::Workspace::IWorkspaceEditor* WorkspaceEditor = WorkspaceEditorModule.OpenWorkspaceForObject(CurrentAsset, UE::Workspace::EOpenWorkspaceMethod::Default, UAnimNextWorkspaceFactory::StaticClass()))
		{
			UObject* EditorObject = EditorData->GetEditorObjectForRigVMGraph(NewFunction->GetContainedGraph());
			WorkspaceEditor->OpenObjects({EditorObject});
		}
	};

	InHeaderRow
	.NameContent()
	[
		InPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	[
		SNew(SRigVMFunctionPicker)
		.CurrentAsset(FAssetData(CurrentAsset))
		.FilterAssets(FilterAssets)
		.IsContextSensitive(bHasContext)
		.AllowNew(bHasContext)
		.FunctionName_Lambda([this]()
		{
			const FRigVMGraphFunctionHeader Header = GetCurrentFunctionHeader();
			return Header.IsValid() ? FText::FromName(Header.Name) : LOCTEXT("NoFunctionSelectedLabel", "None");
		})
		.FunctionToolTip_Lambda([this]()
		{
			const FRigVMGraphFunctionHeader Header = GetCurrentFunctionHeader();
			if (!Header.IsValid())
			{
				return LOCTEXT("NoFunctionSelectedLabel", "None");
			}
			if (!Header.Description.IsEmpty())
			{
				return FText::FromString(Header.Description);
			}
			return FText::FromName(Header.Name);
		})
		.OnRigVMFunctionPicked_Lambda(OnFunctionPicked)
		.OnNewFunction_Lambda(OnNewFunction)
	];
}

FRigVMGraphFunctionHeader FAnimNextFunctionReferenceDetails::GetCurrentFunctionHeader()
{
	TOptional<FAnimNextFunctionReference> Ref;
	bool bMultipleValues = false;
	PropertyHandle->EnumerateConstRawData([&Ref, &bMultipleValues](const void* InRawData, const int32 InDataIndex, const int32 InNumDatas)
	{
		if (InRawData == nullptr)
		{
			return true;
		}
		
		const FAnimNextFunctionReference* Current = static_cast<const FAnimNextFunctionReference*>(InRawData);
		if (!Ref.IsSet())
		{
			Ref = *Current;
		}
		else if (!(Ref.GetValue() == *Current))
		{
			bMultipleValues = true;
			return false;
		}
		return true;
	});

	// Multi-edit collapses to "no selection" — the picker shows a single function, so divergent values across the selection have nothing meaningful to display.
	if (bMultipleValues || !Ref.IsSet() || Ref->IsNone())
	{
		CachedRef.Reset();
		CachedHeader = FRigVMGraphFunctionHeader();
		return CachedHeader;
	}

	// Cache hit: same reference as last call.
	if (CachedRef.IsSet() && CachedRef.GetValue() == Ref.GetValue())
	{
		return CachedHeader;
	}

	// Miss: resolve and cache. ResolveFunctionHeader walks the asset-registry public-function exports
	CachedRef = Ref.GetValue();
	CachedHeader = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(*Ref);
	return CachedHeader;
}

}

#undef LOCTEXT_NAMESPACE
