// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFGraphChooserWidget.h"
#include "CoreMinimal.h"
#include "DetailCategoryBuilder.h"
#include "IObjectChooser.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Modules/ModuleManager.h"
#include "ObjectChooserWidgetFactories.h"
#include "ObjectChooser_UAFGraph.h"
#include "Editor/EditorEngine.h"
#include "Editor.h"
#include "Factory/AnimGraphFactory.h"
#include "UAF/UAFAssetData.h"
#include "UAF/UAFAssetFactory.h"

#define LOCTEXT_NAMESPACE "UAFGraphChooserWidget"

namespace UE::UAF::ChooserEditor
{
	TSharedRef<SWidget> CreateUAFGraphWidget(bool bReadOnly, UObject* TransactionObject, void* Value, UClass* ResultBaseClass,  UE::ChooserEditor::FChooserWidgetValueChanged ValueChanged)
	{
		FUAFGraphChooser* GraphChooser = static_cast<FUAFGraphChooser*>(Value);

		const UObject* InitialObject = GraphChooser->GetReferencedObject();
		TSharedRef<FString> CachedAssetPath = MakeShared<FString>(
			InitialObject ? InitialObject->GetPathName() : TEXT(""));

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

					if (UClass* Class = AssetData.GetClass())
					{
						// The class can also refuse an asset, for example an anim tree that needs an input pose
						return !UE::UAF::FAssetDataFactory::GetRegisteredObjectClasses().Contains(Class) || !UE::UAF::FAssetDataFactory::IsAssetAllowed(AssetData);
					}

					return true;
				}
				)
			.ObjectPath_Lambda([CachedAssetPath]()
				{
					return *CachedAssetPath;
				})
			.bOnlyRecognizeOnDragEnter(true)
			.OnObjectChanged_Lambda([TransactionObject, GraphChooser, ValueChanged, CachedAssetPath](const FAssetData& AssetData)
			{
				const FScopedTransaction Transaction(LOCTEXT("Edit Asset", "Edit Asset"));
				TransactionObject->Modify(true);
				UObject* Asset = AssetData.GetAsset();

				if (Asset)
				{
					// Create a UAF asset from the uobject
					FGraphAssetHandle UAFAsset = UE::UAF::FAssetDataFactory::CreateUAFAssetDataFromObject<FUAFGraphFactoryAsset>(Asset);
					if (UAFAsset.IsValid() && UAFAsset.Get().Validate())
					{
						GraphChooser->AssetData = MoveTemp(UAFAsset);
					}
				}
				else
				{
					GraphChooser->AssetData.Reset();
				}

				const UObject* UpdatedObject = GraphChooser->GetReferencedObject();
				*CachedAssetPath = UpdatedObject ? UpdatedObject->GetPathName() : TEXT("");

				TransactionObject->PostEditChange();

				ValueChanged.ExecuteIfBound();
			});
	}
	
	void RegisterChooserWidgets()
	{
		UE::ChooserEditor::FObjectChooserWidgetFactories::RegisterWidgetCreator(FUAFGraphChooser::StaticStruct(), CreateUAFGraphWidget);
	}
}

#undef LOCTEXT_NAMESPACE
