// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SEaseCurveLibraryComboBox.h"
#include "EaseCurveLibrary.h"
#include "EaseCurveStyle.h"
#include "EaseCurveTool.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SButton.h"

#define LOCTEXT_NAMESPACE "SEaseCurveLibraryComboBox"

namespace UE::EaseCurveTool
{

void SEaseCurveLibraryComboBox::Construct(const FArguments& InArgs, const TSharedRef<FEaseCurveTool>& InTool)
{
	WeakTool = InTool;
	Host = InArgs._Host;

	PresetLibraryFactory = TStrongObjectPtr(NewObject<UEaseCurveLibraryFactory>());

	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.ButtonStyle(FEaseCurveStyle::Get(), TEXT("ToolButton"))
			.VAlign(VAlign_Center)
			.ToolTipText(LOCTEXT("OpenEaseCurveToolTabToolTip", "Open the Ease Curve Tool in its own tab window"))
			.Visibility(this, &SEaseCurveLibraryComboBox::GetOpenTabButtonVisibility)
			.OnClicked(this, &SEaseCurveLibraryComboBox::OpenEaseCurveToolTab)
			[
				SNew(SImage)
				.DesiredSizeOverride(FVector2D(FEaseCurveStyle::Get().GetFloat(TEXT("ToolButton.ImageSize"))))
				.ColorAndOpacity(FSlateColor::UseForeground())
				.Image(FAppStyle::GetBrush(TEXT("Profiler.EventGraph.ExpandSelection")))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UEaseCurveLibrary::StaticClass())
			.NewAssetFactories(TArray<UFactory*> { PresetLibraryFactory.Get() })
			.AllowClear(false)
			.AllowCreate(true)
			.DisplayThumbnail(true)
			.DisplayUseSelected(true)
			.DisplayBrowse(true)
			.ObjectPath(this, &SEaseCurveLibraryComboBox::GetSelectedPath)
			.OnObjectChanged(this, &SEaseCurveLibraryComboBox::HandleLibrarySelected)
		]
	];
}

FString SEaseCurveLibraryComboBox::GetSelectedPath() const
{
	const TSharedPtr<FEaseCurveTool> Tool = WeakTool.Pin();
	const UEaseCurveLibrary* const PresetLibrary = Tool.IsValid() ? Tool->GetPresetLibrary() : nullptr;
	return PresetLibrary ? PresetLibrary->GetPathName() : FString();
}

void SEaseCurveLibraryComboBox::HandleLibrarySelected(const FAssetData& InAssetData)
{
	const TSharedPtr<FEaseCurveTool> Tool = WeakTool.Pin();
	if (!Tool.IsValid())
	{
		return;
	}

	UEaseCurveLibrary* const PresetLibrary = Cast<UEaseCurveLibrary>(InAssetData.GetAsset());
	Tool->SetPresetLibrary(PresetLibrary);
}

EVisibility SEaseCurveLibraryComboBox::GetOpenTabButtonVisibility() const
{
	// The tab this widget sits in is the tab the button opens, so the widget the tab shows never offers
	// it, whatever the tool reports.
	if (Host == EEaseCurveToolHost::Tab)
	{
		return EVisibility::Collapsed;
	}

	if (const TSharedPtr<FEaseCurveTool> Tool = WeakTool.Pin())
	{
		// Offered by every other host only while the tab is closed, because a tab that is already open
		// has nothing to open.
		return Tool->IsToolTabVisible() ? EVisibility::Collapsed : EVisibility::Visible;
	}
	return EVisibility::Collapsed;
}

FReply SEaseCurveLibraryComboBox::OpenEaseCurveToolTab()
{
	if (const TSharedPtr<FEaseCurveTool> Tool = WeakTool.Pin())
	{
		Tool->ShowHideToolTab(true);
	}
	return FReply::Handled();
}

} // namespace UE::EaseCurveTool

#undef LOCTEXT_NAMESPACE
