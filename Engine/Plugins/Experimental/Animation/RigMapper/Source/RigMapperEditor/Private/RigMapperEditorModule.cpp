// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperEditorModule.h"

#include "RigMapperAssetService.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperGraphService.h"
#include "RigMapperDefinitionAssetTypeActions.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphSchema.h"
#include "RigMapperLinkedDefinitionsAssetTypeActions.h"

#include "AssetToolsModule.h"
#include "ContentBrowserMenuContexts.h"
#include "DesktopPlatformModule.h"
#include "EdGraphUtilities.h"
#include "EditorDirectories.h"
#include "IDesktopPlatform.h"
#include "MessageLogModule.h"
#include "Brushes/SlateImageBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Modules/ModuleManager.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "ToolMenus.h"
#include "Logging/MessageLog.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/RigMapperGraphCommands.h"
#include "RigMapperDefinitionEditorToolkit.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "RigMapperEditorLog.h"
#include "RigMapperEditorGraphUtils.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Docking/SDockTab.h"
#include "Styling/AppStyle.h"
#include "WorkspaceMenuStructureModule.h"
#include "WorkspaceMenuStructure.h"

#include "CrossRig/RigMapperAuthoringSetupResolver.h"
#include "CrossRig/SRigMapperCrossRigLauncher.h"
#include "CrossRig/SRigMapperCurveImportPicker.h"

namespace UE::RigMapper::EditorModule::Private
{
	// Registered in StartupModule; removed in ShutdownModule.
	static FDelegateHandle GDefinitionPreSaveHandle;

	/**
	 * Apply an out-of-sync editor graph before ANY save path persists the definition - Save All,
	 * content-browser save, autosave or an AI host save, not only the toolkit's own Save button.
	 * The definition is what gets serialized; an unapplied graph would otherwise be persisted while
	 * the definition stays stale. Cooking and procedural saves are left alone: WITH_EDITORONLY_DATA
	 * graphs are absent there, and procedural passes must not mutate content.
	 */
	static void ApplyGraphBeforeDefinitionSave(UObject* InObject, FObjectPreSaveContext InSaveContext)
	{
		if (!InObject || InObject->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			return;
		}
		if (InSaveContext.IsCooking() || InSaveContext.IsProceduralSave())
		{
			return;
		}
		URigMapperDefinition* Definition = Cast<URigMapperDefinition>(InObject);
		if (!Definition)
		{
			return;
		}
		URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
		if (!Graph || !Graph->IsDefinitionOutOfSync())
		{
			return;
		}
		// Kept in the saved flag, so a reload does not rebuild the graph from the restored definition.
		Graph->RecordRestoredDefinitionConflict();
		if (Graph->HasSyncConflictWithDefinition())
		{
			UE_LOGF(LogRigMapperEditor, Warning,
				"Skipped applying the unapplied RigMapper graph of %ls during save: the definition also changed outside the graph. Resolve the conflict before saving.",
				*Definition->GetPathName());
			return;
		}
		Graph->ApplyToDefinition();
		Definition->InvalidateCache();
	}
}

namespace UE::RigMapper::Editor::Private
{
	static FRigMapperDefinitionEditorToolkit* FindDefinitionToolkit(UAssetEditorSubsystem* /*InAssetEditorSubsystem*/, URigMapperDefinition* InDefinition)
	{
		return UE::RigMapper::EditorGraph::FindDefinitionToolkit(InDefinition);
	}
}

const FName FRigMapperEditorModule::AppIdentifier("RigMapperEditorApp");

const FName FRigMapperEditorModule::MessageLogIdentifier("RigMapperEditor");

const FName FRigMapperEditorModule::CrossRigLauncherTabId("RigMapperCrossRigLauncher");

#define LOCTEXT_NAMESPACE "RigMapperEditorModule"

void FRigMapperEditorModule::StartupModule()
{
	AssetServiceToolsetRegistration.Emplace(URigMapperAssetService::StaticClass());
	DefinitionServiceToolsetRegistration.Emplace(URigMapperDefinitionService::StaticClass());
	GraphServiceToolsetRegistration.Emplace(URigMapperGraphService::StaticClass());
	AuthoringSubsystemToolsetRegistration.Emplace(URigMapperAuthoringSubsystem::StaticClass());

	RegisterSlateStyle();
	
	if (FModuleManager::Get().IsModuleLoaded("AssetTools"))
	{
		// Register asset, editor & asset actions
		RigMapperDefinitionAssetTypeActions = MakeShared<FRigMapperDefinitionAssetTypeActions>();
		RigMapperLinkedDefinitionsAssetTypeActions = MakeShared<FRigMapperLinkedDefinitionsAssetTypeActions>();
		
		FAssetToolsModule::GetModule().Get().RegisterAssetTypeActions(RigMapperDefinitionAssetTypeActions.ToSharedRef());
		FAssetToolsModule::GetModule().Get().RegisterAssetTypeActions(RigMapperLinkedDefinitionsAssetTypeActions.ToSharedRef());
	}
	
	FToolMenuOwnerScoped OwnerScoped(this);

	RegisterRigMapperDefinitionContextMenuEntries();
	RegisterRigMapperDefinitionToolbarEntries();
	RegisterRigMapperLinkedDefinitionsContextMenuEntries();
	RegisterRigMapperLinkedDefinitionsToolbarEntries();

	FRigMapperGraphCommands::Register();

	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	MessageLogModule.RegisterLogListing(MessageLogIdentifier, LOCTEXT("RigMapperEditorMessageLog", "Rig Mapper"));

	RigMapperDefinitionGraphEditorNodeFactory = MakeShareable(new URigMapperDefinitionEditorGraphNode::NodeFactory());
	FEdGraphUtilities::RegisterVisualNodeFactory(RigMapperDefinitionGraphEditorNodeFactory);

	RegisterCrossRigLauncherTab();

	UE::RigMapper::EditorModule::Private::GDefinitionPreSaveHandle = FCoreUObjectDelegates::OnObjectPreSave.AddStatic(
		&UE::RigMapper::EditorModule::Private::ApplyGraphBeforeDefinitionSave);
}

