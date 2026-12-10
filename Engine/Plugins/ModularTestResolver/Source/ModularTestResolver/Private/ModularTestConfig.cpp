// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestConfig.h"

#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogModularTestConfig, Log, All);

namespace ModularTestConfigParser
{

static bool ParseSingleEntry(const TSharedPtr<FJsonObject>& JsonObject, const FString& SourceLabel, int32 EntryIndex, FModularTestConfigEntry& OutEntry)
{
	if (!JsonObject.IsValid())
	{
		UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig[%d] must be an object", *SourceLabel, EntryIndex);
		return false;
	}

	static const TSet<FString> AllowedFields = { TEXT("TestPlugin"), TEXT("Suites"), TEXT("TagFilter"), TEXT("Then") };

	for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : JsonObject->Values)
	{
		if (AllowedFields.Contains(Pair.Key))
		{
			continue;
		}

		UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig[%d] has unknown field \"%ls\" (allowed: TestPlugin, Suites, TagFilter, Then)", *SourceLabel, EntryIndex, *Pair.Key);
		return false;
	}

	{
		FString TmpTestPlugin;
		JsonObject->TryGetStringField(TEXT("TestPlugin"), TmpTestPlugin);
		OutEntry.TestPlugin = FModularTestUnresolvedPluginRef(MoveTemp(TmpTestPlugin));
	}

	if (OutEntry.TestPlugin.IsEmpty())
	{
		UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig[%d] missing required field \"TestPlugin\"", *SourceLabel, EntryIndex);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* SuitesArray = nullptr;
	if (JsonObject->TryGetArrayField(TEXT("Suites"), SuitesArray) && SuitesArray)
	{
		for (const TSharedPtr<FJsonValue>& SuiteValue : *SuitesArray)
		{
			FString SuiteName;
			if (SuiteValue.IsValid() && SuiteValue->TryGetString(SuiteName))
			{
				OutEntry.Suites.Add(MoveTemp(SuiteName));
			}
		}
	}

	const TSharedPtr<FJsonValue> TagFilterValue = JsonObject->TryGetField(TEXT("TagFilter"));
	if (TagFilterValue.IsValid() && TagFilterValue->Type != EJson::Null)
	{
		FString TagFilterString;
		if (!TagFilterValue->TryGetString(TagFilterString))
		{
			UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig[%d].TagFilter must be a string expression (e.g. \"[Smoke] AND NOT [Slow]\")", *SourceLabel, EntryIndex);
			return false;
		}
		OutEntry.TagFilter = MoveTemp(TagFilterString);
	}

	return true;
}

static bool ParseEntryAndThenForTest(const TSharedPtr<FJsonObject>& JsonObject, const FString& SourceLabel, const FModularTestUnresolvedPluginRef& ParentCompanion, const TArray<FModularTestUnresolvedPluginRef>& AncestorCompanions, FModularTestConfig& OutConfig)
{
	FModularTestConfigEntry Entry;
	if (!ParseSingleEntry(JsonObject, SourceLabel, OutConfig.Entries.Num(), Entry))
	{
		return false;
	}

	Entry.DependsOnCompanion = ParentCompanion;

	if (AncestorCompanions.Contains(Entry.TestPlugin))
	{
		UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig \"Then\" nesting forms a cycle on TestPlugin '%ls'.", *SourceLabel, *Entry.TestPlugin.ToString());
		return false;
	}

	const FModularTestUnresolvedPluginRef ThisCompanion = Entry.TestPlugin;
	OutConfig.Entries.Add(MoveTemp(Entry));

	const TArray<TSharedPtr<FJsonValue>>* ThenArray = nullptr;
	if (!JsonObject->TryGetArrayField(TEXT("Then"), ThenArray) || !ThenArray)
	{
		return true;
	}

	TArray<FModularTestUnresolvedPluginRef> ChildAncestors = AncestorCompanions;
	ChildAncestors.Add(ThisCompanion);

	for (const TSharedPtr<FJsonValue>& ChildValue : *ThenArray)
	{
		const TSharedPtr<FJsonObject>* ChildObject = nullptr;
		if (!ChildValue.IsValid() || !ChildValue->TryGetObject(ChildObject) || !ChildObject || !(*ChildObject).IsValid())
		{
			UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig \"Then\" under '%ls' must contain only objects.", *SourceLabel, *ThisCompanion.ToString());
			return false;
		}

		if (!ParseEntryAndThenForTest(*ChildObject, SourceLabel, ThisCompanion, ChildAncestors, OutConfig))
		{
			return false;
		}
	}

	return true;
}

} // namespace ModularTestConfigParser

bool FModularTestConfig::IsValid() const
{
	return Entries.ContainsByPredicate([](const FModularTestConfigEntry& Entry)
	{
		return Entry.IsValid();
	});
}

const FModularTestConfigEntry* FModularTestConfig::FindMatchingEntry(const FModularTestUnresolvedPluginRef& TestCompanion) const
{
	if (!TestCompanion.IsEmpty())
	{
		for (const FModularTestConfigEntry& Entry : Entries)
		{
			if (Entry.TestPlugin == TestCompanion)
			{
				return &Entry;
			}
		}
	}
	return nullptr;
}

