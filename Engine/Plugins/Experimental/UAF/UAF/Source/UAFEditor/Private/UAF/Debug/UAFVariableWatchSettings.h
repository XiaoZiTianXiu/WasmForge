// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "Variables/UAFVariableScope.h"

#include "UAFVariableWatchSettings.generated.h"

// A named, collapsible grouping of watched variables.
USTRUCT()
struct FUAFVariableWatchGroupState
{
	GENERATED_BODY()

	UPROPERTY(Config)
	FString Name;

	UPROPERTY(Config)
	bool bExpanded = true;
};

// One watched variable. Stored by soft path, name and guid so the list can be restored without
// loading the owning asset, and can survive a rename that keeps the guid.
USTRUCT()
struct FUAFVariableWatchEntryState
{
	GENERATED_BODY()

	// Asset or native struct declaring the variable
	UPROPERTY(Config)
	FSoftObjectPath OwnerPath;

	UPROPERTY(Config)
	FName VariableName;

	// Invalid for variables that come from a native struct property rather than an asset entry
	UPROPERTY(Config)
	FGuid VariableGuid;

	// FAnimNextParamType round-tripped through ToString/FromString, which avoids storing a hard
	// reference to the type's enum, struct or class
	UPROPERTY(Config)
	FString Type;

	UPROPERTY(Config)
	EUAFVariableScope Scope = EUAFVariableScope::Internal;

	// Name of the containing group, empty when ungrouped
	UPROPERTY(Config)
	FString GroupName;

	UPROPERTY(Config)
	bool bOverrideEnabled = false;

	// Override value as exported text, so any watchable type persists without a bespoke schema
	UPROPERTY(Config)
	FString OverrideValue;
};

// The watch list for a single workspace asset.
USTRUCT()
struct FUAFVariableWatchWorkspaceState
{
	GENERATED_BODY()

	UPROPERTY(Config)
	FSoftObjectPath WorkspacePath;

	UPROPERTY(Config)
	TArray<FUAFVariableWatchGroupState> Groups;

	UPROPERTY(Config)
	TArray<FUAFVariableWatchEntryState> Entries;
};

// Persists the Variable Watch window's contents per workspace asset, so a debugging setup
// survives closing the editor rather than having to be rebuilt every session.
UCLASS(Config = EditorPerProjectUserSettings)
class UUAFVariableWatchSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// State for a workspace, or null when it has never been watched
	const FUAFVariableWatchWorkspaceState* FindWorkspaceState(const FSoftObjectPath& InWorkspacePath) const;

	// Replaces a workspace's state and writes the config. An empty state removes the entry so
	// the config does not accumulate a row per workspace ever opened.
	void SetWorkspaceState(const FSoftObjectPath& InWorkspacePath, const FUAFVariableWatchWorkspaceState& InState);

private:
	UPROPERTY(Config)
	TArray<FUAFVariableWatchWorkspaceState> Workspaces;
};
