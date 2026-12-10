// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "McpMetaTools.h"

#include "McpToolRegistry.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	/** Serialize an object to a single-line JSON string, matching FMcpServer::SendResponse. */
	FString SerializeCompact(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer, /*bCloseWriter=*/true);
		return Out;
	}

	/**
	 * A meta-tool failure, shaped like every other tool error on this wire: the text is a
	 * compact {"error":"<message>"} object (built through the JSON writer so the message is
	 * escaped) and isError is true.
	 */
	FMcpToolResult MakeErrorResult(const FString& Message)
	{
		TSharedRef<FJsonObject> ErrorObject = MakeShared<FJsonObject>();
		ErrorObject->SetStringField(TEXT("error"), Message);
		return FMcpToolResult::MakeResult(SerializeCompact(ErrorObject), /*bIsError=*/true);
	}

	TSharedRef<FJsonObject> MakeMetaStringProp(const FString& Description)
	{
		TSharedRef<FJsonObject> Prop = MakeShared<FJsonObject>();
		Prop->SetStringField(TEXT("type"), TEXT("string"));
		Prop->SetStringField(TEXT("description"), Description);
		return Prop;
	}

	TSharedRef<FJsonObject> MakeObjectProp(const FString& Description)
	{
		TSharedRef<FJsonObject> Prop = MakeShared<FJsonObject>();
		Prop->SetStringField(TEXT("type"), TEXT("object"));
		Prop->SetStringField(TEXT("description"), Description);
		return Prop;
	}

	/** Build an object schema from its properties and an optional `required` name list. */
	TSharedRef<FJsonObject> MakeObjectSchema(const TSharedRef<FJsonObject>& Properties, const TArray<FString>& RequiredNames)
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		Schema->SetObjectField(TEXT("properties"), Properties);
		if (RequiredNames.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> Required;
			Required.Reserve(RequiredNames.Num());
			for (const FString& Name : RequiredNames)
			{
				Required.Add(MakeShared<FJsonValueString>(Name));
			}
			Schema->SetArrayField(TEXT("required"), Required);
		}
		return Schema;
	}

	/**
	 * Presentation blurb for a toolset. The SET of toolsets always comes from the registry
	 * (single source); only the human-readable description lives here, and a toolset with no
	 * entry is still listed by name. Preconditions are surfaced so the catalog is actionable.
	 */
	FString ToolsetDescription(const FName Toolset)
	{
		static const TMap<FName, FString> Descriptions =
		{
			{ FName("trace-cpu"),     TEXT("CPU timing, frames, hitches, counters, and session metadata.") },
			{ FName("trace-gpu"),     TEXT("GPU queues, GPU frame time (union of GpuWork), busy/wait/idle time, frames over budget; start with trace_gpu_overview (requires trace_open include_gpu=true).") },
			{ FName("trace-logs"),    TEXT("Log message summary and filtered message listing.") },
			{ FName("trace-memory"),  TEXT("Memory overview, timeline, allocation growth by LLM tag, and resident memory per content package at a timepoint or as a time series over a range (attributes bytes to asset/package paths, so plugin memory under /PluginName/... can be summed, and group_by='mount' gives one curve per plugin). Requires trace_open include_memory=true.") },
			{ FName("trace-assets"),  TEXT("Async asset-loading requests (requires trace_open include_asset_loading=true).") },
			{ FName("trace-net"),     TEXT("NetProfiler bytes-on-wire, hitches, and huge-object analysis (requires trace_open include_net=true).") },
			{ FName("trace-verse"),   TEXT("VerseVM sampling: top Verse functions, per-function callers/callees, hot source lines, and sample density over time, from server traces captured with the verse channel (requires trace_open include_verse=true).") },
			{ FName("trace-export"),  TEXT("Raw streaming export of trace events to a file, mirroring the one-shot CLI export.") },
			{ FName("trace-objects"), TEXT("UObject snapshot: how many objects exist, of which classes, and the memory they account for. This is what a UEFN memory snapshot contains, so analyse one with these tools rather than trace-memory (requires trace_open include_objects=true).") },
			{ FName("trace-live"),    TEXT("Live trace control of running Unreal processes over MessageBus, in the daemon only (-mcp-proxy): trace_targets lists the processes that answer (editors, and game clients started with -messaging), with their process id once their session service has answered; trace_target_status reports one's trace state, settings and channels; trace_start starts a trace to a file on the target or to a trace server; trace_stop stops a trace however it started (and can load it); and trace_channels, trace_pause, trace_resume, trace_bookmark and trace_screenshot control it. Start a client you launch yourself with -messaging -InstanceId=<a new GUID> to find it by that id.") },
			{ FName("trace-session"), TEXT("The server and the loaded traces: server_info (version, build, process memory, the trace this conversation works on), trace_sessions (the loaded traces and their session_id, which any trace tool takes to work on a trace other than the current one) and trace_close (frees a loaded trace and its memory).") },
		};

		const FString* Found = Descriptions.Find(Toolset);
		return Found != nullptr ? *Found : FString();
	}
}