void FRigMapperEditorModule::ShutdownModule()
{
	AuthoringSubsystemToolsetRegistration.Reset();
	GraphServiceToolsetRegistration.Reset();
	DefinitionServiceToolsetRegistration.Reset();
	AssetServiceToolsetRegistration.Reset();

	FCoreUObjectDelegates::OnObjectPreSave.Remove(UE::RigMapper::EditorModule::Private::GDefinitionPreSaveHandle);
	UE::RigMapper::EditorModule::Private::GDefinitionPreSaveHandle.Reset();

	// The resolver's lambdas live in this module; unbind them before its code can unload.
	UE::RigMapper::PoseAuthoring::ShutdownMeshDefaultsInvalidation();

	FSlateStyleRegistry::UnRegisterSlateStyle(*Style.Get());
	Style.Reset();
	
	if (FModuleManager::Get().IsModuleLoaded("AssetTools"))
	{
		IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
		if (RigMapperDefinitionAssetTypeActions.IsValid())
		{
			AssetTools.UnregisterAssetTypeActions(RigMapperDefinitionAssetTypeActions.ToSharedRef());
		}
		if (RigMapperLinkedDefinitionsAssetTypeActions.IsValid())
		{
			AssetTools.UnregisterAssetTypeActions(RigMapperLinkedDefinitionsAssetTypeActions.ToSharedRef());
		}
	}
	RigMapperDefinitionAssetTypeActions.Reset();
	RigMapperLinkedDefinitionsAssetTypeActions.Reset();

	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	MessageLogModule.UnregisterLogListing(MessageLogIdentifier);

	if (RigMapperDefinitionGraphEditorNodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(RigMapperDefinitionGraphEditorNodeFactory);
	}

	FRigMapperGraphCommands::Unregister();

	UnregisterCrossRigLauncherTab();
}

void FRigMapperEditorModule::RegisterCrossRigLauncherTab()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		CrossRigLauncherTabId,
		FOnSpawnTab::CreateStatic(&FRigMapperEditorModule::SpawnCrossRigLauncherTab))
		.SetDisplayName(LOCTEXT("RigMapperCrossRigLauncherTabTitle", "RigMapper Cross-Rig Launcher"))
		.SetTooltipText(LOCTEXT("RigMapperCrossRigLauncherTabTooltip", "Find or create a RigMapperDefinition between two rigs"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("ClassIcon.DataAsset")));
}

void FRigMapperEditorModule::UnregisterCrossRigLauncherTab()
{
	// Slate, and with it the global tab manager, can already be torn down by the time module shutdown
	// runs on engine exit - the same guard every other UnregisterNomadTabSpawner call site in the engine
	// uses (see ClassViewerModule, CSVtoSVGModule, DerivedDataEditor).
	if (FSlateApplication::IsInitialized())
	{
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(CrossRigLauncherTabId);
	}
}

TSharedRef<SDockTab> FRigMapperEditorModule::SpawnCrossRigLauncherTab(const FSpawnTabArgs& InSpawnTabArgs)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SRigMapperCrossRigLauncher)
		];
}

void FRigMapperEditorModule::RegisterSlateStyle()
{
	Style = MakeShareable(new FSlateStyleSet("RigMapperEditorStyle"));
	Style->SetContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
	Style->SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));
	
	Style->Set("ClassIcon.RigMapperDefinition", new FSlateVectorImageBrush(
		Style->RootToContentDir("Starship/Common/Blueprint", TEXT(".svg")),
		FVector2D(16.0f, 16.0f)));
	Style->Set("ClassThumbnail.RigMapperDefinition", new FSlateVectorImageBrush(
		Style->RootToContentDir("Starship/Common/Blueprint", TEXT(".svg"))
		, FVector2D(64.0f, 64.0f)));

	Style->Set("ClassIcon.RigMapperLinkedDefinitions", new FSlateVectorImageBrush(
		Style->RootToContentDir("Starship/Common/Struct", TEXT(".svg")),
		FVector2D(16.0f, 16.0f)));
	Style->Set("ClassThumbnail.RigMapperLinkedDefinitions", new FSlateVectorImageBrush(
		Style->RootToContentDir("Starship/Common/Struct", TEXT(".svg"))
		, FVector2D(64.0f, 64.0f)));
	
	FSlateStyleRegistry::RegisterSlateStyle(*Style.Get());
}

