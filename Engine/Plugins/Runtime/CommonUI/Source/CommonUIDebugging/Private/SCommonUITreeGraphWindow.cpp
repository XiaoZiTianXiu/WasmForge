// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SCommonUITreeGraphWindow.h"
#include "CommonUITreeGraphReader.h"
#include "Editor/EditorEngineDelegates.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Layout/Geometry.h"
#include "Layout/Margin.h"
#include "Layout/Visibility.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/StringBuilder.h"
#include "SCommonUITreeGraphCanvas.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/StyleColors.h"
#include "Templates/UnrealTemplate.h"
#include "Textures/SlateIcon.h"
#include "Types/SlateEnums.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SCommonUITreeGraphWindow"

namespace CommonUITreeGraphWindowPrivate
{
	/** Fast enough that the 1.4 s pulse reads as a fade rather than steps, slow enough to be free. */
	static constexpr float PulseRepaintSeconds = 1.0f / 30.0f;
	static constexpr float NoticeSeconds = 4.0f;
	static constexpr float SplitterHandleSize = 5.0f;
	static constexpr float DetailsLabelWidth = 170.0f;
	static constexpr float LegendSwatchSize = 10.0f;
	static constexpr int32 ChipFontSize = 9;
	static constexpr int32 HeaderFontSize = 9;
	static constexpr int32 DetailsFontSize = 9;

	static FText NameOrNone(const FString& Name)
	{
		return Name.IsEmpty() ? LOCTEXT("None", "none") : FText::FromString(Name);
	}

	static FText BoolText(bool bValue)
	{
		return bValue ? LOCTEXT("True", "true") : LOCTEXT("False", "false");
	}

	static FText StateText(ECommonUITreeGraphNodeState State)
	{
		switch (State)
		{
		case ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot:
			return LOCTEXT("StateActivatedOutsideActiveRoot", "Activated outside active root");
		case ECommonUITreeGraphNodeState::Activated:
			return LOCTEXT("StateActivated", "Activated");
		case ECommonUITreeGraphNodeState::Leafmost:
			return LOCTEXT("StateLeafmost", "Leafmost");
		case ECommonUITreeGraphNodeState::Deactivated:
		default:
			return LOCTEXT("StateDeactivated", "Deactivated");
		}
	}

	static FSlateIcon MakeIcon(const FName& StyleName)
	{
		return FSlateIcon(FAppStyle::GetAppStyleSetName(), StyleName);
	}

	/** Every value the details pane prints, flattened so an unchanged poll leaves the widgets alone. */
	static FString BuildDetailsSignature(const FString& SelectedKey, const FCommonUITreeGraph* Graph, int32 NodeIndex, const FString& DesiredFocusTargetName)
	{
		TStringBuilder<512> Signature;
		Signature << TEXT("Selected=") << SelectedKey << TEXT('|') << NodeIndex;
		if (!Graph || NodeIndex == INDEX_NONE)
		{
			return FString(Signature.ToView());
		}

		const FCommonUITreeGraphNode& Node = Graph->Nodes[NodeIndex];
		Signature << TEXT('|') << Node.WidgetName
			<< TEXT('|') << static_cast<int32>(Node.State)
			<< TEXT('|') << Node.bIsActivated
			<< TEXT('|') << Node.PaintLayer
			<< TEXT('|') << Node.bSupportsActivationFocus
			<< TEXT('|') << Node.Depth
			<< TEXT('|') << Node.Children.Num();

		const FCommonUITreeGraphRoot* Root = Graph->Roots.FindByPredicate([NodeIndex](const FCommonUITreeGraphRoot& Candidate)
		{
			return Candidate.NodeIndex == NodeIndex;
		});
		if (Root)
		{
			Signature << TEXT("|Root=") << LexToString(Root->Kind) << TEXT('|') << Root->DomainName << TEXT('|') << Root->bIsActiveRoot;
		}

		Signature << TEXT("|Focus=") << DesiredFocusTargetName
			<< TEXT('|') << Node.bOwnsFocus
			<< TEXT('|') << Node.bFocusMatchedByClass
			<< TEXT('|') << Node.FocusCaption;

		Signature << TEXT("|Bindings=") << Node.NumBindings;
		for (const FCommonUITreeGraphBinding& Binding : Node.Bindings)
		{
			Signature << TEXT('|') << Binding.ActionName << TEXT('=') << Binding.InputMode << TEXT('/') << Binding.bDisplayInActionBar;
		}
		return FString(Signature.ToView());
	}
}

SCommonUITreeGraphWindow::~SCommonUITreeGraphWindow()
{
	UE::Editor::PIE::OnEnd.Remove(EndPIEHandle);
}

