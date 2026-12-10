// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Registry/MarkingMenuRegistry.h"

#include "Containers/Array.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Logging/LogMacros.h"
#include "MarkingMenusLog.h"
#include "Templates/Function.h"

void FMarkingMenuRegistry::RegisterContextProvider(FName InProviderName, TSharedRef<IMarkingMenuContextProvider> InProvider, int32 InPriority, FToolMenuOwner InOwner)
{
	if (Providers.Contains(InProviderName))
	{
		UE_LOGF(LogMarkingMenus, Warning, "Context provider '%ls' is already registered; replacing it.", *InProviderName.ToString());
	}
	Providers.Add(InProviderName, FProviderEntry{ MoveTemp(InProvider), InPriority, InOwner });
}

void FMarkingMenuRegistry::RegisterTrigger(const FMarkingMenuTrigger& InTrigger, FToolMenuOwner InOwner)
{
	if (Triggers.Contains(InTrigger.Name))
	{
		UE_LOGF(LogMarkingMenus, Warning, "Trigger '%ls' is already registered; replacing it.", *InTrigger.Name.ToString());
	}
	Triggers.Add(InTrigger.Name, FTriggerEntry{ InTrigger, InOwner, NextSequence++ });
}

void FMarkingMenuRegistry::RegisterSuggestedCommandContext(FName InMenuName, FName InBindingContextName, FToolMenuOwner InOwner)
{
	// One entry per context keeps its first-registration position when another owner drops out.
	for (FSuggestionEntry& Suggestion : Suggestions)
	{
		if (Suggestion.MenuName == InMenuName && Suggestion.ContextName == InBindingContextName)
		{
			Suggestion.Owners.AddUnique(InOwner);
			return;
		}
	}

	FSuggestionEntry& NewSuggestion = Suggestions.AddDefaulted_GetRef();
	NewSuggestion.MenuName = InMenuName;
	NewSuggestion.ContextName = InBindingContextName;
	NewSuggestion.Owners.Add(InOwner);
}

void FMarkingMenuRegistry::RegisterSubMenuTarget(FName InMenuName, FName InEntryName, FName InTargetMenuName, FToolMenuOwner InOwner)
{
	SubMenuTargets.Add(TPair<FName, FName>(InMenuName, InEntryName), FSubMenuTargetEntry{ InTargetMenuName, InOwner });
}

FName FMarkingMenuRegistry::FindSubMenuTarget(FName InMenuName, FName InEntryName) const
{
	const FSubMenuTargetEntry* Entry = SubMenuTargets.Find(TPair<FName, FName>(InMenuName, InEntryName));
	return Entry != nullptr ? Entry->TargetMenuName : FName(NAME_None);
}

TArray<FName> FMarkingMenuRegistry::GetSuggestedCommandContexts(FName InMenuName) const
{
	TArray<FName> Result;
	for (const FSuggestionEntry& Suggestion : Suggestions)
	{
		if (Suggestion.MenuName == InMenuName)
		{
			Result.Add(Suggestion.ContextName);
		}
	}
	return Result;
}

void FMarkingMenuRegistry::UnregisterOwner(FToolMenuOwner InOwner)
{
	for (FSuggestionEntry& Suggestion : Suggestions)
	{
		Suggestion.Owners.Remove(InOwner);
	}
	Suggestions.RemoveAll([](const FSuggestionEntry& InSuggestion)
	{
		return InSuggestion.Owners.IsEmpty();
	});

	for (auto It = Providers.CreateIterator(); It; ++It)
	{
		if (It.Value().Owner == InOwner)
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = Triggers.CreateIterator(); It; ++It)
	{
		if (It.Value().Owner == InOwner)
		{
			It.RemoveCurrent();
		}
	}

	for (auto It = SubMenuTargets.CreateIterator(); It; ++It)
	{
		if (It.Value().Owner == InOwner)
		{
			It.RemoveCurrent();
		}
	}
}

