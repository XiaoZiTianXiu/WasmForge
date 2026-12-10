// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "UObject/NameTypes.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"

#include "IHotkeyHintProvider.generated.h"


UINTERFACE(MinimalAPI)
class UHotkeyHintProvider :
	public UInterface
{
	GENERATED_BODY()
};


class IHotkeyHintProvider : public IInterface
{
	GENERATED_BODY()

public:
	struct FHotkeyHint
	{
		FText Label;
		FText HotkeyText;

		/** Action this hint's command was registered under, matching FInteractiveToolAction::ActionName. Unset for a hint no action owns. */
		FName ActionName;
	};

	/** Returns the command context name from which default hotkeys are added. */
	virtual FName GetHotkeyCommandContextName() const
	{
		return NAME_None;
	}

	/**
	 * Can be implemented to add, remove, reorder, or rename hotkey hints.
	 * InOutHints already holds the mode's own hints and one default hotkey
	 * per bound command in the context GetHotkeyCommandContextName names.
	 */
	virtual void CustomizeHotkeyHints(TArray<FHotkeyHint>& InOutHints) const
	{
	}

	UE_DEPRECATED(5.9, "GetHotkeyHints has been replaced by GetHotkeyCommandContextName and CustomizeHotkeyHints. Override those instead.")
	virtual void GetHotkeyHints(TArray<FHotkeyHint>& OutHints) const
	{
	}

	/**
	 * If CommandList is provided, the hint is filtered by CanExecute and skipped if Command
	 * isn't bound on the list. If null, the hint is always appended (tool actions, which are
	 * inherently always-executable while the tool is active, can pass null).
	 */
	static bool TryAppendCommandHint(TArray<FHotkeyHint>& OutHints,
		const TSharedPtr<const FUICommandInfo>& Command,
		const TSharedPtr<const FUICommandList>& CommandList = nullptr)
	{
		if (!Command.IsValid())
		{
			return false;
		}
		if (CommandList.IsValid())
		{
			const FUIAction* Action = CommandList->GetActionForCommand(Command);
			if (!Action || !Action->CanExecute())
			{
				return false;
			}
		}
		const TSharedRef<const FInputChord> Chord = Command->GetActiveChord(EMultipleKeyBindingIndex::Primary);
		const FText ChordText = Chord->IsValidChord()
			? Chord->GetInputText()
			: NSLOCTEXT("HotkeyHintProvider", "UnboundChord", "Unbound");
		OutHints.Add({ Command->GetLabel(), ChordText });
		return true;
	}

	static bool TryAppendCommandHint(TArray<FHotkeyHint>& OutHints,
		const FName ContextName, 
		const FName CommandName,
		const TSharedPtr<const FUICommandList>& CommandList = nullptr)
	{
		return TryAppendCommandHint(OutHints,
			FInputBindingManager::Get().FindCommandInContext(ContextName, CommandName),
			CommandList);
	}
};

