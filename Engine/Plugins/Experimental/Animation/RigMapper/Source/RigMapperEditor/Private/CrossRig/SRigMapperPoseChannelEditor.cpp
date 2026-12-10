// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/SRigMapperPoseChannelEditor.h"

#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "Misc/MessageDialog.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "RigMapperPoseChannelEditor"

void SRigMapperPoseChannelEditor::Construct(
	const FArguments& InArgs, const TSharedRef<FRigMapperPoseAuthoringViewModel>& InViewModel, bool bInSource)
{
	ViewModel = InViewModel;
	bSource = bInSource;

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock)
			.Text(bSource ? LOCTEXT("SourceHeading", "SOURCE") : LOCTEXT("TargetHeading", "TARGET — desired result"))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("SearchChannels", "Search channels"))
			.OnTextChanged(this, &SRigMapperPoseChannelEditor::SearchChanged)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
			[
				MakeFilter(LOCTEXT("AllFilter", "All"), EChannelFilter::All)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
			[
				MakeFilter(LOCTEXT("IncludedFilter", "Selected"), EChannelFilter::Included)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				MakeFilter(LOCTEXT("ModifiedFilter", "Modified"), EChannelFilter::Modified)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SVerticalBox)
			.Visibility(this, &SRigMapperPoseChannelEditor::GetAnimationVisibility)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("TimeSeconds", "Time (s)"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SSpinBox<double>)
					.EnableSlider(false)
					.EnableWheel(false)
					.Value(this, &SRigMapperPoseChannelEditor::GetDraftFrameTime)
					.OnValueChanged(this, &SRigMapperPoseChannelEditor::DraftFrameTimeChanged)
					.ToolTipText(LOCTEXT("DraftTimeTooltip", "Set a time, then click Sample Frame. Changing this field does not sample."))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("SampleFrame", "Sample Frame"))
					.ToolTipText(LOCTEXT("SampleTooltip", "Sample the requested time, replacing any edits layered over the frozen frame."))
					.OnClicked(this, &SRigMapperPoseChannelEditor::SampleFrame)
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f)
				[
					SNew(SButton)
					.Text(LOCTEXT("FreezeFrame", "Freeze and Edit"))
					.IsEnabled(this, &SRigMapperPoseChannelEditor::CanFreezeFrame)
					.OnClicked(this, &SRigMapperPoseChannelEditor::FreezeFrame)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("InclusionHint", "Check channels to record in this example. Zero is recorded; unchecked channels are not."))
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("WeightHint", "Right column: blend weight of each source channel (can be negative)"))
			.Visibility(this, &SRigMapperPoseChannelEditor::GetMixerVisibility)
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 4.0f)
		[
			SAssignNew(ChannelList, SListView<TSharedPtr<FString>>)
			.ListItemsSource(&ShownChannels)
			.SelectionMode(ESelectionMode::None)
			.OnGenerateRow(this, &SRigMapperPoseChannelEditor::GenerateChannelRow)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(STextBlock).Text(this, &SRigMapperPoseChannelEditor::GetCounts)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
		[
			SNew(SComboButton)
			.OnGetMenuContent(this, &SRigMapperPoseChannelEditor::BuildChannelActions)
			.ButtonContent()
			[
				SNew(STextBlock).Text(LOCTEXT("ChannelActions", "Selection & pose actions"))
			]
		]
	];

	RefreshChannels();
}

