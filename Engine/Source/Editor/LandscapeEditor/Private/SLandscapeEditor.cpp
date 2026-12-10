// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLandscapeEditor.h"
#include "Framework/MultiBox/MultiBoxDefs.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Materials/Material.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Modules/ModuleManager.h"
#include "SlateOptMacros.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SErrorText.h"
#include "Styling/AppStyle.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "LandscapeEditTypes.h"
#include "LandscapeEditorCommands.h"
#include "LandscapeEditorObject.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "LandscapeSettings.h"
#include "HAL/IConsoleManager.h"
#include "Toolkits/AssetEditorModeUILayer.h"

#define LOCTEXT_NAMESPACE "LandscapeEditor"

void SLandscapeAssetThumbnail::Construct(const FArguments& InArgs, UObject* Asset, TSharedRef<FAssetThumbnailPool> ThumbnailPool, const FName& ClassThumbnailBrushOverride)
{
	FIntPoint ThumbnailSize = InArgs._ThumbnailSize;

	AssetThumbnail = MakeShareable(new FAssetThumbnail(Asset, ThumbnailSize.X, ThumbnailSize.Y, ThumbnailPool));
	OnAccessAsset = InArgs._OnAccessAsset;

	FAssetThumbnailConfig AssetThumbnailConfig;
	AssetThumbnailConfig.ShowAssetColor = false;

	// If the asset is null, then we purposefully don't want this layer to have a thumbnail. Display a generic icon in that case :
	if (Asset == nullptr)
	{
		AssetThumbnailConfig.bForceGenericThumbnail = true;
		AssetThumbnailConfig.ClassThumbnailBrushOverride = ClassThumbnailBrushOverride;
		AssetThumbnailConfig.bAllowHintText = false;
		AssetThumbnailConfig.AlwaysExpandTooltip = false;
		AssetThumbnailConfig.AllowAssetStatusThumbnailOverlay = false;
		AssetThumbnailConfig.ThumbnailLabel = EThumbnailLabel::Type::NoLabel;
	}

	TSharedRef<SWidget> AssetThumbnailWidget = AssetThumbnail->MakeThumbnailWidget(AssetThumbnailConfig);

	// Disable the asset tooltip altogether, the calling code will add its own if needed
	AssetThumbnailWidget->SetToolTip(TSharedPtr<IToolTip>());

	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(static_cast<float>(ThumbnailSize.X))
		.HeightOverride(static_cast<float>(ThumbnailSize.Y))
		[
			AssetThumbnailWidget
		]
	];

	if (UMaterialInterface* MaterialInterface = Cast<UMaterialInterface>(Asset))
	{
		UMaterial::OnMaterialCompilationFinished().AddSP(this, &SLandscapeAssetThumbnail::OnMaterialCompilationFinished);
	}
}

SLandscapeAssetThumbnail::~SLandscapeAssetThumbnail()
{
	UMaterial::OnMaterialCompilationFinished().RemoveAll(this);
}

void SLandscapeAssetThumbnail::OnMaterialCompilationFinished(UMaterialInterface* MaterialInterface)
{
	UMaterialInterface* MaterialAsset = Cast<UMaterialInterface>(AssetThumbnail->GetAsset());
	if (MaterialAsset)
	{
		if (MaterialAsset->IsDependent(MaterialInterface))
		{
			// Refresh thumbnail
			AssetThumbnail->SetAsset(AssetThumbnail->GetAsset());
		}
	}
}

void SLandscapeAssetThumbnail::SetAsset(UObject* Asset)
{
	AssetThumbnail->SetAsset(Asset);
}

FReply SLandscapeAssetThumbnail::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMyGeometry.IsUnderLocation(InMouseEvent.GetScreenSpacePosition()))
	{
		if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && OnAccessAsset.IsBound())
		{
			if (OnAccessAsset.Execute(AssetThumbnail->GetAsset()))
			{
				return FReply::Handled();
			}
		}
	}
	return FReply::Unhandled();
}

