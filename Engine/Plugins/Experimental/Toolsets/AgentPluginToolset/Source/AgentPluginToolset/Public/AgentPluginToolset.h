// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"

#include "AgentPluginToolset.generated.h"

#define UE_API AGENTPLUGINTOOLSET_API

namespace UE::AgentPluginToolset
{
	/** Applies one tool execution's working directory and optional agent plugin directory override to the current thread. */
	class FScopedExecutionSettings
	{
	public:
		UE_API FScopedExecutionSettings(const FString& WorkingDirectory, const TArray<FString>* AgentPluginDirectories);
		UE_API ~FScopedExecutionSettings();
		FScopedExecutionSettings(const FScopedExecutionSettings&) = delete;
		FScopedExecutionSettings& operator=(const FScopedExecutionSettings&) = delete;

	private:
		FString ScopedWorkingDirectory;
		TOptional<TArray<FString>> ScopedAgentPluginDirectories;
		const FString* PreviousWorkingDirectory;
		const TArray<FString>* PreviousAgentPluginDirectories;
	};
}

/// What kind of thing a discovered capability is.
UENUM(BlueprintType)
enum class EAgentPluginCapabilityType : uint8
{
	/// A configured Claude or Codex plugin, described by its manifest.
	Plugin,

	/// A workflow the model follows itself.
	Skill,

	/// A subagent definition that the model can delegate to.
	Agent,

	/// A CLAUDE.md or AGENTS.md file in the current working directory root. This passive context has no Reference.
	WorkspaceInstructions,
};

/// One discovered capability, as reported by ListCapabilities.
USTRUCT(BlueprintType)
struct FAgentPluginCapability
{
	GENERATED_BODY()

	/// Stable, unique identifier. Pass this to GetCapabilities.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString Id;

	/// What kind of capability this is.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	EAgentPluginCapabilityType Type = EAgentPluginCapabilityType::Skill;

	/// Description of what the capability does or when to use it.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString Description;

	/**
	 * How the capability is named where it is used, or empty when it has no such name.
	 * An agent carries the exact string its skills pass as 'subagent_type', for example
	 * '<plugin-name>:<agent-name>'. Plugin skills use the same namespace.
	 * Personal skills and agents use their bare names.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString Reference;
};

/// Instructions and source location for one capability, as reported by GetCapabilities.
USTRUCT(BlueprintType)
struct FAgentPluginCapabilityDetails
{
	GENERATED_BODY()

	/// What kind of capability this is.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	EAgentPluginCapabilityType Type = EAgentPluginCapabilityType::Skill;

	/// How the capability is named where it is used, or empty when it has no such name.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString Reference;

	/// Capability instructions. Plugins use a generated summary, while other capability types use their source file body.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString Instructions;

	/// The absolute directory that owns the capability. Relative file paths resolve against it.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString SourceDirectory;

	/// The absolute source file this capability was read from. A plugin carries its manifest path.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FString SourceFile;
};

/// The result of one ListCapabilities call.
USTRUCT(BlueprintType)
struct FAgentPluginCapabilityListResult
{
	GENERATED_BODY()

	/// Discovered capabilities, sorted by ID.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	TArray<FAgentPluginCapability> Capabilities;

	/// Bounded messages for rejected directories, manifests, or capability files, followed by a truncation message when required.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	TArray<FString> Warnings;
};

/// Async result for a capability listing.
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultAgentPluginCapabilityList : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "AgentPluginToolset")
	UE_API bool SetValue(const FAgentPluginCapabilityListResult& InValue);

	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FAgentPluginCapabilityListResult Value;
};

/// The result of one GetCapabilities call.
USTRUCT(BlueprintType)
struct FAgentPluginCapabilityDetailsResult
{
	GENERATED_BODY()

	/// Capability details keyed by capability ID.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	TMap<FString, FAgentPluginCapabilityDetails> Capabilities;

	/// Bounded messages for rejected directories, manifests, or capability files, followed by a truncation message when required.
	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	TArray<FString> Warnings;
};

/// Async result for capability details keyed by capability ID.
UCLASS(BlueprintType, MinimalAPI)
class UToolCallAsyncResultAgentPluginCapabilityDetails : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "AgentPluginToolset")
	UE_API bool SetValue(const FAgentPluginCapabilityDetailsResult& InValue);

	UPROPERTY(BlueprintReadOnly, Category = "AgentPluginToolset")
	FAgentPluginCapabilityDetailsResult Value;
};

namespace UE::AgentPluginToolset
{
	/// How a discovered manifest participates in the plugin directory.
	enum class EAgentPluginManifestStatus : uint8
	{
		Invalid,
		Unselected,
		Selected,
	};

	/// One manifest found in a plugin directory.
	struct FAgentPluginManifestSummary
	{
		/// Source label from the recognized manifest format.
		FString Source;

		/// Absolute path to the manifest file.
		FString FilePath;

		/// Declared plugin name, or empty when the manifest is invalid.
		FString PluginName;

		/// Selected supplies the directory's metadata and paths; Unselected is valid but has lower priority.
		EAgentPluginManifestStatus Status = EAgentPluginManifestStatus::Invalid;
	};

	/// One skill or agent found while previewing an agent plugin directory.
	struct FAgentPluginCapabilitySummary
	{
		FString Id;
		FString Reference;
		FString Description;
	};

	/**
	 * What the loader finds in one agent plugin directory. Settings user interfaces use this to preview that
	 * directory. Duplicate resolution across configured directories can change the final tool listing.
	 */
	struct FAgentPluginDirectoryPreview
	{
		/// False when the configured path is not a directory.
		bool bDirectoryExists = false;