void SCommonUITreeGraphWindow::Construct(const FArguments& InArgs)
{
	Prefs.Load();
	ChangeTracker = MakeShared<FCommonUITreeGraphChangeTracker>();
	Now = NowSeconds();

	// Probed before the first paint so it names the missing session rather than inviting a Start.
	if (!CommonUITreeGraphReader::IsSessionRunning())
	{
		bLastNoPIE = true;
		LastError = CommonUITreeGraphReader::NoPIEMessage;
	}

	EndPIEHandle = UE::Editor::PIE::OnEnd.AddSP(this, &SCommonUITreeGraphWindow::HandleEndPIE);

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
		[
			BuildToolbar()
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(6.0f, 2.0f)
		[
			BuildStatusStrip()
		]

		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(4.0f)
		[
			SAssignNew(Splitter, SSplitter)
			.Orientation(Orient_Horizontal)
			.PhysicalSplitterHandleSize(CommonUITreeGraphWindowPrivate::SplitterHandleSize)
			.OnSplitterFinishedResizing(FSimpleDelegate::CreateSP(this, &SCommonUITreeGraphWindow::OnSplitterFinishedResizing))

			+ SSplitter::Slot().Value(1.0f)
			[
				BuildGraphPanel()
			]

			+ SSplitter::Slot().Value(0.35f).MinSize(200.0f)
			[
				BuildDetailsPane()
			]
		]
	];

	// The persisted width is in pixels, and the splitter only has a width once it has been arranged.
	RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SCommonUITreeGraphWindow::HandleApplyDetailsWidth));

	Rebuild();
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::BuildToolbar()
{
	using namespace CommonUITreeGraphWindowPrivate;

	FSlimHorizontalToolBarBuilder ToolbarBuilder(TSharedPtr<const FUICommandList>(), FMultiBoxCustomization::None);
	ToolbarBuilder.SetStyle(&FAppStyle::Get(), "SlimToolBar");

	ToolbarBuilder.AddToolBarButton(
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnTogglePolling),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsPolling)),
		NAME_None,
		MakeAttributeSP(this, &SCommonUITreeGraphWindow::GetPollToggleLabel),
		LOCTEXT("PollToggleTT", "Poll the activatable tree at the configured interval"),
		MakeAttributeSP(this, &SCommonUITreeGraphWindow::GetPollToggleIcon),
		EUserInterfaceActionType::ToggleButton);

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnRefresh)),
		NAME_None,
		LOCTEXT("Refresh", "Refresh"),
		LOCTEXT("RefreshTT", "Read the activatable tree once"),
		MakeIcon("Icons.Refresh"));

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnFit)),
		NAME_None,
		LOCTEXT("Fit", "Fit"),
		LOCTEXT("FitTT", "Frame the whole graph in the canvas"),
		MakeIcon("Icons.FrameActor"));

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnJumpToLeafmost)),
		NAME_None,
		LOCTEXT("JumpToLeafmost", "Jump to leafmost"),
		LOCTEXT("JumpToLeafmostTT", "Select and center the node CommonUI is routing input through"),
		MakeIcon("Icons.SelectInViewport"));

	ToolbarBuilder.AddToolBarButton(
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnToggleTrace),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsTracing)),
		NAME_None,
		MakeAttributeSP(this, &SCommonUITreeGraphWindow::GetTraceToggleLabel),
		LOCTEXT("TraceTT", "Keep the node owning Slate focus centered as focus moves; starts polling if needed"),
		MakeIcon("Icons.Visible"),
		EUserInterfaceActionType::ToggleButton);

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnExpandAll)),
		NAME_None,
		LOCTEXT("ExpandAll", "Expand all"),
		LOCTEXT("ExpandAllTT", "Open every collapsed node"),
		MakeIcon("Icons.ChevronDown"));

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnCollapseAll)),
		NAME_None,
		LOCTEXT("CollapseAll", "Collapse all"),
		LOCTEXT("CollapseAllTT", "Collapse every node below the roots"),
		MakeIcon("Icons.ChevronRight"));

	ToolbarBuilder.AddToolBarWidget(
		SNew(SBox).MinDesiredWidth(180.0f)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("FilterHint", "Filter widgets"))
			.OnTextChanged(this, &SCommonUITreeGraphWindow::OnFilterTextChanged)
		],
		FText::GetEmpty());

	ToolbarBuilder.AddComboButton(
		FUIAction(FExecuteAction(), FCanExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::HasPlayers)),
		FOnGetContent::CreateSP(this, &SCommonUITreeGraphWindow::MakePlayerMenu),
		MakeAttributeSP(this, &SCommonUITreeGraphWindow::GetPlayerLabel),
		LOCTEXT("PlayerTT", "Which local player's tree to show"),
		MakeIcon("PlayWorld.PossessPlayer"));

	ToolbarBuilder.AddWidget(SNew(SSpacer), NAME_None, true, HAlign_Right);

	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SCommonUITreeGraphWindow::MakeSettingsMenu),
		LOCTEXT("Settings", "Settings"),
		LOCTEXT("SettingsTT", "Layout, display and polling settings"),
		MakeIcon("Icons.Toolbar.Settings"));

	return ToolbarBuilder.MakeWidget();
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::MakeChip(TSharedPtr<STextBlock>& OutText) const
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Recessed"))
		.Padding(FMargin(8.0f, 3.0f))
		[
			SAssignNew(OutText, STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", CommonUITreeGraphWindowPrivate::ChipFontSize))
		];
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::BuildStatusStrip()
{
	TSharedRef<SWrapBox> Strip = SNew(SWrapBox)
		.UseAllottedSize(true)
		.InnerSlotPadding(FVector2D(6.0, 4.0));

	TSharedPtr<STextBlock>* ChipTexts[] = { &InputModeChip, &InputTypeChip, &SlateFocusChip, &LeafmostChip, &FocusOwnerChip };
	for (TSharedPtr<STextBlock>* ChipText : ChipTexts)
	{
		TSharedRef<SWidget> Chip = MakeChip(*ChipText);
		StateChipBorders.Add(Chip);
		Strip->AddSlot()
		[
			Chip
		];
	}

	ErrorChipBorder = MakeChip(ErrorChip);
	ErrorChip->SetColorAndOpacity(FStyleColors::AccentRed);
	Strip->AddSlot()
	[
		ErrorChipBorder.ToSharedRef()
	];

	return Strip;
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::MakeLegendItem(const FLinearColor& Color, const FText& Label) const
{
	using namespace CommonUITreeGraphWindowPrivate;

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(LegendSwatchSize).HeightOverride(LegendSwatchSize)
			[
				SNew(SImage)
				.Image(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.ColorAndOpacity(FSlateColor(Color))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", ChipFontSize))
			.Text(Label)
		];
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::BuildGraphPanel()
{
	using namespace CommonUITreeGraphWindowPrivate;

	const auto StateStroke = [](ECommonUITreeGraphNodeState State)
	{
		return SCommonUITreeGraphCanvas::GetStateColor(State, ECommonUITreeGraphColorRole::Stroke);
	};

	return SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", HeaderFontSize))
				.Text(LOCTEXT("GraphHeader", "ACTIVATABLE TREE"))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				SNew(SSpacer)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SAssignNew(CountText, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", HeaderFontSize))
				.ColorAndOpacity(FStyleColors::Foreground)
			]
		]

		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SAssignNew(Canvas, SCommonUITreeGraphCanvas)
				.OnNodeClicked(this, &SCommonUITreeGraphWindow::OnNodeClicked)
				.OnChevronClicked(this, &SCommonUITreeGraphWindow::OnChevronClicked)
				.OnBackgroundClicked(this, &SCommonUITreeGraphWindow::OnBackgroundClicked)
				.OnZoom(this, &SCommonUITreeGraphWindow::OnZoom)
				.OnPanned(this, &SCommonUITreeGraphWindow::OnPanned)
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(24.0f)
			[
				SAssignNew(EmptyStateText, STextBlock)
				.Visibility(EVisibility::HitTestInvisible)
				.AutoWrapText(true)
				.Justification(ETextJustify::Center)
				.ColorAndOpacity(FStyleColors::Foreground)
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 3.0f)
		[
			SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(12.0, 2.0))
			+ SWrapBox::Slot()
			[
				MakeLegendItem(StateStroke(ECommonUITreeGraphNodeState::Deactivated), StateText(ECommonUITreeGraphNodeState::Deactivated))
			]
			+ SWrapBox::Slot()
			[
				MakeLegendItem(StateStroke(ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot), StateText(ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot))
			]
			+ SWrapBox::Slot()
			[
				MakeLegendItem(StateStroke(ECommonUITreeGraphNodeState::Activated), StateText(ECommonUITreeGraphNodeState::Activated))
			]
			+ SWrapBox::Slot()
			[
				MakeLegendItem(StateStroke(ECommonUITreeGraphNodeState::Leafmost), StateText(ECommonUITreeGraphNodeState::Leafmost))
			]
			+ SWrapBox::Slot()
			[
				MakeLegendItem(SCommonUITreeGraphCanvas::FocusRingColor, LOCTEXT("LegendFocusRing", "Owns focus (ring)"))
			]
			+ SWrapBox::Slot()
			[
				MakeLegendItem(SCommonUITreeGraphCanvas::ActiveRootRingColor, LOCTEXT("LegendActiveRootRing", "Active root (ring)"))
			]
		];
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::BuildDetailsPane()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
		.Padding(6.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				SAssignNew(DetailsBox, SVerticalBox)
			]
		];
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::MakeSettingsMenu()
{
	FMenuBuilder Menu(/*bShouldCloseWindowAfterMenuSelection*/ false, nullptr);

	Menu.BeginSection(NAME_None, LOCTEXT("LayoutHdr", "Layout"));
	Menu.AddMenuEntry(
		LOCTEXT("OrientationTopDown", "Top down"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnOrientationSelected, ECommonUITreeGraphOrientation::TopDown),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsOrientationSelected, ECommonUITreeGraphOrientation::TopDown)),
		NAME_None, EUserInterfaceActionType::RadioButton);
	Menu.AddMenuEntry(
		LOCTEXT("OrientationLeftToRight", "Left to right"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnOrientationSelected, ECommonUITreeGraphOrientation::LeftToRight),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsOrientationSelected, ECommonUITreeGraphOrientation::LeftToRight)),
		NAME_None, EUserInterfaceActionType::RadioButton);

	// Committed on every change: a menu spin box only commits on focus loss, after the menu is gone.
	AddFloatSetting(Menu, LOCTEXT("NodeWidth", "Node width"), &FCommonUITreeGraphPrefs::NodeWidth, 120.0f, 420.0f, 1.0f);
	AddFloatSetting(Menu, LOCTEXT("NodeHeight", "Node height"), &FCommonUITreeGraphPrefs::NodeHeight, 32.0f, 90.0f, 1.0f);
	AddFloatSetting(Menu, LOCTEXT("LevelGap", "Level gap"), &FCommonUITreeGraphPrefs::LevelGap, 16.0f, 200.0f, 1.0f);
	AddFloatSetting(Menu, LOCTEXT("SiblingGap", "Sibling gap"), &FCommonUITreeGraphPrefs::SiblingGap, 4.0f, 120.0f, 1.0f);
	AddFloatSetting(Menu, LOCTEXT("ConnectorCurve", "Connector curve"), &FCommonUITreeGraphPrefs::Curve, 0.0f, 1.0f, 0.05f);
	AddIntSetting(Menu, LOCTEXT("DepthLimit", "Depth limit (0 = all)"), &FCommonUITreeGraphPrefs::MaxDepth, 0, 40);
	Menu.EndSection();

	Menu.BeginSection(NAME_None, LOCTEXT("DisplayHdr", "Display"));
	AddToggleSetting(Menu, LOCTEXT("ShowDeactivated", "Show deactivated nodes"), LOCTEXT("ShowDeactivatedTT", "Include deactivated subtrees in the graph"), &FCommonUITreeGraphPrefs::bShowDeactivated);
	AddToggleSetting(Menu, LOCTEXT("ShowLayer", "Show paint layer"), LOCTEXT("ShowLayerTT", "Show each node's Slate layer id under its name"), &FCommonUITreeGraphPrefs::bShowLayer);
	AddToggleSetting(Menu, LOCTEXT("ShowBindings", "Show binding counts"), LOCTEXT("ShowBindingsTT", "Show how many action bindings each node holds"), &FCommonUITreeGraphPrefs::bShowBindings);
	AddToggleSetting(Menu, LOCTEXT("DimUnmatched", "Dim nodes not matching the filter"), LOCTEXT("DimUnmatchedTT", "Fade nodes whose name does not contain the filter text"), &FCommonUITreeGraphPrefs::bDimUnmatched);
	Menu.EndSection();

	Menu.BeginSection(NAME_None, LOCTEXT("PollingHdr", "Polling"));
	AddIntSetting(Menu, LOCTEXT("PollInterval", "Poll interval (ms)"), &FCommonUITreeGraphPrefs::PollMs, 100, 5000);
	Menu.EndSection();

	return Menu.MakeWidget();
}

