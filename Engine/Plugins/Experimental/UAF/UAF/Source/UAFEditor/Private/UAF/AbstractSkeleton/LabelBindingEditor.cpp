// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LabelBindingEditor.h"

#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ToolMenus.h"
#include "PersonaModule.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IPersonaToolkit.h"
#include "IPersonaEditorModeManager.h"
#include "Animation/Skeleton.h"
#include "DetailsViewArgs.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserModule.h"
#include "ContentBrowserDataSource.h"
#include "IPersonaPreviewScene.h"
#include "UAF/AbstractSkeleton/Labels/SLabelBinding.h"
#include "UAF/AbstractSkeleton/Labels/SLabelSkeletonTree.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::FLabelBindingEditor"

namespace UE::UAF::Editor
{
	namespace LabelBindingEditorTabs
	{
		static const FName TabId_Viewport(TEXT("Viewport"));
		static const FName TabId_Details(TEXT("Details"));
		static const FName TabId_AssetBrowser(TEXT("AssetBrowser"));
		static const FName TabId_SkeletonTree(TEXT("SkeletonTree"));
		static const FName TabId_Attributes(TEXT("Attributes"));
		static const FName TabId_Bindings(TEXT("Bindings"));
	}

	void FLabelBindingEditor::InitEditor(TNonNullPtr<UAbstractSkeletonLabelBinding> InLabelBinding, const TSharedPtr<IToolkitHost> InToolkitHost)
	{
		using namespace LabelBindingEditorTabs;

		LabelBinding = InLabelBinding.Get();

		FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");
		PersonaToolkit = PersonaModule.CreatePersonaToolkit(LabelBinding.Get(), FPersonaToolkitArgs(), LabelBinding->GetSkeleton());

		const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("FLabelBindingEditor_v1")
			->AddArea
			(
				FTabManager::NewPrimaryArea()->SetOrientation(Orient_Horizontal)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.35f)
					->SetHideTabWell(true)
					->AddTab(TabId_Viewport, ETabState::OpenedTab)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.25f)
					->AddTab(TabId_SkeletonTree, ETabState::OpenedTab)
					->AddTab(TabId_Attributes, ETabState::OpenedTab)
					->SetForegroundTab(TabId_SkeletonTree)
				)
				->Split
				(
					FTabManager::NewStack()
					->SetSizeCoefficient(0.2f)
					->AddTab(TabId_Bindings, ETabState::OpenedTab)
					->SetForegroundTab(TabId_Bindings)
				)
				->Split
				(
					FTabManager::NewSplitter()
					->SetSizeCoefficient(0.2f)
					->SetOrientation(Orient_Vertical)
					->Split
					(
						FTabManager::NewStack()
						->SetHideTabWell(false)
						->SetSizeCoefficient(0.5f)
						->AddTab(TabId_Details, ETabState::OpenedTab)
					)
					->Split
					(
						FTabManager::NewStack()
						->SetHideTabWell(false)
						->SetSizeCoefficient(0.5f)
						->AddTab(TabId_AssetBrowser, ETabState::OpenedTab)
					)
				)
			);

		FAssetEditorToolkit::InitAssetEditor(EToolkitMode::Standalone, InToolkitHost, "LabelBindingEditor", Layout, true, true, InLabelBinding.Get());

		ExtendToolbar();
		RegenerateMenusAndToolbars();
	}

	void FLabelBindingEditor::RegisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		using namespace LabelBindingEditorTabs;

		FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

		CreateEditorModeManager();

		WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenuCategory", "Label Binding"));

		// Viewport tab
		InTabManager->RegisterTabSpawner(TabId_Viewport, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

				FPersonaViewportArgs PersonaViewportArgs(PersonaToolkit->GetPreviewScene());

				TSharedRef<FWorkflowTabFactory> ViewportTabFactory = PersonaModule.CreatePersonaViewportTabFactory(SharedThis(this), PersonaViewportArgs);

				FWorkflowTabSpawnInfo SpawnInfo;

				return SNew(SDockTab)
					[
						ViewportTabFactory->CreateTabBody(SpawnInfo)
					];
			}))
			.SetDisplayName(LOCTEXT("ViewportTab_DisplayName", "Viewport"))
			.SetGroup(WorkspaceMenuCategory.ToSharedRef());

		// Skeleton tree tab
		InTabManager->RegisterTabSpawner(TabId_SkeletonTree, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				return SNew(SDockTab)
					[
						SAssignNew(LabelSkeletonTreeWidget, SLabelSkeletonTree, LabelBinding)
						.OnBoneSelected_Lambda([this]()
							{
								const TArray<FName> SelectedBones = LabelSkeletonTreeWidget->GetSelection();
								PersonaToolkit->GetPreviewScene()->SetSelectedBones(SelectedBones, ESelectInfo::Direct);
							})
						.OnHyperlinkLabel_Lambda([this](FUAFLabelReference InLabel)
							{
								LabelBindingWidget->ScrollToLabel(InLabel);
							})
					];
			}))
			.SetDisplayName(LOCTEXT("SkeletonTree_TabDisplayName", "Skeleton Tree"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Persona.Tabs.SkeletonTree"));

		// Attributes tab
		InTabManager->RegisterTabSpawner(TabId_Attributes, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				return SNew(SDockTab)
					[
						SNullWidget::NullWidget
					];
			}))
			.SetDisplayName(LOCTEXT("Attributes_TabDisplayName", "Attributes"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "AnimGraph.Attribute.Attributes.Icon"));

		// Bindings tab
		InTabManager->RegisterTabSpawner(TabId_Bindings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				return SNew(SDockTab)
					[
						SAssignNew(LabelBindingWidget, SLabelBinding, LabelBinding)
					];
			}))
			.SetDisplayName(LOCTEXT("BindingsTab_DisplayName", "Label Bindings"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Link"));

		// Details tab
		InTabManager->RegisterTabSpawner(TabId_Details, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				FDetailsViewArgs DetailsArgs;
				DetailsArgs.bAllowFavoriteSystem = false;
				DetailsArgs.bAllowSearch = false;
				DetailsArgs.bLockable = false;
				DetailsArgs.bHideSelectionTip = true;
				DetailsArgs.bShowOptions = false;

				FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
				TSharedRef<IDetailsView> DetailsView = PropertyEditorModule.CreateDetailView(DetailsArgs);

				DetailsView->SetObject(LabelBinding);

				return SNew(SDockTab)
					[
						DetailsView
					];
			}))
			.SetDisplayName(LOCTEXT("DetailsTab_DisplayName", "Details"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

		// Asset browser tab
		InTabManager->RegisterTabSpawner(TabId_AssetBrowser, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				FARFilter Filter;
				Filter.ClassPaths.Add(UAbstractSkeletonLabelBinding::StaticClass()->GetClassPathName());

				FAssetPickerConfig Config;
				Config.Filter = Filter;
				Config.InitialAssetViewType = EAssetViewType::Column;
				Config.bShowPathInColumnView = true;
				Config.bSortByPathInColumnView = true;

				Config.HiddenColumnNames.Add(TEXT("Class"));
				Config.HiddenColumnNames.Add(ContentBrowserItemAttributes::ItemDiskSize.ToString());
				Config.HiddenColumnNames.Add(ContentBrowserItemAttributes::VirtualizedData.ToString());

				FContentBrowserModule& ContentBrowserModule = FModuleManager::Get().LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));

				return SNew(SDockTab)
					[
						ContentBrowserModule.Get().CreateAssetPicker(Config)
					];
			}))
			.SetDisplayName(LOCTEXT("AssetBrowserTab_DisplayName", "Asset Browser"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ContentBrowser.TabIcon"));
	}

	void FLabelBindingEditor::UnregisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		using namespace LabelBindingEditorTabs;

		FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
		InTabManager->UnregisterTabSpawner(TabId_SkeletonTree);
		InTabManager->UnregisterTabSpawner(TabId_Attributes);
		InTabManager->UnregisterTabSpawner(TabId_Bindings);
		InTabManager->UnregisterTabSpawner(TabId_Viewport);
		InTabManager->UnregisterTabSpawner(TabId_Details);
		InTabManager->UnregisterTabSpawner(TabId_AssetBrowser);
	}
	
	void FLabelBindingEditor::ExtendToolbar()
	{
		TSharedPtr<FExtender> ToolbarExtender = MakeShareable(new FExtender);
		AddToolbarExtender(ToolbarExtender);

		ToolbarExtender->AddToolBarExtension(
			"Asset",
			EExtensionHook::After,
			GetToolkitCommands(),
			FToolBarExtensionDelegate::CreateLambda([this](FToolBarBuilder& ToolbarBuilder)
				{
					FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

					if (LabelBinding)
					{
						TSharedRef<class IAssetFamily> AssetFamily = PersonaModule.CreatePersonaAssetFamily(LabelBinding);
						TSharedRef<SWidget> Widget = PersonaModule.CreateAssetFamilyShortcutWidget(SharedThis(this), AssetFamily);
						AddToolbarWidget(Widget);
					}
				}
			));
	}

	void FLabelBindingEditor::CreateEditorModeManager()
	{
		FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");
		TSharedPtr<IPersonaEditorModeManager> PersonaModeManager = MakeShareable(PersonaModule.CreatePersonaEditorModeManager());

		EditorModeManager = PersonaModeManager;
	}

	FText FLabelBindingEditor::GetToolkitToolTipText() const
	{
		return LOCTEXT("ToolkitTooltip", "Editor for manipulating a skeleton's label bindings");
	}

	FName FLabelBindingEditor::GetToolkitFName() const
	{
		return "LabelBindingEditor";
	}

	FText FLabelBindingEditor::GetBaseToolkitName() const
	{
		return LOCTEXT("BaseToolkitName", "Label Binding Editor");
	}

	FString FLabelBindingEditor::GetWorldCentricTabPrefix() const
	{
		return "Label Binding Editor ";
	}
}

#undef LOCTEXT_NAMESPACE