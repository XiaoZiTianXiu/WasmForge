// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/UniquePtr.h"

class FAutoConsoleCommand;
class IConsoleVariable;

namespace UE::IoStore
{

/**
 * Persists a set of console variables across game sessions.
 *
 * A user's live console edits (SetByConsole) to the managed cvars are saved to the per-user config and
 * re-applied on the next session, so they come back the way the user left them. Saved values are applied at
 * SetByConsoleVariablesIni priority, which sits below SetByCommandline. A -dpcvars override on the command line
 * therefore still wins for that session, while the saved value persists underneath and applies whenever no
 * command line override is present. Only console edits are persisted, so a command line override is never saved
 * back as if the user had chosen it.
 *
 * Construct one of these with the cvars to manage; its lifetime drives the whole feature. While it lives it
 * watches those cvars and saves the user's edits; when it is destroyed it stops watching and unregisters its
 * reset command.
 */
class FPersistentCVarSettings
{
public:
	/**
	 * Resolves the managed cvars, starts watching them for console edits, and applies any previously saved values.
	 *
	 * @param InSettingsSection		Config section under GGameUserSettingsIni where the values are stored.
	 * @param InCVarNames			Names of the cvars whose console edits are persisted. Also used as the config keys.
	 * @param InResetCommandName	Optional console command that clears the saved values and restores the built-in
	 *								defaults. Pass nullptr to register no command.
	 * @param InResetCommandHelp	Help text shown for the reset command.
	 */
	FPersistentCVarSettings(
		const TCHAR* InSettingsSection,
		TConstArrayView<const TCHAR*> InCVarNames,
		const TCHAR* InResetCommandName = nullptr,
		const TCHAR* InResetCommandHelp = nullptr);

	~FPersistentCVarSettings();

	FPersistentCVarSettings(const FPersistentCVarSettings&) = delete;
	FPersistentCVarSettings& operator=(const FPersistentCVarSettings&) = delete;
	FPersistentCVarSettings(FPersistentCVarSettings&&) = delete;
	FPersistentCVarSettings& operator=(FPersistentCVarSettings&&) = delete;

	/** Clears the saved settings and restores the built-in default of every managed cvar. */
	void ResetToDefault();

private:
	/** A managed cvar resolved to its console object, paired with the name used as its config key. */
	struct FManagedCVar
	{
		const TCHAR* Name = nullptr;
		IConsoleVariable* Variable = nullptr;

		/** Handle for this instance's entry in the cvar's multicast OnChanged delegate, so it can remove only its own. */
		FDelegateHandle OnChangedHandle;
	};

	/** Applies any previously saved values, below command line priority so a -dpcvars override still wins. */
	void Load();

	/** Change callback shared by every managed cvar. Persists the value only when the edit came from the console. */
	void OnCVarChanged(IConsoleVariable* CVar);

	/** Writes one cvar's current value into the saved config section and flushes it to disk. */
	void PersistCVar(const FManagedCVar& Managed);

	FString SettingsSection;
	TArray<FManagedCVar> ManagedCVars;

	/**
	 * Set while values are applied programmatically (load and reset), so the change callback does not write those
	 * values straight back to the config. The callback fires synchronously inside Set on the game thread, so a
	 * plain flag is sufficient.
	 */
	bool bSuppressPersistence = false;

	/** Optional console command bound to ResetToDefault. Unregistered automatically when this object is destroyed. */
	TUniquePtr<FAutoConsoleCommand> ResetCommand;
};

} // namespace UE::IoStore
