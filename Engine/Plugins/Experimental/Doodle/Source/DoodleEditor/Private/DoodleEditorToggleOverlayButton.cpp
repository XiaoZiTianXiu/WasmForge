// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorToggleOverlayButton.h"
#include "DoodleEditorCommands.h"
#include "DoodleEditorFunctions.h"
#include "DoodleEditorSettings.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Internationalization/Text.h"
#include "Modes/DoodleEditorContext.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "Modes/DoodleEditorMode.h"
#include "Modes/DoodleEditorModeRegistry.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Widgets/SDoodleEditorOverlay.h"

#define LOCTEXT_NAMESPACE "DoodleEditorToggleOverlayButton"

namespace UE::Doodle
{
namespace Private
{
namespace
{

const FLazyName ToggleOverlayButtonStyleName = "ViewportToolbar.Raised";

TSharedPtr<const IEditorContext> GetContext(const FToggleOverlayButtonArgs& InArgs)
{
	return InArgs.GetContext.IsBound() ? InArgs.GetContext.Execute() : nullptr;
}

TSharedPtr<SEditorOverlay> GetOpenOverlay(const FToggleOverlayButtonArgs& InArgs)
{
	return InArgs.GetOpenOverlay.IsBound() ? InArgs.GetOpenOverlay.Execute() : nullptr;
}

/** Returns true if more than one mode supports the host, so the button needs its mode menu */
bool HasModeChoice(const FToggleOverlayButtonArgs& InArgs)
{
	const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr();

	const TSharedPtr<const IEditorContext> Context = GetContext(InArgs);
	return ModeRegistry && Context.IsValid() && ModeRegistry->NumSupportedModes(*Context) > 1;
}

/** Returns the mode the overlay is in, or the mode it opens in */
FName GetShownModeName(const FToggleOverlayButtonArgs& InArgs)
{
	if (const TSharedPtr<SEditorOverlay> Overlay = GetOpenOverlay(InArgs))
	{
		if (const TSharedPtr<FMode> ActiveMode = Overlay->GetActiveMode())
		{
			return ActiveMode->GetModeName();
		}
	}

	const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr();
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();

	const TSharedPtr<const IEditorContext> Context = GetContext(InArgs);
	if (ModeRegistry && Settings && Context.IsValid())
	{
		const FName LastModeName = Settings->GetLastModeName(*Context);
		if (ModeRegistry->IsModeSupported(LastModeName, *Context))
		{
			return LastModeName;
		}
	}
	return TModeTraits<FDefaultMode>::GetModeName();
}

FSlateIcon GetShownModeIcon(const FToggleOverlayButtonArgs& InArgs)
{
	if (const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr())
	{
		const TOptional<FModeMetadata> Metadata = ModeRegistry->GetModeMetadata(GetShownModeName(InArgs));
		if (Metadata.IsSet() && Metadata->Icon.IsSet())
		{
			return Metadata->Icon;
		}
	}
	return FEditorCommands::Get().ToggleOpenDoodleCanvas->GetIcon();
}

/** Returns the tooltip of the button with the mode menu. It names the Cycle Mode key, if one is bound. */
FText GetModeToggleToolTip()
{
	const FEditorCommands& Commands = FEditorCommands::Get();
	const FText& Description = Commands.ToggleOpenDoodleCanvas->GetDescription();

	if (!Commands.CycleMode->GetFirstValidChord()->IsValidChord())
	{
		return Description;
	}

	return FText::Format(LOCTEXT("ModeToggleToolTip", "{0}\n{1} ({2})")
		, Description
		, Commands.CycleMode->GetLabel()
		, Commands.CycleMode->GetInputText());
}

/** Opens the overlay if it is closed, and switches it to the given mode */
void PickMode(const FToggleOverlayButtonArgs& InArgs, FName InModeName)
{
	if (!GetOpenOverlay(InArgs).IsValid())
	{
		InArgs.ToggleAction.Execute();
	}

	if (const TSharedPtr<SEditorOverlay> Overlay = GetOpenOverlay(InArgs))
	{
		Overlay->ActivateMode(InModeName);
		Overlay->RequestKeyboardFocus();
	}
}

/** Toggles the overlay, opening it in the mode the button shows */
FUIAction MakeModeToggleAction(TSharedRef<const FToggleOverlayButtonArgs> InArgs)
{
	FUIAction Action = InArgs->ToggleAction;
	Action.ExecuteAction = FExecuteAction::CreateLambda([InArgs]
		{
			// Read before opening: a new overlay starts in the default mode
			const FName ModeName = GetShownModeName(*InArgs);
			InArgs->ToggleAction.Execute();

			if (const TSharedPtr<SEditorOverlay> Overlay = GetOpenOverlay(*InArgs))
			{
				Overlay->ActivateMode(ModeName);
			}
		});
	return Action;
}

/** Makes the menu of the modes that support the host */
TSharedRef<SWidget> MakeModeMenu(TSharedRef<const FToggleOverlayButtonArgs> InArgs)
{
	FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection*/true, /*InCommandList*/nullptr);

	const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr();
	const TSharedPtr<const IEditorContext> Context = GetContext(*InArgs);
	if (!ModeRegistry || !Context.IsValid())
	{
		return MenuBuilder.MakeWidget();
	}

