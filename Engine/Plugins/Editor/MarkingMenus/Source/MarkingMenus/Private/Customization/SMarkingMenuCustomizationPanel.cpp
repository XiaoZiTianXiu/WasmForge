// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/SMarkingMenuCustomizationPanel.h"

#include "Containers/Array.h"
#include "CustomMenus/MarkingMenuCustomMenus.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "DetailLayoutBuilder.h"
#include "Framework/Commands/UICommandInfo.h"
#include "GenericPlatform/GenericApplication.h"
#include "IMarkingMenuContextProvider.h"
#include "IMarkingMenusModule.h"
#include "Internationalization/Internationalization.h"
#include "Layout/Margin.h"
#include "Layout/Visibility.h"
#include "Logging/LogMacros.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenusLog.h"
#include "Math/Color.h"
#include "Misc/Optional.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateColor.h"
#include "Templates/Function.h"
#include "Textures/SlateIcon.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SInputKeySelector.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchableComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MarkingMenuCustomizationPanel"

namespace UE::MarkingMenus::Private::CustomizationPanel
{
	static constexpr float PreviewWidth = 480.0f;
	static constexpr float CellMinWidth = 150.0f;
	static constexpr float CellMinHeight = 28.0f;
	static constexpr float ActionLabelWidth = 120.0f;
	static constexpr float IconSize = 16.0f;
	static constexpr float DisabledIconAlpha = 0.4f;
	static constexpr float RowPadding = 2.0f;
	static constexpr float SectionPadding = 8.0f;
	static constexpr float ScriptBoxMinHeight = 48.0f;

	static FText GetTriggerDisplayName(const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.DisplayName.IsEmpty() ? FText::FromName(InTrigger.Name) : InTrigger.DisplayName;
	}

	/** Marking Menu entries open only menus that have a trigger, as at runtime. */
	static bool HasTriggerForMenu(const TArray<FMarkingMenuTrigger>& InTriggers, FName InMenuName)
	{
		return InTriggers.ContainsByPredicate([InMenuName](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.MenuName == InMenuName;
		});
	}

	/** The provider's description, or its name when it has none or is not registered. */
	static FText GetProviderText(FName InProviderName)
	{
		const TSharedPtr<const IMarkingMenuContextProvider> Provider = IMarkingMenusModule::Get().FindContextProvider(InProviderName);
		const FText Description = Provider.IsValid() ? Provider->GetDescription() : FText::GetEmpty();
		return Description.IsEmpty() ? FText::FromName(InProviderName) : Description;
	}

	static FText GetSlotText(EMarkingMenuSlot InSlot)
	{
		switch (InSlot)
		{
		case EMarkingMenuSlot::N:
			return LOCTEXT("SlotN", "N");
		case EMarkingMenuSlot::NE:
			return LOCTEXT("SlotNE", "NE");
		case EMarkingMenuSlot::E:
			return LOCTEXT("SlotE", "E");
		case EMarkingMenuSlot::SE:
			return LOCTEXT("SlotSE", "SE");
		case EMarkingMenuSlot::S:
			return LOCTEXT("SlotS", "S");
		case EMarkingMenuSlot::SW:
			return LOCTEXT("SlotSW", "SW");
		case EMarkingMenuSlot::W:
			return LOCTEXT("SlotW", "W");
		case EMarkingMenuSlot::NW:
			return LOCTEXT("SlotNW", "NW");
		case EMarkingMenuSlot::Overflow:
			break;
		}
		return LOCTEXT("SlotOverflow", "Overflow");
	}

	static const FMarkingMenuPreviewItem* FindOverflowItem(const FMarkingMenuPreview& InPreview, FName InEntryName)
	{
		return InPreview.Overflow.FindByPredicate([InEntryName](const FMarkingMenuPreviewItem& InItem)
		{
			return InItem.Item.EntryName == InEntryName;
		});
	}

	static const FMarkingMenuPreviewEntry* FindHiddenEntry(const FMarkingMenuPreview& InPreview, FName InEntryName)
	{
		return InPreview.HiddenEntries.FindByPredicate([InEntryName](const FMarkingMenuPreviewEntry& InEntry)
		{
			return InEntry.EntryName == InEntryName;
		});
	}

	static FText GetMouseButtonText(const FKey& InMouseButton)
	{
		return InMouseButton.IsValid() ? InMouseButton.GetDisplayName() : LOCTEXT("NoMouseButton", "None");
	}

	static FText GetEntryLabel(const FMarkingMenuItem& InItem)
	{
		return InItem.Label.IsEmpty() ? FText::FromName(InItem.EntryName) : InItem.Label;
	}

	/** Changes are stored by entry name, so an unnamed entry (a camera in the Cameras menu) can only be shown. */
	static FText GetUnnamedEntryNote()
	{
		return LOCTEXT("UnnamedEntryNote", "This entry can't be moved or hidden.");
	}

	static FText GetItemText(const FMarkingMenuPreviewItem& InItem)
	{
		FText Text = GetEntryLabel(InItem.Item);
		if (InItem.Source != EMarkingMenuPreviewSource::Registered)
		{
			Text = FText::Format(LOCTEXT("UserPlacedItem", "{0} *"), Text);
		}
		if (InItem.Item.bIsSubMenu)
		{
			Text = FText::Format(LOCTEXT("SubMenuItem", "{0} >"), Text);
		}
		return Text;
	}

	static FSlateColor GetButtonColor(bool bInIsSelected)
	{
		if (bInIsSelected)
		{
			return FAppStyle::GetSlateColor("SelectionColor");
		}
		return FSlateColor(FLinearColor::White);
	}

	static TSharedRef<SWidget> MakeItemContent(const FMarkingMenuPreviewItem& InItem)
	{
		const bool bIsEnabled = InItem.Item.IsEnabled();

		TSharedRef<SHorizontalBox> Content = SNew(SHorizontalBox);
		if (InItem.Item.Icon.IsSet())
		{
			Content->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(IconSize)
					.HeightOverride(IconSize)
					[
						SNew(SImage)
						.Image(InItem.Item.Icon.GetIcon())
						.ColorAndOpacity(FLinearColor(1.0f, 1.0f, 1.0f, bIsEnabled ? 1.0f : DisabledIconAlpha))
					]
				];
		}
		Content->AddSlot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(GetItemText(InItem))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(bIsEnabled ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground())
			];
		return Content;
	}

	static TSharedRef<SWidget> MakeMessage(const FText& InMessage)
	{
		return SNew(STextBlock)
			.Text(InMessage)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.AutoWrapText(true);
	}

	static TSharedRef<SWidget> MakeHeading(const FText& InText)
	{
		return SNew(STextBlock)
			.Text(InText)
			.Font(IDetailLayoutBuilder::GetDetailFontBold());
	}

	static TSharedRef<SWidget> MakeLabeledRow(const FText& InLabel, const TSharedRef<SWidget>& InContent)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(ActionLabelWidth)
				[
					SNew(STextBlock)
					.Text(InLabel)
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				InContent
			];
	}
}

void SMarkingMenuCustomizationPanel::Construct(const FArguments& InArgs)
{
	MouseButtonOptions.Add(MakeShared<FKey>(EKeys::Invalid));
	MouseButtonOptions.Add(MakeShared<FKey>(EKeys::LeftMouseButton));
	MouseButtonOptions.Add(MakeShared<FKey>(EKeys::RightMouseButton));
	MouseButtonOptions.Add(MakeShared<FKey>(EKeys::MiddleMouseButton));

	// Indexed by static_cast<int32>(EMarkingMenuSlot), so a slot finds its option directly.
	for (int32 SlotIndex = 0; SlotIndex <= static_cast<int32>(EMarkingMenuSlot::Overflow); ++SlotIndex)
	{
		SlotOptions.Add(MakeShared<EMarkingMenuSlot>(static_cast<EMarkingMenuSlot>(SlotIndex)));
	}
	for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
	{
		RadialSlotOptions.Add(SlotOptions[SlotIndex]);
	}

	// Undo, redo and scripts write the CDO behind the panel's back.
	UE::MarkingMenus::Private::OnUserSettingsChanged().AddSP(this, &SMarkingMenuCustomizationPanel::Rebuild);

	RefreshCommandOptions();
	Rebuild();
}