TArray<McpMetaTools::FMcpMetaToolInfo> McpMetaTools::GetMetaToolInfos()
{
	TArray<FMcpMetaToolInfo> Infos;
	Infos.Reserve(3);

	Infos.Add(FMcpMetaToolInfo{
		FName(ListToolsetsName),
		TEXT("List all available toolsets, one per line as '- name: description'."),
		MakeObjectSchema(MakeShared<FJsonObject>(), {}) });

	{
		TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
		Props->SetObjectField(TEXT("toolset_name"),
			MakeMetaStringProp(TEXT("Name of the toolset to describe. Use list_toolsets to see available names.")));
		Infos.Add(FMcpMetaToolInfo{
			FName(DescribeToolsetName),
			TEXT("Get each tool's description and JSON input schema for every tool in a toolset, keyed by tool name. Call before call_tool."),
			MakeObjectSchema(Props, { TEXT("toolset_name") }) });
	}

	{
		TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
		Props->SetObjectField(TEXT("toolset_name"),
			MakeMetaStringProp(TEXT("Optional. Name of the toolset containing the tool. Omit to call a top-level tool. Use list_toolsets to discover toolset names.")));
		Props->SetObjectField(TEXT("tool_name"),
			MakeMetaStringProp(TEXT("Name of the tool to call, without toolset prefix. Use describe_toolset to discover tool names and input schemas.")));
		Props->SetObjectField(TEXT("arguments"),
			MakeObjectProp(TEXT("Arguments to pass to the tool. Must match the tool's input schema. Defaults to an empty object.")));
		Infos.Add(FMcpMetaToolInfo{
			FName(CallToolName),
			TEXT("Call a tool by name. Provide toolset_name to call a toolset tool, or omit it to call a top-level tool. Use list_toolsets and describe_toolset to discover tools and their input schemas."),
			MakeObjectSchema(Props, { TEXT("tool_name") }) });
	}

	return Infos;
}

FMcpToolResult McpMetaTools::ListToolsets(const FMcpToolRegistry& Registry)
{
	FString Catalog;
	for (const FName& Toolset : Registry.GetToolsets())
	{
		Catalog += FString::Printf(TEXT("- %s"), *Toolset.ToString());

		const FString Description = ToolsetDescription(Toolset);
		if (!Description.IsEmpty())
		{
			Catalog += FString::Printf(TEXT(": %s"), *Description);
		}
		Catalog += TEXT("\n");
	}

	return FMcpToolResult::MakeResult(Catalog, /*bIsError=*/false);
}