TSharedRef<SWidget> SRigMapperPoseChannelEditor::BuildChannelActions()
{
	FMenuBuilder Menu(true, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("SelectionSection", "Next example selection"));
	Menu.AddMenuEntry(LOCTEXT("SelectShown", "Select visible channels"),
		LOCTEXT("SelectShownTip", "Select channels matching the current filter without changing their values."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]()
		{
			IncludeShown(true);
		})));
	Menu.AddMenuEntry(LOCTEXT("DeselectShown", "Deselect visible channels"),
		LOCTEXT("DeselectShownTip", "Deselect channels matching the current filter without changing their values."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]()
		{
			IncludeShown(false);
		})));
	Menu.EndSection();
	Menu.BeginSection(NAME_None, LOCTEXT("PoseSection", "Live pose only"));
	Menu.AddMenuEntry(LOCTEXT("NeutralSelected", "Reset selected values to neutral"),
		LOCTEXT("NeutralSelectedTip", "Reset selected channels, including hidden ones. Keep selections and recorded examples."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]()
		{
			ResetChannels(true);
		}), FCanExecuteAction::CreateSP(this, &SRigMapperPoseChannelEditor::CanEditPose)));
	Menu.AddMenuEntry(LOCTEXT("NeutralAll", "Reset all values to neutral"),
		LOCTEXT("NeutralAllTip", "Reset every channel on this rig. Keep selections and recorded examples."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([this]()
		{
			ResetChannels(false);
		}), FCanExecuteAction::CreateSP(this, &SRigMapperPoseChannelEditor::CanEditPose)));
	Menu.EndSection();
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SRigMapperPoseChannelEditor::MakeFilter(const FText& Label, EChannelFilter Filter)
{
	return SNew(SCheckBox)
		.IsChecked(this, &SRigMapperPoseChannelEditor::GetFilterState, Filter)
		.OnCheckStateChanged(this, &SRigMapperPoseChannelEditor::FilterChanged, Filter)
		.ToolTipText(LOCTEXT("FilterTooltip",
			"Display filter only. Modified means different from neutral. Filters do not change the pose or example selection."))
		[
			SNew(STextBlock).Text(Label)
		];
}

TSharedRef<ITableRow> SRigMapperPoseChannelEditor::GenerateChannelRow(
	TSharedPtr<FString> InName, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<TSharedPtr<FString>>, OwnerTable)
		.Padding(FMargin(0.0f, 2.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked(this, &SRigMapperPoseChannelEditor::GetIncluded, InName)
				.OnCheckStateChanged(this, &SRigMapperPoseChannelEditor::InclusionChanged, InName)
				.ToolTipText(LOCTEXT("IncludeTooltip", "Record this channel in the next example, including a zero value. Existing examples are unchanged."))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(InName.IsValid() ? *InName : FString()))
				.ToolTipText(this, &SRigMapperPoseChannelEditor::GetChannelTooltip, InName)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(86.0f)
				[
					SNew(SSpinBox<double>)
					.Value(this, &SRigMapperPoseChannelEditor::GetChannelValue, InName)
					.MinValue(TOptional<double>())
					.MaxValue(TOptional<double>())
					.MinSliderValue(this, &SRigMapperPoseChannelEditor::GetSliderMinimum, InName)
					.MaxSliderValue(this, &SRigMapperPoseChannelEditor::GetSliderMaximum, InName)
					.EnableWheel(false)
					.IsEnabled(this, &SRigMapperPoseChannelEditor::IsChannelEditable, InName)
					.OnValueChanged(this, &SRigMapperPoseChannelEditor::ChannelValueChanged, InName)
					.OnValueCommitted(this, &SRigMapperPoseChannelEditor::ChannelValueCommitted, InName)
					.OnEndSliderMovement(this, &SRigMapperPoseChannelEditor::ChannelSliderFinished)
					.ToolTipText(LOCTEXT("ValueTooltip", "Live channel value. Type any finite number; the slider range is only a convenience."))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(66.0f)
				.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
				.Visibility(this, &SRigMapperPoseChannelEditor::GetMixerVisibility)
				[
					SNew(SSpinBox<double>)
					.Value(this, &SRigMapperPoseChannelEditor::GetMixerWeight, InName)
					.EnableSlider(false)
					.EnableWheel(false)
					.MinValue(TOptional<double>())
					.MaxValue(TOptional<double>())
					.OnValueChanged(this, &SRigMapperPoseChannelEditor::MixerWeightChanged, InName)
					.ToolTipText(LOCTEXT("WeightTooltip", "Blend weight of this channel in the weighted sum that drives the targets. Not a pose value."))
				]
			]
		];
}

void SRigMapperPoseChannelEditor::RefreshChannels()
{
	const FGuid GroupId = ViewModel->GetSession().GroupId;
	if (FilterGroupId != GroupId)
	{
		// Observe the shared group so UI and scripted New Group actions reset both channel lists.
		FilterGroupId = GroupId;
		ActiveFilter = EChannelFilter::All;
	}
	if (!bHasDraftFrameTime)
	{
		DraftFrameTime = ViewModel->GetSide(bSource).Settings.TimeSeconds;
		bHasDraftFrameTime = true;
	}
	if (!ViewModel->GetSide(bSource).Settings.bFrozenFrame)
	{
		CaptureFrameBaseline();
	}
	RebuildChannelList();
}