void FRigMapperEditorModule::RegisterRigMapperDefinitionContextMenuEntries()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu.RigMapperDefinition");

	const FToolMenuInsert SectionInsertLocation("GetAssetActions", EToolMenuInsertType::After);
	FToolMenuSection& Section = Menu->AddSection("RigMapperActions", LOCTEXT("RigMapperMenuSectionName", "Rig Mapper"), SectionInsertLocation);

	Section.AddMenuEntry(
		"RigMapperDefinition_LoadFromJson",
		LOCTEXT("RigMapperDefinitionContextMenu_LoadFromJson_Label", "Load from Json"),
		LOCTEXT("RigMapperDefinitionContextMenu_LoadFromJson_Tooltip", "Reload this definition from the given json file"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Import"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::LoadFromJson, false)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_ExportToJson",
		LOCTEXT("RigMapperDefinitionContextMenu_ExportToJson_Label", "Export to Json"),
		LOCTEXT("RigMapperDefinitionContextMenu_ExportToJson_Tooltip", "Export this definition as a json file"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Export"),
			FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ExportToJson, false)
			);
			Section.AddMenuEntry(
				"RigMapperDefinition_Validate",
				LOCTEXT("RigMapperDefinitionContextMenu_Validate_Label", "Validate Definition"),
				LOCTEXT("RigMapperDefinitionContextMenu_Validate_Tooltip", "Check if the definition has any noticable issue"),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Validate"),
				FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ValidateDefinition, false)
			);
}

