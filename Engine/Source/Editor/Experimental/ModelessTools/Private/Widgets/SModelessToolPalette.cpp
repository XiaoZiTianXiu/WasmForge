// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SModelessToolPalette.h"

#include "ContextObjectStore.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "InteractiveToolsContext.h"
#include "ModelessToolPaletteContextObject.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "ViewportPanelStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/ModelessPaletteTree.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SModelessToolPalette"

namespace UE::ModelessTools::Private
{
	/** Render order indent step in pixels per nested section level. */
	constexpr float SectionIndentPx = 8.f;
}

SModelessToolPalette::SModelessToolPalette() = default;

SModelessToolPalette::~SModelessToolPalette()
{
	if (OnTreeChangedHandle.IsValid())
	{
		if (UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext())
		{
			PaletteCtx->OnTreeChanged.Remove(OnTreeChangedHandle);
		}
		OnTreeChangedHandle.Reset();
	}
}

void SModelessToolPalette::Construct(const FArguments& InArgs)
{
	ToolsContextWeak = InArgs._ToolsContext;

	if (UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext())
	{
		OnTreeChangedHandle = PaletteCtx->OnTreeChanged.AddSP(
			this, &SModelessToolPalette::RefreshFromContext);
	}

	RefreshFromContext();
}

bool SModelessToolPalette::HasAnyTabs() const
{
	if (UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext())
	{
		return PaletteCtx->GetTabs().Num() > 0;
	}
	return false;
}

UModelessToolPaletteContextObject* SModelessToolPalette::ResolvePaletteContext() const
{
	UInteractiveToolsContext* Context = ToolsContextWeak.Get();
	if (!Context || !Context->ContextObjectStore)
	{
		return nullptr;
	}
	return Context->ContextObjectStore->FindContext<UModelessToolPaletteContextObject>();
}