void SRigMapperPoseChannelEditor::RebuildChannelList()
{
	ShownChannels.Reset();
	for (const FRigMapperAuthoringChannel& Channel : ViewModel->GetSide(bSource).Channels)
	{
		if (!SearchText.IsEmpty() && !Channel.Name.Contains(SearchText))
		{
			continue;
		}
		if (ActiveFilter == EChannelFilter::Included && !Channel.bIncluded)
		{
			continue;
		}
		if (ActiveFilter == EChannelFilter::Modified && FMath::IsNearlyEqual(Channel.Value, Channel.NeutralValue))
		{
			continue;
		}
		ShownChannels.Add(MakeShared<FString>(Channel.Name));
	}
	if (ChannelList.IsValid())
	{
		ChannelList->RequestListRefresh();
	}
}

void SRigMapperPoseChannelEditor::SearchChanged(const FText& InText)
{
	SearchText = InText.ToString();
	RebuildChannelList();
}

void SRigMapperPoseChannelEditor::FilterChanged(ECheckBoxState InState, EChannelFilter InFilter)
{
	if (InState == ECheckBoxState::Checked)
	{
		ActiveFilter = InFilter;
	}
	else if (ActiveFilter == InFilter)
	{
		ActiveFilter = EChannelFilter::All;
	}
	RebuildChannelList();
}