//////////////////////////////////////////////////////////////////////////



void FLandscapeToolKit::Init(const TSharedPtr<IToolkitHost>& InitToolkitHost)
{
	TMap<FName, TSharedPtr<FUICommandInfo>> NameToCommandMap = FLandscapeEditorCommands::Get().NameToCommandMap;

	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	TSharedRef<FUICommandList> CommandList = LandscapeEdMode->GetUICommandList();

#define MAP_MODE(ModeName) CommandList->MapAction(NameToCommandMap.FindChecked(ModeName), FUIAction(FExecuteAction::CreateSP(this, &FLandscapeToolKit::OnChangeMode, FName(ModeName)), FCanExecuteAction::CreateSP(this, &FLandscapeToolKit::IsModeEnabled, FName(ModeName)), FIsActionChecked::CreateSP(this, &FLandscapeToolKit::IsModeActive, FName(ModeName))));
	MAP_MODE(UE::Landscape::Editor::Private::Mode::Manage);
	MAP_MODE(UE::Landscape::Editor::Private::Mode::Sculpt);
	MAP_MODE(UE::Landscape::Editor::Private::Mode::Paint);
#undef MAP_MODE

#define MAP_TOOL(ToolName) CommandList->MapAction(NameToCommandMap.FindChecked(*(TEXT("Tool_") + ToolName.ToString())), FUIAction(FExecuteAction::CreateSP(this, &FLandscapeToolKit::OnChangeTool, FName(ToolName)), FCanExecuteAction::CreateSP(this, &FLandscapeToolKit::IsToolEnabled, FName(ToolName)), FIsActionChecked::CreateSP(this, &FLandscapeToolKit::IsToolActive, FName(ToolName))));
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::NoTool);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::NewLandscape);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::ResizeLandscape);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::ImportExport);

	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Sculpt);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Erase);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Paint);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Smooth);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Flatten);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Ramp);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Erosion);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::HydraErosion);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Noise);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Visibility);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::BlueprintBrush);

	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Select);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::AddComponent);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::DeleteComponent);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::MoveToLevel);

	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Mask);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::CopyPaste);
	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Mirror);

	MAP_TOOL(UE::Landscape::Editor::Private::Tool::Splines);
#undef MAP_TOOL

#define MAP_BRUSH_SET(BrushSetName) CommandList->MapAction(NameToCommandMap.FindChecked(BrushSetName), FUIAction(FExecuteAction::CreateSP(this, &FLandscapeToolKit::OnChangeBrushSet, FName(BrushSetName)), FCanExecuteAction::CreateSP(this, &FLandscapeToolKit::IsBrushSetEnabled, FName(BrushSetName)), FIsActionChecked::CreateSP(this, &FLandscapeToolKit::IsBrushSetActive, FName(BrushSetName))));
	MAP_BRUSH_SET(UE::Landscape::Editor::Private::Brush::Circle);
	MAP_BRUSH_SET(UE::Landscape::Editor::Private::Brush::Alpha);
	MAP_BRUSH_SET(UE::Landscape::Editor::Private::Brush::Pattern);
	MAP_BRUSH_SET(UE::Landscape::Editor::Private::Brush::Component);
	MAP_BRUSH_SET(UE::Landscape::Editor::Private::Brush::Gizmo);
#undef MAP_BRUSH_SET

#define MAP_BRUSH(BrushName) CommandList->MapAction(NameToCommandMap.FindChecked(BrushName), FUIAction(FExecuteAction::CreateSP(this, &FLandscapeToolKit::OnChangeBrush, FName(BrushName)), FCanExecuteAction(), FIsActionChecked::CreateSP(this, &FLandscapeToolKit::IsBrushActive, FName(BrushName))));
	MAP_BRUSH(UE::Landscape::Editor::Private::Falloff::Smooth);
	MAP_BRUSH(UE::Landscape::Editor::Private::Falloff::Linear);
	MAP_BRUSH(UE::Landscape::Editor::Private::Falloff::Spherical);
	MAP_BRUSH(UE::Landscape::Editor::Private::Falloff::Tip);