void FRigMapperEditorModule::RegisterRigMapperDefinitionToolbarEntries()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("AssetEditor.RigMapperDefinitionEditor.ToolBar");

	// Blueprint-compile-style status chip. The section is dynamic because the chip state lives on the
	// per-instance toolkit; TAttribute bindings keep the label/icon live without menu rebuilds.
	// Guarded: this register is also called from FRigMapperDefinitionEditorToolkit::Initialize, and a
	// second AddDynamicSection of the same name would duplicate the chip.
	if (Menu->FindSection("DefinitionApplyStatus") == nullptr)
	{
		Menu->AddDynamicSection("DefinitionApplyStatus", FNewToolMenuDelegate::CreateStatic(&FRigMapperEditorModule::ConstructApplyStatusSection),
			FToolMenuInsert(NAME_None, EToolMenuInsertType::First));
	}

	FToolMenuSection& Section = Menu->FindOrAddSection("AssetEditorActions");

	Section.AddMenuEntry(
		"RigMapperDefinition_LoadFromJson",
		LOCTEXT("RigMapperDefinitionToolbar_LoadFromJson_Label", "Load"),
		LOCTEXT("RigMapperDefinitionToolbar_LoadFromJson_Tooltip", "Reload this definition from the given json file"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Import"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::LoadFromJson, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_ExportToJson",
		LOCTEXT("RigMapperDefinitionToolbar_ExportToJson_Label", "Export"),
		LOCTEXT("RigMapperDefinitionToolbar_ExportToJson_Tooltip", "Export this definition as a json file"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Export"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ExportToJson, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_Validate",
		LOCTEXT("RigMapperDefinitionToolbar_Validate_Label", "Validate"),
		LOCTEXT("RigMapperDefinitionToolbar_Validate_Tooltip", "Check if the definition has any noticable issue"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Validate"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ValidateDefinition, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_OpenPreview",
		LOCTEXT("RigMapperDefinitionToolbar_Preview_Label", "Preview"),
		LOCTEXT("RigMapperDefinitionToolbar_Preview_Tooltip", "Open the live cross-rig Preview viewport for this definition"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Viewports"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::OpenPreviewTab, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_OpenPosePairs",
		LOCTEXT("RigMapperDefinitionToolbar_PosePairs_Label", "Pose Pairs"),
		LOCTEXT("RigMapperDefinitionToolbar_PosePairs_Tooltip",
			"Open the Pose Pairs wizard: choose rigs, pose channels independently, and create a mapping"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.Tabs.Palette"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::OpenPosePairsTab, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_PopulateInputsFromMesh",
		LOCTEXT("RigMapperDefinitionToolbar_InputImport_Label", "Populate Inputs from Mesh"),
		LOCTEXT("RigMapperDefinitionToolbar_InputImport_Tooltip", "Pick a Skeletal Mesh and auto-create Input nodes from its curves and controls"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::PopulateInputNodesFromMesh, true)
	);
	Section.AddMenuEntry(
		"RigMapperDefinition_PopulateOutputsFromMesh",
		LOCTEXT("RigMapperDefinitionToolbar_OutputImport_Label", "Populate Outputs from Mesh"),
		LOCTEXT("RigMapperDefinitionToolbar_OutputImport_Tooltip", "Pick a Skeletal Mesh and auto-create Output nodes from its curves and controls"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::PopulateOutputNodesFromMesh, true)
	);
}


void FRigMapperEditorModule::RegisterRigMapperLinkedDefinitionsContextMenuEntries()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu.RigMapperLinkedDefinitions");

	const FToolMenuInsert SectionInsertLocation("GetAssetActions", EToolMenuInsertType::After);
	FToolMenuSection& Section = Menu->AddSection("RigMapperActions", LOCTEXT("RigMapperActionsSectionName", "Rig Mapper"), SectionInsertLocation);

	Section.AddMenuEntry(
		"RigMapperLinkedDefinitions_Bake",
		LOCTEXT("RigMapperLinkedDefinitionsContextMenu_Bake_Label", "Bake Definitions"),
		LOCTEXT("RigMapperLinkedDefinitionsContextMenu_Bake_Tooltip", "The linked definitions will be baked to the output definition"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "AssetEditor.Apply"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::BakeDefinitions, false)
	);
	Section.AddMenuEntry(
		"RigMapperLinkedDefinitions_Validate",
		LOCTEXT("RigMapperLinkedDefinitionsContextMenu_Validate_Label", "Validate Linked Definitions"),
		LOCTEXT("RigMapperLinkedDefinitionsContextMenu_Validate_Tooltip", "Check if the definitions are valid and link together correctly"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Validate"),
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ValidateLinkedDefinitions, false)
	);
}

void FRigMapperEditorModule::RegisterRigMapperLinkedDefinitionsToolbarEntries()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("AssetEditor.RigMapperLinkedDefinitionsEditor.ToolBar");
	FToolMenuSection& Section = Menu->FindOrAddSection("AssetEditorActions");

	// todo: bake to new

	Section.AddEntry(FToolMenuEntry::InitToolBarButton(
		"RigMapperLinkedDefinitions_Bake",
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::BakeDefinitions, true),
		LOCTEXT("RigMapperLinkedDefinitionsToolbar_Bake_Label", "Bake"),
		LOCTEXT("RigMapperLinkedDefinitionsToolbar_Bake_Tooltip", "The linked definitions will be baked to the output definition"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "AssetEditor.Apply")
	));

	Section.AddEntry(FToolMenuEntry::InitToolBarButton(
		"RigMapperLinkedDefinitions_Validate",
		FToolMenuExecuteAction::CreateStatic(&FRigMapperEditorModule::ValidateLinkedDefinitions, true),
		LOCTEXT("RigMapperLinkedDefinitionsToolbar_Validate_Label", "Validate"),
		LOCTEXT("RigMapperLinkedDefinitionsToolbar_Validate_Tooltip", "Check if the definitions are valid and link together correctly"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Validate")
	));
}

void FRigMapperEditorModule::ConstructApplyStatusSection(UToolMenu* InToolMenu)
{
	const UAssetEditorToolkitMenuContext* ToolkitMenuContext = InToolMenu->Context.FindContext<UAssetEditorToolkitMenuContext>();
	if (!ToolkitMenuContext || !ToolkitMenuContext->Toolkit.IsValid())
	{
		return;
	}

	// This menu only exists for the definition editor, so the cast is safe by construction.
	TWeakPtr<FRigMapperDefinitionEditorToolkit> WeakToolkit =
		StaticCastSharedPtr<FRigMapperDefinitionEditorToolkit>(ToolkitMenuContext->Toolkit.Pin());

	FToolMenuSection& Section = InToolMenu->FindOrAddSection("DefinitionApplyStatus");

	const auto IsUnapplied = [WeakToolkit]() -> bool
	{
		const TSharedPtr<FRigMapperDefinitionEditorToolkit> Toolkit = WeakToolkit.Pin();
		return Toolkit.IsValid() && Toolkit->HasUnappliedChanges();
	};

	// Display-only: the editor already has a Save. This chip must not look or act like another one.
	TSharedRef<SWidget> StatusChip =
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
		.BorderBackgroundColor_Lambda([IsUnapplied]()
		{
			return IsUnapplied()
				? FLinearColor(0.15f, 0.25f, 0.45f, 1.0f)
				: FLinearColor(0.05f, 0.35f, 0.10f, 1.0f);
		})
		.Padding(FMargin(8.f, 2.f))
		.ToolTipText_Lambda([IsUnapplied]()
		{
			return IsUnapplied()
				? LOCTEXT("ApplyStatus_UnappliedTooltip", "The definition graph needs to be saved in order to apply changes to runtime")
				: LOCTEXT("ApplyStatus_AppliedTooltip", "The runtime is using the latest saved definition graph");
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SImage)
				.Image_Lambda([IsUnapplied]()
				{
					return FAppStyle::GetBrush(IsUnapplied()
						? TEXT("Icons.WarningWithColor")
						: TEXT("Icons.SuccessWithColor"));
				})
				.DesiredSizeOverride(FVector2D(12.f, 12.f))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([IsUnapplied]()
				{
					return IsUnapplied()
						? LOCTEXT("ApplyStatus_Unapplied", "Unapplied")
						: LOCTEXT("ApplyStatus_Applied", "Applied");
				})
				.ColorAndOpacity(FLinearColor::White)
			]
		];

	Section.AddEntry(FToolMenuEntry::InitWidget(
		"RigMapperDefinition_ApplyStatus",
		StatusChip,
		FText::GetEmpty(),
		true /*bNoIndent*/,
		false /*bSearchable*/,
		false /*bNoPadding*/));
}

bool FRigMapperEditorModule::GetUserPickedPath(FString& OutPath, bool bImport)
{
	TArray<FString> Filenames;
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();

	bool bOpen;

	if (bImport)
	{
		FString LastRigMapperImportDirectory;
		if (!GConfig->GetString(TEXT("RigMapper"), TEXT("LastImportDirectory"), LastRigMapperImportDirectory, GEditorPerProjectIni))
		{
			LastRigMapperImportDirectory = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_IMPORT);
		}

		bOpen = DesktopPlatform->OpenFileDialog(
			FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			NSLOCTEXT("RigMapperDefinitionIO", "ImportFromJson", "Import Definition from Json...").ToString(), 
			LastRigMapperImportDirectory,
			TEXT(""), 
			TEXT("json (*.json)|*.json|"),
			EFileDialogFlags::None,
			Filenames
		);
	}
	else
	{
		constexpr bool bDirectory = true;

		FString LastRigMapperExportDirectory;
		if (!GConfig->GetString(TEXT("RigMapper"), TEXT("LastExportDirectory"), LastRigMapperExportDirectory, GEditorPerProjectIni))
		{
			LastRigMapperExportDirectory = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_EXPORT);
		}
		
		if (bDirectory)
		{
			return DesktopPlatform->OpenDirectoryDialog(
				FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
				NSLOCTEXT("RigMapperDefinitionIO", "ExportToJson", "Export Definition to Json...").ToString(), 
				LastRigMapperExportDirectory,
				OutPath
			);
		}
		bOpen = DesktopPlatform->SaveFileDialog(
			FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			NSLOCTEXT("RigMapperDefinitionIO", "ExportToJson", "Export Definition to Json...").ToString(), 
			LastRigMapperExportDirectory,
			TEXT(""), 
			TEXT("json (*.json)|*.json|"),
			EFileDialogFlags::None,
			Filenames
		);
	}
	
	if (bOpen && !Filenames.IsEmpty())
	{
		OutPath = Filenames[0];
	}

	return bOpen;
}