FReply SModelessToolPalette::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	/**
	 * Per the active-tab-only hotkey rule: route key events through the
	 * palette context object's ProcessCommandBindings, which BFS-walks only
	 * the active tab's subtree. The mode-manager InputKey path also calls
	 * the same hook last (lowest priority); routing here lets palette focus
	 * pick up chord input without depending on mode-manager dispatch.
	 */
	if (UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext())
	{
		const bool bHandled = PaletteCtx->ProcessCommandBindings(
			InKeyEvent.GetKey(),
			InKeyEvent.GetModifierKeys(),
			InKeyEvent.IsRepeat());
		if (bHandled)
		{
			return FReply::Handled();
		}
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SModelessToolPalette::RefreshFromContext()
{
	UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext();
	if (!PaletteCtx)
	{
		ActiveTabIndex = INDEX_NONE;
		RebuildLayout();
		return;
	}

	const TArray<UE::ModelessTools::FModelessPaletteNode>& Tabs = PaletteCtx->GetTabs();

	/**
	 * Preserve the active tab across rebuilds when possible. If the previously
	 * active index falls off the end of the new tab list, fall back to the
	 * first tab; if the list is empty, INDEX_NONE.
	 */
	if (Tabs.IsEmpty())
	{
		ActiveTabIndex = INDEX_NONE;
	}
	else if (ActiveTabIndex < 0 || ActiveTabIndex >= Tabs.Num())
	{
		ActiveTabIndex = 0;
	}

	PaletteCtx->SetActiveTabIndex(ActiveTabIndex);

	RebuildLayout();
}

FName SModelessToolPalette::MakeSectionKey(const UE::ModelessTools::FModelessPaletteNode& SectionNode)
{
	return FName(*SectionNode.DisplayName.ToString());
}

TSharedPtr<SWidget> SModelessToolPalette::BuildEntryRow(const UE::ModelessTools::FModelessPaletteEntry& Entry, int32 IndentLevel)
{
	if (!Entry.Command.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<ISlateStyle> StylePtr = FViewportPanelStyle::Get();
	const ISlateStyle* Style = StylePtr.Get();

	const FText EntryLabel = Entry.Command->GetLabel();

	/**
	 * Surface the configured input chord as a tooltip suffix on the row.
	 * Keeps the button label compact and avoids fighting the SCheckBox
	 * style for trailing text alignment.
	 */
	FText TooltipText;
	const FText ChordText = Entry.Command->GetInputText();
	const FText CommandTooltip = Entry.Command->GetDescription();
	if (!ChordText.IsEmpty())
	{
		if (!CommandTooltip.IsEmpty())
		{
			TooltipText = FText::Format(
				LOCTEXT("ToolTooltipWithChord", "{0} ({1})"),
				CommandTooltip, ChordText);
		}
		else
		{
			TooltipText = ChordText;
		}
	}
	else
	{
		TooltipText = CommandTooltip;
	}

	/**
	 * Capture the entry's bound delegates by value so the lambdas own
	 * their own copies. Tree rebuilds replace the FModelessPaletteEntry
	 * array on the context object; the SCheckBox we hand back outlives that
	 * but the renderer will rebuild it on the next OnTreeChanged anyway.
	 */
	const FExecuteAction CapturedExecute = Entry.ExecuteAction;
	const FCanExecuteAction CapturedCanExecute = Entry.CanExecuteAction;
	const TAttribute<ECheckBoxState> CapturedCheckState = Entry.CheckState;

	auto IsCheckedFunc = [CapturedCheckState]() -> ECheckBoxState
	{
		if (CapturedCheckState.IsSet() || CapturedCheckState.IsBound())
		{
			return CapturedCheckState.Get();
		}
		return ECheckBoxState::Unchecked;
	};

	auto IsEnabledFunc = [CapturedCanExecute]() -> bool
	{
		if (CapturedCanExecute.IsBound())
		{
			return CapturedCanExecute.Execute();
		}
		return true;
	};

	auto OnCheckStateChangedFunc = [CapturedExecute](const ECheckBoxState /*NewState*/)
	{
		if (CapturedExecute.IsBound())
		{
			CapturedExecute.Execute();
		}
	};

	const float LeftIndent = static_cast<float>(IndentLevel) * UE::ModelessTools::Private::SectionIndentPx;

	TSharedRef<SCheckBox> EntryButton = SNew(SCheckBox)
		.Padding(4.f)
		.HAlign(HAlign_Left)
		.Style(Style, "ViewportPanel.ToolButton")
		.ToolTipText(TooltipText)
		.IsChecked_Lambda(IsCheckedFunc)
		.IsEnabled_Lambda(IsEnabledFunc)
		.OnCheckStateChanged_Lambda(OnCheckStateChangedFunc)
		[
			SNew(STextBlock)
			.Text(EntryLabel)
			.OverflowPolicy(ETextOverflowPolicy::Clip)
		];

	return SNew(SBox)
		.Padding(4.f + LeftIndent, 2.f, 4.f, 2.f)
		[
			EntryButton
		];
}

TSharedRef<SWidget> SModelessToolPalette::BuildSectionRow(const UE::ModelessTools::FModelessPaletteNode& SectionNode, int32 IndentLevel)
{
	const TSharedPtr<ISlateStyle> StylePtr = FViewportPanelStyle::Get();
	const ISlateStyle* Style = StylePtr.Get();

	const FName SectionKey = MakeSectionKey(SectionNode);
	bool& bExpanded = ExpandedSubgroupsByName.FindOrAdd(SectionKey, false);
	const FText SectionLabel = SectionNode.DisplayName.IsEmpty()
		? FText::FromName(SectionKey)
		: SectionNode.DisplayName;

	/**
	 * Header is an SCheckBox styled ExpanderHeader -- no checked-state tint
	 * on the row regardless of expand state. A chevron icon rotates to
	 * indicate collapsed vs expanded. Lambdas capture by `this` and the
	 * stable section key.
	 */
	auto HeaderIsCheckedFunc = [this, SectionKey]() -> ECheckBoxState
	{
		const bool* Found = ExpandedSubgroupsByName.Find(SectionKey);
		const bool bIsExpanded = Found ? *Found : false;
		return bIsExpanded ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	};

	auto HeaderOnCheckStateChangedFunc = [this, SectionKey](const ECheckBoxState NewState)
	{
		bool& bIsExpandedRef = ExpandedSubgroupsByName.FindOrAdd(SectionKey, false);
		bIsExpandedRef = (NewState == ECheckBoxState::Checked);
		RebuildLayout();
	};

	auto HeaderChevronImageFunc = [this, SectionKey]() -> const FSlateBrush*
	{
		const bool* Found = ExpandedSubgroupsByName.Find(SectionKey);
		const bool bIsExpanded = Found ? *Found : false;
		return bIsExpanded
			? FAppStyle::Get().GetBrush("DetailsView.PulldownArrow.Down")
			: FAppStyle::Get().GetBrush("DetailsView.PulldownArrow.Up");
	};

	const float LeftIndent = static_cast<float>(IndentLevel) * UE::ModelessTools::Private::SectionIndentPx;

	TSharedRef<SCheckBox> Header = SNew(SCheckBox)
		.Padding(FMargin(2.f, 3.f))
		.HAlign(HAlign_Left)
		.Style(Style, "ViewportPanel.ExpanderHeader")
		.ToolTipText(SectionNode.Tooltip)
		.IsChecked_Lambda(HeaderIsCheckedFunc)
		.OnCheckStateChanged_Lambda(HeaderOnCheckStateChangedFunc)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.AutoWidth()
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SImage)
				.DesiredSizeOverride(FVector2D(10.f, 10.f))
				.ColorAndOpacity(FSlateColor::UseForeground())
				.Image_Lambda(HeaderChevronImageFunc)
			]
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.FillWidth(1.f)
			[
				SNew(STextBlock)
				.Text(SectionLabel)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		];

	TSharedRef<SVerticalBox> SectionBox = SNew(SVerticalBox);
	SectionBox->AddSlot()
		.AutoHeight()
		.Padding(4.f + LeftIndent, 4.f, 4.f, 2.f)
		[
			Header
		];

	if (bExpanded)
	{
		/**
		 * When expanded, the section's own Entries render directly under the
		 * header (one indent level deeper), then nested children recurse for
		 * arbitrary depth.
		 */
		AppendNodeRows(SectionBox, SectionNode, IndentLevel + 1);
	}

	return SectionBox;
}