void SCommonUITreeGraphWindow::AddFloatSetting(FMenuBuilder& Menu, const FText& Label, float FCommonUITreeGraphPrefs::* Member, float Min, float Max, float Delta)
{
	Menu.AddWidget(
		SNew(SBox).Padding(4.0f).MinDesiredWidth(140.0f)
		[
			SNew(SSpinBox<float>)
			.MinValue(Min)
			.MaxValue(Max)
			.Delta(Delta)
			.Value(Prefs.*Member)
			.OnValueChanged(SSpinBox<float>::FOnValueChanged::CreateSP(this, &SCommonUITreeGraphWindow::OnFloatPrefChanged, Member))
		],
		Label);
}

void SCommonUITreeGraphWindow::AddIntSetting(FMenuBuilder& Menu, const FText& Label, int32 FCommonUITreeGraphPrefs::* Member, int32 Min, int32 Max)
{
	Menu.AddWidget(
		SNew(SBox).Padding(4.0f).MinDesiredWidth(140.0f)
		[
			SNew(SSpinBox<int32>)
			.MinValue(Min)
			.MaxValue(Max)
			.Value(Prefs.*Member)
			.OnValueChanged(SSpinBox<int32>::FOnValueChanged::CreateSP(this, &SCommonUITreeGraphWindow::OnIntPrefChanged, Member))
		],
		Label);
}

void SCommonUITreeGraphWindow::AddToggleSetting(FMenuBuilder& Menu, const FText& Label, const FText& ToolTip, bool FCommonUITreeGraphPrefs::* Member)
{
	Menu.AddMenuEntry(
		Label, ToolTip, FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::OnBoolPrefToggled, Member),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsBoolPrefSet, Member)),
		NAME_None, EUserInterfaceActionType::ToggleButton);
}