#undef MAP_BRUSH

	LandscapeEditorWidgets = SNew(SLandscapeEditor, SharedThis(this));
	BrushesWidgets = StaticCastSharedRef<FLandscapeEditorDetails>(FLandscapeEditorDetails::MakeInstance());

	FModeToolkit::Init(InitToolkitHost);
}

FName FLandscapeToolKit::GetToolkitFName() const
{
	return FName("LandscapeEditor");
}

FText FLandscapeToolKit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "Landscape");
}

FEdModeLandscape* FLandscapeToolKit::GetEditorMode() const
{
	return (FEdModeLandscape*)GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Landscape);
}

TSharedPtr<SWidget> FLandscapeToolKit::GetInlineContent() const
{
	return LandscapeEditorWidgets;
}

const TArray<FName> FLandscapeToolKit::PaletteNames = { UE::Landscape::Editor::Private::Mode::Manage, UE::Landscape::Editor::Private::Mode::Sculpt, UE::Landscape::Editor::Private::Mode::Paint };

void FLandscapeToolKit::GetToolPaletteNames(TArray<FName>& InPaletteName) const
{
	InPaletteName = PaletteNames;
}

FText FLandscapeToolKit::GetToolPaletteDisplayName(FName PaletteName) const
{

	if (PaletteName == UE::Landscape::Editor::Private::Mode::Manage)
	{
		return LOCTEXT("Mode.Manage", "Manage");
	}
	else if (PaletteName == UE::Landscape::Editor::Private::Mode::Sculpt)
	{
		return LOCTEXT("Mode.Sculpt", "Sculpt");
	}
	else if (PaletteName == UE::Landscape::Editor::Private::Mode::Paint)
	{
		return LOCTEXT("Mode.Paint",  "Paint");
	}

	return FText();
}

void FLandscapeToolKit::BuildToolPalette(FName PaletteName, class FToolBarBuilder& ToolBarBuilder)
{
	FLandscapeEditorCommands& Commands = FLandscapeEditorCommands::Get();
	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	check(LandscapeEdMode != nullptr);
	const ULandscapeSettings* Settings = GetDefault<ULandscapeSettings>();
	check(Settings != nullptr);
	const FLandscapeToolMode* LandscapeToolMode = LandscapeEdMode->FindLandscapeToolMode(PaletteName);
	check(LandscapeToolMode != nullptr);

	// Add a button for each tool using the order declared in FLandscapeToolMode, because the "toggle to next/previous tool" command needs them in the same order :
	for (const FName& ToolName : LandscapeToolMode->ValidTools)
	{
		// To be considered "effective", a tool needs to be anything but the "NoTool" mode
		bool bIsValidTool = (ToolName != UE::Landscape::Editor::Private::Tool::NoTool);

		// Make an exception for BP brush, which is is conditional to a settings : 
		if (ToolName == UE::Landscape::Editor::Private::Tool::BlueprintBrush)
		{
			bIsValidTool &= Settings->AreBlueprintToolsAllowed();
		}

		if (bIsValidTool)
		{
			TSharedPtr<FUICommandInfo> ToolCommand = Commands.NameToCommandMap.FindChecked(*(TEXT("Tool_") + ToolName.ToString()));
			ToolBarBuilder.AddToolBarButton(ToolCommand);
		}
	}
}

