// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingViewportMenu.h"

#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "Layout/Geometry.h"
#include "LevelEditor.h"
#include "Math/Color.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Textures/SlateIcon.h"
#include "TimePosing/TimePosingCommands.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingToggle.h"
#include "Tools/MotionTrailOptions.h"
#include "ISequencerModule.h"
#include "TimePosing/Sequencer/STimePosingSequencerOverlay.h"
#include "TimePosing/TimePosingTypes.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuMisc.h"
#include "ToolMenus.h"
#include "TrackInstancePropertyBindings.h"
#include "UObject/UnrealType.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Colors/SColorPicker.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "TimePosingViewportMenu"

namespace UE::AIE::TimePosing::ViewportMenu::Private
{
	const FName TimePosingToolbarOwnerName("SequencerTimePosingToolbar");

	/** Control Rig's Motion Paths entry, which we sit immediately to the right of. */
	const FName MotionPathsEntryName("ControlRigTrails");

	/** Upper bound for the seed-width spin boxes, in seconds. The anchors are dragged after seeding. */
	constexpr double MaxSeedWidthSeconds = 10.0;

	/**
	 * Holds the MapAction bindings for FTimePosingCommands. Appended to the level editor's global
	 * action list so the chords fire while the viewport has focus, and handed to the menu entries so
	 * they render whatever chord is currently bound.
	 *
	 * Reset in UnregisterTimePosingToolbarEntry - the level editor keeps only a weak reference to
	 * appended lists, so dropping this detaches the bindings without needing an un-append call.
	 */
	TSharedPtr<FUICommandList> TimePosingCommandList;

	/** ISequencerModule section underlay painter for the Time Posing band. */
	FDelegateHandle SectionUnderlayHandle;

	/**
	 * Push a settings edit through PostEditChangeProperty, and persist it unless the edit is still
	 * in flight. The details-panel path saves for us; menu edits bypass it, so without SaveConfig
	 * the value is lost on restart - but saving on every interactive tick would rewrite the ini
	 * once per spin-box drag frame, so callers pass Interactive until the value settles.
	 */
	void NotifyPropertyChanged(UTimePosingSettings* InSettings, FName InPropertyName, EPropertyChangeType::Type InChangeType)
	{
		FPropertyChangedEvent Event(InSettings->GetClass()->FindPropertyByName(InPropertyName), InChangeType);
		InSettings->PostEditChangeProperty(Event);

		if (InChangeType != EPropertyChangeType::Interactive)
		{
			InSettings->SaveConfig();
		}
	}