TSharedRef<SWidget> SCommonUITreeGraphWindow::MakePlayerMenu()
{
	FMenuBuilder Menu(/*bShouldCloseWindowAfterMenuSelection*/ true, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("PlayerHdr", "Player"));
	if (LastSnapshots.IsEmpty())
	{
		Menu.AddMenuEntry(LOCTEXT("NoPlayers", "No players"), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction(), FCanExecuteAction::CreateLambda([]() { return false; })));
	}
	for (const FCommonUITreeSnapshot& Snapshot : LastSnapshots)
	{
		Menu.AddMenuEntry(
			FText::Format(LOCTEXT("PlayerEntry", "Player {0}"), Snapshot.LocalPlayerIndex), FText::GetEmpty(), FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SCommonUITreeGraphWindow::SelectPlayer, Snapshot.LocalPlayerIndex),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(this, &SCommonUITreeGraphWindow::IsPlayerSelected, Snapshot.LocalPlayerIndex)),
			NAME_None, EUserInterfaceActionType::RadioButton);
	}
	Menu.EndSection();
	return Menu.MakeWidget();
}

void SCommonUITreeGraphWindow::ReadOnce()
{
	FCommonUITreeGraphReadResult Result = CommonUITreeGraphReader::ReadSnapshots();
	LastSnapshots = MoveTemp(Result.Snapshots);
	LastFailedPlayers = MoveTemp(Result.FailedPlayers);
	LastError = MoveTemp(Result.Error);
	bLastNoPIE = Result.bNoPIE;

	ApplyActiveSnapshot(/*bReadExtras*/ true);
	FollowFocus();
	EnsurePulseTimer();
}

void SCommonUITreeGraphWindow::ApplyActiveSnapshot(bool bReadExtras)
{
	int32 ActivePlayer = Prefs.ActivePlayer;
	const FCommonUITreeSnapshot* Snapshot = CommonUITreeGraph::PickSnapshot(LastSnapshots, ActivePlayer);

	// A player whose read failed is still in the session: the view stays on it and the error chip
	// reports the failure, whether another player's snapshot came back or none did.
	if ((!Snapshot || ActivePlayer != Prefs.ActivePlayer) && LastFailedPlayers.Contains(Prefs.ActivePlayer))
	{
		Rebuild();
		return;
	}

	// Only a player that has left hands over, with the resets a manual switch gets.
	if (ActivePlayer != Prefs.ActivePlayer)
	{
		ResetPlayerState();
		Prefs.ActivePlayer = ActivePlayer;
		Prefs.Save();
	}

	if (!Snapshot)
	{
		Graph.Reset();
		ActiveInputMode.Reset();
		LeafmostName.Reset();
		Routing = FCommonUIInputRoutingState();
		Focus = FCommonUIFocusState();
		Rebuild();
		return;
	}

	ActiveInputMode = Snapshot->ActiveInputMode;
	LeafmostName = Snapshot->LeafmostWidgetName;
	if (bReadExtras)
	{
		Routing = FCommonUIInputRoutingState();
		Focus = FCommonUIFocusState();
		CommonUITreeGraphReader::ReadPlayerExtras(Snapshot->LocalPlayerIndex, Routing, Focus);
	}

	FCommonUITreeGraph NewGraph = CommonUITreeGraph::BuildGraphFromSnapshot(*Snapshot);
	CommonUITreeGraph::ClassifyNodes(NewGraph, LeafmostName, CommonUITreeGraph::MakeFocusInput(Focus));

	Now = NowSeconds();
	ChangeTracker->Note(NewGraph, Now);
	Graph = MakeShared<FCommonUITreeGraph>(MoveTemp(NewGraph));
	Rebuild();
}

void SCommonUITreeGraphWindow::Rebuild()
{
	if (Graph.IsValid())
	{
		TSharedRef<FCommonUITreeGraphVisible> NewVisible = MakeShared<FCommonUITreeGraphVisible>(CommonUITreeGraph::BuildVisibleNodes(*Graph, Prefs, Collapsed));
		LayoutBounds = CommonUITreeGraph::LayoutTree(*NewVisible, Prefs);
		Visible = NewVisible;
		Subtitles = MakeShared<TArray<FString>>(SCommonUITreeGraphCanvas::BuildSubtitles(*Graph, *NewVisible, Prefs));

		if (bPendingFit && Graph->Nodes.Num() > 0)
		{
			const FVector2f CanvasSize = GetCanvasSize();
			if (CanvasSize.X > 0.0f && CanvasSize.Y > 0.0f)
			{
				View.Fit(LayoutBounds, CanvasSize);
				bPendingFit = false;
			}
		}
	}
	else
	{
		Visible.Reset();
		Subtitles.Reset();
		LayoutBounds = FBox2f(ForceInit);
	}

	UpdateCountText();
	UpdateChips();
	UpdateEmptyState();
	RefreshDetails();
	PushCanvasState();
}

void SCommonUITreeGraphWindow::PushCanvasState()
{
	if (!Canvas.IsValid())
	{
		return;
	}

	TSharedRef<FCommonUITreeGraphCanvasState> State = MakeShared<FCommonUITreeGraphCanvasState>();
	State->Graph = Graph;
	State->Visible = Visible;
	State->Subtitles = Subtitles;
	State->ChangeTracker = ChangeTracker;
	State->Prefs = Prefs;
	State->View = View;
	State->SelectedKey = SelectedKey;
	State->FilterText = FilterText;
	State->Now = Now;
	Canvas->SetState(State);
}

void SCommonUITreeGraphWindow::UpdateCountText()
{
	if (CountText.IsValid())
	{
		const int32 NodeCount = Graph.IsValid() ? Graph->Nodes.Num() : 0;
		const int32 ShownCount = Visible.IsValid() ? Visible->List.Num() : 0;
		CountText->SetText(FText::Format(LOCTEXT("NodeCount", "{0} nodes / {1} shown"), NodeCount, ShownCount));
	}
}