TArray<const FModularTestConfigEntry*> FModularTestConfig::FindMatchingEntries(const FModularTestUnresolvedPluginRef& TestCompanion) const
{
	TArray<const FModularTestConfigEntry*> Matches;

	if (TestCompanion.IsEmpty())
	{
		return Matches;
	}

	for (const FModularTestConfigEntry& Entry : Entries)
	{
		if (Entry.TestPlugin == TestCompanion)
		{
			Matches.Add(&Entry);
		}
	}

	return Matches;
}

namespace ModularTestConfigParser
{
	// Sibling entries may name one companion repeatedly to ask for different slices of it; registration admits a
	// test if any one of those entries takes it, so each test still runs once. A companion on either end of a
	// "Then" edge cannot be sliced: the dependency edge is keyed on the companion, so one entry declaring a
	// prerequisite gates every other entry naming it, and sort priority is fixed at the companion's first visit,
	// which can band a dependent ahead of the prerequisite it waits on.
	static bool RejectSlicedPrerequisites(const FString& SourceLabel, const FModularTestConfig& Config)
	{
		TSet<FModularTestUnresolvedPluginRef> InThenEdge;

		for (const FModularTestConfigEntry& Entry : Config.Entries)
		{
			if (!Entry.DependsOnCompanion.IsEmpty())
			{
				InThenEdge.Add(Entry.DependsOnCompanion);
				InThenEdge.Add(Entry.TestPlugin);
			}
		}

		for (const FModularTestUnresolvedPluginRef& Companion : InThenEdge)
		{
			int32 Appearances = 0;

			for (const FModularTestConfigEntry& Entry : Config.Entries)
			{
				if (Entry.TestPlugin == Companion)
				{
					++Appearances;
				}
			}

			if (Appearances > 1)
			{
				UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig names TestPlugin '%ls' %d times and it also takes part in a \"Then\", which cannot be sliced.", *SourceLabel, *Companion.ToString(), Appearances);
				return false;
			}
		}

		return true;
	}
}

bool FModularTestConfig::TryParseEntriesArray(const TArray<TSharedPtr<FJsonValue>>& Values, const FString& SourceLabel, FModularTestConfig& OutConfig)
{
	OutConfig.SourceLabel = SourceLabel;
	OutConfig.Entries.Reset();
	OutConfig.OwnerPlugin = FModularTestUnresolvedPluginRef();

	for (const TSharedPtr<FJsonValue>& Value : Values)
	{
		const TSharedPtr<FJsonObject>* EntryObject = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(EntryObject) || !EntryObject || !(*EntryObject).IsValid())
		{
			UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig[%d] must be an object", *SourceLabel, OutConfig.Entries.Num());
			OutConfig.Entries.Reset();
			return false;
		}

		if (!ModularTestConfigParser::ParseEntryAndThenForTest(*EntryObject, SourceLabel, FModularTestUnresolvedPluginRef(), TArray<FModularTestUnresolvedPluginRef>(), OutConfig))
		{
			OutConfig.Entries.Reset();
			return false;
		}
	}

	if (!ModularTestConfigParser::RejectSlicedPrerequisites(SourceLabel, OutConfig))
	{
		OutConfig.Entries.Reset();
		return false;
	}

	return OutConfig.IsValid();
}

bool FModularTestConfig::TryParseTestConfigValue(const TSharedPtr<FJsonValue>& Value, const FString& SourceLabel, FModularTestConfig& OutConfig)
{
	OutConfig.OwnerPlugin = FModularTestUnresolvedPluginRef();

	if (!Value.IsValid())
	{
		UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig field is missing or null", *SourceLabel);
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* ArrayValues = nullptr;
	if (Value->TryGetArray(ArrayValues) && ArrayValues)
	{
		return TryParseEntriesArray(*ArrayValues, SourceLabel, OutConfig);
	}

	const TSharedPtr<FJsonObject>* AsObject = nullptr;
	if (Value->TryGetObject(AsObject) && AsObject && (*AsObject).IsValid())
	{
		TArray<TSharedPtr<FJsonValue>> SyntheticArray;
		SyntheticArray.Add(MakeShared<FJsonValueObject>(*AsObject));
		return TryParseEntriesArray(SyntheticArray, SourceLabel, OutConfig);
	}

	UE_LOGF(LogModularTestConfig, Error, "%ls: TestConfig must be an object (single entry) or array (multiple entries)", *SourceLabel);
	return false;
}

bool FModularTestConfig::TryParseFromDescriptorJson(const TSharedPtr<FJsonObject>& DescriptorJson, const FString& SourceLabel, FModularTestConfig& OutConfig)
{
	OutConfig.OwnerPlugin = FModularTestUnresolvedPluginRef();

	if (!DescriptorJson.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonValue> TestConfigValue = DescriptorJson->TryGetField(TEXT("TestConfig"));
	if (!TestConfigValue.IsValid())
	{
		return false;
	}

	if (!TryParseTestConfigValue(TestConfigValue, SourceLabel, OutConfig))
	{
		return false;
	}

	FString OwnerVersePath;
	if (DescriptorJson->TryGetStringField(TEXT("VersePath"), OwnerVersePath))
	{
		OutConfig.OwnerPlugin = FModularTestUnresolvedPluginRef(MoveTemp(OwnerVersePath));
	}

	return true;
}
