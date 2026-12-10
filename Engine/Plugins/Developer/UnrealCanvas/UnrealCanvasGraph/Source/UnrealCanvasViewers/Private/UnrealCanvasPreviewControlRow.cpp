// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPreviewControlRow.h"

#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UnrealCanvasPreviewControls::MakeControlRow(TConstArrayView<FUnrealCanvasPreviewControl> Controls)
{
	if (Controls.Num() == 0)
	{
		// Null rather than an empty box, so a viewer with no controls leaves no reserved gap in the header
		// and no widgets holding closures onto a body that has been replaced.
		return SNullWidget::NullWidget;
	}

	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);

	for (const FUnrealCanvasPreviewControl& Control : Controls)
	{
		// By value: the descriptor lives only as long as the array above, and the closures inside it are
		// what the widget calls for the rest of its life.
		const FUnrealCanvasPreviewControl Copy = Control;

		auto VisibilityOf = [Copy]
		{
			return !Copy.IsAvailable || Copy.IsAvailable() ? EVisibility::Visible : EVisibility::Collapsed;
		};

		// The tag is API, not decoration -- it is what a driven test aims at. Built from the control's
		// own id so a new control is drivable the moment it exists.
		const FString ControlTag = FString::Printf(TEXT("UnrealCanvas.PreviewControl.%s"), *Copy.Id.ToString());

		if (Copy.Kind == EUnrealCanvasPreviewControlKind::Slider)
		{
			// Labelled, unlike the toggles, because a bare number says nothing: two spin boxes side by side
			// with no words are indistinguishable, and these arrive in pairs (elevation and intensity).
			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(SHorizontalBox)
					.Visibility_Lambda(VisibilityOf)

					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, 3.f, 0.f)
					[
						SNew(STextBlock).Text(Copy.Label).ToolTipText(Copy.ToolTip)
					]

					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(64.f)
						[
							SNew(SSpinBox<float>)
							.ToolTipText(Copy.ToolTip)
							.MinValue(Copy.MinValue)
							.MaxValue(Copy.MaxValue)
							.MinSliderValue(Copy.MinValue)
							.MaxSliderValue(Copy.MaxValue)
							// Re-read rather than seeded once: a viewer whose value moves for any other
							// reason would otherwise leave the box showing what it used to be.
							.Value_Lambda([Copy] { return Copy.GetValue ? Copy.GetValue() : 0.f; })
							.OnValueChanged_Lambda([Copy](float NewValue)
							{
								if (Copy.SetValue)
								{
									Copy.SetValue(NewValue);
								}
							})
							.AddMetaData<FTagMetaData>(FTagMetaData(*ControlTag))
						]
					]

					/**
					 * The property editor's own reset affordance, shown only while the value differs from
					 * its default -- the same gesture, icon and rule as the hole-punch viewport's Key Light
					 * section, because a user who has learned it there should not have to learn it twice.
					 *
					 * Hidden rather than collapsed so the row does not reflow as a slider is dragged past
					 * its default and back.
					 */
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(2.f, 0.f, 0.f, 0.f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "NoBorder")
						.ContentPadding(0.f)
						.ToolTipText(NSLOCTEXT("UnrealCanvasPreviewControls", "ResetToDefault", "Reset to default"))
						.Visibility_Lambda([Copy]
						{
							if (!Copy.GetDefaultValue || !Copy.GetValue)
							{
								return EVisibility::Collapsed;
							}
							return FMath::IsNearlyEqual(Copy.GetValue(), Copy.GetDefaultValue(), 0.01f)
								? EVisibility::Hidden : EVisibility::Visible;
						})
						.OnClicked_Lambda([Copy]
						{
							if (Copy.SetValue && Copy.GetDefaultValue)
							{
								Copy.SetValue(Copy.GetDefaultValue());
							}
							return FReply::Handled();
						})
						[
							SNew(SImage).Image(FAppStyle::GetBrush("PropertyWindow.DiffersFromDefault"))
						]
					]
				];
		}
		else if (Copy.Kind == EUnrealCanvasPreviewControlKind::Toggle)
		{
			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SCheckBox)
					.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
					.ToolTipText(Copy.ToolTip)
					.Visibility_Lambda(VisibilityOf)
					.IsChecked_Lambda([Copy]
					{
						return Copy.IsChecked && Copy.IsChecked() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged_Lambda([Copy](ECheckBoxState NewState)
					{
						if (Copy.SetChecked)
						{
							Copy.SetChecked(NewState == ECheckBoxState::Checked);
						}
					})
					.AddMetaData<FTagMetaData>(FTagMetaData(*ControlTag))
					[
						SNew(STextBlock)
						.Text(Copy.Label)
						.Margin(FMargin(6.f, 2.f))
					]
				];
		}
		else
		{
			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.f, 0.f, 4.f, 0.f)
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ToolTipText(Copy.ToolTip)
					.Visibility_Lambda(VisibilityOf)
					.OnClicked_Lambda([Copy]
					{
						if (Copy.Execute)
						{
							Copy.Execute();
						}
						return FReply::Handled();
					})
					.AddMetaData<FTagMetaData>(FTagMetaData(*ControlTag))
					[
						SNew(STextBlock).Text(Copy.Label)
					]
				];
		}
	}

	return Row;
}