void SCommonUITreeGraphWindow::UpdateChips()
{
	using namespace CommonUITreeGraphWindowPrivate;

	if (!ErrorChip.IsValid() || !ErrorChipBorder.IsValid())
	{
		return;
	}

	// The state chips describe the tree on screen, so they stay while one is held through a failed
	// read; only a failure with nothing to show leaves the error chip alone.
	const bool bHasError = !LastError.IsEmpty();
	const bool bReadFailed = bHasError && !Graph.IsValid();
	for (const TSharedPtr<SWidget>& Chip : StateChipBorders)
	{
		Chip->SetVisibility(bReadFailed ? EVisibility::Collapsed : EVisibility::Visible);
	}
	ErrorChipBorder->SetVisibility(bHasError ? EVisibility::Visible : EVisibility::Collapsed);
	ErrorChip->SetText(FText::AsCultureInvariant(LastError));

	InputModeChip->SetText(FText::Format(LOCTEXT("InputModeChip", "Input mode: {0}"), NameOrNone(ActiveInputMode)));
	InputTypeChip->SetText(FText::Format(LOCTEXT("InputTypeChip", "Input type: {0}"), NameOrNone(Routing.CurrentInputType)));
	SlateFocusChip->SetText(FText::Format(LOCTEXT("SlateFocusChip", "Slate focus: {0}"), NameOrNone(GetFocusedWidgetName())));
	LeafmostChip->SetText(FText::Format(LOCTEXT("LeafmostChip", "Leafmost: {0}"), NameOrNone(LeafmostName)));

	// Focus outside any activatable is the case the tool exists to catch, so it is called out.
	const bool bFocusOutsideTree = !GetFocusedWidgetName().IsEmpty() && FindFocusOwnerNode() == INDEX_NONE;
	if (bFocusOutsideTree)
	{
		FocusOwnerChip->SetText(LOCTEXT("FocusOutsideTree", "Focus outside the CommonUI tree"));
		FocusOwnerChip->SetColorAndOpacity(FStyleColors::Warning);
	}
	else
	{
		FocusOwnerChip->SetText(FText::Format(LOCTEXT("FocusOwnerChip", "Focus owner: {0}"), NameOrNone(Focus.FocusedOwningActivatableName)));
		FocusOwnerChip->SetColorAndOpacity(FStyleColors::Foreground);
	}
}

void SCommonUITreeGraphWindow::UpdateEmptyState()
{
	if (!EmptyStateText.IsValid())
	{
		return;
	}

	const bool bHasGraph = Graph.IsValid() && Graph->Nodes.Num() > 0;
	EmptyStateText->SetVisibility(bHasGraph ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
	FText EmptyText;
	if (!LastError.IsEmpty())
	{
		EmptyText = FText::AsCultureInvariant(LastError);
	}
	else if (bPolling)
	{
		EmptyText = LOCTEXT("EmptyStatePolling", "The activatable tree is empty; polling for changes");
	}
	else
	{
		EmptyText = LOCTEXT("EmptyState", "Press Start or Refresh to read the activatable tree");
	}
	EmptyStateText->SetText(EmptyText);
}

void SCommonUITreeGraphWindow::RefreshDetails()
{
	using namespace CommonUITreeGraphWindowPrivate;

	if (!DetailsBox.IsValid())
	{
		return;
	}

	// Rebuild runs on every poll; the pane's widgets are only rebuilt when a printed value changed.
	const int32 NodeIndex = SelectedKey.IsEmpty() ? INDEX_NONE : FindNodeByKey(SelectedKey);
	FString Signature = BuildDetailsSignature(SelectedKey, Graph.Get(), NodeIndex, Focus.DesiredFocusTargetName);
	if (Signature == LastDetailsSignature)
	{
		return;
	}
	LastDetailsSignature = MoveTemp(Signature);
	DetailsBox->ClearChildren();

	if (NodeIndex == INDEX_NONE)
	{
		DetailsBox->AddSlot().AutoHeight().Padding(4.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.ColorAndOpacity(FStyleColors::Foreground)
			.Text(SelectedKey.IsEmpty()
				? LOCTEXT("DetailsEmpty", "Select a node to view its properties")
				: FText::Format(LOCTEXT("DetailsMissing", "{0} is no longer in the tree"), FText::FromString(SelectedName)))
		];
		return;
	}

	const FCommonUITreeGraphNode& Node = Graph->Nodes[NodeIndex];

	AddDetailsHeader(LOCTEXT("NodeHdr", "Node"));
	AddDetailsRow(LOCTEXT("WidgetName", "Widget Name"), FText::FromString(Node.WidgetName));
	AddDetailsRow(LOCTEXT("State", "State"), StateText(Node.State));
	AddDetailsRow(LOCTEXT("Activated", "Activated"), BoolText(Node.bIsActivated));
	// Identifiers, not quantities: a layer id of 1401 must not read as "1,401".
	AddDetailsRow(LOCTEXT("PaintLayer", "Paint Layer"), Node.PaintLayer == INDEX_NONE ? LOCTEXT("None", "none") : FText::AsNumber(Node.PaintLayer, &FNumberFormattingOptions::DefaultNoGrouping()));
	AddDetailsRow(LOCTEXT("SupportsActivationFocus", "Supports Activation Focus"), BoolText(Node.bSupportsActivationFocus));
	AddDetailsRow(LOCTEXT("Depth", "Depth"), FText::AsNumber(Node.Depth, &FNumberFormattingOptions::DefaultNoGrouping()));
	AddDetailsRow(LOCTEXT("Children", "Children"), FText::AsNumber(Node.Children.Num()));

	const FCommonUITreeGraphRoot* Root = Graph->Roots.FindByPredicate([NodeIndex](const FCommonUITreeGraphRoot& Candidate)
	{
		return Candidate.NodeIndex == NodeIndex;
	});
	if (Root)
	{
		AddDetailsHeader(LOCTEXT("RootHdr", "Root"));
		AddDetailsRow(LOCTEXT("RootKind", "Kind"), Root->Kind == ECommonUITreeGraphRootKind::ActionDomain ? LOCTEXT("RootKindActionDomain", "Action domain") : LOCTEXT("RootKindStandard", "Standard"));
		AddDetailsRow(LOCTEXT("ActionDomain", "Action Domain"), NameOrNone(Root->DomainName));
		AddDetailsRow(LOCTEXT("IsActiveRoot", "Is Active Root"), BoolText(Root->bIsActiveRoot));
	}

	const bool bIsLeafmost = Node.State == ECommonUITreeGraphNodeState::Leafmost;
	AddDetailsHeader(LOCTEXT("FocusHdr", "Focus"));
	AddDetailsRow(LOCTEXT("IsLeafmost", "Is Leafmost"), BoolText(bIsLeafmost));
	AddDetailsRow(LOCTEXT("DesiredFocusTarget", "Desired Focus Target"), bIsLeafmost ? NameOrNone(Focus.DesiredFocusTargetName) : LOCTEXT("None", "none"));
	AddDetailsRow(LOCTEXT("OwnsSlateFocus", "Owns Slate Focus"), Node.bOwnsFocus
		? (Node.bFocusMatchedByClass ? LOCTEXT("OwnsFocusInexact", "true (inexact - matched by class)") : LOCTEXT("True", "true"))
		: LOCTEXT("False", "false"));
	AddDetailsRow(LOCTEXT("FocusedWidget", "Focused Widget"), Node.bOwnsFocus ? NameOrNone(Node.FocusCaption) : LOCTEXT("None", "none"));

	AddDetailsHeader(FText::Format(LOCTEXT("BindingsHdr", "Action Bindings ({0})"), FMath::Max(Node.NumBindings, Node.Bindings.Num())));
	for (const FCommonUITreeGraphBinding& Binding : Node.Bindings)
	{
		const FText Mode = Binding.bDisplayInActionBar
			? FText::Format(LOCTEXT("BindingModeActionBar", "{0} / action bar"), NameOrNone(Binding.InputMode))
			: NameOrNone(Binding.InputMode);
		AddDetailsRow(FText::FromString(Binding.ActionName), Mode);
	}
}

void SCommonUITreeGraphWindow::AddDetailsHeader(const FText& Title)
{
	DetailsBox->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 3.0f)
	[
		SNew(STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", CommonUITreeGraphWindowPrivate::HeaderFontSize))
		.Text(Title)
	];
}

void SCommonUITreeGraphWindow::AddDetailsRow(const FText& Label, const FText& Value)
{
	using namespace CommonUITreeGraphWindowPrivate;

	DetailsBox->AddSlot().AutoHeight().Padding(0.0f, 1.0f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
		[
			SNew(SBox).WidthOverride(DetailsLabelWidth)
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", DetailsFontSize))
				.ColorAndOpacity(FStyleColors::Foreground)
				.Text(Label)
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Top)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", DetailsFontSize))
			.AutoWrapText(true)
			.Text(Value)
		]
	];
}

