// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PersistentCVarSettings.h"

#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Templates/UnrealTemplate.h"

namespace UE::IoStore
{

FPersistentCVarSettings::FPersistentCVarSettings(
	const TCHAR* InSettingsSection,
	TConstArrayView<const TCHAR*> InCVarNames,
	const TCHAR* InResetCommandName,
	const TCHAR* InResetCommandHelp)
	: SettingsSection(InSettingsSection)
{
	for (const TCHAR* Name : InCVarNames)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			// Add to the cvar's multicast OnChanged delegate rather than SetOnChangedCallback, which owns the single
			// legacy slot. The returned handle lets the destructor remove only this instance's entry, so several
			// FPersistentCVarSettings (or any other system) can watch the same cvar without clobbering each other.
			const FDelegateHandle OnChangedHandle = Variable->OnChangedDelegate().AddRaw(this, &FPersistentCVarSettings::OnCVarChanged);
			ManagedCVars.Add(FManagedCVar{ Name, Variable, OnChangedHandle });
		}
	}

	Load();

	if (InResetCommandName != nullptr)
	{
		ResetCommand = MakeUnique<FAutoConsoleCommand>(
			InResetCommandName,
			InResetCommandHelp != nullptr ? InResetCommandHelp : TEXT(""),
			FConsoleCommandDelegate::CreateRaw(this, &FPersistentCVarSettings::ResetToDefault));
	}
}

FPersistentCVarSettings::~FPersistentCVarSettings()
{
	for (const FManagedCVar& Managed : ManagedCVars)
	{
		Managed.Variable->OnChangedDelegate().Remove(Managed.OnChangedHandle);
	}
}

void FPersistentCVarSettings::PersistCVar(const FManagedCVar& Managed)
{
	if (GConfig == nullptr)
	{
		return;
	}

	GConfig->SetString(*SettingsSection, Managed.Name, *Managed.Variable->GetString(), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void FPersistentCVarSettings::OnCVarChanged(IConsoleVariable* CVar)
{
	if (bSuppressPersistence)
	{
		return;
	}

	// Only edits made through the console (SetByConsole) are the user's own choices, so only those are persisted.
	// Command line, ini load and code changes are ignored, which keeps a -dpcvars override from being saved back
	// as if the user had chosen it.
	const EConsoleVariableFlags SetBy = EConsoleVariableFlags(CVar->GetFlags() & ECVF_SetByMask);
	if (SetBy != ECVF_SetByConsole)
	{
		return;
	}

	for (const FManagedCVar& Managed : ManagedCVars)
	{
		if (Managed.Variable == CVar)
		{
			PersistCVar(Managed);
			break;
		}
	}
}

void FPersistentCVarSettings::Load()
{
	if (GConfig == nullptr)
	{
		return;
	}

	// Apply the saved values below command line priority, so a -dpcvars override still wins for this session.
	TGuardValue<bool> SuppressGuard(bSuppressPersistence, true);
	for (const FManagedCVar& Managed : ManagedCVars)
	{
		FString SavedValue;
		if (GConfig->GetString(*SettingsSection, Managed.Name, SavedValue, GGameUserSettingsIni))
		{
			Managed.Variable->Set(*SavedValue, ECVF_SetByConsoleVariablesIni);
		}
	}
}

void FPersistentCVarSettings::ResetToDefault()
{
	// The defaults are written at SetByConsole so they override any value the user set live this session. The
	// suppress guard keeps that restore from being persisted, so the config is genuinely emptied rather than
	// refilled with the defaults.
	TGuardValue<bool> SuppressGuard(bSuppressPersistence, true);

	if (GConfig != nullptr)
	{
		GConfig->EmptySection(*SettingsSection, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	for (const FManagedCVar& Managed : ManagedCVars)
	{
		Managed.Variable->Set(*Managed.Variable->GetDefaultValue(), ECVF_SetByConsole);
	}
}

} // namespace UE::IoStore
