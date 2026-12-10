// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMultiConstraintsTargetPicker.h"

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

#define LOCTEXT_NAMESPACE "SMultiConstraintsTargetPicker"

namespace UE::ControlRigEditor
{
namespace MultiTargetPickerPrivate
{
static bool IsActorConstrainable(const AActor* InActor)
{
	return InActor && InActor->GetRootComponent();
}

// Returns the display label for InTarget (actor name, optionally suffixed with the socket), or empty when unset.
static FString GetConstrainableLabel(const FConstrainable& InTarget)
{
	if (!InTarget.Actor.IsValid())
	{
		return FString();
	}

	FString TargetLabel = InTarget.Actor->GetActorLabel();
	if (InTarget.Socket != NAME_None)
	{
		TargetLabel = TargetLabel + TEXT(":") + InTarget.Socket.ToString();
	}
	return TargetLabel;
}
}

void SMultiConstraintsTargetPicker::Construct(const FArguments& InArgs)
{
	Label = InArgs._Label;
	SelectTargetText = InArgs._SelectTargetText;
	SelectTargetTooltip = InArgs._SelectTargetTooltip;

	OnConstrainablesChangedDelegate = InArgs._OnConstrainablesChanged;
	OnGetConstrainables = InArgs._OnGetConstrainables;
	PickFromSelectionCommand = InArgs._PickFromSelectionCommand;
	ActorPickingViewModel = InArgs._ActorPickingViewModel;

	// The workflow (eyedropper / socket chooser) is single-actor: a pick replaces the list with that one target.
	const FOnConstrainableChanged SingleAdapter = FOnConstrainableChanged::CreateSP(this, &SMultiConstraintsTargetPicker::OnSinglePicked);
	Workflow = MakeShared<FPickConstraintTargetWorkflow>(SingleAdapter);

	ChildSlot
	[
		SNew(SAssetDropTarget)
		.bSupportsMultiDrop(true)
		.OnAreAssetsAcceptableForDrop_Lambda([](TArrayView<FAssetData> InAssets)
		{
			const bool bHasAnyNotConstrainable = InAssets.ContainsByPredicate([](const FAssetData& Data)
			{
				return !MultiTargetPickerPrivate::IsActorConstrainable(Cast<AActor>(Data.GetAsset()));
			});
			return !bHasAnyNotConstrainable;
		})
		.OnAssetsDropped_Lambda([this](const FDragDropEvent&, TArrayView<FAssetData> InAssets)
		{
			AActor* Actor = InAssets.IsEmpty() ? nullptr : Cast<AActor>(InAssets[0].GetAsset());
			if (Actor)
			{
				PickSingleActorOrOpenSockets(Actor);
			}
		})
		[
			MakeRowContent()
		]
	];
}

TSharedRef<SWidget> SMultiConstraintsTargetPicker::MakeRowContent()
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

TArray<FConstrainable> SMultiConstraintsTargetPicker::GetCurrentTargets() const
{
	return ensure(OnGetConstrainables.IsBound()) ? OnGetConstrainables.Execute() : TArray<FConstrainable>();
}

TSharedRef<SWidget> SMultiConstraintsTargetPicker::MakeActorPickerButtonWidget()
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "SimpleButton")
		.ToolTipText(LOCTEXT("PickActor_Tooltip", "Pick a target actor in the viewport."))
		.OnClicked(this, &SMultiConstraintsTargetPicker::OnPickActorClicked)
		.ContentPadding(0.f)
		.IsFocusable(false)
		[
			SNew(SImage)
			.Image(FAppStyle::GetBrush("Icons.EyeDropper"))
			.ColorAndOpacity(this, &SMultiConstraintsTargetPicker::GetActorPickerIconColor)
		];
}

FSlateColor SMultiConstraintsTargetPicker::GetActorPickerIconColor() const
{
	return Workflow->IsPicking() ? FStyleColors::Primary : FSlateColor::UseForeground();
}

FReply SMultiConstraintsTargetPicker::OnPickActorClicked()
{
	Workflow->BeginActorPicking();
	return FReply::Handled();
}

FText SMultiConstraintsTargetPicker::GetTargetsLabel() const
{
	TArray<FString> Labels;
	for (const FConstrainable& Target : GetCurrentTargets())
	{
		Labels.Add(MultiTargetPickerPrivate::GetConstrainableLabel(Target));
	}
	return FText::FromString(FString::Join(Labels, TEXT(", ")));
}

FText SMultiConstraintsTargetPicker::GetTargetsTooltip() const
{
	const TArray<FConstrainable> Targets = GetCurrentTargets();
	if (Targets.IsEmpty())
	{
		return SelectTargetTooltip;
	}

	TArray<FString> Lines;
	for (const FConstrainable& Target : Targets)
	{
		Lines.Add(FString(TEXT("• ")) + MultiTargetPickerPrivate::GetConstrainableLabel(Target));
	}
	return FText::FromString(FString::Join(Lines, TEXT("\n")));
}