FMcpToolResult McpMetaTools::DescribeToolset(const FMcpToolRegistry& Registry, const TSharedRef<FJsonObject>& Arguments)
{
	FString ToolsetName;
	if (!Arguments->TryGetStringField(TEXT("toolset_name"), ToolsetName) || ToolsetName.IsEmpty())
	{
		return MakeErrorResult(TEXT("Missing required parameter: toolset_name"));
	}

	// Checked against the registry's toolset set, not GetToolsInToolset, which cannot tell an
	// unknown toolset from a real-but-empty one.
	const FName ToolsetKey(*ToolsetName);
	const TArray<FName> Toolsets = Registry.GetToolsets();
	if (!Toolsets.Contains(ToolsetKey))
	{
		TArray<FString> Names;
		Names.Reserve(Toolsets.Num());
		for (const FName& Name : Toolsets)
		{
			Names.Add(Name.ToString());
		}
		return MakeErrorResult(FString::Printf(
			TEXT("Toolset '%s' not found. Available toolsets: %s"),
			*ToolsetName, *FString::Join(Names, TEXT(", "))));
	}

	// Match Epic's describe_toolset, which returns each tool's name, description, AND input schema
	// (ModelContextProtocolToolSearch.h: "all tool names, descriptions, and input schemas"). Keyed
	// by tool name, each value is { "description", "inputSchema" } so a tool-search client sees what
	// each tool does, not just its parameters, before choosing one to call_tool.
	TSharedRef<FJsonObject> Tools = MakeShared<FJsonObject>();
	for (const IMcpTool* Tool : Registry.GetToolsInToolset(ToolsetKey))
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("description"), Tool->GetDescription());
		Entry->SetObjectField(TEXT("inputSchema"), Tool->GetInputJsonSchema());
		Tools->SetObjectField(Tool->GetName().ToString(), Entry);
	}

	return FMcpToolResult::MakeResult(SerializeCompact(Tools), /*bIsError=*/false);
}

FMcpToolResult McpMetaTools::CallTool(const FMcpToolRegistry& Registry, FMcpToolContext& Context, const TSharedRef<FJsonObject>& Arguments)
{
	FString ToolName;
	if (!Arguments->TryGetStringField(TEXT("tool_name"), ToolName) || ToolName.IsEmpty())
	{
		return MakeErrorResult(TEXT("Missing required parameter: tool_name"));
	}

	const IMcpTool* Tool = Registry.FindByName(FName(*ToolName));
	if (Tool == nullptr)
	{
		// The three meta-tools are not registry entries, so a self-referential
		// call_tool(tool_name="call_tool") also lands here and is rejected as not found.
		return MakeErrorResult(FString::Printf(TEXT("Tool '%s' not found"), *ToolName));
	}

	// Wire-compatible toolset split (Epic FToolsetRegistryToolAdapterManager::DispatchToolCall):
	// a non-empty toolset_name scopes the lookup to that toolset; an omitted/empty one dispatches
	// only to a top-level tool.
	FString ToolsetName;
	const bool bHasToolset = Arguments->TryGetStringField(TEXT("toolset_name"), ToolsetName) && !ToolsetName.IsEmpty();
	const FName ToolToolset = Tool->GetToolset();
	if (bHasToolset)
	{
		if (ToolToolset != FName(*ToolsetName))
		{
			return MakeErrorResult(FString::Printf(
				TEXT("Tool '%s' is not in toolset '%s'"), *ToolName, *ToolsetName));
		}
	}
	else if (!ToolToolset.IsNone())
	{
		return MakeErrorResult(FString::Printf(
			TEXT("Tool '%s' belongs to toolset '%s'; pass toolset_name to call it"),
			*ToolName, *ToolToolset.ToString()));
	}

	// Arguments are optional and default to an empty object, so a tool's own required-param
	// check still fires (e.g. call_tool trace_open with no arguments returns the -32602
	// "missing file_path" protocol error, exactly as a direct tools/call would).
	TSharedRef<FJsonObject> InnerArguments = MakeShared<FJsonObject>();
	const TSharedPtr<FJsonObject>* ArgumentsField = nullptr;
	if (Arguments->TryGetObjectField(TEXT("arguments"), ArgumentsField) && ArgumentsField->IsValid())
	{
		InnerArguments = ArgumentsField->ToSharedRef();
	}

	// Return the inner result verbatim -- the whole point of call_tool's parity guarantee.
	return Tool->Run(Context, InnerArguments);
}