void FRigMapperEditorModule::LoadFromJson(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	const TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
	
	FFilePath JsonFile;
	bool bSucceeded = false;
	FString LastPath;

	if (!Definitions.IsEmpty() && GetUserPickedPath(JsonFile.FilePath))
	{
		FScopedTransaction Transaction(LOCTEXT("LoadFromJson", "Load RigMapper Definitions from Json file"));

		for (URigMapperDefinition* Definition : Definitions)
		{
			Definition->Modify();
			if (!Definition->LoadFromJsonFile(JsonFile))
			{
				FMessageLog MessageLog(MessageLogIdentifier);

				FFormatNamedArguments Arguments;
				Arguments.Add(TEXT("ObjectName"), FText::FromString(Definition->GetName()));
	
				MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_ImportFailed", "Failed to load definition \"{ObjectName}\" from Json. See output log for more details"), Arguments));
				MessageLog.Open(EMessageSeverity::Error);
				Transaction.Cancel();
				break;
			}
			else
			{
				bSucceeded = true;

				if (URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph))
				{
					Graph->Modify();
					Graph->RebuildGraph();
					Graph->LayoutNodes();
				}

				LastPath = JsonFile.FilePath;
			}
		}
	}

	if (bSucceeded)
	{
		// set the new import directory from the last successful save
		FString NewLastRigMapperImportDirectory = FPaths::GetPath(LastPath);
		GConfig->SetString(TEXT("RigMapper"), TEXT("LastImportDirectory"), *NewLastRigMapperImportDirectory, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}
}

void FRigMapperEditorModule::ExportToJson(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	const TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
	
	FDirectoryPath Path;
	bool bSucceeded = false;
	FString LastPath;
	
	if (!Definitions.IsEmpty() && GetUserPickedPath(Path.Path, false))
	{
		for (URigMapperDefinition* Definition : Definitions)
		{
			FFilePath ActualFilePath;
			ActualFilePath.FilePath = FPaths::Combine(Path.Path, Definition->GetName() + ".json");

			if (!Definition->ExportAsJsonFile(ActualFilePath))
			{
				FMessageLog MessageLog(MessageLogIdentifier);

				FFormatNamedArguments Arguments;
				Arguments.Add(TEXT("ObjectName"), FText::FromString(Definition->GetName()));
	
				MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_ExportFailed", "Failed to export definition \"{ObjectName}\". See output log for more details"), Arguments));
				MessageLog.Open(EMessageSeverity::Error);
			}
			else
			{
				bSucceeded = true;
				LastPath = ActualFilePath.FilePath;
			}
		}
	}

	if (bSucceeded)
	{
		// set the new export directory
		FString NewLastRigMapperExportDirectory = FPaths::GetPath(LastPath);
		GConfig->SetString(TEXT("RigMapper"), TEXT("LastExportDirectory"), *NewLastRigMapperExportDirectory, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}
}