void SCommonUITreeGraphWindow::RequestStart()
{
	if (bPolling)
	{
		return;
	}

	ReadOnce();

	if (bLastNoPIE)
	{
		Notify(FText::AsCultureInvariant(LastError));
		return;
	}

	bPolling = true;
	RestartPollTimer();
}

void SCommonUITreeGraphWindow::RestartPollTimer()
{
	if (TSharedPtr<FActiveTimerHandle> Existing = PollTimerHandle.Pin())
	{
		UnRegisterActiveTimer(Existing.ToSharedRef());
	}
	bPollIntervalDirty = false;
	PollTimerHandle = RegisterActiveTimer(Prefs.PollMs / 1000.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SCommonUITreeGraphWindow::HandlePollTick));
}

void SCommonUITreeGraphWindow::StopPolling()
{
	if (TSharedPtr<FActiveTimerHandle> Existing = PollTimerHandle.Pin())
	{
		UnRegisterActiveTimer(Existing.ToSharedRef());
	}
	PollTimerHandle.Reset();
	bPolling = false;
	bTracing = false;
	TracedKey.Reset();
}

void SCommonUITreeGraphWindow::OnTogglePolling()
{
	if (bPolling)
	{
		StopPolling();
	}
	else
	{
		RequestStart();
	}
}

bool SCommonUITreeGraphWindow::IsPolling() const
{
	return bPolling;
}

FText SCommonUITreeGraphWindow::GetPollToggleLabel() const
{
	if (bPolling)
	{
		return LOCTEXT("Stop", "Stop");
	}
	return LOCTEXT("Start", "Start");
}

FSlateIcon SCommonUITreeGraphWindow::GetPollToggleIcon() const
{
	return CommonUITreeGraphWindowPrivate::MakeIcon(bPolling ? "Icons.Toolbar.Stop" : "Icons.Toolbar.Play");
}

EActiveTimerReturnType SCommonUITreeGraphWindow::HandlePollTick(double, float)
{
	ReadOnce();

	// The session can vanish before the PIE-end delegate fires; either path stops polling once.
	// The timer stops itself, so its handle is dropped before the shared teardown.
	if (bLastNoPIE && bPolling)
	{
		PollTimerHandle.Reset();
		HandleSessionLost(/*bNotify*/ true);
		return EActiveTimerReturnType::Stop;
	}
	// Returning Stop retires this timer, so the replacement is only registered, never swapped in
	// from inside the callback that Slate is still iterating.
	if (bPolling && bPollIntervalDirty)
	{
		bPollIntervalDirty = false;
		PollTimerHandle = RegisterActiveTimer(Prefs.PollMs / 1000.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SCommonUITreeGraphWindow::HandlePollTick));
		return EActiveTimerReturnType::Stop;
	}
	return bPolling ? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
}

void SCommonUITreeGraphWindow::HandleSessionLost(bool bNotify)
{
	StopPolling();
	LastSnapshots.Reset();
	LastFailedPlayers.Reset();
	bLastNoPIE = true;
	LastError = CommonUITreeGraphReader::NoPIEMessage;

	// Clears the dead session's stamps so the next session's first read is a fresh sighting.
	ChangeTracker->Reset();

	// With no snapshots this rebuilds into the no-session state.
	ApplyActiveSnapshot(/*bReadExtras*/ false);

	if (bNotify)
	{
		Notify(LOCTEXT("PIEEnded", "PIE ended; polling stopped."));
	}
}

void SCommonUITreeGraphWindow::EnsurePulseTimer()
{
	if (!PulseTimerHandle.IsValid() && ChangeTracker->HasAnyFresh(Now))
	{
		PulseTimerHandle = RegisterActiveTimer(CommonUITreeGraphWindowPrivate::PulseRepaintSeconds, FWidgetActiveTimerDelegate::CreateSP(this, &SCommonUITreeGraphWindow::HandlePulseTick));
	}
}

EActiveTimerReturnType SCommonUITreeGraphWindow::HandlePulseTick(double, float)
{
	Now = NowSeconds();
	PushCanvasState();
	if (ChangeTracker->HasAnyFresh(Now))
	{
		return EActiveTimerReturnType::Continue;
	}
	PulseTimerHandle.Reset();
	return EActiveTimerReturnType::Stop;
}

EActiveTimerReturnType SCommonUITreeGraphWindow::HandleApplyDetailsWidth(double, float)
{
	using namespace CommonUITreeGraphWindowPrivate;

	if (!Splitter.IsValid())
	{
		return EActiveTimerReturnType::Stop;
	}

	const FVector2f SplitterSize = Splitter->GetTickSpaceGeometry().GetLocalSize();
	const float ResizableWidth = SplitterSize.X - SplitterHandleSize;
	if (ResizableWidth <= 0.0f)
	{
		return EActiveTimerReturnType::Continue;
	}

	const float DetailsFraction = FMath::Clamp(Prefs.DetailsWidth / ResizableWidth, 0.05f, 0.95f);
	Splitter->SlotAt(0).SetSizeValue(1.0f - DetailsFraction);
	Splitter->SlotAt(1).SetSizeValue(DetailsFraction);
	return EActiveTimerReturnType::Stop;
}

void SCommonUITreeGraphWindow::HandleEndPIE(bool /*bIsSimulating*/)
{
	// The notice only means something to a user who was polling.
	HandleSessionLost(/*bNotify*/ bPolling);
}

void SCommonUITreeGraphWindow::OnRefresh()
{
	ReadOnce();
}