void SMarkingMenuCustomizationPanel::Rebuild()
{
	using namespace UE::MarkingMenus::Private;

	Triggers = IMarkingMenusModule::Get().GetTriggers();
	TriggerOptions.Reset();
	for (int32 TriggerIndex = 0; TriggerIndex < Triggers.Num(); ++TriggerIndex)
	{
		TriggerOptions.Add(MakeShared<int32>(TriggerIndex));
	}
	ProviderOptions.Reset();
	for (const FName ProviderName : IMarkingMenusModule::Get().GetContextProviderNames())
	{
		ProviderOptions.Add(MakeShared<FName>(ProviderName));
	}
	const FName TriggerName = SelectedTriggerName;
	SelectedTriggerIndex = Triggers.IndexOfByPredicate([TriggerName](const FMarkingMenuTrigger& InTrigger)
	{
		return InTrigger.Name == TriggerName;
	});
	if (SelectedTriggerIndex == INDEX_NONE)
	{
		SelectedTriggerName = NAME_None;
		if (!Triggers.IsEmpty())
		{
			SelectedTriggerIndex = 0;
			SelectedTriggerName = Triggers[0].Name;
		}
		MenuStack.Reset();
		Selection = FSelection();
		PendingSelectionEntryName = NAME_None;
	}

	TArray<FShownMenu> PreviousStack = MoveTemp(MenuStack);
	MenuStack.Reset();
	bHasPreviewContext = false;
	Preview = FMarkingMenuPreview();
	bIsShownMenuCustom = false;

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (Trigger != nullptr && ToolMenus != nullptr)
	{
		UToolMenu* RootMenu = GeneratePreviewMenu(*Trigger);
		bHasPreviewContext = RootMenu != nullptr;
		if (RootMenu != nullptr)
		{
			FShownMenu& Root = MenuStack.AddDefaulted_GetRef();
			Root.Menu.Reset(RootMenu);

			// Submenus are found again by entry name, and Marking Menu levels by their target. One whose entry is gone (an
			// edit or a mode change) or whose target no longer has a trigger ends the walk there.
			for (int32 Depth = 1; Depth < PreviousStack.Num(); ++Depth)
			{
				const UToolMenu* ParentMenu = MenuStack.Last().Menu.Get();
				const FName TargetMenuName = PreviousStack[Depth].TargetMenuName;
				UToolMenu* SubMenu = nullptr;
				if (TargetMenuName.IsNone())
				{
					SubMenu = ToolMenus->GenerateSubMenu(ParentMenu, PreviousStack[Depth].EntryName);
				}
				else if (ParentMenu != nullptr && CustomizationPanel::HasTriggerForMenu(Triggers, TargetMenuName))
				{
					SubMenu = ToolMenus->GenerateMenu(TargetMenuName, ParentMenu->Context);
				}
				if (SubMenu == nullptr)
				{
					break;
				}

				FShownMenu& Shown = MenuStack.Add_GetRef(MoveTemp(PreviousStack[Depth]));
				Shown.Menu.Reset(SubMenu);
			}
		}
	}

	const UToolMenu* ShownMenu = GetShownMenu();
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (ShownMenu != nullptr && Settings != nullptr)
	{
		const FName ShownMenuName = ShownMenu->GetMenuName();
		bIsShownMenuCustom = Settings->FindCustomMenu(ShownMenuName) != nullptr;
		Preview = BuildMarkingMenuPreview(*ShownMenu, Settings->FindMenuCustomization(ShownMenuName), bIsShownMenuCustom);
	}

	RegisteredEntryOptions.Reset();
	for (const FMarkingMenuPreviewEntry& Entry : Preview.RegisteredEntries)
	{
		RegisteredEntryOptions.Add(MakeShared<FMarkingMenuPreviewEntry>(Entry));
	}

	MenuOptionStrings.Reset();
	MenuOptionValues.Reset();
	for (const Editing::FMarkingMenuMenuOption& Option : Editing::GetMenuOptions(Triggers, GetShownMenuName()))
	{
		MenuOptionStrings.Add(MakeShared<FString>(Option.DisplayName.ToString()));
		MenuOptionValues.Add(Option.MenuName);
	}

	RefreshSuggestedCommandOptions();
	ResolveSelection();
	RefreshContent();
}

void SMarkingMenuCustomizationPanel::RefreshContent()
{
	ChildSlot
	[
		MakeContent()
	];
}

void SMarkingMenuCustomizationPanel::RefreshCommandOptions()
{
	using namespace UE::MarkingMenus::Private;

	CommandOptionStrings.Reset();
	CommandOptionValues.Reset();
	for (const Editing::FMarkingMenuCommandOption& Option : Editing::GetCommandOptions())
	{
		CommandOptionStrings.Add(MakeShared<FString>(Option.DisplayName.ToString()));
		CommandOptionValues.Add(Option.Value);
	}
}

void SMarkingMenuCustomizationPanel::RefreshSuggestedCommandOptions()
{
	using namespace UE::MarkingMenus::Private;

	SuggestedCommandOptionStrings.Reset();
	SuggestedCommandOptionValues.Reset();

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return;
	}

	const TArray<FName> SuggestedContexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(Trigger->MenuName);
	for (const Editing::FMarkingMenuCommandOption& Option : Editing::GetCommandOptions(SuggestedContexts))
	{
		SuggestedCommandOptionStrings.Add(MakeShared<FString>(Option.DisplayName.ToString()));
		SuggestedCommandOptionValues.Add(Option.Value);
	}
}

void SMarkingMenuCustomizationPanel::ResolveSelection()
{
	using namespace UE::MarkingMenus::Private;

	if (!PendingSelectionEntryName.IsNone())
	{
		const FName EntryName = PendingSelectionEntryName;
		PendingSelectionEntryName = NAME_None;

		for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
		{
			const TOptional<FMarkingMenuPreviewItem>& SlotItem = Preview.Slots[SlotIndex];
			if (SlotItem.IsSet() && SlotItem.GetValue().Item.EntryName == EntryName)
			{
				Selection = FSelection();
				Selection.Kind = ESelectionKind::Slot;
				Selection.Slot = static_cast<EMarkingMenuSlot>(SlotIndex);
				return;
			}
		}

		if (CustomizationPanel::FindOverflowItem(Preview, EntryName) != nullptr)
		{
			Selection = FSelection();
			Selection.Kind = ESelectionKind::Overflow;
			Selection.EntryName = EntryName;
			return;
		}

		if (CustomizationPanel::FindHiddenEntry(Preview, EntryName) != nullptr)
		{
			Selection = FSelection();
			Selection.Kind = ESelectionKind::Hidden;
			Selection.EntryName = EntryName;
			return;
		}
	}

	if (Selection.Kind == ESelectionKind::Overflow && CustomizationPanel::FindOverflowItem(Preview, Selection.EntryName) == nullptr)
	{
		Selection = FSelection();
	}
	else if (Selection.Kind == ESelectionKind::Hidden && CustomizationPanel::FindHiddenEntry(Preview, Selection.EntryName) == nullptr)
	{
		Selection = FSelection();
	}
}

void SMarkingMenuCustomizationPanel::EditSettings(const FText& InTransactionName, TFunctionRef<void(UMarkingMenuUserSettings&)> InEdit, bool bInRebuild)
{
	UE::MarkingMenus::Private::EditUserSettings(InTransactionName, InEdit);

	// An edit that changed nothing still rebuilds: it may have changed panel state, such as the selection.
	if (bInRebuild)
	{
		Rebuild();
	}
}

const FMarkingMenuTrigger* SMarkingMenuCustomizationPanel::GetSelectedTrigger() const
{
	return Triggers.IsValidIndex(SelectedTriggerIndex) ? &Triggers[SelectedTriggerIndex] : nullptr;
}

UToolMenu* SMarkingMenuCustomizationPanel::GetShownMenu() const
{
	if (MenuStack.IsEmpty())
	{
		return nullptr;
	}
	return MenuStack.Last().Menu.Get();
}

FName SMarkingMenuCustomizationPanel::GetShownMenuName() const
{
	if (const UToolMenu* ShownMenu = GetShownMenu())
	{
		return ShownMenu->GetMenuName();
	}

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return NAME_None;
	}
	return Trigger->MenuName;
}

FText SMarkingMenuCustomizationPanel::GetMenuLabel(int32 InDepth) const
{
	using namespace UE::MarkingMenus::Private;

	if (InDepth > 0 && MenuStack.IsValidIndex(InDepth))
	{
		return MenuStack[InDepth].Label;
	}

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return FText::GetEmpty();
	}
	return CustomizationPanel::GetTriggerDisplayName(*Trigger);
}

const UE::MarkingMenus::Private::FMarkingMenuPreviewItem* SMarkingMenuCustomizationPanel::FindSelectedItem() const
{
	using namespace UE::MarkingMenus::Private;

	if (Selection.Kind == ESelectionKind::Slot)
	{
		const int32 SlotIndex = static_cast<int32>(Selection.Slot);
		if (SlotIndex >= MarkingMenuRadialSlotCount)
		{
			return nullptr;
		}

		const TOptional<FMarkingMenuPreviewItem>& SlotItem = Preview.Slots[SlotIndex];
		return SlotItem.IsSet() ? &SlotItem.GetValue() : nullptr;
	}

	if (Selection.Kind == ESelectionKind::Overflow)
	{
		return CustomizationPanel::FindOverflowItem(Preview, Selection.EntryName);
	}

	return nullptr;
}

EMarkingMenuSlot SMarkingMenuCustomizationPanel::GetSelectedItemSlot() const
{
	return Selection.Kind == ESelectionKind::Slot ? Selection.Slot : EMarkingMenuSlot::Overflow;
}