void FLandscapeToolKit::OnToolPaletteChanged(FName PaletteName)
{
	if (PaletteName == UE::Landscape::Editor::Private::Mode::Manage && !IsModeActive(UE::Landscape::Editor::Private::Mode::Manage ))
	{
		OnChangeMode(UE::Landscape::Editor::Private::Mode::Manage);
	}
	else if (PaletteName == UE::Landscape::Editor::Private::Mode::Sculpt && !IsModeActive(UE::Landscape::Editor::Private::Mode::Sculpt ))
	{
		OnChangeMode(UE::Landscape::Editor::Private::Mode::Sculpt); 
	}
	else if (PaletteName == UE::Landscape::Editor::Private::Mode::Paint  && !IsModeActive(UE::Landscape::Editor::Private::Mode::Paint ))
	{
		OnChangeMode(UE::Landscape::Editor::Private::Mode::Paint); 
	}
}

FText FLandscapeToolKit::GetActiveToolDisplayName() const
{
	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	if (LandscapeEdMode && LandscapeEdMode->CurrentTool)
	{
		return LandscapeEdMode->CurrentTool->GetDisplayName();
	}
	return FText::GetEmpty();
}

FText FLandscapeToolKit::GetActiveToolMessage() const
{
	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	if (LandscapeEdMode && LandscapeEdMode->CurrentTool)
	{
		return LandscapeEdMode->CurrentTool->GetDisplayMessage();
	}
	return FText::GetEmpty();
}

void FLandscapeToolKit::NotifyToolChanged()
{
	LandscapeEditorWidgets->NotifyToolChanged();
}

void FLandscapeToolKit::NotifyBrushChanged()
{
	LandscapeEditorWidgets->NotifyBrushChanged();
}

void FLandscapeToolKit::RefreshDetailPanel()
{
	LandscapeEditorWidgets->RefreshDetailPanel();
}

void FLandscapeToolKit::RefreshInspectedObjectsDetailPanel()
{
	// Focus or re-open the inspected objects details view
	if (TSharedPtr<FAssetEditorModeUILayer> ModeUILayerPtr = ModeUILayer.Pin())
	{
		TSharedPtr<FTabManager> TabManagerPtr = ModeUILayerPtr->GetTabManager();
		if (!TabManagerPtr)
		{
			return;
		}
		InspectedObjectsTab = TabManagerPtr->TryInvokeTab(UAssetEditorUISubsystem::BottomLeftTabID);

		// It's possible we fail to create a tab (e.g. permission issue)
		if (InspectedObjectsTab.IsValid())
		{
			// If we managed to create a tab, the callback should have assigned a InspectedObjectsDetailsView, though 
			check(InspectedObjectsDetailsView != nullptr);
			// Refresh the selected objects
			InspectedObjectsDetailsView->RefreshDetailPanel();
		}
	}
}

void FLandscapeToolKit::OnChangeMode(FName ModeName)
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		LandscapeEdMode->SetCurrentToolMode(ModeName);
	}
}

bool FLandscapeToolKit::IsModeEnabled(FName ModeName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsModeEnabled(ModeName);
	}

	return false;
}

bool FLandscapeToolKit::IsModeActive(FName ModeName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsModeActive(ModeName);
	}

	return false;
}

void FLandscapeToolKit::OnChangeTool(FName ToolName)
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		// If re-selecting the same tool as the one that's currently active, activate the NoTool mode, to "exit" the current tool :
		if (LandscapeEdMode->CurrentTool && LandscapeEdMode->CurrentTool->GetToolName() == ToolName)
		{
			ToolName = UE::Landscape::Editor::Private::Tool::NoTool;
		}
		LandscapeEdMode->SetCurrentTool(ToolName);
	}
}

bool FLandscapeToolKit::IsToolEnabled(FName ToolName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsToolEnabled(ToolName);
	}

	return false;
}

bool FLandscapeToolKit::IsToolActive(FName ToolName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsToolActive(ToolName);
	}

	return false;
}

void FLandscapeToolKit::OnChangeBrushSet(FName BrushSetName)
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		LandscapeEdMode->SetCurrentBrushSet(BrushSetName);
	}
}

bool FLandscapeToolKit::IsBrushSetEnabled(FName BrushSetName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsBrushSetEnabled(BrushSetName);
	}

	return false;
}