void SCommonUITreeGraphWindow::OnFit()
{
	if (!Visible.IsValid() || Visible->List.IsEmpty())
	{
		return;
	}

	const FVector2f CanvasSize = GetCanvasSize();
	if (CanvasSize.X <= 0.0f || CanvasSize.Y <= 0.0f)
	{
		bPendingFit = true;
		return;
	}

	View.Fit(LayoutBounds, CanvasSize);
	PushCanvasState();
}

void SCommonUITreeGraphWindow::OnJumpToLeafmost()
{
	const int32 NodeIndex = FindLeafmostNode();
	if (NodeIndex == INDEX_NONE)
	{
		Notify(LOCTEXT("NoLeafmost", "No leafmost widget reported. Press Refresh first."));
		return;
	}

	if (!RevealNode(NodeIndex))
	{
		Notify(FText::Format(LOCTEXT("HiddenByFilters", "{0} is hidden by the current filters."), FText::FromString(LeafmostName)));
		return;
	}

	SelectNode(NodeIndex);
	RefreshDetails();
	CenterOnVisibleNode(NodeIndex);
}

void SCommonUITreeGraphWindow::OnToggleTrace()
{
	if (bTracing)
	{
		bTracing = false;
		TracedKey.Reset();
		return;
	}

	// Starting re-reads, so a missing session surfaces here as the Start notice and tracing stays off.
	if (!bPolling)
	{
		RequestStart();
		if (!bPolling)
		{
			return;
		}
	}

	bTracing = true;
	TracedKey.Reset();

	const int32 OwnerIndex = FindFocusOwnerNode();
	if (OwnerIndex == INDEX_NONE)
	{
		Notify(LOCTEXT("NoFocusYet", "No focused widget yet. Tracing will follow focus once it lands."));
		return;
	}

	// Latched once the owner is on screen, so a hidden owner is retried until visible.
	if (RevealNode(OwnerIndex))
	{
		TracedKey = Graph->Nodes[OwnerIndex].Key;
		SelectNode(OwnerIndex);
		RefreshDetails();
		CenterOnVisibleNode(OwnerIndex);
	}
}

bool SCommonUITreeGraphWindow::IsTracing() const
{
	return bTracing;
}

FText SCommonUITreeGraphWindow::GetTraceToggleLabel() const
{
	return bTracing ? LOCTEXT("TracingFocus", "Tracing focus") : LOCTEXT("TraceFocus", "Trace focus");
}

void SCommonUITreeGraphWindow::OnExpandAll()
{
	Collapsed.Reset();
	Rebuild();
}

void SCommonUITreeGraphWindow::OnCollapseAll()
{
	if (Graph.IsValid())
	{
		CommonUITreeGraph::CollapseAll(*Graph, Collapsed);
		Rebuild();
	}
}

void SCommonUITreeGraphWindow::OnFilterTextChanged(const FText& Text)
{
	// The filter dims rather than hides, so the visible set and layout are untouched.
	FilterText = Text.ToString();
	PushCanvasState();
}

bool SCommonUITreeGraphWindow::HasPlayers() const
{
	return !LastSnapshots.IsEmpty();
}

FText SCommonUITreeGraphWindow::GetPlayerLabel() const
{
	if (LastSnapshots.IsEmpty())
	{
		return LOCTEXT("NoPlayers", "No players");
	}
	return FText::Format(LOCTEXT("PlayerEntry", "Player {0}"), Prefs.ActivePlayer);
}

void SCommonUITreeGraphWindow::ResetPlayerState()
{
	SelectedKey.Reset();
	SelectedName.Reset();
	TracedKey.Reset();
	ChangeTracker->Reset();
	Routing = FCommonUIInputRoutingState();
	Focus = FCommonUIFocusState();
	bPendingFit = true;
}

void SCommonUITreeGraphWindow::SelectPlayer(int32 PlayerIndex)
{
	ResetPlayerState();

	Prefs.ActivePlayer = PlayerIndex;
	Prefs.Save();

	// Redrawn from the last read first, so a slow read never shows the old tree under the new label.
	ApplyActiveSnapshot(/*bReadExtras*/ false);
	ReadOnce();
}

bool SCommonUITreeGraphWindow::IsPlayerSelected(int32 PlayerIndex) const
{
	return Prefs.ActivePlayer == PlayerIndex;
}

void SCommonUITreeGraphWindow::OnOrientationSelected(ECommonUITreeGraphOrientation Orientation)
{
	Prefs.Orientation = Orientation;
	ApplyPrefsChange();
}

bool SCommonUITreeGraphWindow::IsOrientationSelected(ECommonUITreeGraphOrientation Orientation) const
{
	return Prefs.Orientation == Orientation;
}

void SCommonUITreeGraphWindow::OnFloatPrefChanged(float NewValue, float FCommonUITreeGraphPrefs::* Member)
{
	Prefs.*Member = NewValue;
	ApplyPrefsChange();
}

void SCommonUITreeGraphWindow::OnIntPrefChanged(int32 NewValue, int32 FCommonUITreeGraphPrefs::* Member)
{
	Prefs.*Member = NewValue;
	ApplyPrefsChange();
	if (Member == &FCommonUITreeGraphPrefs::PollMs)
	{
		bPollIntervalDirty = true;
	}
}

void SCommonUITreeGraphWindow::OnBoolPrefToggled(bool FCommonUITreeGraphPrefs::* Member)
{
	Prefs.*Member = !(Prefs.*Member);
	ApplyPrefsChange();
}

bool SCommonUITreeGraphWindow::IsBoolPrefSet(bool FCommonUITreeGraphPrefs::* Member) const
{
	return Prefs.*Member;
}

void SCommonUITreeGraphWindow::ApplyPrefsChange()
{
	Prefs.Clamp();
	Prefs.Save();
	Rebuild();
}

void SCommonUITreeGraphWindow::OnSplitterFinishedResizing()
{
	using namespace CommonUITreeGraphWindowPrivate;

	if (!Splitter.IsValid())
	{
		return;
	}

	const FVector2f SplitterSize = Splitter->GetTickSpaceGeometry().GetLocalSize();
	const float ResizableWidth = SplitterSize.X - SplitterHandleSize;
	const float GraphValue = Splitter->SlotAt(0).GetSizeValue();
	const float DetailsValue = Splitter->SlotAt(1).GetSizeValue();
	const float ValueTotal = GraphValue + DetailsValue;
	if (ResizableWidth <= 0.0f || ValueTotal <= 0.0f)
	{
		return;
	}

	Prefs.DetailsWidth = ResizableWidth * DetailsValue / ValueTotal;
	Prefs.Clamp();
	Prefs.Save();
}

