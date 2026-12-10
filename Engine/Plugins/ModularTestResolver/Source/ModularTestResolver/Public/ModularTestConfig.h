// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
class FJsonValue;

#define UE_API MODULARTESTRESOLVER_API

/**
 * Strongly typed unresolved reference to a modular test.
 * May be the raw plugin name, a Verse path, or any other identifier that a IModularTestResolver can handle.
 */
class FModularTestUnresolvedPluginRef
{
public:
	FModularTestUnresolvedPluginRef() = default;

	explicit FModularTestUnresolvedPluginRef(FString InValue)
		: Value(MoveTemp(InValue))
	{
	}

	bool IsEmpty() const
	{
		return Value.IsEmpty();
	}

	const FString& ToString() const
	{
		return Value;
	}

	friend bool operator==(const FModularTestUnresolvedPluginRef& LHS, const FModularTestUnresolvedPluginRef& RHS)
	{
		return LHS.Value == RHS.Value;
	}

	friend bool operator!=(const FModularTestUnresolvedPluginRef& LHS, const FModularTestUnresolvedPluginRef& RHS)
	{
		return LHS.Value != RHS.Value;
	}

	friend uint32 GetTypeHash(const FModularTestUnresolvedPluginRef& Instance)
	{
		return GetTypeHash(Instance.Value);
	}

private:
	FString Value;
};

/**
 * A single entry in a TestConfig block — identifies one test companion plugin to run.
 */
struct FModularTestConfigEntry
{
	// Plugin name whose tests this entry runs. Required.
	FModularTestUnresolvedPluginRef TestPlugin;

	// Optional suite-class allow-list (U-prefix tolerated).
	TArray<FString> Suites;

	// Optional tag expression composed with the global -TagFilter cmdline.
	FString TagFilter;

	// Companion this entry nests under via "Then"; empty for top-level.
	FModularTestUnresolvedPluginRef DependsOnCompanion;

	bool IsValid() const { return !TestPlugin.IsEmpty(); }
};

/**
 * The full TestConfig for a parent plugin — one or more entries, each naming a test companion.
 */
struct FModularTestConfig
{
	TArray<FModularTestConfigEntry> Entries;

	// Origin label for parser error logs (uplugin path or "<file>:..." for standalone configs).
	FString SourceLabel;

	// Identity of the descriptor owner, independent of any installed plugin name.
	FModularTestUnresolvedPluginRef OwnerPlugin;

	UE_API bool IsValid() const;

	// First entry whose TestPlugin matches TestCompanion, or null. Only for callers that genuinely want one entry:
	// a config can name the same companion several times to ask for different slices of it.
	UE_API const FModularTestConfigEntry* FindMatchingEntry(const FModularTestUnresolvedPluginRef& TestCompanion) const;

	// Every entry whose TestPlugin matches TestCompanion, in declaration order.
	UE_API TArray<const FModularTestConfigEntry*> FindMatchingEntries(const FModularTestUnresolvedPluginRef& TestCompanion) const;

	// Parse a "TestConfig" JSON value (either a single entry object, or an array of entries) into OutConfig.
	UE_API static bool TryParseTestConfigValue(const TSharedPtr<FJsonValue>& Value, const FString& SourceLabel, FModularTestConfig& OutConfig);

	// Parse an array of TestConfig entry objects into OutConfig.
	UE_API static bool TryParseEntriesArray(const TArray<TSharedPtr<FJsonValue>>& Values, const FString& SourceLabel, FModularTestConfig& OutConfig);

	// Look up the "TestConfig" field on a parsed .uplugin (or any other) JSON object and parse it into OutConfig.
	// Returns false if the field is missing, or if present but malformed.
	UE_API static bool TryParseFromDescriptorJson(const TSharedPtr<FJsonObject>& DescriptorJson, const FString& SourceLabel, FModularTestConfig& OutConfig);
};

#undef UE_API