TSharedRef<SWidget> SMultiConstraintsTargetPicker::OnGetTargetMenuContent()
{
	constexpr bool bAllowClear = true, bAllowPicking = false, bUseSelected = true, bShowTransient = true;

	FOnShouldFilterActor FilterActorDelegate = FOnShouldFilterActor::CreateLambda([](const AActor* InActor)
	{
		return MultiTargetPickerPrivate::IsActorConstrainable(InActor);
	});

	FOnActorSelected SelectedActorDelegate = FOnActorSelected::CreateLambda([this](AActor* InActor)
	{
		PickSingleActorOrOpenSockets(InActor);
	});

	FSimpleDelegate OnCloseDelegate = FSimpleDelegate::CreateLambda([this]
	{
		GetActorChooserWidget()->SetIsOpen(false);
	});

	// Setting the children from the selection goes through the view model, so it matches the pick command exactly.
	FSimpleDelegate UseSelectedDelegate = FSimpleDelegate::CreateSP(ActorPickingViewModel.ToSharedRef(), &FActorPickingViewModel::PickChildrenFromSelection);

	const TArray<FConstrainable> Targets = GetCurrentTargets();
	AActor* CurrentActor = Targets.IsEmpty() ? nullptr : Targets[0].Actor.Get();

	return PropertyCustomizationHelpers::MakeActorPickerWithMenu(
		CurrentActor,
		bAllowClear,
		bAllowPicking,
		FilterActorDelegate,
		SelectedActorDelegate,
		OnCloseDelegate,
		UseSelectedDelegate,
		bUseSelected,
		bShowTransient);
}

TSharedPtr<SComboButton> SMultiConstraintsTargetPicker::GetActorChooserWidget()
{
	if (!ActorSelectionButtons.IsValid())
	{
		SAssignNew(ActorSelectionButtons, SComboButton)
		.ToolTipText(this, &SMultiConstraintsTargetPicker::GetTargetsTooltip)
		.OnGetMenuContent(this, &SMultiConstraintsTargetPicker::OnGetTargetMenuContent)
		.OnMenuOpenChanged(this, &SMultiConstraintsTargetPicker::OnTargetMenuOpenChanged)
		.ButtonContent()
		[
			SNew(SHorizontalBox)

			+SHorizontalBox::Slot()
			.FillWidth(1)
			.VAlign(VAlign_Center)
			[
				// Show the comma-delimited list of targets, truncated with an ellipsis when it overflows.
				SNew(STextBlock)
				.Font(FAppStyle::Get().GetFontStyle("PropertyWindow.NormalFont"))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				.Text_Lambda([this]()
				{
					return GetCurrentTargets().IsEmpty() ? SelectTargetText : GetTargetsLabel();
				})
			]
		];
	}

	return ActorSelectionButtons;
}

TSharedRef<SWidget> SMultiConstraintsTargetPicker::GetUseSelectedActorWidget()
{
	const FText UseSelectedTooltip = LOCTEXT("SetFromSelection", "Set from current selection.");

	return SNew( SHorizontalBox )

	+ SHorizontalBox::Slot()
	.VAlign(VAlign_Center)
	.AutoWidth()
	.Padding( 2.0f, 0.0f )
	[
		// The tooltip surfaces the "pick children from selection" shortcut on the button that performs the same action.
		SNew(SPickerButton)
		.ToolTip(CreateToolTip(UseSelectedTooltip, PickFromSelectionCommand))
		.OnClicked_Lambda([this]
		{
			ActorPickingViewModel->PickChildrenFromSelection();
			return FReply::Handled();
		})
	];
}

void SMultiConstraintsTargetPicker::OnTargetMenuOpenChanged(bool bOpened)
{
	if (!bOpened)
	{
		GetActorChooserWidget()->SetMenuContent(SNullWidget::NullWidget);
	}
}

void SMultiConstraintsTargetPicker::OnSinglePicked(const FConstrainable& InTarget)
{
	// A single-actor pick replaces the whole list with that one target.
	OnConstrainablesChangedDelegate.ExecuteIfBound({ InTarget });
}

void SMultiConstraintsTargetPicker::PickSingleActorOrOpenSockets(AActor* InActor)
{
	if (InActor && !PickingUtils::OpenSocketChooserIfActorHasSockets(InActor, FOnConstrainableChanged::CreateSP(this, &SMultiConstraintsTargetPicker::OnSinglePicked)))
	{
		FConstrainable NewTarget;
		NewTarget.Actor = InActor;
		NewTarget.Object = InActor;
		OnSinglePicked(NewTarget);
	}
}

}

#undef LOCTEXT_NAMESPACE
