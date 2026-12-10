// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModelContextProtocolVersion.h"

#include "Modules/ModuleManager.h"

struct IModelContextProtocolResourceProvider;
struct IModelContextProtocolTool;

#define UE_API MODELCONTEXTPROTOCOL_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogModelContextProtocol, Log, All);

namespace UE::ModelContextProtocol
{
	static constexpr const TCHAR* JsonRpcVersion = TEXT("2.0");

	static constexpr uint32 DefaultServerPort = 8000;
	static constexpr const TCHAR* DefaultServerUrlPath = TEXT("/mcp");
	static constexpr const TCHAR* DefaultServerName = TEXT("unreal-mcp");

	/** Formats the MCP server URL from a port and URL path (e.g. (8000, "/mcp") -> "http://127.0.0.1:8000/mcp"). */
	inline FString FormatServerUrl(uint32 Port, const FString& UrlPath)
	{
		return FString::Printf(TEXT("http://127.0.0.1:%u%s"), Port, *UrlPath);
	}

	/** Tool name validation result per MCP spec (2025-11-25). */
	enum class EToolNameValidation : uint8
	{
		Valid,
		Empty,
		ExceedsMaxLength,
		InvalidCharacters
	};

	/**
	 * Validates a tool name per MCP spec (2025-11-25) tool name rules.
	 * Names SHOULD be 1-128 chars using only A-Z, a-z, 0-9, underscore, hyphen, and dot.
	 * @see https://modelcontextprotocol.io/specification/2025-11-25/server/tools#tool-names
	 */
	UE_API EToolNameValidation ValidateToolName(const FString& ToolName);

	static constexpr const TCHAR* PODWrapperResultPropertyName = TEXT("result");

	static constexpr const TCHAR* ContentTypeEventStream = TEXT("text/event-stream");

	// CVars
	UE_API extern bool bWrapPODResultsInObject;
	UE_API extern bool bAudioResultOggFormat;
	UE_API extern float ProgressIntervalSeconds;
	UE_API extern int32 PaginationPageSize;

	// Default for IsToolSearchEnabled() and UModelContextProtocolSettings::bEnableToolSearch.
	static constexpr bool DefaultToolSearchEnabled = true;

	// Controls how the ToolsetRegistry adapter surfaces toolset tools. When true
	// (default), the adapter registers only the list_toolsets / describe_toolsets /
	// describe_tools / call_tool meta-tools and dispatches toolset tools on demand through call_tool.
	// When false, every toolset tool is registered as a native MCP tool at startup.
	// Returns DefaultToolSearchEnabled if no provider is installed.
	UE_API bool IsToolSearchEnabled();

	// Installs a getter consulted by IsToolSearchEnabled(). Downstream modules that own
	// a live setting (project settings CDO, cvar, etc.) install one so IsToolSearchEnabled
	// reads the current value on every call instead of a stale snapshot. Pass an empty
	// TFunction to clear; IsToolSearchEnabled then returns DefaultToolSearchEnabled.
	UE_API void SetToolSearchEnabledProvider(TFunction<bool()> Provider);

	DECLARE_MULTICAST_DELEGATE(FOnToolSearchEnabledChanged);
	UE_API FOnToolSearchEnabledChanged& OnToolSearchEnabledChanged();
}

#undef UE_API