bool FLandscapeToolKit::IsBrushSetActive(FName BrushSetName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsBrushSetActive(BrushSetName);
	}

	return false;
}

void FLandscapeToolKit::OnChangeBrush(FName BrushName)
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		LandscapeEdMode->SetCurrentBrush(BrushName);
	}
}

bool FLandscapeToolKit::IsBrushActive(FName BrushName) const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return LandscapeEdMode->IsBrushActive(BrushName);
	}

	return false;
}

void FLandscapeToolKit::RequestModeUITabs()
{
	FModeToolkit::RequestModeUITabs();
	if (TSharedPtr<FAssetEditorModeUILayer> ModeUILayerPtr = ModeUILayer.Pin())
	{
		TSharedPtr<FWorkspaceItem> MenuModeCategoryPtr = ModeUILayerPtr->GetModeMenuCategory();

		if (!MenuModeCategoryPtr)
		{
			return;
		}

		InspectedObjectsTabInfo.OnSpawnTab = FOnSpawnTab::CreateSP(SharedThis(this), &FLandscapeToolKit::CreateInspectedObjectsDetailsViewTab);
		InspectedObjectsTabInfo.TabLabel = LOCTEXT("LandscapeModeDetailsViewToolboxTabLabel", "Landscape Details");
		InspectedObjectsTabInfo.TabTooltip = LOCTEXT("LandscapeModeDetailsViewToolboxTabTooltipText", "Open the Landscape Details tab, which contains the landscape editor mode's inspected object details.");
		InspectedObjectsTabInfo.TabIcon = GetEditorModeIcon();
		ModeUILayerPtr->SetModePanelInfo(UAssetEditorUISubsystem::BottomLeftTabID, InspectedObjectsTabInfo);
	}
}

void FLandscapeToolKit::InvokeUI()
{
	FModeToolkit::InvokeUI();
}

TSharedRef<SDockTab> FLandscapeToolKit::CreateInspectedObjectsDetailsViewTab(const FSpawnTabArgs& Args)
{
	TSharedPtr<SDockTab> CreatedTab = SNew(SDockTab)
		.Label(LOCTEXT("LandscapeDetailsTab", "Landscape Details"))
		.ToolTipText(LOCTEXT("LandscapeDetailsTabToolTip", "Landscape Details"))
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.Padding(2.0)
				[
					SAssignNew(InspectedObjectsDetailsView, SLandscapeEditorInspectedDetailsView)
				]
		];

	InspectedObjectsTab = CreatedTab;
	return CreatedTab.ToSharedRef();
}

//////////////////////////////////////////////////////////////////////////

BEGIN_SLATE_FUNCTION_BUILD_OPTIMIZATION
void SLandscapeEditor::Construct(const FArguments& InArgs, TSharedRef<FLandscapeToolKit> InParentToolkit)
{
	ParentToolkit = InParentToolkit;

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bAllowSearch = false;
	// Minimum size to allow the ResetToDefault button to be hit testable.
	DetailsViewArgs.RightColumnMinWidth = 35;

	DetailsPanel = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsPanel->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateSP(this, &SLandscapeEditor::GetIsPropertyVisible));

	const FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	if (LandscapeEdMode)
	{
		DetailsPanel->SetObject(LandscapeEdMode->UISettings);
	}

	ChildSlot
	[
		SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 5)
			[
				SAssignNew(Error, SErrorText)
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(0)
			[
				SNew(SVerticalBox)
					.IsEnabled(this, &SLandscapeEditor::GetLandscapeEditorIsEnabled)
					+ SVerticalBox::Slot()
					.Padding(0)
					[
						DetailsPanel.ToSharedRef()
					]
			]
	];
}
END_SLATE_FUNCTION_BUILD_OPTIMIZATION

FEdModeLandscape* SLandscapeEditor::GetEditorMode() const
{
	return (FEdModeLandscape*)GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Landscape);
}

