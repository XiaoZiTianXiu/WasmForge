// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolSession.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Templates/ValueOrError.h"

#include <atomic>

namespace UE::ModelContextProtocol
{
	inline constexpr TCHAR ListToolsetsName[] = TEXT("list_toolsets");
	inline constexpr TCHAR DescribeToolsetsName[] = TEXT("describe_toolsets");
	inline constexpr TCHAR DescribeToolsName[] = TEXT("describe_tools");
	inline constexpr TCHAR CallToolName[] = TEXT("call_tool");
}

/** Callback: returns a text listing of all available toolsets (name + description). */
using FListToolsetsDelegate = TFunction<FString()>;

using FDescribeResults = TMap<FString, TValueOrError<TSharedPtr<FJsonObject>, FString>>;

using FDescribeToolsetsDelegate = TFunction<FDescribeResults(const TArray<FString>& ToolsetNames, bool bIncludeSchemas)>;
using FDescribeToolsDelegate = TFunction<FDescribeResults(const TArray<FString>& ToolNames)>;

/** Toolset dispatch stays with the adapter because these tools are not registered in the MCP module. */
using FResolveToolsetToolDelegate = TFunction<TSharedPtr<IModelContextProtocolTool>(const FString& ToolsetName, const FString& ToolName)>;

/**
 * Lists all available toolsets with their names and descriptions.
 * Use this to discover what toolsets are available before describing or calling their tools.
 */
struct FListToolsetsTool : IModelContextProtocolTool
{
	explicit FListToolsetsTool(FListToolsetsDelegate InDelegate);

	virtual FString GetName() const override { return UE::ModelContextProtocol::ListToolsetsName; }
	virtual FString GetDescription() const override { return TEXT("List all available toolsets with names and descriptions."); }
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual TSharedPtr<FJsonObject> GetAnnotations() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;

private:
	FListToolsetsDelegate ListDelegate;
};

/**
 * Returns detailed information about one or more toolsets, including all tool names,
 * descriptions, and optional schemas. Use describe_tools to get individual tool schemas.
 */
struct FDescribeToolsetsTool : IModelContextProtocolTool
{
	explicit FDescribeToolsetsTool(FDescribeToolsetsDelegate InDelegate);

	virtual FString GetName() const override { return UE::ModelContextProtocol::DescribeToolsetsName; }
	virtual FString GetDescription() const override
	{
		return TEXT("Get detailed information about one or more toolsets, including tool names and descriptions. Schemas are omitted by default. Set include_schemas to true to include input and output schemas, or use describe_tools for individual tools. Returns {\"toolsets\": {name: schema}, \"errors\": {name: message}}.");
	}
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual TSharedPtr<FJsonObject> GetAnnotations() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;

private:
	FDescribeToolsetsDelegate DescribeDelegate;
};

struct FDescribeToolsTool : IModelContextProtocolTool
{
	explicit FDescribeToolsTool(FDescribeToolsDelegate InDelegate);

	virtual FString GetName() const override { return UE::ModelContextProtocol::DescribeToolsName; }
	virtual FString GetDescription() const override { return TEXT("Get complete schemas for the listed tools. Use ToolsetName.ToolName for toolset tools, or a bare name for a top-level MCP tool. Returns {\"tools\": {name: descriptor}, \"errors\": {name: message}}."); }
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual TSharedPtr<FJsonObject> GetAnnotations() const override;
	virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override;

private:
	FDescribeToolsDelegate DescribeDelegate;
};

/**
 * Calls a single tool by name without registering it as a native MCP tool.
 * Provide toolset_name to call a tool inside a toolset; omit it to call a top-level MCP tool.
 * Use list_toolsets, describe_toolsets, and describe_tools to discover available tools and their input schemas.
 */
struct FCallTool : IModelContextProtocolTool
{
	explicit FCallTool(FResolveToolsetToolDelegate InDelegate);

	virtual FString GetName() const override { return UE::ModelContextProtocol::CallToolName; }
	virtual FString GetDescription() const override
	{
		return TEXT("Call a tool by name. Provide toolset_name to call a toolset tool, or omit it to call a top-level MCP tool. Use list_toolsets, describe_toolsets, and describe_tools to discover available tools and their input schemas.");
	}
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete) override;
	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, UE::ModelContextProtocol::EProtocolVersion Version, const FResultCallback& OnComplete) override;
	virtual void CancelAsync(const FModelContextProtocolToolRequestId& RequestId) override;
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;

private:
	void DispatchToolAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, TOptional<UE::ModelContextProtocol::EProtocolVersion> Version, const FResultCallback& OnComplete);

	FResolveToolsetToolDelegate ResolveToolsetTool;
	struct FActiveTool
	{
		explicit FActiveTool(const TSharedPtr<IModelContextProtocolTool>& InTool) : Tool(InTool) {}

		TSharedPtr<IModelContextProtocolTool> Tool;
		std::atomic<bool> CancellationAllowed{true};
	};
	TMap<FModelContextProtocolToolRequestId, TSharedRef<FActiveTool, ESPMode::ThreadSafe>> ActiveTools;
};