	for (const FName ModeName : ModeRegistry->GetSupportedModeNames(*Context))
	{
		const TOptional<FModeMetadata> Metadata = ModeRegistry->GetModeMetadata(ModeName);
		if (!ensure(Metadata.IsSet()))
		{
			continue;
		}

		MenuBuilder.AddMenuEntry(Metadata->DisplayName
			, Metadata->ToolTip
			, Metadata->Icon
			, FUIAction(FExecuteAction::CreateLambda([InArgs, ModeName]
					{
						PickMode(*InArgs, ModeName);
					})
				, FCanExecuteAction::CreateLambda([InArgs]
					{
						return GetOpenOverlay(*InArgs).IsValid() || InArgs->ToggleAction.CanExecute();
					})
				, FIsActionChecked::CreateLambda([InArgs, ModeName]
					{
						return GetShownModeName(*InArgs) == ModeName;
					}))
			, NAME_None
			, EUserInterfaceActionType::RadioButton);
	}

	return MenuBuilder.MakeWidget();
}

/** Maps the toggle command to the host's toggle action */
TSharedRef<FUICommandList> MakeCommandList(const FToggleOverlayButtonArgs& InArgs)
{
	const TSharedRef<FUICommandList> CommandList = MakeShared<FUICommandList>();
	CommandList->MapAction(FEditorCommands::Get().ToggleOpenDoodleCanvas, InArgs.ToggleAction);
	return CommandList;
}

} // Anonymous namespace
} // Private

TSharedRef<SWidget> MakeToggleOverlayButton(const FToggleOverlayButtonArgs& InArgs)
{
	const FEditorCommands& Commands = FEditorCommands::Get();
	const TSharedRef<const FToggleOverlayButtonArgs> Args = MakeShared<FToggleOverlayButtonArgs>(InArgs);

	FSlimHorizontalToolBarBuilder ToolBarBuilder(Private::MakeCommandList(InArgs), FMultiBoxCustomization::None);
	ToolBarBuilder.SetStyle(&FAppStyle::Get(), "NoBackgroundViewportToolbar");
	ToolBarBuilder.SetIsFocusable(false);
	ToolBarBuilder.SetLabelVisibility(EVisibility::Collapsed);
	ToolBarBuilder.BeginStyleOverride(Private::ToggleOverlayButtonStyleName);

	ToolBarBuilder.AddToolBarButton(Commands.ToggleOpenDoodleCanvas
		, NAME_None
		, TAttribute<FText>()
		, TAttribute<FText>()
		, TAttribute<FSlateIcon>()
		, NAME_None
		, FNewMenuDelegate()
		, TAttribute<EVisibility>::CreateLambda([Args]
			{
				return Private::HasModeChoice(*Args) ? EVisibility::Collapsed : EVisibility::Visible;
			}));

	ToolBarBuilder.AddComboButton(Private::MakeModeToggleAction(Args)
		, FOnGetContent::CreateLambda([Args]
			{
				return Private::MakeModeMenu(Args);
			})
		, Commands.ToggleOpenDoodleCanvas->GetLabel()
		, TAttribute<FText>::CreateStatic(&Private::GetModeToggleToolTip)
		, TAttribute<FSlateIcon>::CreateLambda([Args]
			{
				return Private::GetShownModeIcon(*Args);
			})
		, /*bInSimpleComboBox*/false
		, NAME_None
		, TAttribute<EVisibility>::CreateLambda([Args]
			{
				return Private::HasModeChoice(*Args) ? EVisibility::Visible : EVisibility::Collapsed;
			})
		, /*InToolbarLabelOverride*/FText()
		, TAttribute<EMenuPlacement>()
		, EUserInterfaceActionType::ToggleButton);

	ToolBarBuilder.EndStyleOverride();

	return ToolBarBuilder.MakeWidget();
}

TSharedRef<SWidget> MakeToggleOverlayButton(const FUIAction& InAction)
{
	return MakeToggleOverlayButton(FToggleOverlayButtonArgs{ .ToggleAction = InAction });
}

void AddToggleOverlayButton(FToolMenuSection& InSection, const FToggleOverlayButtonArgs& InArgs)
{
	const FEditorCommands& Commands = FEditorCommands::Get();
	const TSharedRef<const FToggleOverlayButtonArgs> Args = MakeShared<FToggleOverlayButtonArgs>(InArgs);

	FToolMenuEntry& ButtonEntry = InSection.AddMenuEntryWithCommandList(Commands.ToggleOpenDoodleCanvas, Private::MakeCommandList(InArgs));
	ButtonEntry.ToolBarData.LabelOverride = FText();
	ButtonEntry.StyleNameOverride = Private::ToggleOverlayButtonStyleName;
	ButtonEntry.Visibility = TAttribute<bool>::CreateLambda([Args]
		{
			return !Private::HasModeChoice(*Args);
		});

	FToolMenuEntry ModesEntry = FToolMenuEntry::InitComboButton("ToggleOpenDoodleCanvasModes"
		, FToolUIActionChoice(Private::MakeModeToggleAction(Args))
		, FNewToolMenuChoice(FOnGetContent::CreateLambda([Args]
			{
				return Private::MakeModeMenu(Args);
			}))
		, Commands.ToggleOpenDoodleCanvas->GetLabel()
		, TAttribute<FText>::CreateStatic(&Private::GetModeToggleToolTip)
		, TAttribute<FSlateIcon>::CreateLambda([Args]
			{
				return Private::GetShownModeIcon(*Args);
			}));

	ModesEntry.UserInterfaceActionType = EUserInterfaceActionType::ToggleButton;
	ModesEntry.ToolBarData.LabelOverride = FText();
	ModesEntry.StyleNameOverride = Private::ToggleOverlayButtonStyleName;
	ModesEntry.Visibility = TAttribute<bool>::CreateLambda([Args]
		{
			return Private::HasModeChoice(*Args);
		});

	InSection.AddEntry(ModesEntry);
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