FText SLandscapeEditor::GetErrorText() const
{
	const FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	if (LandscapeEdMode == nullptr)
	{
		return FText::GetEmpty();
	}

	ELandscapeEditingState EditState = LandscapeEdMode->GetEditingState();
	switch (EditState)
	{
		case ELandscapeEditingState::SIEWorld:
		{

			if (LandscapeEdMode->NewLandscapePreviewMode != ENewLandscapePreviewMode::None)
			{
				return LOCTEXT("IsSimulatingError_create", "Can't create landscape while simulating!");
			}
			else
			{
				return LOCTEXT("IsSimulatingError_edit", "Can't edit landscape while simulating!");
			}
		}
		case ELandscapeEditingState::PIEWorld:
		{
			if (LandscapeEdMode->NewLandscapePreviewMode != ENewLandscapePreviewMode::None)
			{
				return LOCTEXT("IsPIEError_create", "Can't create landscape in PIE!");
			}
			else
			{
				return LOCTEXT("IsPIEError_edit", "Can't edit landscape in PIE!");
			}
		}
		case ELandscapeEditingState::BadFeatureLevel:
		{
			if (LandscapeEdMode->NewLandscapePreviewMode != ENewLandscapePreviewMode::None)
			{
				return LOCTEXT("IsFLError_create", "Can't create landscape with a feature level less than SM5!");
			}
			else
			{
				return LOCTEXT("IsFLError_edit", "Can't edit landscape with a feature level less than SM5!");
			}
		}
		case ELandscapeEditingState::NoLandscape:
		{
			return LOCTEXT("NoLandscapeError", "No Landscape!");
		}
		case ELandscapeEditingState::Enabled:
		{
			return FText::GetEmpty();
		}
		default:
			checkNoEntry();
	}

	return FText::GetEmpty();
}

bool SLandscapeEditor::GetLandscapeEditorIsEnabled() const
{
	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	if (LandscapeEdMode)
	{
		Error->SetError(GetErrorText());
		return LandscapeEdMode->GetEditingState() == ELandscapeEditingState::Enabled;
	}
	return false;
}

bool SLandscapeEditor::GetInspectedObjectsDetailsIsVisible() const
{
	if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		return !LandscapeEdMode->GetInspectedObjects().IsEmpty();
	}
	return false;
}

bool SLandscapeEditor::GetIsPropertyVisible(const FPropertyAndParent& PropertyAndParent) const
{
	return ParentToolkit.Pin()->GetIsPropertyVisibleFromProperty(PropertyAndParent.Property);
}