void FRigMapperEditorModule::ValidateDefinition(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	const TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);

	for (URigMapperDefinition* Definition : Definitions)
	{
		FRigMapperValidationContext Context;
		const bool bValid = Definition->Validate(&Context);

		// Log to output log
		Definition->LogAll(Context);

		// Update the validation banner
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::Editor::Private::FindDefinitionToolkit(AssetEditorSubsystem, Definition);
		if (Toolkit)
		{
			Toolkit->ShowValidationResult(Context);
		}

		// Open MessageLog for errors, if any
		if (Context.HasErrors())
		{
			FMessageLog MessageLog(MessageLogIdentifier);
			for (const FRigMapperValidationMessage& Msg : Context.Messages)
			{
				if (Msg.Severity == ERigMapperValidationSeverity::Error)
				{
					MessageLog.Error(FText::FromString(Msg.Message));
				}
				else
				{
					MessageLog.Warning(FText::FromString(Msg.Message));
				}
			}
			FFormatNamedArguments Arguments;
			Arguments.Add(TEXT("ObjectName"), FText::FromString(Definition->GetName()));
			MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_ValidateFailed", "Failed to validate definition \"{ObjectName}\". See output log for more details"), Arguments));
			MessageLog.Open(EMessageSeverity::Error);
		}
	}
}

void FRigMapperEditorModule::BakeDefinitions(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<URigMapperLinkedDefinitions*> Definitions = GetLinkedDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
	
	for (URigMapperLinkedDefinitions* LinkedDefinition : Definitions)
	{
		FRigMapperValidationContext Context;
		const bool bValid = LinkedDefinition->BakeDefinitions(&Context);

		// Log to output log
		LinkedDefinition->LogAll(Context);

		FNotificationInfo Info(FText::GetEmpty());
		Info.bFireAndForget = false;  // Persists until dismissed
		Info.FadeOutDuration = 0.0f;
		Info.ExpireDuration = 0.0f;

		if (Context.HasErrors())
		{
			Info.Text = FText::Format(LOCTEXT("LinkedDefBakingFailed", "Baking linked definitions failed: {0} error(s), {1} warning(s)"),
				FText::AsNumber(Context.GetErrorCount()), FText::AsNumber(Context.GetWarningCount()));
			Info.Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
		}
		else if (Context.HasWarnings())
		{
			Info.Text = FText::Format(LOCTEXT("LinkedDefBakingWarnings", "Baking linked definitions passed with {0} warning(s)"),
				FText::AsNumber(Context.GetWarningCount()));
			Info.Image = FAppStyle::GetBrush("Icons.WarningWithColor");
		}
		else
		{
			Info.Text = LOCTEXT("LinkedDefBakingSuccess", "Baking linked definitions successful");
			Info.Image = FAppStyle::GetBrush("Icons.SuccessWithColor");
			Info.bFireAndForget = true;
			Info.ExpireDuration = 5.0f;  // Auto-dismiss success after 5s
		}

		TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification)
		{
			Notification->SetCompletionState(Context.HasErrors() ? SNotificationItem::CS_Fail :
				Context.HasWarnings() ? SNotificationItem::CS_None :
				SNotificationItem::CS_Success);
		}

		// Open MessageLog for errors, if any
		if (Context.HasErrors())
		{
			FMessageLog MessageLog(MessageLogIdentifier);
			for (const FRigMapperValidationMessage& Msg : Context.Messages)
			{
				if (Msg.Severity == ERigMapperValidationSeverity::Error)
				{
					MessageLog.Error(FText::FromString(Msg.Message));
				}
				else
				{
					MessageLog.Warning(FText::FromString(Msg.Message));
				}
			}
			FFormatNamedArguments Arguments;
			Arguments.Add(TEXT("ObjectName"), FText::FromString(LinkedDefinition->GetName()));

			MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_BakeFailed", "Failed to bake definitions from Linked Definition \"{ObjectName}\". See output log for more details"), Arguments));
			MessageLog.Open(EMessageSeverity::Error);
		}
	}
}

