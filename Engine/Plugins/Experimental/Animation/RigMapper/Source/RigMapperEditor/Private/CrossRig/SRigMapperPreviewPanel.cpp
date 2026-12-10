// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperPreviewPanel.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "CrossRig/RigMapperPreviewScene.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "CrossRig/SRigMapperPreviewViewport.h"
#include "Engine/SkeletalMesh.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RigMapperPreviewPanel"

void SRigMapperPreviewPanel::Construct(
	const FArguments& InArgs,
	const TSharedRef<FRigMapperPreviewViewModel>& InViewModel,
	const TSharedRef<FRigMapperPreviewScene>& InPreviewScene)
{
	ViewModel = InViewModel;

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			BuildAssetPickerRow()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f, 0.0f, 4.0f, 4.0f)
		[
			BuildTransportRow()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f, 0.0f, 4.0f, 4.0f)
		[
			BuildIsolateRow()
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(Viewport, SRigMapperPreviewViewport, InPreviewScene, InViewModel)
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SNew(STextBlock)
				.Text(this, &SRigMapperPreviewPanel::GetStatusText)
				.ToolTipText(this, &SRigMapperPreviewPanel::GetStatusToolTipText)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		]
	];
}

TSharedRef<SWidget> SRigMapperPreviewPanel::BuildAssetPickerRow()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(USkeletalMesh::StaticClass())
			.ObjectPath(this, &SRigMapperPreviewPanel::GetSourceMeshPath)
			.OnObjectChanged(this, &SRigMapperPreviewPanel::OnSourceMeshChanged)
			.ToolTipText(LOCTEXT("SourceMeshTooltip", "The rig the definition reads curves FROM"))
			.AllowClear(true)
			.DisplayThumbnail(true)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(USkeletalMesh::StaticClass())
			.ObjectPath(this, &SRigMapperPreviewPanel::GetTargetMeshPath)
			.OnObjectChanged(this, &SRigMapperPreviewPanel::OnTargetMeshChanged)
			.ToolTipText(LOCTEXT("TargetMeshTooltip", "The rig the definition writes curves TO"))
			.AllowClear(true)
			.DisplayThumbnail(true)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UAnimSequence::StaticClass())
			.ObjectPath(this, &SRigMapperPreviewPanel::GetSourceAnimationPath)
			.OnObjectChanged(this, &SRigMapperPreviewPanel::OnSourceAnimationChanged)
			.ToolTipText(LOCTEXT("SourceAnimationTooltip", "The animation the source rig plays. Its evaluated curves are what drive the target."))
			.AllowClear(true)
			.DisplayThumbnail(true)
		];
}

TSharedRef<SWidget> SRigMapperPreviewPanel::BuildTransportRow()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(this, &SRigMapperPreviewPanel::GetPlayPauseText)
			.OnClicked(this, &SRigMapperPreviewPanel::OnPlayPauseClicked)
			.IsEnabled(this, &SRigMapperPreviewPanel::CanUsePlayback)
			.ToolTipText(this, &SRigMapperPreviewPanel::GetPlaybackDisabledReason)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			// Disabled alongside Play/Pause rather than only the button: scrubbing calls SetPlaying(false),
			// so leaving it live during isolate would silently drop the user out of the mode they just chose.
			SNew(SSlider)
			.Value(this, &SRigMapperPreviewPanel::GetNormalizedPlaybackPosition)
			.OnValueChanged(this, &SRigMapperPreviewPanel::OnPlaybackSliderMoved)
			.IsEnabled(this, &SRigMapperPreviewPanel::CanUsePlayback)
			.ToolTipText(this, &SRigMapperPreviewPanel::GetPlaybackDisabledReason)
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SButton)
			.Text(LOCTEXT("RefreshButton", "Refresh"))
			.ToolTipText(LOCTEXT("RefreshButtonTooltip",
				"Recompile the preview from the current graph. Most edits refresh automatically; use this after one that did not."))
			.OnClicked(this, &SRigMapperPreviewPanel::OnRefreshClicked)
		];
}

