// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SModelessToolPropertiesPanel.h"

#include "HAL/IConsoleManager.h"
#include "IDetailsView.h"
#include "InteractiveTool.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "UObject/Class.h"
#include "ViewportPanelStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SModelessSectionedDetailsView.h"

/**
 * Mirrors MeshTerrainMode.DetailsViewStyle. 0 = sectioned details view,
 * 1 = full IDetailsView. Default 0 -- the sectioned view is the headline
 * surface for modeless tools.
 */
static TAutoConsoleVariable<int32> CVarModelessDetailsViewStyle(
	TEXT("ModelessTools.DetailsViewStyle"),
	0,
	TEXT("0 = Sectioned Details View, 1 = Full Details View"));

EModelessDetailsViewStyle SModelessToolPropertiesPanel::GetDetailsViewStyle()
{
	return CVarModelessDetailsViewStyle.GetValueOnGameThread() == 0
		? EModelessDetailsViewStyle::Sectioned
		: EModelessDetailsViewStyle::Full;
}

void SModelessToolPropertiesPanel::Construct(const FArguments& InArgs)
{
	/**
	 * Build the vanilla IDetailsView once at construction. SetObjects is later
	 * driven by SetActiveTool. Args mirror MeshTerrainModeToolkit's full-view
	 * configuration.
	 *
	 * The Full path uses IDetailsView (rather than a hand-rolled walker)
	 * because IDetailsView already honors RegisterCustomClassLayout /
	 * RegisterCustomPropertyTypeLayout end-to-end.
	 */
	{
		FDetailsViewArgs FullDetailsViewArgs;
		FullDetailsViewArgs.bAllowSearch = false;
		FullDetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		FullDetailsViewArgs.bHideSelectionTip = true;
		FullDetailsViewArgs.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Automatic;
		FullDetailsViewArgs.bShowOptions = false;
		FullDetailsViewArgs.bAllowMultipleTopLevelObjects = true;

		FPropertyEditorModule& PropertyEditor =
			FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FullDetailsView = PropertyEditor.CreateDetailView(FullDetailsViewArgs);
	}

	/**
	 * Hierarchy: drop-shadow chrome -> rounded chrome -> sizing SBox -> SScrollBox.
	 * Drop shadow + rounded brush match the visual language used elsewhere
	 * (palette, QS bar, visualizer overlays) -- panel-versus-viewport chrome.
	 */
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"))
		.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			.Padding(2.f, 6.f, 0.f, 6.f)
			.BorderImage(FViewportPanelStyle::Get()->GetBrush("ViewportPanel.RoundedSectionBandBrush"))
			[
				SNew(SBox)
				.WidthOverride(250.f)
				.MaxDesiredHeight(300.f)
				[
					SNew(SScrollBox)
					.Orientation(Orient_Vertical)
					.ConsumeMouseWheel(EConsumeMouseWheel::Always)

					/** Sectioned tabs view -- visible when cvar == Sectioned. */
					+ SScrollBox::Slot()
					[
						SNew(SBox)
						.Visibility_Lambda([]()
						{
							return GetDetailsViewStyle() == EModelessDetailsViewStyle::Sectioned
								? EVisibility::Visible : EVisibility::Collapsed;
						})
						[
							SAssignNew(SectionedDetailsView, UE::ModelessTools::SModelessSectionedDetailsView)
							.ToolsContext(InArgs._ToolsContext)
							.CompletionButtonVisibility(InArgs._CompletionButtonVisibility)
						]
					]

					/** Full IDetailsView -- visible when cvar == Full. */
					+ SScrollBox::Slot()
					[
						SNew(SBox)
						.Visibility_Lambda([]()
						{
							return GetDetailsViewStyle() == EModelessDetailsViewStyle::Full
								? EVisibility::Visible : EVisibility::Collapsed;
						})
						[
							FullDetailsView.ToSharedRef()
						]
					]
				]
			]
		]
	];
}

void SModelessToolPropertiesPanel::SetActiveTool(UInteractiveTool* Tool)
{
	WeakActiveTool = Tool;

	if (SectionedDetailsView.IsValid())
	{
		SectionedDetailsView->SetActiveTool(Tool);
	}
	if (FullDetailsView.IsValid())
	{
		FullDetailsView->SetObjects(Tool ? Tool->GetToolProperties(true) : TArray<UObject*>());
	}
}

void SModelessToolPropertiesPanel::ClearActiveTool()
{
	WeakActiveTool = nullptr;

	if (SectionedDetailsView.IsValid())
	{
		SectionedDetailsView->ClearActiveTool();
	}
	if (FullDetailsView.IsValid())
	{
		FullDetailsView->SetObject(nullptr);
	}
}

void SModelessToolPropertiesPanel::RefreshProperties()
{
	if (UInteractiveTool* Tool = WeakActiveTool.Get())
	{
		if (SectionedDetailsView.IsValid())
		{
			SectionedDetailsView->RefreshProperties();
		}
		if (FullDetailsView.IsValid())
		{
			FullDetailsView->SetObjects(Tool->GetToolProperties(true));
		}
	}
}