		/// Manifests found in this directory, in selection priority order. At most one is selected.
		TArray<FAgentPluginManifestSummary> Manifests;

		/// Plugin name from the manifest the loader uses. Empty when no manifest is usable.
		FString PluginName;

		/// Plugin description from the manifest the loader uses.
		FString PluginDescription;

		/// Absolute skills directory the loader scans.
		FString SkillsDirectory;

		/// Absolute agents directory the loader scans.
		FString AgentsDirectory;

		/// Discovered skills, sorted by ID.
		TArray<FAgentPluginCapabilitySummary> Skills;

		/// Discovered agents, sorted by ID.
		TArray<FAgentPluginCapabilitySummary> Agents;

		/// Bounded actionable messages for rejected manifests, SKILL.md files, or agent files.
		TArray<FString> Warnings;
	};
}

/**
 * Reads Claude and Codex plugins, skills, and agents from configured directories, plus CLAUDE.md and AGENTS.md from the current working directory.
 * File edits appear on the next call. Configured directories are trusted instruction sources.
 */
UCLASS(BlueprintType, MinimalAPI)
class UAgentPluginToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Lists available capabilities from the current agent plugin directories and working directory.
	 * Discovery fails after 60 seconds. Warnings report rejected sources and discovery limits.
	 * Treat capability IDs as opaque values and pass them unchanged to GetCapabilities.
	 * Use an agent's Reference, not its ID, when a skill asks for a 'subagent_type'.
	 *
	 * @return Capabilities sorted by ID, plus bounded warnings for rejected directories, manifests, or files.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AgentPluginToolset")
	static UE_API UToolCallAsyncResultAgentPluginCapabilityList* ListCapabilities();

	/**
	 * Returns details for specific capabilities.
	 * Discovery fails after 60 seconds.
	 *
	 * @param CapabilityIds Capability IDs previously returned by ListCapabilities. Unknown IDs are omitted.
	 * @return Capability details keyed by ID, plus bounded warnings for rejected directories, manifests, or files.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "AgentPluginToolset")
	static UE_API UToolCallAsyncResultAgentPluginCapabilityDetails* GetCapabilities(const TArray<FString>& CapabilityIds);

	/**
	 * Replaces the application-wide agent plugin directory list. The application owns the list.
	 * Paths are normalized, made absolute, and deduplicated. No file is read here.
	 * A tool execution that has no override of its own scans this list.
	 */
	static UE_API void SetApplicationAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories);

	/// Returns the normalized application-wide agent plugin directory list.
	static UE_API TArray<FString> GetApplicationAgentPluginDirectories();

	/** Trims each path, converts it to an absolute normalized directory path, preserves input order, and removes duplicate paths. */
	static UE_API TArray<FString> NormalizeAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories);

	/**
	 * Scans one agent plugin directory and reports what the tools would find there, without configuring anything.
	 * Uses the same per-directory scan as ListCapabilities.
	 */
	static UE_API UE::AgentPluginToolset::FAgentPluginDirectoryPreview PreviewAgentPluginDirectory(const FString& AgentPluginDirectory, TFunction<bool()>&& IsCanceled = {});

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface
};

#undef UE_API
