// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSingleConstraintTargetPicker.h"

#include "Editor.h"
#include "Editor/Constraints/Commands/CommandTooltipUtils.h"
#include "Editor/Constraints/ViewModels/Creation/ActorPickingViewModel.h"
#include "Editor/Constraints/Views/Picking/PickingUtils.h"
#include "PropertyCustomizationHelpers.h"
#include "SAssetDropTarget.h"
#include "SPickerButton.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SConstraintsTargetPicker"

namespace UE::ControlRigEditor
{
namespace TargetPickerPrivate
{
static bool IsActorConstrainable(const AActor* InActor)
{
	if (!InActor)
	{
		return false;
	}

	if (!InActor->GetRootComponent())
	{
		return false;
	}

	return true;
}
}

void SSingleConstraintTargetPicker::Construct(const FArguments& InArgs)
{
	Label = InArgs._Label;
	SelectTargetText = InArgs._SelectTargetText;
	SelectTargetTooltip = InArgs._SelectTargetTooltip;
	
	OnConstrainableChangedDelegate = InArgs._OnConstrainableChanged;
	OnGetConstrainableDelegate = InArgs._OnGetConstrainable;
	PickFromSelectionCommand = InArgs._PickFromSelectionCommand;
	ActorPickingViewModel = InArgs._ActorPickingViewModel;

	Workflow = MakeShared<FPickConstraintTargetWorkflow>(InArgs._OnConstrainableChanged);

	ChildSlot
	[
		SNew(SAssetDropTarget)
		.bSupportsMultiDrop(true)
		.OnAreAssetsAcceptableForDrop_Lambda([](TArrayView<FAssetData> InAssets)
		{
			const bool bHasAnyNotConstrainable = InAssets.ContainsByPredicate([](const FAssetData& Data)
			{
				return !TargetPickerPrivate::IsActorConstrainable(Cast<AActor>(Data.GetAsset()));
			});
			return !bHasAnyNotConstrainable;
		})
		.OnAssetsDropped_Lambda( [this](const FDragDropEvent&, TArrayView<FAssetData> InAssets)
		{
			AActor* Actor = InAssets.IsEmpty() ? nullptr : Cast<AActor>(InAssets[0].GetAsset());
			if (Actor)
			{
				PickingUtils::OpenSocketChooserIfActorHasSockets(Actor, OnConstrainableChangedDelegate);
			}
		})
		[
			MakeRowContent()
		]
	];
}

TSharedRef<SWidget> SSingleConstraintTargetPicker::MakeRowContent()
{
	return SNew(SHorizontalBox)

		// actor chooser widget
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			GetActorChooserWidget().ToSharedRef()
		]

		// use selected widget
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.Padding(FMargin(4.0f, 0.0f))
			[
				GetUseSelectedActorWidget()
			]
		]

		// viewport actor picker (eyedropper)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			MakeActorPickerButtonWidget()
		];
}

FConstrainable SSingleConstraintTargetPicker::GetCurrentTarget() const
{
	return ensure(OnGetConstrainableDelegate.IsBound()) ? OnGetConstrainableDelegate.Execute() : FConstrainable();
}

TSharedRef<SWidget> SSingleConstraintTargetPicker::MakeActorPickerButtonWidget()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ToolTipText(LOCTEXT("PickActor_Tooltip", "Pick a target actor in the viewport."))
		.OnClicked(this, &SSingleConstraintTargetPicker::OnPickActorClicked)
		.ContentPadding(0.f)
		.IsFocusable(false)
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("Icons.EyeDropper"))
			.ColorAndOpacity(this, &SSingleConstraintTargetPicker::GetActorPickerIconColor)
		];
}

FSlateColor SSingleConstraintTargetPicker::GetActorPickerIconColor() const
{
	return Workflow->IsPicking() ? FStyleColors::Primary : FSlateColor::UseForeground();
}

FReply SSingleConstraintTargetPicker::OnPickActorClicked()
{
	Workflow->BeginActorPicking();
	return FReply::Handled();
}