TSharedRef<SWidget> SRigMapperPreviewPanel::BuildIsolateRow()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SCheckBox)
			.IsChecked(this, &SRigMapperPreviewPanel::GetIsolateCheckState)
			.OnCheckStateChanged(this, &SRigMapperPreviewPanel::OnIsolateCheckStateChanged)
			.ToolTipText(LOCTEXT("IsolateTooltip",
				"Pause the animation and drive only the selected graph node through the definition. Selecting an "
				"Output or feature drives the Inputs that feed it, so what you see is the mapping working, not the "
				"target rig being posed directly."))
			[
				SNew(STextBlock)
				.Text(LOCTEXT("IsolateLabel", "Isolate Selected"))
			]
		]

		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(SSlider)
			.Value(this, &SRigMapperPreviewPanel::GetInjectionValue)
			.OnValueChanged(this, &SRigMapperPreviewPanel::OnInjectionValueChanged)
			.IsEnabled(this, &SRigMapperPreviewPanel::IsInjectionEnabled)
			.ToolTipText(LOCTEXT("IsolateValueTooltip",
				"Value the isolated inputs are driven to. Sweep it rather than leaving it at 1 - the shape of an "
				"SDK curve or a weighted-sum range is only visible in motion."))
		];
}

FString SRigMapperPreviewPanel::GetSourceMeshPath() const
{
	return ViewModel.IsValid() ? ViewModel->GetSourceMeshPath() : FString();
}

FString SRigMapperPreviewPanel::GetTargetMeshPath() const
{
	return ViewModel.IsValid() ? ViewModel->GetTargetMeshPath() : FString();
}

FString SRigMapperPreviewPanel::GetSourceAnimationPath() const
{
	const UAnimSequence* Sequence = ViewModel.IsValid() ? ViewModel->GetSourceAnimation() : nullptr;
	return Sequence ? Sequence->GetPathName() : FString();
}

void SRigMapperPreviewPanel::OnSourceMeshChanged(const FAssetData& InAssetData)
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetSourceMeshPath(InAssetData.GetSoftObjectPath());
	}
}

void SRigMapperPreviewPanel::OnTargetMeshChanged(const FAssetData& InAssetData)
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetTargetMeshPath(InAssetData.GetSoftObjectPath());
	}
}

void SRigMapperPreviewPanel::OnSourceAnimationChanged(const FAssetData& InAssetData)
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetSourceAnimation(Cast<UAnimSequence>(InAssetData.GetAsset()));
	}
}

FReply SRigMapperPreviewPanel::OnPlayPauseClicked()
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetPlaying(!ViewModel->IsPlaying());
	}

	return FReply::Handled();
}

FText SRigMapperPreviewPanel::GetPlayPauseText() const
{
	const bool bPlaying = ViewModel.IsValid() && ViewModel->IsPlaying();
	return bPlaying ? LOCTEXT("Pause", "Pause") : LOCTEXT("Play", "Play");
}

ECheckBoxState SRigMapperPreviewPanel::GetIsolateCheckState() const
{
	const bool bEnabled = ViewModel.IsValid() && ViewModel->IsInjectionEnabled();
	return bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SRigMapperPreviewPanel::OnIsolateCheckStateChanged(ECheckBoxState InState)
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetInjectionEnabled(InState == ECheckBoxState::Checked);
	}
}

float SRigMapperPreviewPanel::GetInjectionValue() const
{
	return ViewModel.IsValid() ? ViewModel->GetInjectionValue() : 0.0f;
}

void SRigMapperPreviewPanel::OnInjectionValueChanged(float InValue)
{
	if (ViewModel.IsValid())
	{
		ViewModel->SetInjectionValue(InValue);
	}
}

bool SRigMapperPreviewPanel::IsInjectionEnabled() const
{
	return ViewModel.IsValid() && ViewModel->IsInjectionEnabled();
}

bool SRigMapperPreviewPanel::CanUsePlayback() const
{
	if (!ViewModel.IsValid())
	{
		return false;
	}

	return ViewModel->GetSourceAnimation() != nullptr && !ViewModel->IsInjectionEnabled();
}