bool FLandscapeToolKit::GetIsPropertyVisibleFromProperty(const FProperty& Property) const
{
	FEdModeLandscape* LandscapeEdMode = GetEditorMode();
	
	if (LandscapeEdMode != nullptr && LandscapeEdMode->CurrentTool != nullptr)
	{
	    // Hide all properties if the current target can't be edited. Except in New Landscape tool
		if (!LandscapeEdMode->IsToolActive(UE::Landscape::Editor::Private::Tool::NewLandscape) && !LandscapeEdMode->CanEditCurrentTarget())
		{
			return false;
		}

		if (Property.HasMetaData("ShowForMask"))
		{
			const bool bMaskEnabled = LandscapeEdMode->CurrentTool &&
				LandscapeEdMode->CurrentTool->SupportsMask() &&
				LandscapeEdMode->CurrentToolTarget.LandscapeInfo.IsValid() &&
				LandscapeEdMode->CurrentToolTarget.LandscapeInfo->SelectedRegion.Num() > 0;

			if (bMaskEnabled)
			{
				return true;
			}
		}
		if (Property.HasMetaData("ShowForTools"))
		{
			const FName CurrentToolName = LandscapeEdMode->CurrentTool->GetToolName();

			TArray<FString> ShowForTools;
			Property.GetMetaData("ShowForTools").ParseIntoArray(ShowForTools, TEXT(","), true);
			if (!ShowForTools.Contains(CurrentToolName.ToString()))
			{
				return false;
			}
		}
		if (Property.HasMetaData("ShowForBrushes") && LandscapeEdMode->LandscapeBrushSets.IsValidIndex(LandscapeEdMode->CurrentBrushSetIndex))
		{
			const FName CurrentBrushSetName = LandscapeEdMode->LandscapeBrushSets[LandscapeEdMode->CurrentBrushSetIndex].BrushSetName;
			// const FName CurrentBrushName = LandscapeEdMode->CurrentBrush->GetBrushName();

			TArray<FString> ShowForBrushes;
			Property.GetMetaData("ShowForBrushes").ParseIntoArray(ShowForBrushes, TEXT(","), true);
			if (!ShowForBrushes.Contains(CurrentBrushSetName.ToString()))
				//&& !ShowForBrushes.Contains(CurrentBrushName.ToString())
			{
				return false;
			}
		}
		if (Property.HasMetaData("ShowForTargetTypes"))
		{
			static const TCHAR* TargetTypeNames[] = { TEXT("Heightmap"), TEXT("Weightmap"), TEXT("Visibility") };

			TArray<FString> ShowForTargetTypes;
			Property.GetMetaData("ShowForTargetTypes").ParseIntoArray(ShowForTargetTypes, TEXT(","), true);

			// Target-agnostic tools (ELandscapeToolTargetType::Invalid) use the weightmap settings (see ULandscapeEditorObject::IsWeightmapTarget) :
			const ELandscapeToolTargetType CurrentTargetType = LandscapeEdMode->UISettings->IsWeightmapTarget() ? ELandscapeToolTargetType::Weightmap : LandscapeEdMode->CurrentToolTarget.TargetType;
			if (ShowForTargetTypes.FindByKey(TargetTypeNames[static_cast<uint8>(CurrentTargetType)]) == nullptr)
			{
				return false;
			}
		}
		if (Property.HasMetaData("ShowForBlueprintBrushTool"))
		{
			if (!LandscapeEdMode->IsToolActive(UE::Landscape::Editor::Private::Tool::BlueprintBrush))
			{
				return false;
			}
		}
		return true;
	}

	return false;
}

void SLandscapeEditor::NotifyToolChanged()
{
	RefreshDetailPanel();
}

void SLandscapeEditor::NotifyBrushChanged()
{
	RefreshDetailPanel();
}

void SLandscapeEditor::RefreshDetailPanel()
{
	if (const FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		// Refresh details panel
		DetailsPanel->SetObject(LandscapeEdMode->UISettings, true);
	}
}

//////////////////////////////////////////////////////////////////////////

void SLandscapeEditorInspectedDetailsView::Construct(const FArguments& InArgs)
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::ObjectsUseNameArea;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.bShowScrollBar = true;
	DetailsViewArgs.bCustomNameAreaLocation = true;
	// Minimum size to allow the ResetToDefault button to be hit testable.
	DetailsViewArgs.RightColumnMinWidth = 35;

	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);

	ChildSlot
		[
			SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.Padding(10.f, 6.f, 0.f, 4.f)
				.AutoHeight()
				[
					DetailsView->GetNameAreaWidget().ToSharedRef()
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					DetailsView.ToSharedRef()
				]
		];

	// Ensure that the details view calls SetObjects on construction
	// If its not called the panel will not show the "Select an object" message
	RefreshDetailPanel();
}

FEdModeLandscape* SLandscapeEditorInspectedDetailsView::GetEditorMode() const
{
	return (FEdModeLandscape*)GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Landscape);
}

void SLandscapeEditorInspectedDetailsView::RefreshDetailPanel()
{
	if (const FEdModeLandscape* LandscapeEdMode = GetEditorMode())
	{
		DetailsView->SetObjects(LandscapeEdMode->GetInspectedObjects());
	}
}

#undef LOCTEXT_NAMESPACE