ECheckBoxState SRigMapperPoseChannelEditor::GetFilterState(EChannelFilter InFilter) const
{
	return ActiveFilter == InFilter ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

ECheckBoxState SRigMapperPoseChannelEditor::GetIncluded(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel && Channel->bIncluded ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SRigMapperPoseChannelEditor::InclusionChanged(ECheckBoxState InState, TSharedPtr<FString> InName)
{
	if (InName.IsValid())
	{
		ViewModel->SetChannelIncluded(bSource, *InName, InState == ECheckBoxState::Checked);
		if (ActiveFilter == EChannelFilter::Included)
		{
			RebuildChannelList();
		}
	}
}

double SRigMapperPoseChannelEditor::GetChannelValue(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel ? Channel->Value : 0.0;
}

TOptional<double> SRigMapperPoseChannelEditor::GetSliderMinimum(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel ? TOptional<double>(Channel->SliderMin) : TOptional<double>();
}

TOptional<double> SRigMapperPoseChannelEditor::GetSliderMaximum(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel ? TOptional<double>(Channel->SliderMax) : TOptional<double>();
}

bool SRigMapperPoseChannelEditor::IsChannelEditable(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel && Channel->bEditable;
}

FText SRigMapperPoseChannelEditor::GetChannelTooltip(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	if (!Channel)
	{
		return FText::FromString(InName.IsValid() ? *InName : FString());
	}
	return FText::Format(LOCTEXT("ChannelTooltip", "{0}\nOrigin: {1}\nNeutral: {2}"),
		FText::FromString(Channel->Name), FText::FromString(Channel->Origin), FText::AsNumber(Channel->NeutralValue));
}

void SRigMapperPoseChannelEditor::ChannelValueChanged(double InValue, TSharedPtr<FString> InName)
{
	if (InName.IsValid() && IsChannelEditable(InName) && GetChannelValue(InName) != InValue)
	{
		ViewModel->SetChannelValue(bSource, *InName, InValue);
	}
}

void SRigMapperPoseChannelEditor::ChannelValueCommitted(double InValue, ETextCommit::Type CommitType, TSharedPtr<FString> InName)
{
	ChannelValueChanged(InValue, InName);
	ChannelSliderFinished(InValue);
}

void SRigMapperPoseChannelEditor::ChannelSliderFinished(double InValue)
{
	// Keep row widgets alive throughout a drag; apply the modified filter only after editing finishes.
	if (ActiveFilter == EChannelFilter::Modified)
	{
		RebuildChannelList();
	}
}

double SRigMapperPoseChannelEditor::GetMixerWeight(TSharedPtr<FString> InName) const
{
	const FRigMapperAuthoringChannel* Channel = InName.IsValid() ? ViewModel->FindChannel(bSource, *InName) : nullptr;
	return Channel ? Channel->MixerWeight : 1.0;
}

void SRigMapperPoseChannelEditor::MixerWeightChanged(double InValue, TSharedPtr<FString> InName)
{
	if (bSource && InName.IsValid() && GetMixerWeight(InName) != InValue)
	{
		ViewModel->SetMixerWeight(*InName, InValue);
	}
}

EVisibility SRigMapperPoseChannelEditor::GetMixerVisibility() const
{
	return bSource && ViewModel->GetSession().Rule == ERigMapperAuthoringRule::CombinedExpression
		? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SRigMapperPoseChannelEditor::GetAnimationVisibility() const
{
	return ViewModel->GetSide(bSource).Settings.Provider == ERigMapperAuthoringProvider::AnimationFrame
		? EVisibility::Visible : EVisibility::Collapsed;
}

bool SRigMapperPoseChannelEditor::CanEditPose() const
{
	const FRigMapperAuthoringRigSettings& Settings = ViewModel->GetSide(bSource).Settings;
	return ViewModel->IsConfigured() && (Settings.Provider != ERigMapperAuthoringProvider::AnimationFrame || Settings.bFrozenFrame);
}

bool SRigMapperPoseChannelEditor::CanFreezeFrame() const
{
	return ViewModel->IsConfigured() && !ViewModel->GetSide(bSource).Settings.bFrozenFrame;
}

FText SRigMapperPoseChannelEditor::GetCounts() const
{
	const uint32 Revision = ViewModel->GetChannelRevision();
	if (Revision != CountsRevision)
	{
		CountsRevision = Revision;
		const TArray<FRigMapperAuthoringChannel>& Channels = ViewModel->GetSide(bSource).Channels;
		TotalChannelCount = Channels.Num();
		IncludedChannelCount = 0;
		for (const FRigMapperAuthoringChannel& Channel : Channels)
		{
			IncludedChannelCount += Channel.bIncluded ? 1 : 0;
		}
	}
	return FText::Format(LOCTEXT("ChannelCounts", "{0} total · {1} shown · {2} selected for this example"),
		FText::AsNumber(TotalChannelCount), FText::AsNumber(ShownChannels.Num()), FText::AsNumber(IncludedChannelCount));
}

FReply SRigMapperPoseChannelEditor::ResetChannels(bool bIncludedOnly)
{
	ViewModel->ResetPose(bSource, bIncludedOnly);
	RebuildChannelList();
	return FReply::Handled();
}

FReply SRigMapperPoseChannelEditor::IncludeShown(bool bInclude)
{
	for (const TSharedPtr<FString>& Name : ShownChannels)
	{
		ViewModel->SetChannelIncluded(bSource, *Name, bInclude);
	}
	RebuildChannelList();
	return FReply::Handled();
}

double SRigMapperPoseChannelEditor::GetDraftFrameTime() const
{
	return DraftFrameTime;
}

void SRigMapperPoseChannelEditor::DraftFrameTimeChanged(double InValue)
{
	DraftFrameTime = InValue;
	bHasDraftFrameTime = true;
}

FReply SRigMapperPoseChannelEditor::SampleFrame()
{
	if (HasFrozenFrameEdits())
	{
		const FText Warning = LOCTEXT("ReplaceFrozenEdits", "Sampling a new frame replaces the edited frozen pose. Continue?");
		if (FMessageDialog::Open(EAppMsgType::YesNo, Warning) != EAppReturnType::Yes)
		{
			return FReply::Handled();
		}
	}
	if (ViewModel->SampleAnimation(bSource, DraftFrameTime))
	{
		// SampleAnimation clamps to [0, PlayLength]. Drop the typed draft so RefreshChannels
		// copies the time that was actually sampled.
		bHasDraftFrameTime = false;
		RefreshChannels();
	}
	return FReply::Handled();
}

FReply SRigMapperPoseChannelEditor::FreezeFrame()
{
	if (ViewModel->FreezeAnimation(bSource))
	{
		CaptureFrameBaseline();
		RebuildChannelList();
	}
	return FReply::Handled();
}

void SRigMapperPoseChannelEditor::InvalidateFrameBaseline()
{
	bHasFrameBaseline = false;
	FrameBaseline.Reset();
	// Restore/load replaced the committed frame; the next refresh should reseed the draft from it.
	bHasDraftFrameTime = false;
}

void SRigMapperPoseChannelEditor::CaptureFrameBaseline()
{
	FrameBaseline.Reset();
	for (const FRigMapperAuthoringChannel& Channel : ViewModel->GetSide(bSource).Channels)
	{
		FrameBaseline.Add(Channel.Name, Channel.Value);
	}
	bHasFrameBaseline = true;
}

bool SRigMapperPoseChannelEditor::HasFrozenFrameEdits() const
{
	const FRigMapperAuthoringSide& Side = ViewModel->GetSide(bSource);
	if (!Side.Settings.bFrozenFrame)
	{
		return false;
	}
	// A restored frozen session has no trustworthy sampled baseline in this widget; confirm conservatively.
	if (!bHasFrameBaseline || FrameBaseline.Num() != Side.Channels.Num())
	{
		return true;
	}
	for (const FRigMapperAuthoringChannel& Channel : Side.Channels)
	{
		const double* BaselineValue = FrameBaseline.Find(Channel.Name);
		if (!BaselineValue || *BaselineValue != Channel.Value)
		{
			return true;
		}
	}
	return false;
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperPoseChannelGroupFilterTest,
	"RigMapper.CrossRig.PoseAuthoring.NewGroupChannelFilters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPoseChannelGroupFilterTest::RunTest(const FString& Parameters)
{
	const TSharedRef<FRigMapperPoseAuthoringViewModel> ViewModel = MakeShared<FRigMapperPoseAuthoringViewModel>(nullptr);
	FRigMapperPoseAuthoringSession& Session = const_cast<FRigMapperPoseAuthoringSession&>(ViewModel->GetSession());
	FRigMapperAuthoringChannel Mouth;
	Mouth.Name = TEXT("Mouth");
	Mouth.Value = 1.0;
	Mouth.bIncluded = true;
	FRigMapperAuthoringChannel Brow;
	Brow.Name = TEXT("Brow");
	Session.Source.Channels = { Mouth, Brow };
	Session.Target.Channels = { Mouth, Brow };

	const TSharedRef<SRigMapperPoseChannelEditor> Source = SNew(SRigMapperPoseChannelEditor, ViewModel, true);
	const TSharedRef<SRigMapperPoseChannelEditor> Target = SNew(SRigMapperPoseChannelEditor, ViewModel, false);
	Source->FilterChanged(ECheckBoxState::Checked, SRigMapperPoseChannelEditor::EChannelFilter::Modified);
	Target->FilterChanged(ECheckBoxState::Checked, SRigMapperPoseChannelEditor::EChannelFilter::Included);
	Source->RefreshChannels();
	Target->RefreshChannels();
	TestEqual(TEXT("Same-group refresh keeps the source Modified filter"), Source->ShownChannels.Num(), 1);
	TestEqual(TEXT("Same-group refresh keeps the target Selected filter"), Target->ShownChannels.Num(), 1);

	TestTrue(TEXT("Start a new mapping group through the shared view model"), ViewModel->StartNewMappingGroup());
	Source->RefreshChannels();
	Target->RefreshChannels();
	for (const TSharedRef<SRigMapperPoseChannelEditor>& Editor : { Source, Target })
	{
		TestTrue(TEXT("New group selects All on both sides"),
			Editor->GetFilterState(SRigMapperPoseChannelEditor::EChannelFilter::All) == ECheckBoxState::Checked);
		TestEqual(TEXT("Neutral, unchecked channels are visible in the new group"), Editor->ShownChannels.Num(), 2);
		Editor->FilterChanged(ECheckBoxState::Checked, SRigMapperPoseChannelEditor::EChannelFilter::Modified);
		Editor->RefreshChannels();
		TestTrue(TEXT("A filter chosen after New Group survives subsequent refreshes"),
			Editor->GetFilterState(SRigMapperPoseChannelEditor::EChannelFilter::Modified) == ECheckBoxState::Checked);
		TestEqual(TEXT("Modified stays empty after the neutral reset"), Editor->ShownChannels.Num(), 0);
	}
	ViewModel->Shutdown();
	return true;
}

#endif

#undef LOCTEXT_NAMESPACE
