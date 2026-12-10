// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintKeyStatus.h"

#include "ControlRigEditorStyle.h"
#include "Editor/Constraints/ViewModels/List/ConstraintsListViewModel.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"

#define LOCTEXT_NAMESPACE "SConstraintKeyStatus"

namespace UE::ControlRigEditor
{
void SConstraintKeyStatus::Construct(
	const FArguments& InArgs,
	const TSharedPtr<FConstraintListItem>& InItem,
	const TSharedPtr<FConstraintsListViewModel>& InViewModel)
{
	Item = InItem;
	ViewModel = InViewModel;

	ChildSlot
	[
		SNew(SButton)
		.ButtonStyle(&FControlRigEditorStyle::Get().GetWidgetStyle<FButtonStyle>("ControlRig.Constraints.IconButton"))
		.ContentPadding(FControlRigEditorStyle::Get().GetFloat("ControlRig.Constraints.IconButtonPadding"))
		.OnClicked(this, &SConstraintKeyStatus::OnClicked)
		.IsEnabled_Lambda([this]{ return ViewModel->CanAddToggleConstraintKey(); })
		.ToolTipText(LOCTEXT("KeyConstraintToolTip", "Toggle this constraint on / off.\nAdds an active keyframe for this constraint."))
		[
			SNew(SImage)
			.Image(this, &SConstraintKeyStatus::GetKeyBrush)
			.ColorAndOpacity(FSlateColor::UseForeground())
		]
	];
}

const FSlateBrush* SConstraintKeyStatus::GetKeyBrush() const
{
	const FName KeyedBrush("ControlRig.Constraints.Keyed");
	const FName UnkeyedBrush("ControlRig.Constraints.Unkeyed");
	const bool bKeyed = ViewModel.IsValid() && ViewModel->IsConstraintKeyed(Item);
	return FControlRigEditorStyle::Get().GetBrush(bKeyed ? KeyedBrush : UnkeyedBrush);
}

FReply SConstraintKeyStatus::OnClicked()
{
	ViewModel->AddToggleConstraintKey(Item);
	return FReply::Handled();
}
}

#undef LOCTEXT_NAMESPACE