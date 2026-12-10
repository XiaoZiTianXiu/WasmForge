// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimDetailsOptions.h"

#include "AnimDetails/AnimDetailsOptionsMenuContext.h"
#include "AnimDetails/AnimDetailsSettings.h"
#include "LevelEditor.h"
#include "ToolMenuEntry.h"
#include "ToolMenus.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"

#define LOCTEXT_NAMESPACE "SAnimDetailsOptions"

namespace UE::ControlRigEditor
{
	void SAnimDetailsOptions::Construct(const FArguments& InArgs)
	{
		OnOptionsChangedDelegate = InArgs._OnOptionsChanged;

		ChildSlot
		[
			SNew(SComboButton)
			.HasDownArrow(false)
			.ContentPadding(0.0f)
			.ForegroundColor(FSlateColor::UseForeground())
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("ViewOptions")))
			.MenuContent()
			[
				MakeOptionsMenu()
			]
			.ButtonContent()
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("DetailsView.ViewOptions"))
				.ColorAndOpacity(FSlateColor::UseForeground())
			]
		];
	}

	FOnAnimDetailsOptionChanged& SAnimDetailsOptions::OnChanged()
	{
		static FOnAnimDetailsOptionChanged OnChangedDelegate;
		return OnChangedDelegate;
	}

	TSharedRef<SWidget> SAnimDetailsOptions::MakeOptionsMenu()
	{
		constexpr const TCHAR* AnimDetailsOptionsMenuName = TEXT("AnimDetails.Options");

		if (!UToolMenus::Get()->IsMenuRegistered(AnimDetailsOptionsMenuName))
		{
			UToolMenu* Menu = UToolMenus::Get()->RegisterMenu(AnimDetailsOptionsMenuName);

			Menu->AddDynamicSection("PopulateAnimDetailsMenu", FNewToolMenuDelegate::CreateStatic(&SAnimDetailsOptions::PopulateMenu));
		}

		FLevelEditorModule& LevelEditorModule = FModuleManager::Get().LoadModuleChecked<FLevelEditorModule>("LevelEditor");
		const TSharedRef<FUICommandList> CommandList = LevelEditorModule.GetGlobalLevelEditorActions();

		UAnimDetailsOptionsMenuContext* ContextObject = NewObject<UAnimDetailsOptionsMenuContext>();
		ContextObject->WeakAnimDetailsOptions = SharedThis(this);

		const FToolMenuContext MenuContext(CommandList, TSharedPtr<FExtender>(), ContextObject);
		UToolMenu* ToolMenu = UToolMenus::Get()->GenerateMenu(AnimDetailsOptionsMenuName, MenuContext);

		return UToolMenus::Get()->GenerateWidget(AnimDetailsOptionsMenuName, MenuContext);
	}

	void SAnimDetailsOptions::PopulateMenu(UToolMenu* InMenu)
	{
		constexpr const TCHAR* AnimDetailsOptionsMenuName = TEXT("AnimDetails.Options");

		UAnimDetailsOptionsMenuContext* ContextObject = InMenu ? InMenu->FindContext<UAnimDetailsOptionsMenuContext>() : nullptr;
		SAnimDetailsOptions* This = ContextObject && ContextObject->WeakAnimDetailsOptions.IsValid() ?
			ContextObject->WeakAnimDetailsOptions.Pin().Get() :
			nullptr;

		if (!InMenu ||
			!This)
		{
			return;
		}

		FToolMenuSection& OptionsSection = InMenu->AddSection(TEXT("Options"), LOCTEXT("OptionsHeading", "Options"));

		OptionsSection.AddMenuEntry(
			TEXT("ExpandTransformProperties"),
			LOCTEXT("ExpandTransformPropertiesLabel", "Expand Transform Properties"),
			LOCTEXT("ExpandTransformPropertiesTooltip", "When checked, expands Location, Rotation, and Scale properties in anim details"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(This, &SAnimDetailsOptions::ToggleExpandTransformProperties),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(This, &SAnimDetailsOptions::IsExpandTransformPropertiesChecked)
			),
			EUserInterfaceActionType::ToggleButton);

		{
			constexpr bool bNoIndent = false;
			constexpr bool bSearchable = false;
			constexpr bool bNoPadding = false;
			constexpr uint8 MinNumFractionalDigits = 0;
			constexpr uint8 MaxNumFractionalDigits = 8;

			const TSharedRef<SWidget> NumFractionalDigitsOptionWidget = SNew(SBox)
				.HAlign(HAlign_Right)
				[
					SNew(SBox)
					.WidthOverride(100.f)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::Get().GetBrush(TEXT("Menu.WidgetBorder")))
						.Padding(FMargin(1.f))
						[
							SNew(SSpinBox<uint8>)
							.Style(&FAppStyle::Get(), TEXT("Menu.SpinBox"))
							.Font(FAppStyle::GetFontStyle(TEXT("MenuItem.Font")))
							.MinValue(MinNumFractionalDigits)
							.MaxValue(MaxNumFractionalDigits)
							.Value(This, &SAnimDetailsOptions::GetNumFractionalDigits)
							.OnValueChanged(This, &SAnimDetailsOptions::OnNumFractionalDigitsChanged)
							.OnValueCommitted(This, &SAnimDetailsOptions::OnNumFractionalDigitsCommitted)
						]
					]
				];

			OptionsSection.AddEntry(
				FToolMenuEntry::InitWidget(
					TEXT("NumFractionalDigitsOptionWidget"),
					NumFractionalDigitsOptionWidget,
					LOCTEXT("NumFractionalDigitsLabel", "Num Fractional Digits"),
					bNoIndent,
					bSearchable,
					bNoPadding,
					LOCTEXT("NumFractionalDigitsTooltip", "Sets the displayed num fractional digits"))
			);
		}

		OptionsSection.AddMenuEntry(
			TEXT("LMBSelectsRange"),
			LOCTEXT("LMBSelectsRangeLabel", "LMB Selects Range"),
			LOCTEXT("LMBSelectsRangeTooltip", "When checked, selects a range when the left mouse button is down"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(This, &SAnimDetailsOptions::ToggleLMBSelectsRange),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(This, &SAnimDetailsOptions::IsLMBSelectsRangeChecked)
			),
			EUserInterfaceActionType::ToggleButton);

		OptionsSection.AddMenuEntry(
			TEXT("SyncTimelineDisplay"),
			LOCTEXT("SyncTimelineDisplayLabel", "Sync Timeline Display"),
			LOCTEXT("SyncTimelineDisplayTooltip", "When checked, the simple view timeline only shows keys of the properties selected in anim details"),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(This, &SAnimDetailsOptions::ToggleSyncTimelineDisplay),
				FCanExecuteAction(),
				FIsActionChecked::CreateSP(This, &SAnimDetailsOptions::IsSyncTimelineDisplayChecked)
			),
			EUserInterfaceActionType::ToggleButton);
	}

	bool SAnimDetailsOptions::IsExpandTransformPropertiesChecked() const
	{
		return GetDefault<UAnimDetailsSettings>()->bExpandTransformProperties;
	}

	void SAnimDetailsOptions::ToggleExpandTransformProperties()
	{
		UAnimDetailsSettings* const Settings = GetMutableDefault<UAnimDetailsSettings>();
		Settings->bExpandTransformProperties = !Settings->bExpandTransformProperties;
		Settings->SaveConfig();

		OnChanged().Broadcast(GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, bExpandTransformProperties));

		OnOptionsChangedDelegate.ExecuteIfBound();
	}

	uint8 SAnimDetailsOptions::GetNumFractionalDigits() const
	{
		return GetDefault<UAnimDetailsSettings>()->NumFractionalDigits;
	}

	void SAnimDetailsOptions::OnNumFractionalDigitsChanged(const uint8 InNumFractionalDigits)
	{
		// The config is only saved once the value is committed
		GetMutableDefault<UAnimDetailsSettings>()->NumFractionalDigits = InNumFractionalDigits;

		OnChanged().Broadcast(GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, NumFractionalDigits));

		OnOptionsChangedDelegate.ExecuteIfBound();
	}

	void SAnimDetailsOptions::OnNumFractionalDigitsCommitted(const uint8 InNumFractionalDigits, const ETextCommit::Type InTextCommit)
	{
		UAnimDetailsSettings* Settings = GetMutableDefault<UAnimDetailsSettings>();
		Settings->NumFractionalDigits = InNumFractionalDigits;

		Settings->SaveConfig();

		OnChanged().Broadcast(GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, NumFractionalDigits));

		OnOptionsChangedDelegate.ExecuteIfBound();
	}

	bool SAnimDetailsOptions::IsLMBSelectsRangeChecked() const
	{
		return GetDefault<UAnimDetailsSettings>()->bLMBSelectsRange;
	}

	void SAnimDetailsOptions::ToggleLMBSelectsRange()
	{
		UAnimDetailsSettings* Settings = GetMutableDefault<UAnimDetailsSettings>();
		Settings->bLMBSelectsRange = !Settings->bLMBSelectsRange;

		Settings->SaveConfig();

		OnChanged().Broadcast(GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, bLMBSelectsRange));

		OnOptionsChangedDelegate.ExecuteIfBound();
	}

	bool SAnimDetailsOptions::IsSyncTimelineDisplayChecked() const
	{
		return GetDefault<UAnimDetailsSettings>()->bSyncTimelineDisplay;
	}

	void SAnimDetailsOptions::ToggleSyncTimelineDisplay()
	{
		UAnimDetailsSettings* Settings = GetMutableDefault<UAnimDetailsSettings>();
		Settings->bSyncTimelineDisplay = !Settings->bSyncTimelineDisplay;

		Settings->SaveConfig();

		OnChanged().Broadcast(GET_MEMBER_NAME_CHECKED(UAnimDetailsSettings, bSyncTimelineDisplay));

		OnOptionsChangedDelegate.ExecuteIfBound();
	}
}

#undef LOCTEXT_NAMESPACE
