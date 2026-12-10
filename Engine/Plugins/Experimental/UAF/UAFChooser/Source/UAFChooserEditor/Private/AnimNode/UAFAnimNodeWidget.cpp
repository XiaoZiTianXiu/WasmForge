// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeWidget.h"
#include "CoreMinimal.h"
#include "DetailCategoryBuilder.h"
#include "IObjectChooser.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Modules/ModuleManager.h"
#include "ObjectChooserWidgetFactories.h"
#include "Editor/EditorEngine.h"
#include "Editor.h"
#include "AnimNode/UAFChooserPlayerNode.h"
#include "AnimNode/AnimNodeResult.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAFAnimNodeEditor/Public/UAFAnimNodeDescFactory.h"

#define LOCTEXT_NAMESPACE "UAFAnimNodeWidget"

namespace UE::UAF::ChooserEditor
{

using namespace UE::UAF::Chooser;

TSharedRef<SWidget> CreateUAFAnimNodeWidget(bool bReadOnly, UObject* TransactionObject, void* Value, UClass* ResultBaseClass,  UE::ChooserEditor::FChooserWidgetValueChanged ValueChanged)
{
	Chooser::FAnimNodeResult*  AnimNodeResult = static_cast<FAnimNodeResult*>(Value);

	const FUAFAnimNodeDesc* AnimNodeData = AnimNodeResult->NodeData.Get().GetPtr();

	UObject* Asset = nullptr;

	if (AnimNodeData)
	{
		if (const IUAFAnimNodeDescHasAsset* HasAsset = AnimNodeData->FindInterface<IUAFAnimNodeDescHasAsset>())
		{
			Asset = HasAsset->GetAsset();
		}
	}
	
	FAssetReferenceFilterContext AssetReferenceFilterContext;
	AssetReferenceFilterContext.AddReferencingAssets({&TransactionObject, 1});
	TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter = GEditor ? GEditor->MakeAssetReferenceFilter(AssetReferenceFilterContext) : nullptr;	
	
	return SNew(SObjectPropertyEntryBox)
		.IsEnabled(!bReadOnly)
		.AllowedClass(UObject::StaticClass())
		.OnShouldFilterAsset_Lambda([AssetReferenceFilter](const FAssetData& AssetData)
			{
				if (AssetReferenceFilter.IsValid())
				{
					 if (!AssetReferenceFilter->PassesFilter(AssetData))
					 {
						// filter out assets that can't be referenced due to to being in unrelated game feature plugins
						return true;
					 }
				}

				// The asset becomes the base of a node list, which gets no input pose, so an asset that makes a
				// modifier would wrap nothing
				FUAFAnimNodeDataFactory::FAssetFilterContext FilterContext;
				FilterContext.bAllowModifiers = false;
				return !FUAFAnimNodeDataFactory::IsAssetAllowed(AssetData, FilterContext);
			}
			)
		.ObjectPath_Lambda([AnimNodeResult]()
			{
				if (const FUAFAnimNodeDesc* AnimNodeData = AnimNodeResult->NodeData.Get().GetPtr())
				{
					if (const IUAFAnimNodeDescHasAsset* HasAsset = AnimNodeData->FindInterface<IUAFAnimNodeDescHasAsset>())
					{
						if (UObject* Asset = HasAsset->GetAsset())
						{
							return Asset->GetPathName();
						}
					}
				}
				return FString();
			})
		.bOnlyRecognizeOnDragEnter(true)
		.OnObjectChanged_Lambda([TransactionObject, AnimNodeResult, ValueChanged](const FAssetData& AssetData)
		{
			// The factory checks the loaded asset against the base slot again, because the asset registry data that
			// the picker filters on can be out of date. A refused asset leaves the base as it was
			TInstancedStruct<FUAFAnimNodeDesc> NewBase;
			if (AssetData.IsValid())
			{
				// An asset that fails to load changes nothing. Only an invalid asset, the Clear entry, empties the base
				UObject* Asset = AssetData.GetAsset();
				if (Asset == nullptr)
				{
					return;
				}

				FUAFAnimNodeDataFactory::FAssetFilterContext FilterContext;
				FilterContext.bAllowModifiers = false;

				NewBase = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(Asset, FilterContext);
				if (!NewBase.IsValid())
				{
					FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(Asset, FilterContext);
					return;
				}
			}

			const FScopedTransaction Transaction(LOCTEXT("Edit Asset", "Edit Asset"));
			TransactionObject->Modify(true);
			AnimNodeResult->NodeData.SetBase(NewBase);

			ValueChanged.ExecuteIfBound();
			TransactionObject->PostEditChange();
	});
}

void RegisterChooserAnimNodeWidgets()
{
	UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterWidgetCreator(Chooser::FAnimNodeResult::StaticStruct(), CreateUAFAnimNodeWidget);
}
	
}

#undef LOCTEXT_NAMESPACE