TArray<FMarkingMenuTrigger> FMarkingMenuRegistry::GetTriggers() const
{
	TArray<const FTriggerEntry*> Entries;
	Entries.Reserve(Triggers.Num());
	for (const TPair<FName, FTriggerEntry>& TriggerPair : Triggers)
	{
		Entries.Add(&TriggerPair.Value);
	}

	Entries.Sort([](const FTriggerEntry& InLeft, const FTriggerEntry& InRight)
	{
		return InLeft.Sequence < InRight.Sequence;
	});

	TArray<FMarkingMenuTrigger> Result;
	Result.Reserve(Entries.Num());
	for (const FTriggerEntry* Entry : Entries)
	{
		Result.Add(Entry->Trigger);
	}
	return Result;
}

TSharedPtr<const IMarkingMenuContextProvider> FMarkingMenuRegistry::FindContextProvider(FName InProviderName) const
{
	const FProviderEntry* Entry = Providers.Find(InProviderName);
	if (Entry == nullptr)
	{
		return nullptr;
	}
	return Entry->Provider;
}

TArray<FName> FMarkingMenuRegistry::GetContextProviderNames() const
{
	TArray<FName> Result;
	Result.Reserve(Providers.Num());
	for (const TPair<FName, FProviderEntry>& ProviderPair : Providers)
	{
		Result.Add(ProviderPair.Key);
	}
	Result.Sort(FNameLexicalLess());
	return Result;
}

TOptional<FMarkingMenuTriggerMatch> FMarkingMenuRegistry::FindBestTrigger(const FInputChord& InChord, const FKey& InMouseButton, const FMarkingMenuInvocation& InInvocation, TFunctionRef<const FMarkingMenuTriggerOverride*(FName)> InFindTriggerOverride) const
{
	TOptional<FMarkingMenuTriggerMatch> Best;
	// Slate reports unmapped keys as Invalid, which would match a command's unbound (empty) secondary chord.
	if (!InChord.IsValidChord())
	{
		return Best;
	}

	int32 BestPriority = 0;
	uint32 BestSequence = 0;

	for (const TPair<FName, FTriggerEntry>& TriggerPair : Triggers)
	{
		const FTriggerEntry& Entry = TriggerPair.Value;
		const FMarkingMenuTriggerOverride* Override = InFindTriggerOverride(Entry.Trigger.Name);
		if (Override != nullptr && !Override->bEnabled)
		{
			continue;
		}

		FMarkingMenuTrigger EffectiveTrigger = Entry.Trigger;
		if (Override != nullptr && Override->bOverrideInput)
		{
			if (InChord != Override->Chord || InMouseButton != Override->MouseButton)
			{
				continue;
			}
			EffectiveTrigger.MouseButton = Override->MouseButton;
		}
		else if (!Entry.Trigger.Command.IsValid() || !Entry.Trigger.Command->HasActiveChord(InChord) || Entry.Trigger.MouseButton != InMouseButton)
		{
			continue;
		}

		const FProviderEntry* ProviderEntry = Providers.Find(Entry.Trigger.ProviderName);
		if (ProviderEntry == nullptr)
		{
			continue;
		}

		const int32 MatchIndex = ProviderEntry->Provider->Match(InInvocation);
		if (MatchIndex == INDEX_NONE)
		{
			continue;
		}

		bool bIsBetter = !Best.IsSet();
		if (!bIsBetter)
		{
			if (MatchIndex != Best->MatchIndex)
			{
				bIsBetter = MatchIndex > Best->MatchIndex;
			}
			else if (ProviderEntry->Priority != BestPriority)
			{
				bIsBetter = ProviderEntry->Priority > BestPriority;
			}
			else
			{
				bIsBetter = Entry.Sequence < BestSequence;
			}
		}

		if (bIsBetter)
		{
			Best = FMarkingMenuTriggerMatch{ MoveTemp(EffectiveTrigger), ProviderEntry->Provider, MatchIndex };
			BestPriority = ProviderEntry->Priority;
			BestSequence = Entry.Sequence;
		}
	}

	return Best;
}