	// Spin box bound to a numeric settings property, following the motion trail menu widget pattern
	// (UE::Sequencer::MotionTrailMenu) but with explicit min/max so seconds aren't spinnable to the
	// frame ranges that menu uses.
	//
	// NumericType must match the UPROPERTY's type exactly - the binding reinterprets the property
	// address without validating it, so a float/double mismatch reads garbage rather than failing.
	template<typename NumericType>
	TSharedRef<SWidget> CreateNumericPropertyWidget(UTimePosingSettings* InSettings, FName InPropertyName, NumericType InMinValue, NumericType InMaxValue)
	{
		// clang-format off
		return
			SNew(SBox)
			.HAlign(HAlign_Right)
			[
				SNew(SBox)
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 0.0f))
					.WidthOverride(100.0f)
					[
						SNew(SBorder)
							.BorderImage(FAppStyle::Get().GetBrush("Menu.WidgetBorder"))
							.Padding(FMargin(1.0f))
							[
								SNew(SSpinBox<NumericType>)
									.MinValue(InMinValue)
									.MaxValue(InMaxValue)
									.MinDesiredWidth(50)
									.Value_Lambda(
										[InSettings, InPropertyName]() -> NumericType
										{
											FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
											return Binding.GetCurrentValue<NumericType>(*InSettings);
										}
									)
									.OnValueChanged_Lambda(
										[InSettings, InPropertyName](NumericType InValue)
										{
											FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
											Binding.CallFunction<NumericType>(*InSettings, InValue);
											NotifyPropertyChanged(InSettings, InPropertyName, EPropertyChangeType::Interactive);
										}
									)
									.OnValueCommitted_Lambda(
										[InSettings, InPropertyName](NumericType InValue, ETextCommit::Type)
										{
											FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
											Binding.CallFunction<NumericType>(*InSettings, InValue);
											NotifyPropertyChanged(InSettings, InPropertyName, EPropertyChangeType::ValueSet);
										}
									)
							]
					]
			];
		// clang-format on
	}

	template<typename NumericType>
	FToolMenuEntry CreateNumericProperty(UTimePosingSettings* InSettings, FName InPropertyName, const FText& InLabel, const FText& InTooltip, NumericType InMinValue, NumericType InMaxValue)
	{
		constexpr bool bNoIndent = false;
		constexpr bool bSearchable = true;
		constexpr bool bNoPadding = false;
		return FToolMenuEntry::InitWidget(
			InPropertyName,
			CreateNumericPropertyWidget<NumericType>(InSettings, InPropertyName, InMinValue, InMaxValue),
			InLabel, bNoIndent, bSearchable, bNoPadding, InTooltip);
	}

	// Color swatch that opens a picker. Alpha is suppressed because the renderer supplies its own
	// per-band opacity, so a user-authored alpha would be silently discarded.
	TSharedRef<SWidget> CreateColorPropertyWidget(UTimePosingSettings* InSettings, FName InPropertyName)
	{
		// clang-format off
		return
			SNew(SBox)
			.HAlign(HAlign_Right)
			[
				SNew(SBox)
					.Padding(FMargin(0.0f, 0.0f, 0.0f, 0.0f))
					.WidthOverride(100.0f)
					[
						SNew(SBorder)
							.BorderImage(FAppStyle::Get().GetBrush("Menu.WidgetBorder"))
							.Padding(FMargin(1.0f))
							[
								SNew(SColorBlock)
									.Color_Lambda([InSettings, InPropertyName]()
										{
											FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
											return Binding.GetCurrentValue<FLinearColor>(*InSettings);
										}
									)
									.OnMouseButtonDown_Lambda([InSettings, InPropertyName](const FGeometry&, const FPointerEvent&)
										{
											FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());

											FColorPickerArgs PickerArgs;
											PickerArgs.bUseAlpha = false;
											PickerArgs.InitialColor = Binding.GetCurrentValue<FLinearColor>(*InSettings);
											// Fires continuously while the user drags inside the picker, so stay
											// interactive there and persist once the picker closes.
											PickerArgs.OnColorCommitted = FOnLinearColorValueChanged::CreateLambda(
												[InSettings, InPropertyName](FLinearColor InColor)
												{
													FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
													Binding.CallFunction<FLinearColor>(*InSettings, InColor);
													NotifyPropertyChanged(InSettings, InPropertyName, EPropertyChangeType::Interactive);
												});
											PickerArgs.OnColorPickerWindowClosed = FOnWindowClosed::CreateLambda(
												[InSettings, InPropertyName](const TSharedRef<SWindow>&)
												{
													NotifyPropertyChanged(InSettings, InPropertyName, EPropertyChangeType::ValueSet);
												});

											OpenColorPicker(PickerArgs);
											return FReply::Handled();
										})
							]
					]
			];
		// clang-format on
	}

	FToolMenuEntry CreateColorProperty(UTimePosingSettings* InSettings, FName InPropertyName, const FText& InLabel, const FText& InTooltip)
	{
		constexpr bool bNoIndent = false;
		constexpr bool bSearchable = true;
		constexpr bool bNoPadding = false;
		return FToolMenuEntry::InitWidget(
			InPropertyName,
			CreateColorPropertyWidget(InSettings, InPropertyName),
			InLabel, bNoIndent, bSearchable, bNoPadding, InTooltip);
	}

	/**
	 * Checkbox entry that flips a bool settings property.
	 *
	 * ToggleButton, not Check: Check builds a bare SImage on the Menu.Check style, whose unchecked
	 * brush is FSlateNoResource, so the row renders as empty space when the value is false. ToggleButton
	 * gets a real SCheckBox on Menu.CheckBox, which has a rounded-box background and reads as a
	 * checkbox in both states.
	 */
	FToolMenuEntry CreateBoolProperty(UTimePosingSettings* InSettings, FName InPropertyName, FName InEntryName, const FText& InLabel, const FText& InTooltip)
	{
		FUIAction Action;
		Action.ExecuteAction = FExecuteAction::CreateLambda(
			[InSettings, InPropertyName]()
			{
				FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
				const bool bValue = Binding.GetCurrentValue<bool>(*InSettings);
				Binding.CallFunction<bool>(*InSettings, !bValue);
				NotifyPropertyChanged(InSettings, InPropertyName, EPropertyChangeType::ValueSet);
			});
		Action.GetActionCheckState = FGetActionCheckState::CreateLambda(
			[InSettings, InPropertyName]() -> ECheckBoxState
			{
				FTrackInstancePropertyBindings Binding(InPropertyName, InPropertyName.ToString());
				return Binding.GetCurrentValue<bool>(*InSettings) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			});

		return FToolMenuEntry::InitMenuEntry(InEntryName, InLabel, InTooltip, FSlateIcon(), Action, EUserInterfaceActionType::ToggleButton);
	}

	FToolMenuEntry CreateFalloffRadio(UTimePosingSettings* InSettings, ETimePosingFalloff InFalloff, FName InEntryName, const FText& InLabel, const FText& InTooltip)
	{
		FUIAction Action;
		Action.ExecuteAction = FExecuteAction::CreateLambda(
			[InSettings, InFalloff]()
			{
				InSettings->Falloff = InFalloff;
				NotifyPropertyChanged(InSettings, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, Falloff), EPropertyChangeType::ValueSet);
			});
		Action.GetActionCheckState = FGetActionCheckState::CreateLambda(
			[InSettings, InFalloff]() -> ECheckBoxState
			{
				return InSettings->Falloff == InFalloff ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			});

		return FToolMenuEntry::InitMenuEntry(InEntryName, InLabel, InTooltip, FSlateIcon(), Action, EUserInterfaceActionType::RadioButton);
	}

	void CreateFalloffSection(UToolMenu* InMenu, UTimePosingSettings* InSettings)
	{
		FToolMenuSection& Section = InMenu->AddSection("TimePosingFalloff", LOCTEXT("FalloffSection", "Falloff"));

		Section.AddEntry(CreateFalloffRadio(InSettings, ETimePosingFalloff::Linear,
			"FalloffLinear", LOCTEXT("FalloffLinear", "Linear"),
			LOCTEXT("FalloffLinearTooltip", "Weight falls off in a straight line across each falloff band")));
		Section.AddEntry(CreateFalloffRadio(InSettings, ETimePosingFalloff::EaseIn,
			"FalloffEaseIn", LOCTEXT("FalloffEaseIn", "Ease In"),
			LOCTEXT("FalloffEaseInTooltip", "Weight leaves the outer edge slowly and accelerates toward the center")));
		Section.AddEntry(CreateFalloffRadio(InSettings, ETimePosingFalloff::EaseOut,
			"FalloffEaseOut", LOCTEXT("FalloffEaseOut", "Ease Out"),
			LOCTEXT("FalloffEaseOutTooltip", "Weight leaves the outer edge quickly and decelerates toward the center")));
		Section.AddEntry(CreateFalloffRadio(InSettings, ETimePosingFalloff::EaseInEaseOut,
			"FalloffEaseInEaseOut", LOCTEXT("FalloffEaseInEaseOut", "Ease In / Ease Out"),
			LOCTEXT("FalloffEaseInEaseOutTooltip", "Weight eases at both ends of each falloff band")));
	}

	void CreateBehaviorSection(UToolMenu* InMenu, UTimePosingSettings* InSettings)
	{
		FToolMenuSection& Section = InMenu->AddSection("TimePosingBehavior", LOCTEXT("BehaviorSection", "Behavior"));

		// Built from the commands so each row shows whatever chord is bound to it.
		const FTimePosingCommands& Commands = FTimePosingCommands::Get();
		Section.AddEntry(FToolMenuEntry::InitMenuEntryWithCommandList(Commands.LinkToCurrentFrame, TimePosingCommandList));
		Section.AddEntry(FToolMenuEntry::InitMenuEntryWithCommandList(Commands.LinkAroundRange, TimePosingCommandList));
		Section.AddEntry(FToolMenuEntry::InitMenuEntryWithCommandList(Commands.KeepRangeFixed, TimePosingCommandList));

		Section.AddEntry(CreateBoolProperty(InSettings,
			GET_MEMBER_NAME_CHECKED(UTimePosingSettings, bSetKeyOnBoundaries),
			"SetKeyOnBoundaries",
			LOCTEXT("SetKeyOnBoundaries", "Set Key On Boundaries"),
			LOCTEXT("SetKeyOnBoundariesTooltip", "When posing writes a delta, also key each of the four anchors that has no key yet, sealing the pose inside the falloff range")));
	}

	void CreateDisplaySection(UToolMenu* InMenu, UTimePosingSettings* InSettings)
	{
		FToolMenuSection& Section = InMenu->AddSection("TimePosingDisplay", LOCTEXT("DisplaySection", "Display"));

		Section.AddEntry(CreateColorProperty(InSettings,
			GET_MEMBER_NAME_CHECKED(UTimePosingSettings, CenterColor),
			LOCTEXT("CenterColor", "Center Color"),
			LOCTEXT("CenterColorTooltip", "Color of the full-weight band between the two middle anchors")));

		Section.AddEntry(CreateColorProperty(InSettings,
			GET_MEMBER_NAME_CHECKED(UTimePosingSettings, FalloffColor),
			LOCTEXT("FalloffColor", "Falloff Color"),
			LOCTEXT("FalloffColorTooltip", "Color of the two falloff gradients and of the four anchor bars")));
	}

	void CreateRangeSection(UToolMenu* InMenu, UTimePosingSettings* InSettings)
	{
		FToolMenuSection& Section = InMenu->AddSection("TimePosingRange", LOCTEXT("RangeSection", "Initial Range"));

		Section.AddEntry(CreateNumericProperty<double>(InSettings,
			GET_MEMBER_NAME_CHECKED(UTimePosingSettings, TimePoseCenterWidth),
			LOCTEXT("CenterWidth", "Center Width"),
			LOCTEXT("CenterWidthTooltip", "Seconds spanned by the full-weight band when Time Posing is first seeded for a Sequencer. Drag the middle anchors to change an existing range."),
			0.0, MaxSeedWidthSeconds));

		Section.AddEntry(CreateNumericProperty<double>(InSettings,
			GET_MEMBER_NAME_CHECKED(UTimePosingSettings, TimePoseFalloffWidth),
			LOCTEXT("FalloffWidth", "Falloff Width"),
			LOCTEXT("FalloffWidthTooltip", "Seconds spanned by each falloff band when Time Posing is first seeded for a Sequencer. Drag the outer anchors to change an existing range."),
			0.01, MaxSeedWidthSeconds));
	}

	void PopulateTimePosingMenu(UToolMenu* InMenu)
	{
		UTimePosingSettings* Settings = GetMutableDefault<UTimePosingSettings>();
		if (!InMenu || !Settings)
		{
			return;
		}

		CreateRangeSection(InMenu, Settings);
		CreateFalloffSection(InMenu, Settings);
		CreateBehaviorSection(InMenu, Settings);
		CreateDisplaySection(InMenu, Settings);
	}

	/**
	 * True while the Control Rig edit mode owns the level viewport. Time Posing only applies there,
	 * and the neighbouring Motion Paths and Temporary Pivot entries are contributed on that mode's
	 * Enter and removed on its Exit, so this keeps the section from carrying a permanent resident.
	 */
	bool IsControlRigEditModeActive()
	{
		// Unguarded on purpose: GLevelEditorModeToolsIsValid is deprecated (and unimplemented) because
		// the check is unnecessary, and this only runs while the level viewport toolbar is painting,
		// by which point the global mode manager exists.
		return GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName);
	}

	bool IsLinkMode(ETimePosingLinkMode InLinkMode)
	{
		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		return Settings != nullptr && Settings->LinkMode == InLinkMode;
	}

	void SetLinkMode(ETimePosingLinkMode InLinkMode)
	{
		if (UTimePosingSettings* Settings = GetMutableDefault<UTimePosingSettings>())
		{
			Settings->LinkMode = InLinkMode;
			NotifyPropertyChanged(Settings, GET_MEMBER_NAME_CHECKED(UTimePosingSettings, LinkMode), EPropertyChangeType::ValueSet);
		}
	}

	void BindCommands()
	{
		if (TimePosingCommandList.IsValid())
		{
			return;
		}

		TimePosingCommandList = MakeShared<FUICommandList>();

		const FTimePosingCommands& Commands = FTimePosingCommands::Get();

		// CanExecute is deliberately left unbound on the toggle. In the toolbar it becomes a combo
		// button whose enabled state gates the dropdown as well as the toggle, so binding
		// CanToggleActiveSequencerTimePosing would make the settings unreachable rather than just
		// greying the toggle. Applicability is handled by IsControlRigEditModeActive gating the
		// entry's visibility instead; toggling with no Sequencer open is a safe no-op.
		TimePosingCommandList->MapAction(
			Commands.ActivateTimePosingTool,
			FExecuteAction::CreateStatic(&ToggleActiveSequencerTimePosing),
			FCanExecuteAction(),
			FIsActionChecked::CreateStatic(&IsActiveSequencerTimePosingActive));

		const TPair<TSharedPtr<FUICommandInfo>, ETimePosingLinkMode> LinkModeCommands[] =
		{
			{ Commands.LinkToCurrentFrame, ETimePosingLinkMode::CurrentFrame },
			{ Commands.LinkAroundRange,    ETimePosingLinkMode::AroundRange },
			{ Commands.KeepRangeFixed,     ETimePosingLinkMode::Fixed },
		};
		for (const TPair<TSharedPtr<FUICommandInfo>, ETimePosingLinkMode>& LinkModeCommand : LinkModeCommands)
		{
			TimePosingCommandList->MapAction(
				LinkModeCommand.Key,
				FExecuteAction::CreateStatic(&SetLinkMode, LinkModeCommand.Value),
				FCanExecuteAction(),
				FIsActionChecked::CreateStatic(&IsLinkMode, LinkModeCommand.Value));
		}

		// A chord only reaches us if our list sits in the parent chain of whichever list handles the
		// key event; SLevelEditor searches the global action list, so appending there covers the
		// viewport and everything else parented to it.
		FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
		LevelEditorModule.GetGlobalLevelEditorActions()->Append(TimePosingCommandList.ToSharedRef());
	}

	/** Toolbar tooltip with the live chord appended, so rebinding the command updates the button. */
	FText GetToolbarTooltip()
	{
		const FText BaseText = LOCTEXT("TimePosingTooltip", "Toggle the Time Posing tool. While active, edits at the current frame are spread across the posing range using the falloff below.");

		const TSharedPtr<const FUICommandInfo> Command = FTimePosingCommands::Get().ActivateTimePosingTool;
		const FText ChordText = Command.IsValid() ? Command->GetInputText() : FText::GetEmpty();
		if (ChordText.IsEmpty())
		{
			return BaseText;
		}

		return FText::Format(LOCTEXT("TimePosingTooltipWithChord", "{0} ({1})"), BaseText, ChordText);
	}
}