void SModelessToolPalette::AppendNodeRows(
	const TSharedRef<SVerticalBox>& TargetList,
	const UE::ModelessTools::FModelessPaletteNode& Node,
	int32 IndentLevel)
{
	for (const UE::ModelessTools::FModelessPaletteEntry& Entry : Node.Entries)
	{
		TSharedPtr<SWidget> Row = BuildEntryRow(Entry, IndentLevel);
		if (Row.IsValid())
		{
			TargetList->AddSlot()
				.AutoHeight()
				[
					Row.ToSharedRef()
				];
		}
	}

	for (const UE::ModelessTools::FModelessPaletteNode& Child : Node.Children)
	{
		TargetList->AddSlot()
			.AutoHeight()
			[
				BuildSectionRow(Child, IndentLevel)
			];
	}
}

void SModelessToolPalette::RebuildLayout()
{
	UModelessToolPaletteContextObject* PaletteCtx = ResolvePaletteContext();
	const TArray<UE::ModelessTools::FModelessPaletteNode>* TabsPtr = PaletteCtx ? &PaletteCtx->GetTabs() : nullptr;

	if (!TabsPtr || TabsPtr->IsEmpty())
	{
		ChildSlot
		[
			SNullWidget::NullWidget
		];
		SetVisibility(EVisibility::Collapsed);
		return;
	}

	const TArray<UE::ModelessTools::FModelessPaletteNode>& Tabs = *TabsPtr;

	SetVisibility(EVisibility::Visible);

	const TSharedPtr<ISlateStyle> StylePtr = FViewportPanelStyle::Get();
	const ISlateStyle* Style = StylePtr.Get();
	const FSlateBrush* LighterBrush = Style ? Style->GetBrush("ViewportPanel.LighterBrush") : nullptr;
	const FSlateBrush* DarkerBrush  = Style ? Style->GetBrush("ViewportPanel.DarkerBrush")  : nullptr;

	/**
	 * Tab column on the left. One SCheckBox styled TabToggleButton per
	 * top-level node. IsChecked tracks ActiveTabIndex; on click, swap the
	 * active index, push it to the context object (so hotkey routing scopes
	 * to the right subtree), and rebuild.
	 */
	TSharedRef<SVerticalBox> TabColumn = SNew(SVerticalBox);
	for (int32 Idx = 0; Idx < Tabs.Num(); ++Idx)
	{
		const UE::ModelessTools::FModelessPaletteNode& Tab = Tabs[Idx];

		const int32 CapturedIdx = Idx;

		auto TabIsCheckedFunc = [this, CapturedIdx]() -> ECheckBoxState
		{
			return ActiveTabIndex == CapturedIdx ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		};

		auto TabOnCheckStateChangedFunc = [this, CapturedIdx](const ECheckBoxState /*NewState*/)
		{
			if (ActiveTabIndex != CapturedIdx)
			{
				ActiveTabIndex = CapturedIdx;
				if (UModelessToolPaletteContextObject* Ctx = ResolvePaletteContext())
				{
					Ctx->SetActiveTabIndex(ActiveTabIndex);
				}
				RebuildLayout();
			}
		};

		const FText TabLabel = Tab.DisplayName;

		TSharedRef<SCheckBox> TabToggle = SNew(SCheckBox)
			.Padding(4.f)
			.HAlign(HAlign_Left)
			.Style(Style, "ViewportPanel.TabToggleButton")
			.ToolTipText(Tab.Tooltip)
			.IsChecked_Lambda(TabIsCheckedFunc)
			.OnCheckStateChanged_Lambda(TabOnCheckStateChangedFunc)
			[
				SNew(STextBlock)
				.Text(TabLabel)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			];

		TabColumn->AddSlot()
			.AutoHeight()
			.Padding(0.f, 2.f)
			[
				TabToggle
			];
	}

	/**
	 * Right column: scrollable list of buttons + section headers for the
	 * active tab. Active tab's Entries render flat at IndentLevel=0, then
	 * its Children render as collapsible sections with IndentLevel growing.
	 */
	TSharedRef<SVerticalBox> ToolList = SNew(SVerticalBox);
	if (ActiveTabIndex >= 0 && ActiveTabIndex < Tabs.Num())
	{
		AppendNodeRows(ToolList, Tabs[ActiveTabIndex], /*IndentLevel=*/0);
	}

	TSharedRef<SScrollBox> ToolScrollBox =
		SNew(SScrollBox)
		.Orientation(Orient_Vertical)
		.ConsumeMouseWheel(EConsumeMouseWheel::Always)
		.ScrollBarThickness(FVector2D(3.0f, 3.0f))
		.ScrollBarPadding(0.5f)
		+ SScrollBox::Slot()
		[
			ToolList
		];

	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.f, 0.f, 4.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"))
			.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
			.HAlign(HAlign_Fill)
			[
				SNew(SBorder)
				.BorderImage(LighterBrush)
				.Padding(4.f)
				[
					TabColumn
				]
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("ProjectBrowser.ProjectTile.DropShadow"))
			.Padding(FMargin(0.f, 0.f, 0.f, 4.f))
			.HAlign(HAlign_Fill)
			[
				SNew(SBorder)
				.BorderImage(DarkerBrush)
				.Padding(4.f)
				[
					ToolScrollBox
				]
			]
		]
	];
}

#undef LOCTEXT_NAMESPACE
