// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Framework/Commands/InputChord.h"
#include "IMarkingMenuContextProvider.h"
#include "InputCoreTypes.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "ToolMenuOwner.h"
#include "UObject/NameTypes.h"

/** The trigger chosen for a key press, with the provider that matched it. */
struct FMarkingMenuTriggerMatch
{
	FMarkingMenuTrigger Trigger;
	TSharedRef<IMarkingMenuContextProvider> Provider;
	int32 MatchIndex = INDEX_NONE;
};

/** Holds registered providers and triggers and picks the best trigger for a key press. */
class FMarkingMenuRegistry
{
public:
	void RegisterContextProvider(FName InProviderName, TSharedRef<IMarkingMenuContextProvider> InProvider, int32 InPriority, FToolMenuOwner InOwner);
	void RegisterTrigger(const FMarkingMenuTrigger& InTrigger, FToolMenuOwner InOwner);
	void RegisterSuggestedCommandContext(FName InMenuName, FName InBindingContextName, FToolMenuOwner InOwner);
	void RegisterSubMenuTarget(FName InMenuName, FName InEntryName, FName InTargetMenuName, FToolMenuOwner InOwner);
	void UnregisterOwner(FToolMenuOwner InOwner);

	/** The marking menu the submenu entry InEntryName of InMenuName opens, or NAME_None when none is registered. */
	FName FindSubMenuTarget(FName InMenuName, FName InEntryName) const;

	/** The binding contexts suggested for InMenuName, in registration order, without duplicates. */
	TArray<FName> GetSuggestedCommandContexts(FName InMenuName) const;

	/** Every registered trigger, in registration order. */
	TArray<FMarkingMenuTrigger> GetTriggers() const;

	/** The provider registered under InProviderName, or null. */
	TSharedPtr<const IMarkingMenuContextProvider> FindContextProvider(FName InProviderName) const;

	/** The name of every registered provider, sorted with FName::LexicalLess. */
	TArray<FName> GetContextProviderNames() const;

	/**
	 * Best candidate is the deepest provider match, then higher provider priority, then earlier trigger registration.
	 * Unset when no registered trigger matches the chord, mouse button, and a provider.
	 * InFindTriggerOverride returns the user's override for a trigger name, or null. A trigger whose override is
	 * disabled is skipped before its provider is asked, so a trigger sharing its chord still opens. An override with
	 * bOverrideInput replaces the command's chord and the trigger's mouse button; the returned match carries the
	 * overridden mouse button.
	 */
	TOptional<FMarkingMenuTriggerMatch> FindBestTrigger(const FInputChord& InChord, const FKey& InMouseButton, const FMarkingMenuInvocation& InInvocation, TFunctionRef<const FMarkingMenuTriggerOverride*(FName)> InFindTriggerOverride) const;

private:
	struct FProviderEntry
	{
		TSharedRef<IMarkingMenuContextProvider> Provider;
		int32 Priority = 0;
		FToolMenuOwner Owner;
	};

	struct FTriggerEntry
	{
		FMarkingMenuTrigger Trigger;
		FToolMenuOwner Owner;
		uint32 Sequence = 0;
	};

	struct FSuggestionEntry
	{
		FName MenuName;
		FName ContextName;
		TArray<FToolMenuOwner> Owners;
	};

	struct FSubMenuTargetEntry
	{
		FName TargetMenuName;
		FToolMenuOwner Owner;
	};

	TMap<FName, FProviderEntry> Providers;
	TMap<FName, FTriggerEntry> Triggers;
	TArray<FSuggestionEntry> Suggestions;
	TMap<TPair<FName, FName>, FSubMenuTargetEntry> SubMenuTargets;
	uint32 NextSequence = 0;
};