void FRigMapperEditorModule::ValidateLinkedDefinitions(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<URigMapperLinkedDefinitions*> Definitions = GetLinkedDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);

	for (URigMapperLinkedDefinitions* LinkedDefinition : Definitions)
	{
		FRigMapperValidationContext Context;
		const bool bValid = LinkedDefinition->Validate(&Context);

		// Log to output log
		LinkedDefinition->LogAll(Context);

		FNotificationInfo Info(FText::GetEmpty());
		Info.bFireAndForget = false;  // Persists until dismissed
		Info.FadeOutDuration = 0.0f;
		Info.ExpireDuration = 0.0f;

		if (Context.HasErrors())
		{
			Info.Text = FText::Format(LOCTEXT("LinkedDefValidationFailed", "Validation failed: {0} error(s), {1} warning(s)"),
				FText::AsNumber(Context.GetErrorCount()), FText::AsNumber(Context.GetWarningCount()));
			Info.Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
		}
		else if (Context.HasWarnings())
		{
			Info.Text = FText::Format(LOCTEXT("LinkedDefValidationWarnings", "Validation passed with {0} warning(s)"),
				FText::AsNumber(Context.GetWarningCount()));
			Info.Image = FAppStyle::GetBrush("Icons.WarningWithColor");
		}
		else
		{
			Info.Text = LOCTEXT("LinkedDefValidationSuccess", "Validation successful");
			Info.Image = FAppStyle::GetBrush("Icons.SuccessWithColor");
			Info.bFireAndForget = true;
			Info.ExpireDuration = 5.0f;  // Auto-dismiss success after 5s
		}

		TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification)
		{
			Notification->SetCompletionState(Context.HasErrors() ? SNotificationItem::CS_Fail :
				Context.HasWarnings() ? SNotificationItem::CS_None :
				SNotificationItem::CS_Success);
		}

		// Open MessageLog for errors, if any
		if (Context.HasErrors())
		{
			FMessageLog MessageLog(MessageLogIdentifier);
			for (const FRigMapperValidationMessage& Msg : Context.Messages)
			{
				if (Msg.Severity == ERigMapperValidationSeverity::Error)
				{
					MessageLog.Error(FText::FromString(Msg.Message));
				}
				else
				{
					MessageLog.Warning(FText::FromString(Msg.Message));
				}
			}
			FFormatNamedArguments Arguments;
			Arguments.Add(TEXT("ObjectName"), FText::FromString(LinkedDefinition->GetName()));

			MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_ValidateLinkFailed", "Failed to validate definitions from Linked Definition \"{ObjectName}\". See output log for more details"), Arguments));
			MessageLog.Open(EMessageSeverity::Error);
		}
	}
}

/**
 * Pick a Skeletal Mesh, then pick which of its curves to import, and return the chosen names.
 */
static void OpenImportCurvesDialogue(TArray<FName>& OutCurveNames)
{
	TSharedPtr<SWindow> PickerWindow;
	TSharedPtr<SRigMapperCurveImportPicker> Picker;

	const FSimpleDelegate CloseWindow = FSimpleDelegate::CreateLambda(
		[&PickerWindow]()
		{
			if (PickerWindow.IsValid())
			{
				PickerWindow->RequestDestroyWindow();
			}
		});

	PickerWindow = SNew(SWindow)
		.Title(LOCTEXT("RigMapperEditorActions_PickCurves", "Import Curves from Skeletal Mesh"))
		.ClientSize(FVector2D(560, 700))
		.SupportsMinimize(false).SupportsMaximize(false)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(8)
			[
				SAssignNew(Picker, SRigMapperCurveImportPicker)
				.OnConfirmed(CloseWindow)
				.OnCancelled(CloseWindow)
			]
		];

	GEditor->EditorAddModalWindow(PickerWindow.ToSharedRef());

	// Reading the selection only on confirm is what makes closing the window by any other route (the X,
	// Escape) behave as a cancel rather than importing whatever happened to be highlighted.
	if (Picker.IsValid() && Picker->WasConfirmed())
	{
		OutCurveNames = Picker->GetSelectedCurveNames();
	}
}

void FRigMapperEditorModule::PopulateOutputNodesFromMesh(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<FName> CurveNames;
	OpenImportCurvesDialogue(CurveNames);

	if (CurveNames.Num() > 0)
	{
		TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
		FScopedTransaction Transaction(LOCTEXT("PopulateOutputNodesFromMesh", "Import output nodes from Skeletal Mesh"));

		for (URigMapperDefinition* Definition : Definitions)
		{
			// Get the live graph from the definition
			URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
			Definition->Modify();
			if (!Graph)
			{
				// Create graph at this point if it does not exist.
				Graph = NewObject<URigMapperDefinitionEditorGraph>(Definition, NAME_None, RF_Transactional);
				Definition->EditorGraph = Graph;
				Graph->Initialize(Definition);
				Graph->RebuildGraph();
				Graph->LayoutNodes();
			}
			else if (!Graph->GetDefinition())
			{
				// Existing graph is loaded from context but not yet opened in editor. Initialize it.
				Graph->Initialize(Definition);
				Graph->RebuildNodeMaps();
				Graph->NotifyGraphChanged();
			}

			Graph->Modify();
			FVector2D LastInputPos = Graph->GetNextNodeSlotPosition(ERigMapperFeatureType::Output);
			for (const FName& CurveName : CurveNames)
			{
				const FString NameStr = CurveName.ToString();

				if (URigMapperDefinitionEditorGraphNode* NewNode = Graph->CreateGraphNode(ERigMapperFeatureType::Output, nullptr, FVector2f(LastInputPos), false, NameStr))
				{
					LastInputPos = Graph->GetNextNodeSlotPositionFromNode(NewNode);
				}
			}
		}
	}
}

