// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinitions/AssetDefinition_MetaHumanCollection.h"

#include "MetaHumanInstance.h"
#include "MetaHumanInstanceFactory.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSubsystem.h"
#include "MetaHumanCharacterPaletteEditorLog.h"
#include "PaletteEditor/MetaHumanCharacterPaletteAssetEditor.h"
#include "MetaHumanCharacterPaletteEditorAnalytics.h"

#include "AssetToolsModule.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IContentBrowserSingleton.h"
#include "Logging/StructuredLog.h"
#include "Misc/PackageName.h"
#include "UObject/GCObjectScopeGuard.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "MetaHumanCharacterPaletteEditor"

FText UAssetDefinition_MetaHumanCollection::GetAssetDisplayName() const
{
	return LOCTEXT("MetaHumanCollectionDisplayName", "MetaHuman Collection");
}

FLinearColor UAssetDefinition_MetaHumanCollection::GetAssetColor() const
{
	return FColor::Orange;
}

TSoftClassPtr<UObject> UAssetDefinition_MetaHumanCollection::GetAssetClass() const
{
	return UMetaHumanCollection::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_MetaHumanCollection::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { FAssetCategoryPath{ LOCTEXT("MetaHumanAssetCategoryPath", "MetaHuman") } };
	return Categories;
}

EAssetCommandResult UAssetDefinition_MetaHumanCollection::OpenAssets(const FAssetOpenArgs& InOpenArgs) const
{
	EAssetCommandResult HandleResult = EAssetCommandResult::Unhandled;

	for (UMetaHumanCollection* Collection : InOpenArgs.LoadObjects<UMetaHumanCollection>())
	{
		UMetaHumanCharacterPaletteAssetEditor* PaletteEditor = NewObject<UMetaHumanCharacterPaletteAssetEditor>(GetTransientPackage(), NAME_None, RF_Transient);
		PaletteEditor->SetObjectToEdit(Collection);
		PaletteEditor->Initialize();

		UE::MetaHuman::Analytics::RecordOpenCollectionEditorEvent(Collection);

		HandleResult = EAssetCommandResult::Handled;
	}

	return HandleResult;
}

namespace MenuExtension_MetaHumanCollection
{

void ExecuteNewInstance(const FToolMenuContext& InContext)
{
	const UContentBrowserAssetContextMenuContext* Context = UContentBrowserAssetContextMenuContext::FindContextWithAssets(InContext);
	check(Context);

	const FString DefaultSuffix = TEXT("_Instance");
	TArray<UObject*> ObjectsToSync;

	IAssetTools& AssetTools = FModuleManager::Get().LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	UMetaHumanInstanceFactory* Factory = NewObject<UMetaHumanInstanceFactory>();
	FGCObjectScopeGuard FactoryGuard(Factory);

	for (UMetaHumanCollection* Collection : Context->LoadSelectedObjects<UMetaHumanCollection>())
	{
		FString Name;
		FString PackageName;
		AssetTools.CreateUniqueAssetName(Collection->GetOutermost()->GetName(), DefaultSuffix, PackageName, Name);

		Factory->Collection = Collection;
		if (UObject* Instance = AssetTools.CreateAsset(Name, FPackageName::GetLongPackagePath(PackageName), UMetaHumanInstance::StaticClass(), Factory))
		{
			ObjectsToSync.Add(Instance);
		}
	}

	if (ObjectsToSync.Num() > 0)
	{
		FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		ContentBrowserModule.Get().SyncBrowserToAssets(ObjectsToSync, /*bAllowLockedBrowsers=*/true);

		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(ObjectsToSync[0]);
	}
}

void ExecuteUnpackAssets(const FToolMenuContext& InContext)
{
	const UContentBrowserAssetContextMenuContext* Context = UContentBrowserAssetContextMenuContext::FindContextWithAssets(InContext);
	check(Context);

	UMetaHumanCollectionEditingSubsystem* EditingSubsystem = GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>();
	for (UMetaHumanCollection* Collection : Context->LoadSelectedObjects<UMetaHumanCollection>())
	{
		// The subsystem refuses while the Collection's session, if any, has unapplied edits or is busy.
		const TValueOrError<void, FText> Result = EditingSubsystem->TryUnpackCollection(Collection);
		if (Result.HasError())
		{
			UE_LOGFMT(LogMetaHumanCharacterPaletteEditor, Warning, "Could not unpack Collection '{Collection}': {Reason}",
				Collection->GetPathName(), Result.GetError().ToString());

			FNotificationInfo Info(FText::Format(LOCTEXT("UnpackFailedNotification", "Could not unpack {0}"), FText::FromString(Collection->GetName())));
			Info.SubText = Result.GetError();
			Info.ExpireDuration = 8.0f;
			FSlateNotificationManager::Get().AddNotification(Info);
		}
	}
}

static FDelayedAutoRegisterHelper DelayedAutoRegister(EDelayedRegisterRunPhase::EndOfEngineInit,
	[]
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda(
			[]()
			{
				FToolMenuOwnerScoped OwnerScoped(UE_MODULE_NAME);
				UToolMenu* Menu = UE::ContentBrowser::ExtendToolMenu_AssetContextMenu(UMetaHumanCollection::StaticClass());

				FToolMenuSection& Section = Menu->FindOrAddSection("GetAssetActions");
				Section.AddDynamicEntry(NAME_None, FNewToolMenuSectionDelegate::CreateLambda(
					[](FToolMenuSection& InSection)
					{
						// New instance
						{
							const TAttribute<FText> Label = LOCTEXT("ContextMenu_NewInstance", "Create New Instance");
							const TAttribute<FText> ToolTip = LOCTEXT("ContextMenu_NewInstanceTooltip", "Creates a new MetaHuman Instance from this Collection");
							const FSlateIcon Icon = FSlateIcon();

							FToolUIAction UIAction;
							UIAction.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecuteNewInstance);
							InSection.AddMenuEntry("MetaHumanCollection_ExecuteNewInstance", Label, ToolTip, Icon, UIAction);
						}
												
						// Unpack assets
						{
							const TAttribute<FText> Label = LOCTEXT("ContextMenu_UnpackAssets", "Unpack Assets");
							const TAttribute<FText> ToolTip = LOCTEXT("ContextMenu_UnpackAssetsTooltip", "Unpacks the built assets stored inside this Collection");
							const FSlateIcon Icon = FSlateIcon();

							FToolUIAction UIAction;
							UIAction.ExecuteAction = FToolMenuExecuteAction::CreateStatic(&ExecuteUnpackAssets);
							InSection.AddMenuEntry("MetaHumanCollection_ExecuteUnpackAssets", Label, ToolTip, Icon, UIAction);
						}
					}));
			}));
	});

} // MenuExtension_MetaHumanCollection

#undef LOCTEXT_NAMESPACE