FText SRigMapperPreviewPanel::GetPlaybackDisabledReason() const
{
	if (!ViewModel.IsValid())
	{
		return FText::GetEmpty();
	}

	// A greyed-out control with no explanation is its own small mystery, so name which of the two reasons
	// applies rather than leaving the user to work it out.
	if (ViewModel->IsInjectionEnabled())
	{
		return LOCTEXT("PlaybackDisabledIsolate", "Playback is unavailable while Isolate Selected is on - isolate drives the inputs directly instead of the animation.");
	}

	if (!ViewModel->GetSourceAnimation())
	{
		return LOCTEXT("PlaybackDisabledNoAnim", "Pick a source animation to enable playback.");
	}

	return LOCTEXT("PlaybackEnabled", "Play or pause the source animation");
}

FReply SRigMapperPreviewPanel::OnRefreshClicked()
{
	if (ViewModel.IsValid())
	{
		ViewModel->RefreshFromGraph();
	}

	return FReply::Handled();
}

float SRigMapperPreviewPanel::GetNormalizedPlaybackPosition() const
{
	if (!ViewModel.IsValid())
	{
		return 0.0f;
	}

	const float Length = ViewModel->GetPlaybackLength();
	if (Length <= 0.0f)
	{
		return 0.0f;
	}

	return FMath::Clamp(ViewModel->GetPlaybackPosition() / Length, 0.0f, 1.0f);
}

void SRigMapperPreviewPanel::OnPlaybackSliderMoved(float InNormalizedPosition)
{
	if (!ViewModel.IsValid())
	{
		return;
	}

	const float Length = ViewModel->GetPlaybackLength();
	if (Length <= 0.0f)
	{
		return;
	}

	// Scrubbing means the user wants to look at one pose; leaving playback running would immediately
	// move off whatever they just landed on.
	ViewModel->SetPlaying(false);
	ViewModel->SetPlaybackPosition(InNormalizedPosition * Length);
}

TArray<FString> SRigMapperPreviewPanel::GetStatusParts() const
{
	/**
	 * Up to three parts, none allowed to hide another, because they answer three different questions that
	 * all present as "why does the target look wrong": what mode the preview is in, whether the setup can
	 * possibly work, and what the mapping actually did.
	 */
	TArray<FString> Parts;

	const FString InjectionSummary = ViewModel->GetInjectionSummary();
	if (!InjectionSummary.IsEmpty())
	{
		// First: while isolate is on, the target is deliberately NOT showing the animation, and every other
		// number after it has to be read in that light.
		Parts.Add(InjectionSummary);
	}

	const FString SetupWarning = ViewModel->GetSetupWarning();
	if (!SetupWarning.IsEmpty())
	{
		Parts.Add(SetupWarning);
	}

	Parts.Add(ViewModel->GetLastStats().ToString());
	return Parts;
}

FText SRigMapperPreviewPanel::GetStatusText() const
{
	if (!ViewModel.IsValid())
	{
		return FText::GetEmpty();
	}

	// A validation message or an input name can span lines; the status bar must stay one line. Every character
	// Slate breaks lines on is replaced, including the Unicode line and paragraph separators.
	FString Line = FString::Join(GetStatusParts(), TEXT(" | "));
	for (int32 Index = 0; Index < Line.Len(); ++Index)
	{
		if (FChar::IsLinebreak(Line[Index]))
		{
			Line[Index] = TEXT(' ');
		}
	}
	return FText::FromString(Line);
}

FText SRigMapperPreviewPanel::GetStatusToolTipText() const
{
	if (!ViewModel.IsValid())
	{
		return FText::GetEmpty();
	}

	TArray<FString> Lines = GetStatusParts();

	/**
	 * Diagnostic line. Reports how many curve overrides the evaluator believes are live on the target,
	 * because "the rig is still posed after I cleared it" has two opposite causes that look identical:
	 * a non-zero count means our own bookkeeping still thinks it is driving something, and zero means we
	 * genuinely released everything and whatever is holding the pose is downstream of this tool.
	 */
	Lines.Add(FString::Printf(TEXT("Overrides live on target: %d"), ViewModel->GetAppliedOverrideCount()));

	return FText::FromString(FString::Join(Lines, LINE_TERMINATOR));
}

#undef LOCTEXT_NAMESPACE
