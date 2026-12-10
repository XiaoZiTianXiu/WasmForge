// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SetBindingEditor.h"

#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "AnimationEditorViewportClient.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "IPersonaViewport.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ToolMenus.h"
#include "PersonaModule.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "PropertyEditorModule.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IPersonaToolkit.h"
#include "IPersonaEditorModeManager.h"
#include "Animation/Skeleton.h"
#include "DetailsViewArgs.h"
#include "UAF/AbstractSkeleton/Sets/SSetSkeletonTree.h"
#include "UAF/AbstractSkeleton/Sets/SSetBinding.h"
#include "UAF/AbstractSkeleton/Sets/SAttributesList.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserModule.h"
#include "ContentBrowserDataSource.h"
#include "IPersonaPreviewScene.h"
#include "Engine/SkeletalMesh.h"

#define LOCTEXT_NAMESPACE "UE::UAF::FAbstractSkeletonEditor"

namespace UE::UAF::Editor
{
	namespace SetBindingEditorTabs
	{
		static const FName TabId_Viewport(TEXT("Viewport"));
		static const FName TabId_Details(TEXT("Details"));
		static const FName TabId_AssetBrowser(TEXT("AssetBrowser"));
		static const FName TabId_SkeletonTree(TEXT("SkeletonTree"));
		static const FName TabId_Attributes(TEXT("Attributes"));
		static const FName TabId_Bindings(TEXT("Bindings"));
	}

	FSetBindingEditor::~FSetBindingEditor()
	{
		SetBinding->UnregisterOnSkeletonChanged(OnSkeletonChangedDelegateHandle);
		SetBinding->UnregisterOnBindingsChanged(BindingsChangedHandle);
	}

	void FSetBindingEditor::InitEditor(TNonNullPtr<UAbstractSkeletonSetBinding> InSetBinding, const TSharedPtr<IToolkitHost> InToolkitHost)
	{
		using namespace SetBindingEditorTabs;
		
		SetBinding = InSetBinding.Get();

		FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");
		PersonaToolkit = PersonaModule.CreatePersonaToolkit(SetBinding.Get(), FPersonaToolkitArgs(), SetBinding->GetSkeleton());
		
		const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("FSetBindingEditor_v1")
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

		FAssetEditorToolkit::InitAssetEditor(EToolkitMode::Standalone, InToolkitHost, "AbstractSkeletonEditor", Layout, true, true, InSetBinding.Get());

		ExtendToolbar();
		RegenerateMenusAndToolbars();
	}

	void FSetBindingEditor::RegisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		using namespace SetBindingEditorTabs;

		FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

		CreateEditorModeManager();

		WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("WorkspaceMenuCategory", "Set Binding"));

		OnSkeletonChangedDelegateHandle = SetBinding->RegisterOnSkeletonChanged(FSimpleMulticastDelegate::FDelegate::CreateLambda([SetBinding = this->SetBinding]()
			{
				// The Persona toolkit and viewports are not well suited to having the skeleton changed.
				// We should follow what the other editors do and reopen the editor when the skeleton changes.
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(SetBinding);
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(SetBinding);
			}));
		
		PersonaToolkit->GetPreviewScene()->RegisterOnSelectedBonesChanged(FOnSelectedBonesChanged::CreateLambda([this](const TArray<FName>& SelectedBoneNames, ESelectInfo::Type)
			{
				SkeletonTreeWidget->SetSelection(SelectedBoneNames);
			}));

		BindingsChangedHandle = SetBinding->RegisterOnBindingsChanged(FSimpleMulticastDelegate::FDelegate::CreateSP(this, &FSetBindingEditor::UpdateBoneColourOverrides));

		// Viewport tab
		InTabManager->RegisterTabSpawner(TabId_Viewport, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");

				FPersonaViewportArgs PersonaViewportArgs(PersonaToolkit->GetPreviewScene());
				PersonaViewportArgs.OnViewportCreated = FOnViewportCreated::CreateSP(this, &FSetBindingEditor::OnViewportCreated);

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
						SAssignNew(SkeletonTreeWidget, SSetsSkeletonTree, SetBinding)
						.OnBoneSelected_Lambda([this]()
							{
								const TArray<FName> SelectedBones = SkeletonTreeWidget->GetSelection();
								PersonaToolkit->GetPreviewScene()->SetSelectedBones(SelectedBones, ESelectInfo::Direct);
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
						SAssignNew(AttributesListWidget, SSetsAttributesList, SetBinding)
					];
			}))
			.SetDisplayName(LOCTEXT("Attributes_TabDisplayName", "Attributes"))
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "AnimGraph.Attribute.Attributes.Icon"));

		// Bindings tab
		InTabManager->RegisterTabSpawner(TabId_Bindings, FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
			{
				return SNew(SDockTab)
					[
						SAssignNew(SetBindingWidget, SSetBinding, SetBinding)
					];
			}))
			.SetDisplayName(LOCTEXT("SetsTab_DisplayName", "Set Bindings"))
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

				DetailsView->SetObject(SetBinding);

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
				Filter.ClassPaths.Add(UAbstractSkeletonSetBinding::StaticClass()->GetClassPathName());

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

	void FSetBindingEditor::UnregisterTabSpawners(const TSharedRef<class FTabManager>& InTabManager)
	{
		using namespace SetBindingEditorTabs;

		FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
		InTabManager->UnregisterTabSpawner(TabId_SkeletonTree);
		InTabManager->UnregisterTabSpawner(TabId_Attributes);
		InTabManager->UnregisterTabSpawner(TabId_Bindings);
		InTabManager->UnregisterTabSpawner(TabId_Viewport);
		InTabManager->UnregisterTabSpawner(TabId_Details);
		InTabManager->UnregisterTabSpawner(TabId_AssetBrowser);
	}
	
	void FSetBindingEditor::OnViewportCreated(const TSharedRef<IPersonaViewport>& InPersonaViewport)
	{
		FAnimationViewportClient& AnimViewportClient = static_cast<FAnimationViewportClient&>(InPersonaViewport->GetViewportClient());
		WeakViewportClient = AnimViewportClient.AsShared();
		UpdateBoneColourOverrides();
	}

	void FSetBindingEditor::UpdateBoneColourOverrides() const
	{
		TSharedPtr<FAnimationViewportClient> ViewportClient = WeakViewportClient.Pin();
		if (!ViewportClient.IsValid() || !SetBinding)
		{
			return;
		}

		UDebugSkelMeshComponent* MeshComp = PersonaToolkit->GetPreviewScene()->GetPreviewMeshComponent();
		if (!MeshComp)
		{
			return;
		}

		const UPersonaOptions* PersonaOptions = GetDefault<UPersonaOptions>();
		const FLinearColor UnboundColour = PersonaOptions->UnboundBoneColor;
		const FLinearColor BoundColour = PersonaOptions->BoundBoneColor;

		TSet<FName> BoundBones;
		for (const FAbstractSkeleton_BoneBinding& Binding : SetBinding->GetBoneBindings())
		{
			BoundBones.Add(Binding.BoneName);
		}

		const FReferenceSkeleton& RefSkeleton = MeshComp->GetReferenceSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();

		TArray<FLinearColor> BoneColors;
		BoneColors.SetNum(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			BoneColors[BoneIndex] = BoundBones.Contains(RefSkeleton.GetBoneName(BoneIndex)) ? BoundColour : UnboundColour;
		}

		ViewportClient->SetBoneColorOverrides(MoveTemp(BoneColors));
	}

	void FSetBindingEditor::ExtendToolbar()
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

					if (SetBinding)
					{
						TSharedRef<class IAssetFamily> AssetFamily = PersonaModule.CreatePersonaAssetFamily(SetBinding);
						TSharedRef<SWidget> Widget = PersonaModule.CreateAssetFamilyShortcutWidget(SharedThis(this), AssetFamily);
						AddToolbarWidget(Widget);
					}
				}
			));
	}

	void FSetBindingEditor::CreateEditorModeManager()
	{
		FPersonaModule& PersonaModule = FModuleManager::LoadModuleChecked<FPersonaModule>("Persona");
		TSharedPtr<IPersonaEditorModeManager> PersonaModeManager = MakeShareable(PersonaModule.CreatePersonaEditorModeManager());

		EditorModeManager = PersonaModeManager;
	}

	FText FSetBindingEditor::GetToolkitToolTipText() const
	{
		return LOCTEXT("ToolkitTooltip", "Editor for manipulating a skeleton's label bindings");
	}

	FName FSetBindingEditor::GetToolkitFName() const
	{
		return "SetBindingEditor";
	}

	FText FSetBindingEditor::GetBaseToolkitName() const
	{
		return LOCTEXT("AbstractSkeletonEditor", "Set Binding Editor");
	}
	
	FString FSetBindingEditor::GetWorldCentricTabPrefix() const
	{
		return "Set Binding Editor ";
	}
}

#undef LOCTEXT_NAMESPACE