const FMarkingMenuUserEntry* SMarkingMenuCustomizationPanel::FindSelectedUserEntry(const UMarkingMenuUserSettings& InSettings) const
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (Item == nullptr || Item->Source != EMarkingMenuPreviewSource::User)
	{
		return nullptr;
	}

	const FMarkingMenuCustomization* Customization = InSettings.FindMenuCustomization(GetShownMenuName());
	if (Customization == nullptr)
	{
		return nullptr;
	}

	const FName EntryName = Item->Item.EntryName;
	return Customization->UserEntries.FindByPredicate([EntryName](const FMarkingMenuUserEntry& InUserEntry)
	{
		return InUserEntry.Name == EntryName;
	});
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeContent()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return CustomizationPanel::MakeMessage(LOCTEXT("NoTriggers", "No marking menus are registered."));
	}

	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox);
	Content->AddSlot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			MakeHeader()
		];

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	const FMarkingMenuCustomMenu* CustomMenu = Settings != nullptr ? Settings->FindCustomMenu(GetShownMenuName()) : nullptr;
	if (CustomMenu != nullptr)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				MakeCustomMenuRow(*CustomMenu)
			];
	}

	if (MenuStack.Num() > 1)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				MakeSubMenuRow()
			];
	}
	else
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				MakeTriggerRow(*Trigger)
			];
	}

	if (!bHasPreviewContext)
	{
		const TSharedPtr<const IMarkingMenuContextProvider> Provider = IMarkingMenusModule::Get().FindContextProvider(Trigger->ProviderName);
		const FText Description = Provider.IsValid() ? Provider->GetDescription() : FText::GetEmpty();
		const FText NoPreviewMessage = Description.IsEmpty()
			? LOCTEXT("NoPreviewContext", "Nothing to preview right now.")
			: FText::Format(LOCTEXT("NoPreviewContextFormat", "Nothing to preview right now. This menu opens over: {0}."), Description);

		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::SectionPadding)
			[
				CustomizationPanel::MakeMessage(NoPreviewMessage)
			];
	}
	else if (GetShownMenu() == nullptr || (!bIsShownMenuCustom && Preview.RegisteredEntries.IsEmpty()))
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::SectionPadding)
			[
				CustomizationPanel::MakeMessage(LOCTEXT("EmptyPreview", "Nothing to show right now. Some menus only fill in certain modes; the Control Rig menu needs Animation mode."))
			];

		if (!Preview.HiddenEntries.IsEmpty())
		{
			Content->AddSlot()
				.AutoHeight()
				.HAlign(HAlign_Left)
				.Padding(0.0f, CustomizationPanel::SectionPadding)
				[
					SNew(SBox)
					.WidthOverride(CustomizationPanel::PreviewWidth)
					[
						MakePreview()
					]
				];
		}
	}
	else
	{
		Content->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.Padding(0.0f, CustomizationPanel::SectionPadding)
			[
				SNew(SBox)
				.WidthOverride(CustomizationPanel::PreviewWidth)
				[
					MakePreview()
				]
			];
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::SectionPadding)
			[
				MakeSelectionActions()
			];
	}

	return Content;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeHeader()
{
	using namespace UE::MarkingMenus::Private;

	TSharedPtr<int32> InitialTrigger;
	if (TriggerOptions.IsValidIndex(SelectedTriggerIndex))
	{
		InitialTrigger = TriggerOptions[SelectedTriggerIndex];
	}

	TSharedRef<SHorizontalBox> Header = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SComboBox<TSharedPtr<int32>>)
			.OptionsSource(&TriggerOptions)
			.InitiallySelectedItem(InitialTrigger)
			.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeTriggerOptionWidget)
			.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnTriggerSelected)
			.ToolTipText(LOCTEXT("MenuPickerToolTip", "The marking menu to show and change."))
			[
				MakeTriggerOptionWidget(InitialTrigger)
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("AddCustomMenu", "+"))
			.ToolTipText(LOCTEXT("AddCustomMenuToolTip", "Creates an empty marking menu of your own."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnAddCustomMenuClicked)
		];

	if (MenuStack.Num() > 1)
	{
		TArray<FText> Breadcrumb;
		for (int32 Depth = 0; Depth < MenuStack.Num(); ++Depth)
		{
			Breadcrumb.Add(GetMenuLabel(Depth));
		}

		Header->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("Back", "Back"))
				.ToolTipText(LOCTEXT("BackToolTip", "Returns to the menu this submenu opens from."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnBackClicked)
			];
		Header->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(FText::Join(LOCTEXT("BreadcrumbSeparator", " > "), Breadcrumb))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			];
	}

	Header->AddSlot()
		.FillWidth(1.0f)
		[
			SNullWidget::NullWidget
		];
	Header->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("ResetMenu", "Reset Menu"))
			.ToolTipText(LOCTEXT("ResetMenuToolTip", "Removes every change to the menu shown here."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnResetMenuClicked)
		];
	Header->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("RevertToDefaults", "Revert to Defaults"))
			.ToolTipText(LOCTEXT("RevertToDefaultsToolTip", "Removes every marking menu change, including your custom menus. Undo brings them back."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnRevertToDefaultsClicked)
		];
	Header->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.Text(LOCTEXT("Refresh", "Refresh"))
			.ToolTipText(LOCTEXT("RefreshToolTip", "Shows the menu again, for example after the editor mode changed or after Import."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnRefreshClicked)
		];

	return Header;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeCustomMenuRow(const FMarkingMenuCustomMenu& InCustomMenu)
{
	using namespace UE::MarkingMenus::Private;

	const FName MenuName = InCustomMenu.MenuName;

	TSharedPtr<FName> InitialProvider;
	for (const TSharedPtr<FName>& Option : ProviderOptions)
	{
		if (Option.IsValid() && *Option == InCustomMenu.ProviderName)
		{
			InitialProvider = Option;
			break;
		}
	}

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CustomMenuNameLabel", "Name"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			// Bound to the saved name rather than set once, so the box shows the old name again after a rejected one.
			SNew(SEditableTextBox)
			.Text_Lambda([MenuName]()
			{
				const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
				const FMarkingMenuCustomMenu* CustomMenu = Settings != nullptr ? Settings->FindCustomMenu(MenuName) : nullptr;
				return CustomMenu != nullptr ? CustomMenu->DisplayName : FText::GetEmpty();
			})
			.ToolTipText(LOCTEXT("CustomMenuNameToolTip", "The name of this menu in the menu picker and on entries that open it. Enter or leaving the box saves."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.RevertTextOnEscape(true)
			.OnTextCommitted(this, &SMarkingMenuCustomizationPanel::OnCustomMenuNameCommitted, MenuName)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CustomMenuProviderLabel", "Opens over"))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SComboBox<TSharedPtr<FName>>)
			.OptionsSource(&ProviderOptions)
			.InitiallySelectedItem(InitialProvider)
			.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeProviderOptionWidget)
			.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnCustomMenuProviderSelected, MenuName)
			.ToolTipText(LOCTEXT("CustomMenuProviderToolTip", "Where this menu's key opens it."))
			[
				SNew(STextBlock)
				.Text(CustomizationPanel::GetProviderText(InCustomMenu.ProviderName))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.Text(LOCTEXT("DeleteCustomMenu", "Delete"))
			.ToolTipText(LOCTEXT("DeleteCustomMenuToolTip", "Deletes this menu and every entry that opens it. Undo brings them back."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnDeleteCustomMenuClicked, MenuName)
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeTriggerRow(const FMarkingMenuTrigger& InTrigger)
{
	using namespace UE::MarkingMenus::Private;

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	const FMarkingMenuTriggerOverride* Override = Settings != nullptr ? Settings->FindTriggerOverride(InTrigger.Name) : nullptr;
	const Editing::FMarkingMenuTriggerInput Input = Editing::GetEffectiveTriggerInput(InTrigger, Override);
	const bool bIsTriggerEnabled = Override == nullptr || Override->bEnabled;

	FText SourceText;
	if (Input.bIsOverride)
	{
		SourceText = LOCTEXT("TriggerSourceCustom", "custom");
	}
	else if (InTrigger.Command.IsValid())
	{
		SourceText = FText::Format(LOCTEXT("TriggerSourceCommand", "default, from {0}"), InTrigger.Command->GetLabel());
	}
	else
	{
		SourceText = LOCTEXT("TriggerSourceDefault", "default");
	}

	TSharedPtr<FKey> InitialMouseButton;
	for (const TSharedPtr<FKey>& Option : MouseButtonOptions)
	{
		if (Option.IsValid() && *Option == Input.MouseButton)
		{
			InitialMouseButton = Option;
			break;
		}
	}

	TSharedRef<SHorizontalBox> InputRow = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SBox)
			.MinDesiredWidth(CustomizationPanel::ActionLabelWidth)
			[
				SNew(SInputKeySelector)
				.SelectedKey(Input.Chord)
				.AllowModifierKeys(true)
				.AllowGamepadKeys(false)
				.EscapeCancelsSelection(true)
				.NoKeySpecifiedText(LOCTEXT("NoTriggerKey", "No key"))
				.ToolTipText(LOCTEXT("TriggerKeyToolTip", "Click, then press the key, with any modifiers, that opens this menu. Escape cancels. This changes the marking menu only, not the command's shortcut."))
				.OnKeySelected(this, &SMarkingMenuCustomizationPanel::OnTriggerKeySelected)
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SComboBox<TSharedPtr<FKey>>)
			.OptionsSource(&MouseButtonOptions)
			.InitiallySelectedItem(InitialMouseButton)
			.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeMouseButtonOptionWidget)
			.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnMouseButtonSelected)
			.ToolTipText(LOCTEXT("TriggerMouseButtonToolTip", "The mouse button pressed while the key is held. None opens the menu on the key alone."))
			[
				SNew(STextBlock)
				.Text(CustomizationPanel::GetMouseButtonText(Input.MouseButton))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(FText::Format(LOCTEXT("TriggerInputWithSource", "{0} ({1})"), Editing::GetTriggerInputText(Input), SourceText))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];

	// Only a built-in trigger can be cleared; a custom trigger already has Reset to remove its key.
	if (Input.Chord.IsValidChord() && InTrigger.Command.IsValid())
	{
		InputRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("ClearTriggerKey", "Clear"))
				.ToolTipText(LOCTEXT("ClearTriggerKeyToolTip", "Removes the key, so this menu won't open until you pick another one."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnClearTriggerKeyClicked)
			];
	}

	if (Input.bIsOverride)
	{
		InputRow->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("ResetTriggerInput", "Reset"))
				.ToolTipText(InTrigger.Command.IsValid() ? LOCTEXT("ResetTriggerInputToolTip", "Uses the command's shortcut again.") : LOCTEXT("ResetCustomTriggerInputToolTip", "Removes the key."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnResetTriggerInputClicked)
			];
	}

	InputRow->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SCheckBox)
			.IsChecked(bIsTriggerEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged(this, &SMarkingMenuCustomizationPanel::OnTriggerEnabledChanged)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("TriggerEnabled", "Enabled"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
		];

	TSharedRef<SVerticalBox> TriggerSection = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			InputRow
		];

	const TSharedPtr<const IMarkingMenuContextProvider> Provider = IMarkingMenusModule::Get().FindContextProvider(InTrigger.ProviderName);
	const FText Description = Provider.IsValid() ? Provider->GetDescription() : FText::GetEmpty();
	if (!Description.IsEmpty())
	{
		TriggerSection->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				SNew(STextBlock)
				.Text(Description)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.AutoWrapText(true)
			];
	}

	return TriggerSection;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeSubMenuRow()
{
	using namespace UE::MarkingMenus::Private;

	const int32 Depth = MenuStack.Num() - 1;
	if (Depth < 1)
	{
		return SNullWidget::NullWidget;
	}

	return CustomizationPanel::MakeMessage(FText::Format(LOCTEXT("OpensFrom", "Opens from {0} {1}"), GetMenuLabel(Depth - 1), CustomizationPanel::GetSlotText(MenuStack[Depth].Slot)));
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakePreview()
{
	using namespace UE::MarkingMenus::Private;

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);

	// A built-in menu with no registered entry stays closed at runtime, so only its Hidden list is useful here. A custom
	// menu has no registered entries and opens with its user entries alone, so even an empty one shows its slots.
	const bool bShowsSlots = bIsShownMenuCustom || !Preview.RegisteredEntries.IsEmpty();
	if (bShowsSlots)
	{
		Column->AddSlot()
			.AutoHeight()
			[
				SNew(SUniformGridPanel)
				.SlotPadding(FMargin(2.0f))
				.MinDesiredSlotWidth(CustomizationPanel::CellMinWidth)
				.MinDesiredSlotHeight(CustomizationPanel::CellMinHeight)
				+ SUniformGridPanel::Slot(0, 0)
				[
					MakeSlotCell(EMarkingMenuSlot::NW)
				]
				+ SUniformGridPanel::Slot(1, 0)
				[
					MakeSlotCell(EMarkingMenuSlot::N)
				]
				+ SUniformGridPanel::Slot(2, 0)
				[
					MakeSlotCell(EMarkingMenuSlot::NE)
				]
				+ SUniformGridPanel::Slot(0, 1)
				[
					MakeSlotCell(EMarkingMenuSlot::W)
				]
				+ SUniformGridPanel::Slot(1, 1)
				[
					MakeCenterCell()
				]
				+ SUniformGridPanel::Slot(2, 1)
				[
					MakeSlotCell(EMarkingMenuSlot::E)
				]
				+ SUniformGridPanel::Slot(0, 2)
				[
					MakeSlotCell(EMarkingMenuSlot::SW)
				]
				+ SUniformGridPanel::Slot(1, 2)
				[
					MakeSlotCell(EMarkingMenuSlot::S)
				]
				+ SUniformGridPanel::Slot(2, 2)
				[
					MakeSlotCell(EMarkingMenuSlot::SE)
				]
			];
	}

	// Shown even when empty: with every direction taken, the Add to Overflow row is the only place a new entry can go.
	if (bShowsSlots)
	{
		Column->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::SectionPadding, 0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeHeading(LOCTEXT("OverflowHeading", "Overflow"))
			];

		for (const FMarkingMenuPreviewItem& Item : Preview.Overflow)
		{
			// Overflow rows are selected by entry name, so an unnamed row is shown but can't be selected.
			if (Item.Item.EntryName.IsNone())
			{
				Column->AddSlot()
					.AutoHeight()
					.Padding(0.0f, 1.0f)
					[
						SNew(SBox)
						.Padding(CustomizationPanel::RowPadding)
						.ToolTipText(CustomizationPanel::GetUnnamedEntryNote())
						[
							CustomizationPanel::MakeItemContent(Item)
						]
					];
				continue;
			}

			const bool bIsSelected = Selection.Kind == ESelectionKind::Overflow && Selection.EntryName == Item.Item.EntryName;
			Column->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 1.0f)
				[
					SNew(SButton)
					.ButtonColorAndOpacity(CustomizationPanel::GetButtonColor(bIsSelected))
					.ToolTipText(FText::FromName(Item.Item.EntryName))
					.OnClicked(this, &SMarkingMenuCustomizationPanel::OnOverflowItemClicked, Item.Item.EntryName)
					[
						CustomizationPanel::MakeItemContent(Item)
					]
				];
		}

		const bool bIsAddRowSelected = Selection.Kind == ESelectionKind::Slot && Selection.Slot == EMarkingMenuSlot::Overflow;
		Column->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 1.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(CustomizationPanel::GetButtonColor(bIsAddRowSelected))
				.ToolTipText(LOCTEXT("AddToOverflowToolTip", "Adds an entry to the Overflow list, which the menu shows below its directions."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnSlotClicked, EMarkingMenuSlot::Overflow)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("AddToOverflow", "+ Add to Overflow"))
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			];
	}

	if (!Preview.HiddenEntries.IsEmpty())
	{
		Column->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::SectionPadding, 0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeHeading(LOCTEXT("HiddenHeading", "Hidden"))
			];

		for (const FMarkingMenuPreviewEntry& Entry : Preview.HiddenEntries)
		{
			const bool bIsSelected = Selection.Kind == ESelectionKind::Hidden && Selection.EntryName == Entry.EntryName;
			Column->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 1.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SNew(SButton)
						.ButtonColorAndOpacity(CustomizationPanel::GetButtonColor(bIsSelected))
						.ToolTipText(FText::FromName(Entry.EntryName))
						.OnClicked(this, &SMarkingMenuCustomizationPanel::OnHiddenEntryClicked, Entry.EntryName)
						[
							SNew(STextBlock)
							.Text(Entry.Label.IsEmpty() ? FText::FromName(Entry.EntryName) : Entry.Label)
							.Font(IDetailLayoutBuilder::GetDetailFont())
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("Restore", "Restore"))
						.ToolTipText(LOCTEXT("RestoreToolTip", "Shows this entry again where its menu puts it."))
						.OnClicked(this, &SMarkingMenuCustomizationPanel::OnRestoreClicked, Entry.EntryName)
					]
				];
		}
	}

	return Column;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeSlotCell(EMarkingMenuSlot InSlot)
{
	using namespace UE::MarkingMenus::Private;

	const int32 SlotIndex = static_cast<int32>(InSlot);
	if (SlotIndex >= MarkingMenuRadialSlotCount)
	{
		return SNullWidget::NullWidget;
	}

	const bool bIsSelected = Selection.Kind == ESelectionKind::Slot && Selection.Slot == InSlot;
	const TOptional<FMarkingMenuPreviewItem>& SlotItem = Preview.Slots[SlotIndex];

	TSharedRef<SWidget> CellContent = SNullWidget::NullWidget;
	FText ToolTip;
	if (SlotItem.IsSet())
	{
		CellContent = CustomizationPanel::MakeItemContent(SlotItem.GetValue());
		ToolTip = FText::FromName(SlotItem.GetValue().Item.EntryName);
	}
	else
	{
		CellContent = SNew(STextBlock)
			.Text(FText::Format(LOCTEXT("EmptySlot", "{0}: empty"), CustomizationPanel::GetSlotText(InSlot)))
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.ColorAndOpacity(FSlateColor::UseSubduedForeground());
	}

	return SNew(SButton)
		.ButtonColorAndOpacity(CustomizationPanel::GetButtonColor(bIsSelected))
		.ToolTipText(ToolTip)
		.VAlign(VAlign_Center)
		.OnClicked(this, &SMarkingMenuCustomizationPanel::OnSlotClicked, InSlot)
		[
			CellContent
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeCenterCell()
{
	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(GetMenuLabel(MenuStack.Num() - 1))
			.Font(IDetailLayoutBuilder::GetDetailFontBold())
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeSelectionActions()
{
	using namespace UE::MarkingMenus::Private;

	if (Selection.Kind == ESelectionKind::None)
	{
		return CustomizationPanel::MakeMessage(LOCTEXT("SelectionHint", "Select a slot or an item to change it."));
	}

	if (Selection.Kind == ESelectionKind::Hidden)
	{
		return MakeHiddenEntryActions();
	}

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (Item == nullptr)
	{
		if (Selection.Kind == ESelectionKind::Slot)
		{
			return MakeEmptySlotActions();
		}
		return SNullWidget::NullWidget;
	}

	if (Item->Source == EMarkingMenuPreviewSource::User)
	{
		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		const FMarkingMenuUserEntry* UserEntry = Settings != nullptr ? FindSelectedUserEntry(*Settings) : nullptr;
		if (UserEntry == nullptr)
		{
			return SNullWidget::NullWidget;
		}
		return MakeUserItemActions(*Item, *UserEntry);
	}

	return MakeRegisteredItemActions(*Item);
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeEmptySlotActions()
{
	using namespace UE::MarkingMenus::Private;

	const TSharedRef<SWidget> PlaceEntryCombo = SNew(SComboBox<TSharedPtr<FMarkingMenuPreviewEntry>>)
		.OptionsSource(&RegisteredEntryOptions)
		.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeRegisteredEntryOptionWidget)
		.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnPlaceEntrySelected)
		.IsEnabled(!RegisteredEntryOptions.IsEmpty())
		.ToolTipText(LOCTEXT("PlaceEntryToolTip", "Moves one of this menu's entries into this slot."))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("PlaceEntryPrompt", "Choose an entry..."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];

	// bAlwaysSelectItem makes Enter commit an item reached with the arrow keys; the handler ignores the navigation itself.
	const TSharedRef<SWidget> AddCommandCombo = SNew(SSearchableComboBox)
		.OptionsSource(&CommandOptionStrings)
		.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeCommandOptionWidget)
		.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnAddCommandSelected)
		.bAlwaysSelectItem(true)
		.ToolTipText(LOCTEXT("AddCommandToolTip", "Adds an entry that runs a registered editor command."))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("AddCommandPrompt", "Choose a command..."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];

	const TSharedRef<SWidget> SuggestedCommandCombo = SNew(SSearchableComboBox)
		.OptionsSource(&SuggestedCommandOptionStrings)
		.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeCommandOptionWidget)
		.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnAddSuggestedCommandSelected)
		.bAlwaysSelectItem(true)
		.ToolTipText(LOCTEXT("SuggestedCommandToolTip", "Adds an entry for a command that fits this menu."))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("SuggestedCommandPrompt", "Choose a suggested command..."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];

	const TSharedRef<SWidget> AddMarkingMenuCombo = SNew(SSearchableComboBox)
		.OptionsSource(&MenuOptionStrings)
		.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeCommandOptionWidget)
		.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnAddMarkingMenuSelected)
		.bAlwaysSelectItem(true)
		.IsEnabled(!MenuOptionStrings.IsEmpty())
		.ToolTipText(LOCTEXT("AddMarkingMenuToolTip", "Adds an entry that opens another marking menu when the cursor moves past this slot."))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("AddMarkingMenuPrompt", "Choose a marking menu..."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];

	const bool bIsOverflowTarget = Selection.Slot == EMarkingMenuSlot::Overflow;
	const FText Heading = bIsOverflowTarget
		? LOCTEXT("AddToOverflowHeading", "Add to Overflow")
		: FText::Format(LOCTEXT("EmptySlotHeading", "Empty slot {0}"), CustomizationPanel::GetSlotText(Selection.Slot));

	TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeHeading(Heading)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("PlaceEntryLabel", "Place entry"), PlaceEntryCombo)
		];

	if (!SuggestedCommandOptionStrings.IsEmpty())
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeLabeledRow(LOCTEXT("SuggestedCommandLabel", "Suggested"), SuggestedCommandCombo)
			];
	}

	Content->AddSlot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("AddCommandLabel", "All commands"), AddCommandCombo)
		];

	// The runtime opens a Marking Menu entry only from a radial slot, so one in Overflow would never open.
	if (!bIsOverflowTarget)
	{
		Content->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeLabeledRow(LOCTEXT("AddMarkingMenuLabel", "Add marking menu"), AddMarkingMenuCombo)
			];
	}

	Content->AddSlot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("AddPython", "Add Python"))
				.ToolTipText(LOCTEXT("AddPythonToolTip", "Adds an entry that runs a Python script. Type the script after adding it."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnAddScriptEntryClicked, EMarkingMenuUserActionType::Python)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("AddConsoleCommand", "Add console command"))
				.ToolTipText(LOCTEXT("AddConsoleCommandToolTip", "Adds an entry that runs a console command. Type the command after adding it."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnAddScriptEntryClicked, EMarkingMenuUserActionType::ConsoleCommand)
			]
		];

	return Content;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeRegisteredItemActions(const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& InItem)
{
	using namespace UE::MarkingMenus::Private;

	const bool bIsMoved = InItem.Source == EMarkingMenuPreviewSource::Moved;
	const FText Label = CustomizationPanel::GetEntryLabel(InItem.Item);
	const FText Heading = bIsMoved ? FText::Format(LOCTEXT("MovedItemHeading", "{0} (moved)"), Label) : Label;

	if (InItem.Item.EntryName.IsNone())
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeHeading(Heading)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeMessage(CustomizationPanel::GetUnnamedEntryNote())
			];
	}

	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("Clear", "Clear"))
			.ToolTipText(LOCTEXT("ClearToolTip", "Hides this entry. It is listed under Hidden, where Restore shows it again."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnClearClicked)
		];

	if (bIsMoved)
	{
		Buttons->AddSlot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("ResetEntry", "Reset"))
				.ToolTipText(LOCTEXT("ResetEntryToolTip", "Returns this entry to the slot its menu gives it."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnResetEntryClicked)
			];
	}

	// The runtime opens submenus only from radial slots, not from Overflow.
	if (InItem.Item.bIsSubMenu && Selection.Kind == ESelectionKind::Slot)
	{
		Buttons->AddSlot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("OpenSubMenu", "Open"))
				.ToolTipText(LOCTEXT("OpenSubMenuToolTip", "Shows this submenu so its slots can be changed."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnOpenSubMenuClicked)
			];
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeHeading(Heading)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("MoveToLabel", "Move to"), MakeMoveToCombo())
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			Buttons
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeUserItemActions(const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& InItem, const FMarkingMenuUserEntry& InUserEntry)
{
	using namespace UE::MarkingMenus::Private;

	const bool bIsMenuEntry = InUserEntry.ActionType == EMarkingMenuUserActionType::Menu;

	TSharedRef<SVerticalBox> Actions = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeHeading(FText::Format(LOCTEXT("UserItemHeading", "{0} (added)"), CustomizationPanel::GetEntryLabel(InItem.Item)))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("UserLabelLabel", "Label"),
				SNew(SEditableTextBox)
				.Text(InUserEntry.Label)
				.HintText(bIsMenuEntry ? LOCTEXT("UserMenuLabelHint", "Empty uses the target menu's name") : LOCTEXT("UserLabelHint", "Empty uses the command's label, or the script"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.RevertTextOnEscape(true)
				.OnTextCommitted(this, &SMarkingMenuCustomizationPanel::OnUserEntryTextCommitted, EUserEntryTextField::Label))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("IconStyleSetLabel", "Icon style set"),
				SNew(SEditableTextBox)
				.Text(InUserEntry.IconStyleSet.IsNone() ? FText::GetEmpty() : FText::FromName(InUserEntry.IconStyleSet))
				.HintText(InUserEntry.ActionType == EMarkingMenuUserActionType::EditorCommand
					? LOCTEXT("IconStyleSetHint", "Style set name; empty uses the command's icon")
					: LOCTEXT("IconStyleSetNoCommandHint", "Style set name; empty shows no icon"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.RevertTextOnEscape(true)
				.OnTextCommitted(this, &SMarkingMenuCustomizationPanel::OnUserEntryTextCommitted, EUserEntryTextField::IconStyleSet))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("IconStyleNameLabel", "Icon name"),
				SNew(SEditableTextBox)
				.Text(InUserEntry.IconStyleName.IsNone() ? FText::GetEmpty() : FText::FromName(InUserEntry.IconStyleName))
				.HintText(LOCTEXT("IconStyleNameHint", "Style name within the set"))
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.RevertTextOnEscape(true)
				.OnTextCommitted(this, &SMarkingMenuCustomizationPanel::OnUserEntryTextCommitted, EUserEntryTextField::IconStyleName))
		];

	if (InUserEntry.ActionType == EMarkingMenuUserActionType::EditorCommand)
	{
		const int32 CommandIndex = CommandOptionValues.IndexOfByKey(InUserEntry.Command);
		TSharedPtr<FString> InitialCommand;
		if (CommandOptionStrings.IsValidIndex(CommandIndex))
		{
			InitialCommand = CommandOptionStrings[CommandIndex];
		}

		FText CommandText;
		if (InitialCommand.IsValid())
		{
			CommandText = FText::FromString(*InitialCommand);
		}
		else if (!InUserEntry.Command.IsNone())
		{
			CommandText = FText::FromName(InUserEntry.Command);
		}
		else
		{
			CommandText = LOCTEXT("NoUserCommand", "Choose a command...");
		}

		Actions->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeLabeledRow(LOCTEXT("UserCommandLabel", "Command"),
					SNew(SSearchableComboBox)
					.OptionsSource(&CommandOptionStrings)
					.InitiallySelectedItem(InitialCommand)
					.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeCommandOptionWidget)
					.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnUserEntryCommandSelected)
					.bAlwaysSelectItem(true)
					[
						SNew(STextBlock)
						.Text(CommandText)
						.Font(IDetailLayoutBuilder::GetDetailFont())
					])
			];
	}
	else if (bIsMenuEntry)
	{
		const int32 TargetIndex = MenuOptionValues.IndexOfByKey(InUserEntry.SubMenu);
		TSharedPtr<FString> InitialTarget;
		if (MenuOptionStrings.IsValidIndex(TargetIndex))
		{
			InitialTarget = MenuOptionStrings[TargetIndex];
		}

		FText TargetText;
		if (InitialTarget.IsValid())
		{
			TargetText = FText::FromString(*InitialTarget);
		}
		else if (!InUserEntry.SubMenu.IsNone())
		{
			TargetText = FText::FromName(InUserEntry.SubMenu);
		}
		else
		{
			TargetText = LOCTEXT("NoUserTarget", "Choose a marking menu...");
		}

		Actions->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeLabeledRow(LOCTEXT("UserTargetLabel", "Target"),
					SNew(SSearchableComboBox)
					.OptionsSource(&MenuOptionStrings)
					.InitiallySelectedItem(InitialTarget)
					.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeCommandOptionWidget)
					.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnUserEntryTargetSelected)
					.bAlwaysSelectItem(true)
					.ToolTipText(LOCTEXT("UserTargetToolTip", "The marking menu this entry opens."))
					[
						SNew(STextBlock)
						.Text(TargetText)
						.Font(IDetailLayoutBuilder::GetDetailFont())
					])
			];
	}
	else
	{
		const FText ScriptLabel = InUserEntry.ActionType == EMarkingMenuUserActionType::Python ? LOCTEXT("PythonScriptLabel", "Python script") : LOCTEXT("ConsoleCommandLabel", "Console command");
		Actions->AddSlot()
			.AutoHeight()
			.Padding(0.0f, CustomizationPanel::RowPadding)
			[
				CustomizationPanel::MakeLabeledRow(ScriptLabel,
					SNew(SBox)
					.MinDesiredHeight(CustomizationPanel::ScriptBoxMinHeight)
					[
						SNew(SMultiLineEditableTextBox)
						.Text(FText::FromString(InUserEntry.Script))
						.HintText(LOCTEXT("ScriptHint", "Enter saves; Shift+Enter adds a line"))
						.Font(IDetailLayoutBuilder::GetDetailFont())
						.AutoWrapText(true)
						.RevertTextOnEscape(true)
						.ModiferKeyForNewLine(EModifierKey::Shift)
						.OnTextCommitted(this, &SMarkingMenuCustomizationPanel::OnUserEntryTextCommitted, EUserEntryTextField::Script)
					])
			];
	}

	Actions->AddSlot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeLabeledRow(LOCTEXT("UserMoveToLabel", "Move to"), MakeMoveToCombo(bIsMenuEntry))
		];

	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(SButton)
			.Text(LOCTEXT("DeleteUserEntry", "Delete"))
			.ToolTipText(LOCTEXT("DeleteUserEntryToolTip", "Removes this added entry."))
			.OnClicked(this, &SMarkingMenuCustomizationPanel::OnDeleteUserEntryClicked)
		];

	// The runtime opens a Marking Menu entry only from a radial slot, and only when its target has a trigger.
	if (bIsMenuEntry && Selection.Kind == ESelectionKind::Slot && CustomizationPanel::HasTriggerForMenu(Triggers, InUserEntry.SubMenu))
	{
		Buttons->AddSlot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("OpenTargetMenu", "Open"))
				.ToolTipText(LOCTEXT("OpenTargetMenuToolTip", "Shows the menu this entry opens so its slots can be changed."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnOpenSubMenuClicked)
			];
	}

	Actions->AddSlot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			Buttons
		];

	return Actions;
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeHiddenEntryActions()
{
	using namespace UE::MarkingMenus::Private;

	const FName EntryName = Selection.EntryName;
	FText Label = FText::FromName(EntryName);
	const FMarkingMenuPreviewEntry* HiddenEntry = CustomizationPanel::FindHiddenEntry(Preview, EntryName);
	if (HiddenEntry != nullptr && !HiddenEntry->Label.IsEmpty())
	{
		Label = HiddenEntry->Label;
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			CustomizationPanel::MakeHeading(FText::Format(LOCTEXT("HiddenEntryHeading", "{0} (hidden)"), Label))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, CustomizationPanel::RowPadding)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("RestoreSelected", "Restore"))
				.ToolTipText(LOCTEXT("RestoreSelectedToolTip", "Shows this entry again where its menu puts it."))
				.OnClicked(this, &SMarkingMenuCustomizationPanel::OnRestoreClicked, EntryName)
			]
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeMoveToCombo(bool bInRadialSlotsOnly)
{
	using namespace UE::MarkingMenus::Private;

	const TArray<TSharedPtr<EMarkingMenuSlot>>& Options = bInRadialSlotsOnly ? RadialSlotOptions : SlotOptions;
	const EMarkingMenuSlot CurrentSlot = GetSelectedItemSlot();
	const int32 CurrentSlotIndex = static_cast<int32>(CurrentSlot);
	TSharedPtr<EMarkingMenuSlot> InitialSlot;
	if (Options.IsValidIndex(CurrentSlotIndex))
	{
		InitialSlot = Options[CurrentSlotIndex];
	}

	return SNew(SComboBox<TSharedPtr<EMarkingMenuSlot>>)
		.OptionsSource(&Options)
		.InitiallySelectedItem(InitialSlot)
		.OnGenerateWidget(this, &SMarkingMenuCustomizationPanel::MakeSlotOptionWidget)
		.OnSelectionChanged(this, &SMarkingMenuCustomizationPanel::OnMoveToSelected)
		.ToolTipText(LOCTEXT("MoveToToolTip", "Pins this item to a slot. Anything else pinned to that slot moves to Overflow."))
		[
			SNew(STextBlock)
			.Text(CustomizationPanel::GetSlotText(CurrentSlot))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeTriggerOptionWidget(TSharedPtr<int32> InOption) const
{
	using namespace UE::MarkingMenus::Private;

	FText Text;
	if (InOption.IsValid() && Triggers.IsValidIndex(*InOption))
	{
		const FMarkingMenuTrigger& Trigger = Triggers[*InOption];
		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		const FMarkingMenuTriggerOverride* Override = Settings != nullptr ? Settings->FindTriggerOverride(Trigger.Name) : nullptr;
		const FText InputText = Editing::GetTriggerInputText(Editing::GetEffectiveTriggerInput(Trigger, Override));
		Text = FText::Format(LOCTEXT("TriggerOption", "{0} ({1})"), CustomizationPanel::GetTriggerDisplayName(Trigger), InputText);
	}

	return SNew(STextBlock)
		.Text(Text)
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeProviderOptionWidget(TSharedPtr<FName> InOption) const
{
	using namespace UE::MarkingMenus::Private;

	return SNew(STextBlock)
		.Text(InOption.IsValid() ? CustomizationPanel::GetProviderText(*InOption) : FText::GetEmpty())
		.ToolTipText(InOption.IsValid() ? FText::FromName(*InOption) : FText::GetEmpty())
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeMouseButtonOptionWidget(TSharedPtr<FKey> InOption) const
{
	using namespace UE::MarkingMenus::Private;

	return SNew(STextBlock)
		.Text(InOption.IsValid() ? CustomizationPanel::GetMouseButtonText(*InOption) : FText::GetEmpty())
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeSlotOptionWidget(TSharedPtr<EMarkingMenuSlot> InOption) const
{
	using namespace UE::MarkingMenus::Private;

	return SNew(STextBlock)
		.Text(InOption.IsValid() ? CustomizationPanel::GetSlotText(*InOption) : FText::GetEmpty())
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeRegisteredEntryOptionWidget(TSharedPtr<UE::MarkingMenus::Private::FMarkingMenuPreviewEntry> InOption) const
{
	FText Text;
	if (InOption.IsValid())
	{
		Text = InOption->Label.IsEmpty() ? FText::FromName(InOption->EntryName) : InOption->Label;
	}

	return SNew(STextBlock)
		.Text(Text)
		.ToolTipText(InOption.IsValid() ? FText::FromName(InOption->EntryName) : FText::GetEmpty())
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

TSharedRef<SWidget> SMarkingMenuCustomizationPanel::MakeCommandOptionWidget(TSharedPtr<FString> InOption) const
{
	return SNew(STextBlock)
		.Text(InOption.IsValid() ? FText::FromString(*InOption) : FText::GetEmpty())
		.Font(IDetailLayoutBuilder::GetDetailFont());
}

void SMarkingMenuCustomizationPanel::OnTriggerSelected(TSharedPtr<int32> InOption, ESelectInfo::Type InSelectInfo)
{
	if (!InOption.IsValid() || !Triggers.IsValidIndex(*InOption) || Triggers[*InOption].Name == SelectedTriggerName)
	{
		return;
	}

	SelectedTriggerName = Triggers[*InOption].Name;
	MenuStack.Reset();
	Selection = FSelection();
	PendingSelectionEntryName = NAME_None;
	Rebuild();
}

FReply SMarkingMenuCustomizationPanel::OnAddCustomMenuClicked()
{
	using namespace UE::MarkingMenus::Private;

	const TArray<FName> ProviderNames = IMarkingMenusModule::Get().GetContextProviderNames();
	const FName ProviderName = Editing::GetDefaultCustomMenuProvider(ProviderNames);
	MenuStack.Reset();
	Selection = FSelection();
	PendingSelectionEntryName = NAME_None;

	// A custom menu's trigger is named for its id. EditSettings registers that trigger before its rebuild shows it.
	EditSettings(LOCTEXT("AddCustomMarkingMenuTransaction", "Add Custom Marking Menu"), [this, ProviderName](UMarkingMenuUserSettings& InSettings)
	{
		SelectedTriggerName = Editing::AddCustomMenu(InSettings, ProviderName);
	});
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnBackClicked()
{
	if (MenuStack.Num() > 1)
	{
		PendingSelectionEntryName = MenuStack.Last().EntryName;
		MenuStack.Pop();
		Selection = FSelection();
		Rebuild();
	}
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnResetMenuClicked()
{
	const FName MenuName = GetShownMenuName();
	if (MenuName.IsNone())
	{
		return FReply::Handled();
	}

	// Nothing to reset records no undo step.
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr || Settings->FindMenuCustomization(MenuName) == nullptr)
	{
		return FReply::Handled();
	}

	EditSettings(LOCTEXT("ResetMarkingMenuTransaction", "Reset Marking Menu"), [MenuName](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::ResetMenu(InSettings, MenuName);
	});
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnRevertToDefaultsClicked()
{
	// The custom menus the panel may be showing are about to be deleted, so Rebuild falls back to the first trigger.
	SelectedTriggerName = NAME_None;
	MenuStack.Reset();
	Selection = FSelection();
	PendingSelectionEntryName = NAME_None;

	EditSettings(LOCTEXT("RevertToDefaultsTransaction", "Revert Marking Menus to Defaults"), [](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::RevertToDefaults(InSettings);
	});
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnRefreshClicked()
{
	// Import writes the settings outside the panel, so custom menus are registered from the CDO here.
	if (const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>())
	{
		UE::MarkingMenus::Private::CustomMenus::SyncCustomMenus(*Settings, IMarkingMenusModule::Get(), FToolMenuOwner(UE::MarkingMenus::Private::CustomMenus::OwnerName.Resolve()));
	}
	RefreshCommandOptions();
	Rebuild();
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnCustomMenuNameCommitted(const FText& InText, ETextCommit::Type InCommitType, FName InMenuName)
{
	using namespace UE::MarkingMenus::Private;

	// Escape reverts the box (RevertTextOnEscape) and commits as OnCleared, which is a cancel.
	if (InCommitType == ETextCommit::OnCleared)
	{
		return;
	}

	// A name RenameCustomMenu would reject records no empty undo step. The box is bound to the saved name, so it
	// shows the old name again by itself.
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr || !Editing::CanRenameCustomMenu(*Settings, InMenuName, InText))
	{
		return;
	}

	// Focus is lost on the mouse-down that moves it, so rebuilding then would destroy the widget about to be clicked.
	const bool bRebuild = InCommitType == ETextCommit::OnEnter;
	EditSettings(LOCTEXT("RenameCustomMarkingMenuTransaction", "Rename Custom Marking Menu"), [InMenuName, InText](UMarkingMenuUserSettings& InSettings)
	{
		Editing::RenameCustomMenu(InSettings, InMenuName, InText);
	}, bRebuild);
}

void SMarkingMenuCustomizationPanel::OnCustomMenuProviderSelected(TSharedPtr<FName> InOption, ESelectInfo::Type InSelectInfo, FName InMenuName)
{
	using namespace UE::MarkingMenus::Private;

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	const FMarkingMenuCustomMenu* CustomMenu = Settings != nullptr ? Settings->FindCustomMenu(InMenuName) : nullptr;
	if (!InOption.IsValid() || CustomMenu == nullptr || CustomMenu->ProviderName == *InOption)
	{
		return;
	}

	const FName ProviderName = *InOption;
	EditSettings(LOCTEXT("ChangeCustomMarkingMenuProviderTransaction", "Change Where Custom Marking Menu Opens"), [InMenuName, ProviderName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::SetCustomMenuProvider(InSettings, InMenuName, ProviderName);
	});
}

FReply SMarkingMenuCustomizationPanel::OnDeleteCustomMenuClicked(FName InMenuName)
{
	// The rebuild no longer finds the menu's trigger, so it shows the first trigger, or for a nested menu the level
	// that opened it.
	EditSettings(LOCTEXT("DeleteCustomMarkingMenuTransaction", "Delete Custom Marking Menu"), [InMenuName](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::DeleteCustomMenu(InSettings, InMenuName);
	});
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnTriggerKeySelected(const FInputChord& InChord)
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return;
	}

	// The selector also reports mouse buttons, and an empty chord when right-clicked; neither is a trigger key. It
	// already shows what it reported, so the panel is rebuilt from the unchanged settings.
	if (!InChord.IsValidChord() || InChord.Key.IsMouseButton())
	{
		Rebuild();
		return;
	}

	EditSettings(LOCTEXT("SetMarkingMenuKeyTransaction", "Set Marking Menu Key"), [Trigger, InChord](UMarkingMenuUserSettings& InSettings)
	{
		const Editing::FMarkingMenuTriggerInput Current = Editing::GetEffectiveTriggerInput(*Trigger, InSettings.FindTriggerOverride(Trigger->Name));
		Editing::SetTriggerInput(InSettings, Trigger->Name, InChord, Current.MouseButton);
	});
}

FReply SMarkingMenuCustomizationPanel::OnClearTriggerKeyClicked()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return FReply::Handled();
	}

	// The mouse button stays, so picking a key afterwards keeps it.
	EditSettings(LOCTEXT("ClearMarkingMenuKeyTransaction", "Clear Marking Menu Key"), [Trigger](UMarkingMenuUserSettings& InSettings)
	{
		const Editing::FMarkingMenuTriggerInput Current = Editing::GetEffectiveTriggerInput(*Trigger, InSettings.FindTriggerOverride(Trigger->Name));
		Editing::SetTriggerInput(InSettings, Trigger->Name, FInputChord(), Current.MouseButton);
	});
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnMouseButtonSelected(TSharedPtr<FKey> InOption, ESelectInfo::Type InSelectInfo)
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (!InOption.IsValid() || Trigger == nullptr)
	{
		return;
	}

	const FKey MouseButton = *InOption;
	EditSettings(LOCTEXT("SetMarkingMenuMouseButtonTransaction", "Set Marking Menu Mouse Button"), [Trigger, MouseButton](UMarkingMenuUserSettings& InSettings)
	{
		const Editing::FMarkingMenuTriggerInput Current = Editing::GetEffectiveTriggerInput(*Trigger, InSettings.FindTriggerOverride(Trigger->Name));
		Editing::SetTriggerInput(InSettings, Trigger->Name, Current.Chord, MouseButton);
	});
}

FReply SMarkingMenuCustomizationPanel::OnResetTriggerInputClicked()
{
	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return FReply::Handled();
	}

	const FName TriggerName = Trigger->Name;
	EditSettings(LOCTEXT("ResetMarkingMenuInputTransaction", "Reset Marking Menu Input"), [TriggerName](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::ResetTriggerInput(InSettings, TriggerName);
	});
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnTriggerEnabledChanged(ECheckBoxState InState)
{
	const FMarkingMenuTrigger* Trigger = GetSelectedTrigger();
	if (Trigger == nullptr)
	{
		return;
	}

	const FName TriggerName = Trigger->Name;
	const bool bEnabled = InState == ECheckBoxState::Checked;
	EditSettings(LOCTEXT("EnableMarkingMenuTransaction", "Enable or Disable Marking Menu"), [TriggerName, bEnabled](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::SetTriggerEnabled(InSettings, TriggerName, bEnabled);
	});
}

FReply SMarkingMenuCustomizationPanel::OnSlotClicked(EMarkingMenuSlot InSlot)
{
	Selection = FSelection();
	Selection.Kind = ESelectionKind::Slot;
	Selection.Slot = InSlot;

	// A full rebuild, not just new content, so a text edit saved on focus loss shows in the preview.
	Rebuild();
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnOverflowItemClicked(FName InEntryName)
{
	Selection = FSelection();
	Selection.Kind = ESelectionKind::Overflow;
	Selection.EntryName = InEntryName;
	Rebuild();
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnHiddenEntryClicked(FName InEntryName)
{
	Selection = FSelection();
	Selection.Kind = ESelectionKind::Hidden;
	Selection.EntryName = InEntryName;
	Rebuild();
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnRestoreClicked(FName InEntryName)
{
	const FName MenuName = GetShownMenuName();
	PendingSelectionEntryName = InEntryName;
	EditSettings(LOCTEXT("RestoreMarkingMenuEntryTransaction", "Restore Marking Menu Entry"), [MenuName, InEntryName](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::ResetEntry(InSettings, MenuName, InEntryName);
	});
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnPlaceEntrySelected(TSharedPtr<UE::MarkingMenus::Private::FMarkingMenuPreviewEntry> InOption, ESelectInfo::Type InSelectInfo)
{
	if (!InOption.IsValid() || Selection.Kind != ESelectionKind::Slot)
	{
		return;
	}

	const FName EntryName = InOption->EntryName;
	const FName MenuName = GetShownMenuName();
	const EMarkingMenuSlot Slot = Selection.Slot;
	PendingSelectionEntryName = EntryName;
	EditSettings(LOCTEXT("PlaceMarkingMenuEntryTransaction", "Place Marking Menu Entry"), [MenuName, EntryName, Slot](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::PlaceEntry(InSettings, MenuName, EntryName, Slot);
	});
}

void SMarkingMenuCustomizationPanel::OnAddCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo)
{
	// SSearchableComboBox reports arrow-key navigation as a selection, which must not add an entry per key press.
	if (InSelectInfo == ESelectInfo::OnNavigation || Selection.Kind != ESelectionKind::Slot)
	{
		return;
	}

	const int32 OptionIndex = CommandOptionStrings.IndexOfByKey(InOption);
	if (!CommandOptionValues.IsValidIndex(OptionIndex))
	{
		return;
	}

	AddCommandEntryToSelectedSlot(CommandOptionValues[OptionIndex]);
}

void SMarkingMenuCustomizationPanel::OnAddSuggestedCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo)
{
	// SSearchableComboBox reports arrow-key navigation as a selection, which must not add an entry per key press.
	if (InSelectInfo == ESelectInfo::OnNavigation || Selection.Kind != ESelectionKind::Slot)
	{
		return;
	}

	const int32 OptionIndex = SuggestedCommandOptionStrings.IndexOfByKey(InOption);
	if (!SuggestedCommandOptionValues.IsValidIndex(OptionIndex))
	{
		return;
	}

	AddCommandEntryToSelectedSlot(SuggestedCommandOptionValues[OptionIndex]);
}

void SMarkingMenuCustomizationPanel::AddCommandEntryToSelectedSlot(FName InCommand)
{
	FMarkingMenuUserEntry NewEntry;
	NewEntry.ActionType = EMarkingMenuUserActionType::EditorCommand;
	NewEntry.Command = InCommand;
	NewEntry.Slot = Selection.Slot;
	const FName MenuName = GetShownMenuName();
	// The new entry's name comes from the edit, and the rebuild inside EditSettings consumes it.
	EditSettings(LOCTEXT("AddMarkingMenuCommandEntryTransaction", "Add Marking Menu Entry"), [this, MenuName, &NewEntry](UMarkingMenuUserSettings& InSettings)
	{
		PendingSelectionEntryName = UE::MarkingMenus::Private::Editing::AddUserEntry(InSettings, MenuName, MoveTemp(NewEntry));
	});
}

void SMarkingMenuCustomizationPanel::OnAddMarkingMenuSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo)
{
	// SSearchableComboBox reports arrow-key navigation as a selection, which must not add an entry per key press.
	if (InSelectInfo == ESelectInfo::OnNavigation || Selection.Kind != ESelectionKind::Slot)
	{
		return;
	}

	const int32 OptionIndex = MenuOptionStrings.IndexOfByKey(InOption);
	if (!MenuOptionValues.IsValidIndex(OptionIndex))
	{
		return;
	}

	FMarkingMenuUserEntry NewEntry;
	NewEntry.ActionType = EMarkingMenuUserActionType::Menu;
	NewEntry.SubMenu = MenuOptionValues[OptionIndex];
	NewEntry.Slot = Selection.Slot;
	const FName MenuName = GetShownMenuName();
	EditSettings(LOCTEXT("AddMarkingMenuMenuEntryTransaction", "Add Marking Menu Entry"), [this, MenuName, &NewEntry](UMarkingMenuUserSettings& InSettings)
	{
		PendingSelectionEntryName = UE::MarkingMenus::Private::Editing::AddUserEntry(InSettings, MenuName, MoveTemp(NewEntry));
	});
}

FReply SMarkingMenuCustomizationPanel::OnAddScriptEntryClicked(EMarkingMenuUserActionType InActionType)
{
	if (Selection.Kind != ESelectionKind::Slot)
	{
		return FReply::Handled();
	}

	FMarkingMenuUserEntry NewEntry;
	NewEntry.ActionType = InActionType;
	NewEntry.Slot = Selection.Slot;
	const FName MenuName = GetShownMenuName();
	EditSettings(LOCTEXT("AddMarkingMenuScriptEntryTransaction", "Add Marking Menu Entry"), [this, MenuName, &NewEntry](UMarkingMenuUserSettings& InSettings)
	{
		PendingSelectionEntryName = UE::MarkingMenus::Private::Editing::AddUserEntry(InSettings, MenuName, MoveTemp(NewEntry));
	});
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnMoveToSelected(TSharedPtr<EMarkingMenuSlot> InOption, ESelectInfo::Type InSelectInfo)
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (!InOption.IsValid() || Item == nullptr)
	{
		return;
	}

	const FName EntryName = Item->Item.EntryName;
	const bool bIsUserEntry = Item->Source == EMarkingMenuPreviewSource::User;
	const FName MenuName = GetShownMenuName();
	const EMarkingMenuSlot Slot = *InOption;
	PendingSelectionEntryName = EntryName;
	EditSettings(LOCTEXT("MoveMarkingMenuEntryTransaction", "Move Marking Menu Entry"), [MenuName, EntryName, Slot, bIsUserEntry](UMarkingMenuUserSettings& InSettings)
	{
		if (bIsUserEntry)
		{
			Editing::PlaceUserEntry(InSettings, MenuName, EntryName, Slot);
		}
		else
		{
			Editing::PlaceEntry(InSettings, MenuName, EntryName, Slot);
		}
	});
}

FReply SMarkingMenuCustomizationPanel::OnClearClicked()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (Item == nullptr)
	{
		return FReply::Handled();
	}

	// The selection stays on the slot, so the cleared slot can be filled again right away.
	const FName EntryName = Item->Item.EntryName;
	const FName MenuName = GetShownMenuName();
	EditSettings(LOCTEXT("ClearMarkingMenuSlotTransaction", "Clear Marking Menu Slot"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::HideEntry(InSettings, MenuName, EntryName);
	});
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnResetEntryClicked()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (Item == nullptr)
	{
		return FReply::Handled();
	}

	const FName EntryName = Item->Item.EntryName;
	const FName MenuName = GetShownMenuName();
	PendingSelectionEntryName = EntryName;
	EditSettings(LOCTEXT("ResetMarkingMenuEntryTransaction", "Reset Marking Menu Entry"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::ResetEntry(InSettings, MenuName, EntryName);
	});
	return FReply::Handled();
}

FReply SMarkingMenuCustomizationPanel::OnOpenSubMenuClicked()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	UToolMenu* ShownMenu = GetShownMenu();
	UToolMenus* ToolMenus = UToolMenus::Get();
	if (Item == nullptr || !Item->Item.bIsSubMenu || Selection.Kind != ESelectionKind::Slot || ShownMenu == nullptr || ToolMenus == nullptr)
	{
		return FReply::Handled();
	}

	// A Marking Menu entry opens its target by name with this menu's context, as at runtime.
	// Only a target with a trigger opens, as at runtime; a deleted custom menu stays registered with ToolMenus.
	const FName TargetMenuName = Item->Item.SubMenuName;
	UToolMenu* SubMenu = nullptr;
	if (TargetMenuName.IsNone())
	{
		SubMenu = ToolMenus->GenerateSubMenu(ShownMenu, Item->Item.EntryName);
	}
	else if (CustomizationPanel::HasTriggerForMenu(Triggers, TargetMenuName))
	{
		SubMenu = ToolMenus->GenerateMenu(TargetMenuName, ShownMenu->Context);
	}

	if (SubMenu == nullptr)
	{
		UE_LOGF(LogMarkingMenus, Verbose, "Submenu '%ls' of '%ls' could not be generated for the customization panel.", *Item->Item.EntryName.ToString(), *ShownMenu->GetMenuName().ToString());
		return FReply::Handled();
	}

	FShownMenu& Shown = MenuStack.AddDefaulted_GetRef();
	Shown.Menu.Reset(SubMenu);
	Shown.EntryName = Item->Item.EntryName;
	Shown.TargetMenuName = TargetMenuName;
	Shown.Label = CustomizationPanel::GetEntryLabel(Item->Item);
	Shown.Slot = GetSelectedItemSlot();
	Selection = FSelection();
	Rebuild();
	return FReply::Handled();
}

void SMarkingMenuCustomizationPanel::OnUserEntryTextCommitted(const FText& InText, ETextCommit::Type InCommitType, EUserEntryTextField InField)
{
	// Escape reverts the box (RevertTextOnEscape) and commits as OnCleared, which is a cancel.
	if (InCommitType == ETextCommit::OnCleared)
	{
		return;
	}

	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (Settings == nullptr)
	{
		return;
	}

	const FMarkingMenuUserEntry* CurrentEntry = FindSelectedUserEntry(*Settings);
	if (CurrentEntry == nullptr)
	{
		return;
	}

	const FString NewValue = InText.ToString();
	FMarkingMenuUserEntry Entry = *CurrentEntry;
	if (InField == EUserEntryTextField::Label)
	{
		Entry.Label = FText::FromString(NewValue);
	}
	else if (InField == EUserEntryTextField::IconStyleSet)
	{
		Entry.IconStyleSet = FName(*NewValue);
	}
	else if (InField == EUserEntryTextField::IconStyleName)
	{
		Entry.IconStyleName = FName(*NewValue);
	}
	else
	{
		Entry.Script = NewValue;
	}

	const bool bIsUnchanged = Entry.Label.ToString().Equals(CurrentEntry->Label.ToString(), ESearchCase::CaseSensitive)
		&& Entry.IconStyleSet == CurrentEntry->IconStyleSet
		&& Entry.IconStyleName == CurrentEntry->IconStyleName
		&& Entry.Script.Equals(CurrentEntry->Script, ESearchCase::CaseSensitive);
	if (bIsUnchanged)
	{
		return;
	}

	// Focus is lost on the mouse-down that moves it, for example onto a combo that is opening or a button about to be
	// clicked. Rebuilding then would destroy that widget and swallow the click, so only Enter rebuilds; the next
	// selection click or edit rebuilds and shows the saved value.
	const bool bRebuild = InCommitType == ETextCommit::OnEnter;
	if (bRebuild)
	{
		PendingSelectionEntryName = Entry.Name;
	}

	const FName MenuName = GetShownMenuName();
	EditSettings(LOCTEXT("EditMarkingMenuEntryTextTransaction", "Edit Marking Menu Entry"), [MenuName, &Entry](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::UpdateUserEntry(InSettings, MenuName, Entry);
	}, bRebuild);
}

void SMarkingMenuCustomizationPanel::OnUserEntryCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo)
{
	// SSearchableComboBox reports arrow-key navigation as a selection; only a committed choice changes the entry.
	if (InSelectInfo == ESelectInfo::OnNavigation)
	{
		return;
	}

	const int32 OptionIndex = CommandOptionStrings.IndexOfByKey(InOption);
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (!CommandOptionValues.IsValidIndex(OptionIndex) || Settings == nullptr)
	{
		return;
	}

	const FMarkingMenuUserEntry* CurrentEntry = FindSelectedUserEntry(*Settings);
	if (CurrentEntry == nullptr || CurrentEntry->Command == CommandOptionValues[OptionIndex])
	{
		return;
	}

	FMarkingMenuUserEntry Entry = *CurrentEntry;
	Entry.Command = CommandOptionValues[OptionIndex];
	const FName MenuName = GetShownMenuName();
	PendingSelectionEntryName = Entry.Name;
	EditSettings(LOCTEXT("EditMarkingMenuEntryCommandTransaction", "Edit Marking Menu Entry"), [MenuName, &Entry](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::UpdateUserEntry(InSettings, MenuName, Entry);
	});
}

void SMarkingMenuCustomizationPanel::OnUserEntryTargetSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo)
{
	// SSearchableComboBox reports arrow-key navigation as a selection; only a committed choice changes the entry.
	if (InSelectInfo == ESelectInfo::OnNavigation)
	{
		return;
	}

	const int32 OptionIndex = MenuOptionStrings.IndexOfByKey(InOption);
	const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
	if (!MenuOptionValues.IsValidIndex(OptionIndex) || Settings == nullptr)
	{
		return;
	}

	const FMarkingMenuUserEntry* CurrentEntry = FindSelectedUserEntry(*Settings);
	if (CurrentEntry == nullptr || CurrentEntry->SubMenu == MenuOptionValues[OptionIndex])
	{
		return;
	}

	FMarkingMenuUserEntry Entry = *CurrentEntry;
	Entry.SubMenu = MenuOptionValues[OptionIndex];
	const FName MenuName = GetShownMenuName();
	PendingSelectionEntryName = Entry.Name;
	EditSettings(LOCTEXT("EditMarkingMenuEntryTargetTransaction", "Edit Marking Menu Entry"), [MenuName, &Entry](UMarkingMenuUserSettings& InSettings)
	{
		UE::MarkingMenus::Private::Editing::UpdateUserEntry(InSettings, MenuName, Entry);
	});
}

FReply SMarkingMenuCustomizationPanel::OnDeleteUserEntryClicked()
{
	using namespace UE::MarkingMenus::Private;

	const FMarkingMenuPreviewItem* Item = FindSelectedItem();
	if (Item == nullptr || Item->Source != EMarkingMenuPreviewSource::User)
	{
		return FReply::Handled();
	}

	const FName EntryName = Item->Item.EntryName;
	const FName MenuName = GetShownMenuName();
	EditSettings(LOCTEXT("DeleteMarkingMenuEntryTransaction", "Delete Marking Menu Entry"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::RemoveUserEntry(InSettings, MenuName, EntryName);
	});
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