void SCommonUITreeGraphWindow::OnNodeClicked(int32 Slot)
{
	if (Graph.IsValid() && Visible.IsValid() && Visible->List.IsValidIndex(Slot))
	{
		const int32 NodeIndex = Visible->List[Slot].Source;
		if (Graph->Nodes.IsValidIndex(NodeIndex))
		{
			SetSelection(NodeIndex);
		}
	}
}

void SCommonUITreeGraphWindow::OnChevronClicked(int32 Slot)
{
	if (!Graph.IsValid() || !Visible.IsValid() || !Visible->List.IsValidIndex(Slot))
	{
		return;
	}

	const int32 NodeIndex = Visible->List[Slot].Source;
	if (!Graph->Nodes.IsValidIndex(NodeIndex))
	{
		return;
	}

	const FString& NodeKey = Graph->Nodes[NodeIndex].Key;
	if (Collapsed.Remove(NodeKey) == 0)
	{
		Collapsed.Add(NodeKey);
	}
	Rebuild();
}

void SCommonUITreeGraphWindow::OnBackgroundClicked()
{
	SetSelection(INDEX_NONE);
}

void SCommonUITreeGraphWindow::OnZoom(const FVector2f& CursorLocal, float WheelDelta)
{
	View.ZoomAt(CursorLocal, WheelDelta);
	PushCanvasState();
}

void SCommonUITreeGraphWindow::OnPanned(const FVector2f& DeltaLocal)
{
	View.Offset += DeltaLocal;
	PushCanvasState();
}

void SCommonUITreeGraphWindow::SetSelection(int32 NodeIndex)
{
	SelectNode(NodeIndex);
	RefreshDetails();
	PushCanvasState();
}

void SCommonUITreeGraphWindow::SelectNode(int32 NodeIndex)
{
	if (Graph.IsValid() && Graph->Nodes.IsValidIndex(NodeIndex))
	{
		SelectedKey = Graph->Nodes[NodeIndex].Key;
		SelectedName = Graph->Nodes[NodeIndex].WidgetName;
	}
	else
	{
		SelectedKey.Reset();
		SelectedName.Reset();
	}
}

void SCommonUITreeGraphWindow::FollowFocus()
{
	if (!bTracing || !Graph.IsValid())
	{
		return;
	}

	const int32 OwnerIndex = FindFocusOwnerNode();
	if (OwnerIndex == INDEX_NONE)
	{
		return;
	}

	const FString& OwnerKey = Graph->Nodes[OwnerIndex].Key;
	if (OwnerKey == TracedKey)
	{
		return;
	}

	if (RevealNode(OwnerIndex))
	{
		TracedKey = OwnerKey;
		SelectNode(OwnerIndex);
		RefreshDetails();
		CenterOnVisibleNode(OwnerIndex);
	}
}

bool SCommonUITreeGraphWindow::RevealNode(int32 NodeIndex)
{
	if (!Graph.IsValid())
	{
		return false;
	}

	if (CommonUITreeGraph::RevealAncestors(*Graph, NodeIndex, Collapsed))
	{
		Rebuild();
	}
	return Visible.IsValid() && Visible->ByIndex.Contains(NodeIndex);
}

void SCommonUITreeGraphWindow::CenterOnVisibleNode(int32 NodeIndex)
{
	const int32* Slot = Visible.IsValid() ? Visible->ByIndex.Find(NodeIndex) : nullptr;
	if (!Slot || !Visible->List.IsValidIndex(*Slot))
	{
		return;
	}

	View.CenterOn(CommonUITreeGraph::MakeNodeRect(Visible->List[*Slot], Prefs), GetCanvasSize());
	PushCanvasState();
}

int32 SCommonUITreeGraphWindow::FindNodeByKey(const FString& NodeKey) const
{
	if (!Graph.IsValid())
	{
		return INDEX_NONE;
	}
	return Graph->Nodes.IndexOfByPredicate([&NodeKey](const FCommonUITreeGraphNode& Node)
	{
		return Node.Key == NodeKey;
	});
}

int32 SCommonUITreeGraphWindow::FindLeafmostNode() const
{
	if (!Graph.IsValid())
	{
		return INDEX_NONE;
	}
	// ClassifyNodes already preferred the active root, so the first match is the router's node.
	return Graph->Nodes.IndexOfByPredicate([](const FCommonUITreeGraphNode& Node)
	{
		return Node.State == ECommonUITreeGraphNodeState::Leafmost;
	});
}

int32 SCommonUITreeGraphWindow::FindFocusOwnerNode() const
{
	if (!Graph.IsValid())
	{
		return INDEX_NONE;
	}
	return Graph->Nodes.IndexOfByPredicate([](const FCommonUITreeGraphNode& Node)
	{
		return Node.bOwnsFocus;
	});
}

FString SCommonUITreeGraphWindow::GetFocusedWidgetName() const
{
	return Focus.FocusedWidgetDebugName.IsEmpty() ? Focus.FocusedSlateWidgetType : Focus.FocusedWidgetDebugName;
}

FVector2f SCommonUITreeGraphWindow::GetCanvasSize() const
{
	if (!Canvas.IsValid())
	{
		return FVector2f::ZeroVector;
	}
	const FVector2f LocalSize = Canvas->GetTickSpaceGeometry().GetLocalSize();
	return LocalSize;
}

double SCommonUITreeGraphWindow::NowSeconds()
{
	return FSlateApplication::Get().GetCurrentTime();
}

void SCommonUITreeGraphWindow::Notify(const FText& Message)
{
	FNotificationInfo Info(Message);
	Info.ExpireDuration = CommonUITreeGraphWindowPrivate::NoticeSeconds;
	Info.bUseLargeFont = false;
	FSlateNotificationManager::Get().AddNotification(Info);
}

TArray<FString> SCommonUITreeGraphWindow::GetDumpLines() const
{
	FCommonUITreeGraphDumpInput Input;
	Input.Graph = Graph.Get();
	Input.Visible = Visible.Get();
	Input.Prefs = &Prefs;
	Input.View = &View;
	Input.Collapsed = &Collapsed;
	Input.PlayerIndex = Prefs.ActivePlayer;
	Input.InputMode = ActiveInputMode;
	Input.LeafmostName = LeafmostName;
	Input.FocusedWidgetName = GetFocusedWidgetName();
	Input.FocusOwnerName = Focus.FocusedOwningActivatableName;
	Input.bPolling = bPolling;
	Input.bTracing = bTracing;
	Input.Error = LastError;
	Input.SelectedName = SelectedName;
	Input.FilterText = FilterText;
	return CommonUITreeGraph::FormatGraphDump(Input);
}

#undef LOCTEXT_NAMESPACE