void FRigMapperEditorModule::OpenPreviewTab(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	/**
	 * The Preview tab is ETabState::ClosedTab by default - opening a definition should not stand up a live
	 * preview world unasked - so without a visible affordance the feature is effectively undiscoverable
	 * outside the Window menu.
	 *
	 * Routes through FindEditorForAsset rather than the menu context's own Toolkit pointer purely for
	 * consistency with ValidateDefinition above, which already resolves the toolkit this way.
	 */
	const TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditorSubsystem)
	{
		return;
	}

	for (URigMapperDefinition* Definition : Definitions)
	{
		// bFocusIfOpen=false: the point of this action is to focus the PREVIEW tab, and raising the whole
		// editor window first would fight that.
		if (FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::Editor::Private::FindDefinitionToolkit(AssetEditorSubsystem, Definition))
		{
			Toolkit->InvokePreviewTab();
		}
	}
}

void FRigMapperEditorModule::OpenPosePairsTab(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	const TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditorSubsystem)
	{
		return;
	}

	for (URigMapperDefinition* Definition : Definitions)
	{
		if (FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::Editor::Private::FindDefinitionToolkit(AssetEditorSubsystem, Definition))
		{
			Toolkit->InvokePosePairsTab();
		}
	}
}

void FRigMapperEditorModule::PopulateInputNodesFromMesh(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<FName> CurveNames;
	OpenImportCurvesDialogue(CurveNames);

	if (CurveNames.Num() > 0)
	{
		TArray<URigMapperDefinition*> Definitions = GetDefinitionsFromContext(ToolMenuContext, bFromAssetEditor);
		FScopedTransaction Transaction(LOCTEXT("PopulateInputNodesFromMesh", "Import input nodes from Skeletal Mesh"));

		for (URigMapperDefinition* Definition : Definitions)
		{
			// Get the live graph from the definition
			URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
			Definition->Modify();
			if (!Graph)
			{ 
				// Create graph at this point if it does not exist.
				Graph = NewObject<URigMapperDefinitionEditorGraph>(Definition, NAME_None, RF_Transactional);
				Definition->EditorGraph = Graph;
				Graph->Initialize(Definition);
				Graph->RebuildGraph();
				Graph->LayoutNodes();
			}
			else if (!Graph->GetDefinition())
			{
				// Existing graph is loaded from context but not yet opened in editor. Initialize it.
				Graph->Initialize(Definition);
				Graph->RebuildNodeMaps();
				Graph->NotifyGraphChanged();
			}

			Graph->Modify();
			FVector2D LastInputPos = Graph->GetNextNodeSlotPosition(ERigMapperFeatureType::Input);
			for (const FName& CurveName : CurveNames)
			{
				const FString NameStr = CurveName.ToString();

				if (URigMapperDefinitionEditorGraphNode* NewNode = Graph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f(LastInputPos), false, NameStr))
				{
					LastInputPos = Graph->GetNextNodeSlotPositionFromNode(NewNode);
				}
			}
		}
	}
}

TArray<URigMapperLinkedDefinitions*> FRigMapperEditorModule::GetLinkedDefinitionsFromContext(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<URigMapperLinkedDefinitions*> Definitions;
	
	if (bFromAssetEditor)
	{
		const UAssetEditorToolkitMenuContext* ToolkitMenuContext = ToolMenuContext.FindContext<UAssetEditorToolkitMenuContext>();
	
		if (ToolkitMenuContext && ToolkitMenuContext->Toolkit.IsValid())
		{
			for (UObject* Object : ToolkitMenuContext->GetEditingObjects())
			{
				if (URigMapperLinkedDefinitions* Definition = Cast<URigMapperLinkedDefinitions>(Object))
				{
					Definitions.Add(Definition);
				}
			}
		}
		
	}
	else
	{
		if (const UContentBrowserAssetContextMenuContext* Context = UContentBrowserAssetContextMenuContext::FindContextWithAssets(ToolMenuContext))
		{
			Definitions = Context->LoadSelectedObjects<URigMapperLinkedDefinitions>();
		}
	}
	return Definitions;
}

TArray<URigMapperDefinition*> FRigMapperEditorModule::GetDefinitionsFromContext(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor)
{
	TArray<URigMapperDefinition*> Definitions;
	
	if (bFromAssetEditor)
	{
		const UAssetEditorToolkitMenuContext* ToolkitMenuContext = ToolMenuContext.FindContext<UAssetEditorToolkitMenuContext>();
	
		if (ToolkitMenuContext && ToolkitMenuContext->Toolkit.IsValid())
		{
			for (UObject* Object : ToolkitMenuContext->GetEditingObjects())
			{
				if (URigMapperDefinition* Definition = Cast<URigMapperDefinition>(Object))
				{
					Definitions.Add(Definition);
				}
			}
		}
		
	}
	else
	{
		if (const UContentBrowserAssetContextMenuContext* Context = UContentBrowserAssetContextMenuContext::FindContextWithAssets(ToolMenuContext))
		{
			Definitions = Context->LoadSelectedObjects<URigMapperDefinition>();
		}
	}
	return Definitions;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FRigMapperEditorModule, RigMapperEditor)
