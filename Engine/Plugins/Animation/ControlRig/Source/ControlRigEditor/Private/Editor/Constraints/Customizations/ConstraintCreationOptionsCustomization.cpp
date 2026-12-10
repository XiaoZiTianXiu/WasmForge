// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintCreationOptionsCustomization.h"

#include "Builder/ConstraintTypeNodeBuilder.h"
#include "ControlRigEditorStyle.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/Commands/ControlRigConstraintsCommands.h"
#include "Editor/Constraints/Data/ConstraintCreationMainOptionsObject.h"
#include "Editor/Constraints/ViewModels/Creation/ConstraintCreationViewModel.h"
#include "Editor/Constraints/Views/Creation/SAutoModeToggleButton.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"

#define LOCTEXT_NAMESPACE "ConstraintCreationOptions"

namespace UE::ControlRigEditor
{
TSharedRef<IDetailCustomization> FConstraintCreationOptionsCustomization::MakeInstance(
	TSharedRef<FConstraintCreationViewModel> InViewModel,
	TSharedRef<FConstraintsAutoModeViewModel> InAutoModeViewModel
	)
{
	return MakeShared<FConstraintCreationOptionsCustomization>(InViewModel, InAutoModeViewModel);
}

FConstraintCreationOptionsCustomization::FConstraintCreationOptionsCustomization(
	const TSharedRef<FConstraintCreationViewModel>& InViewModel,
	const TSharedRef<FConstraintsAutoModeViewModel>& InAutoModeViewModel
	)
	: ViewModel(InViewModel)
	, AutoModeViewModel(InAutoModeViewModel)
{
}

void FConstraintCreationOptionsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// Options is flattened (ShowOnlyInnerProperties), so its members - including Type - appear under the "Options" category.
	const TSharedRef<IPropertyHandle> OptionsHandle =
		DetailBuilder.GetProperty(UControlRig_ConstraintCreationMainOptionsObject::GetOptionsPropertyName());

	IDetailCategoryBuilder& OptionsCategory = DetailBuilder.EditCategory(TEXT("Options"));

	// Places the Swap button and the auto-mode toggle at the end of the "Options" category header row.
	OptionsCategory.HeaderContent(MakeHeaderContent());

	// Replace the default enum drop-downs with icon-button rows, keeping each row under its original category.
	const TSharedPtr<IPropertyHandle> TypeHandle =
		OptionsHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FControlRig_ConstraintCreationMainOptions, Type));
	if (TypeHandle.IsValid() && TypeHandle->IsValidHandle())
	{
		DetailBuilder.HideProperty(TypeHandle);
		OptionsCategory.AddCustomBuilder(MakeShared<FConstraintTypeNodeBuilder>(TypeHandle));
	}
}

TSharedRef<SWidget> FConstraintCreationOptionsCustomization::MakeHeaderContent() const
{
	return SNew(SBox)
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(5.f, 1.f)
		[
			SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				MakeSwapButton()
			]

			+SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SAutoModeToggleButton, AutoModeViewModel)
			]
		];
}

TSharedRef<SWidget> FConstraintCreationOptionsCustomization::MakeSwapButton() const
{
	// Capture the view model by value so the button callbacks stay valid even if this customization is rebuilt.
	const TSharedRef<FConstraintCreationViewModel> CapturedViewModel = ViewModel;

	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.VAlign(VAlign_Center)
		.IsEnabled_Lambda([CapturedViewModel]
		{
			return CapturedViewModel->CanSwapChildrenAndParent();
		})
		.ToolTip(CreateToolTip(
			TAttribute<FText>::CreateLambda([CapturedViewModel]
			{
				return CapturedViewModel->CanSwapChildrenAndParent()
					? LOCTEXT("Swap_Tooltip", "Swap the parent and the child.")
					: LOCTEXT("Swap_Disabled_Tooltip", "Set both a parent and a child to swap them.");
			}),
			FControlRigConstraintsCommands::Get().SwapChildrenAndParent))
		.OnClicked_Lambda([CapturedViewModel]
		{
			CapturedViewModel->SwapChildrenAndParent();
			return FReply::Handled();
		})
		[
			SNew(SImage)
			.Image(FControlRigEditorStyle::Get().GetBrush("ControlRig.Constraints.Swap"))
			.ColorAndOpacity(FSlateColor::UseForeground())
		];
}
}

#undef LOCTEXT_NAMESPACE