FString SSingleConstraintTargetPicker::GetTargetLabel() const
{
	const FConstrainable Target = GetCurrentTarget();

	FString TargetLabel;
	if (Target.Actor.IsValid())
	{
		TargetLabel = Target.Actor->GetActorLabel();
		if (Target.Socket != NAME_None)
		{
			TargetLabel = TargetLabel + ":" + Target.Socket.ToString();
		}
	}
	return TargetLabel;
}

TSharedRef<SWidget> SSingleConstraintTargetPicker::OnGetTargetMenuContent()
{
	constexpr bool bAllowClear = true, bAllowPicking = false, bUseSelected = true, bShowTransient = true;

	FOnShouldFilterActor FilterActorDelegate = FOnShouldFilterActor::CreateLambda([](const AActor* InActor)
	{
		return TargetPickerPrivate::IsActorConstrainable(InActor);
	});

	FOnActorSelected SelectedActorDelegate = FOnActorSelected::CreateLambda([this](AActor* InActor)
	{
		PickActorOrOpenSockets(InActor);
	});

	FSimpleDelegate OnCloseDelegate = FSimpleDelegate::CreateLambda([this]
	{
		GetActorChooserWidget()->SetIsOpen(false);
	});

	// Setting the parent from the selection goes through the view model, so it matches the pick command exactly.
	FSimpleDelegate UseSelectedDelegate = FSimpleDelegate::CreateSP(ActorPickingViewModel.ToSharedRef(), &FActorPickingViewModel::PickParentFromSelection);

	return PropertyCustomizationHelpers::MakeActorPickerWithMenu(
		GetCurrentTarget().Actor.Get(),
		bAllowClear,
		bAllowPicking,
		FilterActorDelegate,
		SelectedActorDelegate,
		OnCloseDelegate,
		UseSelectedDelegate,
		bUseSelected,
		bShowTransient);
}

TSharedPtr<SComboButton> SSingleConstraintTargetPicker::GetActorChooserWidget()
{
	if (!ActorSelectionButtons.IsValid())
	{
		SAssignNew(ActorSelectionButtons, SComboButton)
		.ToolTipText(SelectTargetTooltip)
		.OnGetMenuContent(this, &SSingleConstraintTargetPicker::OnGetTargetMenuContent)
		.OnMenuOpenChanged(this, &SSingleConstraintTargetPicker::OnTargetMenuOpenChanged)
		.ButtonContent()
		[
			SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			.FillWidth(1)
			.VAlign(VAlign_Center)
			[
				// Show the name of the asset or actor
				SNew(STextBlock)
				.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
				.Text_Lambda([this]()
				{
					if (GetCurrentTarget().Actor.IsValid())
					{
						return FText::FromString(GetTargetLabel());
					}
					return SelectTargetText;
				})
			]
		];
	}

	return ActorSelectionButtons;
}

TSharedRef<SWidget> SSingleConstraintTargetPicker::GetUseSelectedActorWidget()
{
	const FText UseSelectedTooltip = LOCTEXT("SetFromSelection", "Set from current selection.");

	return SNew( SHorizontalBox )

	+ SHorizontalBox::Slot()
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding( 2.0f, 0.0f )
	[
		// The tooltip surfaces the "pick parent from selection" shortcut on the button that performs the same action.
		SNew(SPickerButton)
		.ToolTip(CreateToolTip(UseSelectedTooltip, PickFromSelectionCommand))
		.OnClicked_Lambda([this]
		{
			ActorPickingViewModel->PickParentFromSelection();
			return FReply::Handled();
		})
	];
}

void SSingleConstraintTargetPicker::OnTargetMenuOpenChanged(bool bOpened)
{
	if (!bOpened)
	{
		GetActorChooserWidget()->SetMenuContent(SNullWidget::NullWidget);
	}
}

void SSingleConstraintTargetPicker::PickActorOrOpenSockets(AActor* InActor)
{
	if (InActor && !PickingUtils::OpenSocketChooserIfActorHasSockets(InActor, OnConstrainableChangedDelegate))
	{
		FConstrainable NewTarget;
		NewTarget.Actor = InActor;
		NewTarget.Object = InActor;
		OnConstrainableChangedDelegate.Execute(NewTarget);
	}
}
}

#undef LOCTEXT_NAMESPACE
