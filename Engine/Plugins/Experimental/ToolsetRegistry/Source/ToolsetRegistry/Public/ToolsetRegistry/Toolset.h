// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"

#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"

#define UE_API TOOLSETREGISTRY_API

struct FToolsetManifestEntry;
class UFunction;

namespace UE::ToolsetRegistry
{
	bool IsBakedParamNullable(const UFunction* OwningFunction, FName ParamName);

	/// Base class for toolsets.
	class FToolset
	{
	public:
		UE_API FToolset();
		UE_API virtual ~FToolset();

		/// Executes a tool with the given name and JSON input.
		///
		/// @param ToolName Name of the tool to execute.
		/// @param JsonInput JSON argument(s) for the tool.
		/// @param Context Optional per-call context handed to the toolset.
		///
		/// @returns A future with the JSON output or an error string if it failed.
		UE_API TFuture<TValueOrError<FString, FString>> ExecuteTool(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context = {});

		/// Get the schema for the enabled tools in this toolset.
		/// Returns an empty schema if the toolset is disabled or has no enabled tools.
		UE_API FToolsetJsonSchema GetJsonSchema() const;

		/// Returns the name of the toolset
		virtual FString GetToolsetName() const = 0;

		/// Returns the version of the toolset
		virtual FString GetToolsetVersion() const = 0;

		/// Returns a description of what this toolset does and when it should be used.
		virtual FString GetToolsetDescription() const = 0;

		/// Whether this handler still refers to live backing state. An invalid handler is left
		/// out of Find() and of the generated schemas, and the next RegisterToolset under its
		/// name replaces it instead of being refused as a duplicate - so, unlike disabling a
		/// toolset, going invalid releases the registered name. The entry itself is not pruned:
		/// an invalid handler stays registered, and so stays referenced by the registry, until
		/// a replacement takes its place.
		virtual bool IsValid() const
		{
			return true;
		}

		/// Whether this toolset's tools answer a call that no host attributed to itself.
		/// True for most: a tool that acts on the editor does not care who asked.
		///
		/// False for a toolset whose every answer is drawn from the dispatching host's own
		/// state, reached through the id of the tool call that invoked it. A consumer that
		/// serves callers from outside that host - the editor's MCP server, whose clients
		/// dispatch unattributed calls - leaves such a toolset out of what it offers, since
		/// every tool in it could only refuse.
		virtual bool AnswersUnattributedCalls() const
		{
			return true;
		}

		/// Returns true if the toolset is enabled.
		UE_API bool IsEnabled() const;

		/// Enable or disable the toolset.
		UE_API void SetEnabled(bool bInEnabled);

		/// Set the block and allow filter patterns. Patterns enclosed in forward slashes
		/// (e.g., /^Fake.*/) are treated as regular expressions. All other patterns are matched
		/// as case-insensitive substrings. Block always takes precedence over the allow-list.
		/// Patterns that match the toolset name control whether the toolset itself is enabled.
		/// Patterns that don't match the toolset name are applied as per-tool filters.
		/// Passing empty arrays for both clears all filters.
		UE_API void SetNameFilters(
			const TArray<FString>& BlockPatterns, const TArray<FString>& AllowPatterns);

		/// Returns true if the given tool passes the per-tool block/allow filters.
		/// Tool name should be the fully-qualified tool name (e.g., "ToolsetName.ToolName").
		UE_API bool IsToolEnabled(const FString& FullToolName) const;

		/// Returns the full names of all tools in this toolset, ignoring per-tool filters
		/// and the enabled state of the toolset.
		UE_API TArray<FString> ListToolNames() const;

	protected:
		/// Executes a tool by name. Called by ExecuteTool() after enable checks pass.
		virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context) = 0;

		/// Get the schema for all tools in the toolset, before any filtering.
		virtual FToolsetJsonSchema GetJsonSchemaInternal() const = 0;

		/// Returns the baked manifest entry for this toolset, or null if the toolset isn't manifest-driven.
		/// Only accessible to the runtime null-check helper; callers outside the registry should not
		/// reach in directly. That helper finds the toolset by name, so a toolset registered in place
		/// of another one it forwards calls to must return the other's entry (see GetManifestEntryOf).
		virtual const FToolsetManifestEntry* GetManifestEntry() const { return nullptr; }

		/// Returns Other's manifest entry, for a toolset that forwards to Other.
		static const FToolsetManifestEntry* GetManifestEntryOf(const FToolset& Other)
		{
			return Other.GetManifestEntry();
		}

		friend bool UE::ToolsetRegistry::IsBakedParamNullable(const UFunction* OwningFunction, FName ParamName);

	private:
		/// Whether this toolset has been explicitly enabled or disabled via SetEnabled().
		bool bEnabled = true;

		/// Full names of disabled tools. Populated eagerly by SetNameFilters.
		/// An empty set means all tools are enabled (no filters active).
		TSet<FString> DisabledTools;
	};

}

#undef UE_API