namespace UE::AIE::TimePosing::ViewportMenu
{
	void RegisterTimePosingToolbarEntry()
	{
		Private::BindCommands();

		// The Time Posing motion trail style is only pickable while Time Posing is on.
		UMotionTrailToolOptions::GetTrailOptions()->IsTrailStyleAvailableDelegate.BindLambda(
			[](EMotionTrailTrailStyle InStyle)
			{
				return InStyle != EMotionTrailTrailStyle::TimePosing || IsActiveSequencerTimePosingActive();
			});

		// The Time Posing band inside Sequencer sections, under their keys.
		if (!Private::SectionUnderlayHandle.IsValid())
		{
			ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer"));
			Private::SectionUnderlayHandle = SequencerModule.RegisterSectionUnderlayPainter(
				FOnPaintSequencerSectionUnderlay::CreateStatic(&UE::AIE::TimePosing::PaintSectionUnderlay));
		}

		FToolMenuOwnerScoped ScopeOwner(Private::TimePosingToolbarOwnerName);

		UToolMenu* const Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.ViewportToolbar.Transform");
		FToolMenuSection& PreviewToolsSection = Menu->FindOrAddSection("PreviewTools", LOCTEXT("PreviewToolsLabel", "Preview Tools"));

		FToolMenuEntry TimePosingSubmenu = FToolMenuEntry::InitSubMenu(
			"SequencerTimePosing",
			LOCTEXT("TimePosingLabel", "Time Posing"),
			TAttribute<FText>::CreateStatic(&Private::GetToolbarTooltip),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* InSubmenu)
				{
					Private::PopulateTimePosingMenu(InSubmenu);
				}),
			FToolUIActionChoice(FTimePosingCommands::Get().ActivateTimePosingTool, *Private::TimePosingCommandList),
			EUserInterfaceActionType::ToggleButton,
			false,
			FSlateIcon(TEXT("ControlRigEditorStyle"), TEXT("ControlRig.TweenTool")));
		TimePosingSubmenu.SetShowInToolbarTopLevel(true);

		// Registered once at startup, but only shown while the Control Rig edit mode is active, which
		// matches how that mode contributes and removes Motion Paths and Temporary Pivot. Gating
		// visibility rather than CanExecute keeps the settings dropdown reachable - see BindCommands.
		TimePosingSubmenu.Visibility = TAttribute<bool>::CreateStatic(&Private::IsControlRigEditModeActive);

		// Motion Paths is contributed by the Control Rig edit mode, so it is absent in viewports that
		// mode never entered. Fall back to appending there instead of warning every menu rebuild.
		TimePosingSubmenu.InsertPosition = FToolMenuInsert(Private::MotionPathsEntryName, EToolMenuInsertType::After);
		TimePosingSubmenu.InsertPosition.Fallback = EToolMenuInsertFallback::Insert;

		PreviewToolsSection.AddEntry(TimePosingSubmenu);
	}

	void UnregisterTimePosingToolbarEntry()
	{
		if (UObjectInitialized())
		{
			UMotionTrailToolOptions::GetTrailOptions()->IsTrailStyleAvailableDelegate.Unbind();
		}

		if (Private::SectionUnderlayHandle.IsValid())
		{
			if (ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
			{
				SequencerModule->UnRegisterSectionUnderlayPainter(Private::SectionUnderlayHandle);
			}
			Private::SectionUnderlayHandle.Reset();
		}

		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->UnregisterOwnerByName(Private::TimePosingToolbarOwnerName);
		}

		Private::TimePosingCommandList.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
