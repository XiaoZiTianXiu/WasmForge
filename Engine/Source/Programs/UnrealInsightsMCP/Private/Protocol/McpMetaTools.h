// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "McpToolRegistry.h"

class FJsonObject;

/**
 * The three Epic-named meta-tools -- list_toolsets / describe_toolset / call_tool -- as a
 * synchronous, wire-compatible subset of Epic's ModelContextProtocol tool-search surface
 * (Engine ModelContextProtocol plugin, Private/ModelContextProtocolToolSearch.cpp). They
 * operate purely over an FMcpToolRegistry (plus a per-call FMcpToolContext for call_tool):
 *
 *   - list_toolsets    -> a text catalog, one "- <name>: <description>" line per toolset.
 *   - describe_toolset -> a JSON object mapping each tool in the named toolset to its
 *                        description and input schema. An empty/unknown toolset yields a
 *                        {"error":...} tool result.
 *   - call_tool        -> resolve a tool by name and return its result unchanged, so the
 *                        result/error shape is identical to a direct tools/call. A non-empty
 *                        toolset_name scopes the lookup to that toolset; an omitted/empty
 *                        toolset_name calls a top-level tool (trace_open).
 *
 * The excluded Epic surface -- async RequestId/OnComplete, CancelAsync, and output-schema-
 * driven media extraction -- is deliberately absent; the single-threaded stdio server needs
 * none of it.
 */
namespace McpMetaTools
{
	/** Epic-identical meta-tool names (wire-compatible; see ModelContextProtocolToolSearch.h). */
	inline constexpr TCHAR ListToolsetsName[] = TEXT("list_toolsets");
	inline constexpr TCHAR DescribeToolsetName[] = TEXT("describe_toolset");
	inline constexpr TCHAR CallToolName[] = TEXT("call_tool");

	/** A meta-tool's advertised name/description/input schema, consumed by tools/list. */
	struct FMcpMetaToolInfo
	{
		FName Name;
		FString Description;
		TSharedRef<FJsonObject> InputSchema;
	};

	/**
	 * The three meta-tool descriptors, in the order list_toolsets, describe_toolset, call_tool.
	 * This is the single source of the meta-tools' name/description/schema so the tool-search
	 * tools/list can advertise them without re-deriving anything.
	 */
	[[nodiscard]] TArray<FMcpMetaToolInfo> GetMetaToolInfos();

	/** list_toolsets: text catalog of every toolset (name + description) known to the registry. */
	[[nodiscard]] FMcpToolResult ListToolsets(const FMcpToolRegistry& Registry);

	/**
	 * describe_toolset: the description and input schema of every tool in Arguments->toolset_name,
	 * keyed by tool name. Missing/empty toolset_name or an unknown toolset returns a {"error":...}
	 * result.
	 */
	[[nodiscard]] FMcpToolResult DescribeToolset(const FMcpToolRegistry& Registry, const TSharedRef<FJsonObject>& Arguments);

	/**
	 * call_tool: resolve Arguments->tool_name (optionally scoped by Arguments->toolset_name) and
	 * run it with Arguments->arguments, returning its FMcpToolResult unchanged. This is what makes
	 * call_tool transport-identical to a direct tools/call, including a handler's per-tool -32602
	 * protocol errors (which propagate via FMcpToolResult::bProtocolError).
	 */
	[[nodiscard]] FMcpToolResult CallTool(const FMcpToolRegistry& Registry, FMcpToolContext& Context, const TSharedRef<FJsonObject>& Arguments);
}
