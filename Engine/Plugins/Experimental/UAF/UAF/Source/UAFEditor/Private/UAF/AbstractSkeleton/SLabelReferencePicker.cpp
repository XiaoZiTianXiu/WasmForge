// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AbstractSkeleton/SLabelReferencePicker.h"

#include "AttributeTypeUtil.h"
#include "DetailLayoutBuilder.h"
#include "SLabelReferencePickerTreeView.h"
#include "UAFStyle.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"

namespace UE::UAF::Editor
{
	void SLabelReferencePicker::Construct(const FArguments& InArgs)
	{
		LabelReference = InArgs._LabelReference;
		LabelRequiredType = InArgs._LabelRequiredType;
		OnLabelSelectionChanged = InArgs._OnLabelSelectionChanged;
		
		ChildSlot
		[
			SAssignNew(ComboButton, SComboButton)
			.OnGetMenuContent(FOnGetContent::CreateSP(this, &SLabelReferencePicker::CreateMenu))
			.ContentPadding(FMargin(4.0f, 2.0f, 4.0f, 2.0f))
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.AutoWidth()
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SImage)
					.ColorAndOpacity(GetAttributeDisplayColor(LabelRequiredType))
					.Image(FUAFStyle::Get().GetBrush("AbstractSkeleton.Label"))
				]
				+ SHorizontalBox::Slot()
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Visibility(LabelRequiredType ? EVisibility::Visible : EVisibility::Collapsed)
					.Text(GetAttributeDisplayText(LabelRequiredType))
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(STextBlock)
					.Visibility_Lambda([this]()
					{
						return LabelReference.IsBound() && LabelReference.Get().IsValid() ? EVisibility::Visible : EVisibility::Collapsed;
					})
					.Text_Lambda([this]()
					{
						return LabelReference.IsBound()
							? FText::FromString(FString::Format(TEXT("{0}/"), { GetNameSafe(LabelReference.Get().LabelCollection) }))
							: FText::FromName(NAME_None);
					})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text_Lambda([this]()
					{
						return LabelReference.IsBound()
							? FText::FromName(LabelReference.Get().FindName())
							: FText::FromName(NAME_None);
					})
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			]
		];
	}
	
	TSharedRef<SWidget> SLabelReferencePicker::CreateMenu()
	{
		TSharedRef<SLabelReferencePickerTreeView> TreeView = SNew(SLabelReferencePickerTreeView)
			.LabelRequiredType(LabelRequiredType)
			.OnLabelSelectionChanged_Lambda([this](const FUAFLabelReference& InLabelReference)
			{
				// Forward the event outbound
				OnLabelSelectionChanged.ExecuteIfBound(InLabelReference);
			});

		ComboButton->SetMenuContentWidgetToFocus(TreeView->GetWidgetToFocusOnOpen());

		return SNew(SBox)
		.WidthOverride(300.0f)
		.HeightOverride(400.0f)
		[
			SNew(SBorder)
			[
				TreeView
			]
		];
	}
}
