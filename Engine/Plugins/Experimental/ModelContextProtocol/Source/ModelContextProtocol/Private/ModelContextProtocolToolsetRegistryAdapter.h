// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolToolResults.h"
#include "Containers/Map.h"

namespace UE::ToolsetRegistry { struct FToolDescriptor; struct FToolsetJsonSchema; }
namespace UE::Tasks { class FCancellationToken; }

namespace UE::ModelContextProtocol::Private
{
	MODELCONTEXTPROTOCOL_API FModelContextProtocolToolResult MakeMcpResultFromToolsetJson(const FString& JsonString, const FString& ToolName, const TSharedPtr<FJsonObject>& OutputSchema, TOptional<EProtocolVersion> Version);
}

/**
 * Adapts a ToolsetRegistry tool to the IModelContextProtocolTool interface.
 * Bridges ToolsetRegistry tools into the MCP server
 */
struct FToolsetRegistryToolAdapter : IModelContextProtocolTool
{
	FToolsetRegistryToolAdapter(const FString& InToolName, const FString& InDescription, TSharedPtr<FJsonObject> InInputSchema, TSharedPtr<FJsonObject> InOutputSchema = nullptr, TSharedPtr<FJsonObject> InAnnotations = nullptr, bool bPublishOutputSchema = true);

	virtual FString GetName() const override { return ToolName; }
	virtual FString GetDescription() const override { return Description; }
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override { return InputSchema; }
	virtual TSharedPtr<FJsonObject> GetOutputJsonSchema() const override { return McpOutputSchema; }
	virtual TSharedPtr<FJsonObject> GetAnnotations() const override { return Annotations; }
	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete) override;
	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, UE::ModelContextProtocol::EProtocolVersion Version, const FResultCallback& OnComplete) override;
	virtual void CancelAsync(const FModelContextProtocolToolRequestId& RequestId) override;

private:
	void ExecuteToolAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, TOptional<UE::ModelContextProtocol::EProtocolVersion> Version, const FResultCallback& OnComplete);

	FString ToolName;
	FString Description;
	TSharedPtr<FJsonObject> InputSchema;
	TSharedPtr<FJsonObject> ToolsetOutputSchema;
	TSharedPtr<FJsonObject> McpOutputSchema;
	TSharedPtr<FJsonObject> Annotations;
	TMap<FModelContextProtocolToolRequestId, TSharedPtr<UE::Tasks::FCancellationToken>> CancellationSources;
};

/**
 * Registers and manages ToolsetRegistry tool adapters with the MCP module.
 * In eager mode (bEnableToolSearch = false), every toolset tool is registered as a native MCP tool at startup.
 * In tool-search mode (bEnableToolSearch = true), only list_toolsets, describe_toolsets, describe_tools, and call_tool are registered; toolset tools are dispatched through call_tool without being registered.
 */
struct FToolsetRegistryToolAdapterManager
{
	void Initialize();

	void Shutdown();

	/**
	 * Enumerates ToolsetRegistry tools and registers them with the MCP module.
	 * In eager mode, registers all tool adapters directly. In tool-search mode, registers list_toolsets, describe_toolsets, describe_tools, and call_tool for on-demand discovery and dispatch.
	 */
	void RegisterTools();

	/** Removes all previously registered adapter tools. Optionally broadcasts tools/list_changed. */
	void DeregisterTools(bool bBroadcast = true);

	/** Schedules a tools/list_changed broadcast to every connected client. */
	static void NotifyClientsToolsListChanged();

	/** True iff Initialize() successfully bound the OnToolsetRegistered subscription. If ToolsetRegistry
	 *  isn't loaded when Initialize runs, the subscription silently drops and every future toolset
	 *  registration becomes invisible to MCP -- callers rely on this to guard the load-order invariant. */
	bool IsToolsetRegistrySubscriptionBound() const { return OnToolsetRegisteredHandle.IsValid(); }

private:
	/** Parses a toolset schema, caches `outputSchema` by qualified name for tools that resolve to the supplying toolset, and (when `bRegisterAsAdapter`) creates + registers an `FToolsetRegistryToolAdapter` per tool. Returns the number of adapters registered. */
	int32 RegisterToolsFromSchema(const FString& ToolsetName, const UE::ToolsetRegistry::FToolsetJsonSchema& Schema, bool bRegisterAsAdapter);

	/** Returns a compact text listing of all toolsets (name + description). */
	FString GetToolsetCatalogText() const;

	/** Returns the full JSON schema for a named toolset, or an error. Callers must copy the shared registry schema before mutation. */
	TValueOrError<TSharedPtr<FJsonObject>, FString> GetToolsetSchema(const FString& ToolsetName) const;
	TMap<FString, TValueOrError<TSharedPtr<FJsonObject>, FString>> GetToolsetSchemas(const TArray<FString>& ToolsetNames, bool bIncludeSchemas) const;
	TMap<FString, TValueOrError<TSharedPtr<FJsonObject>, FString>> GetToolDescriptors(const TArray<FString>& ToolNames) const;

	/** Tool-search mode needs direct registry dispatch because its toolset tools have no native MCP registration. */
	TSharedPtr<IModelContextProtocolTool> ResolveToolsetTool(const FString& ToolsetName, const FString& ToolName) const;

	TArray<TSharedRef<FToolsetRegistryToolAdapter>> RegisteredAdapters;
	TArray<TSharedRef<IModelContextProtocolTool>> MetaTools;

	/** Tool-search adapters need cached output schemas because their tools have no native MCP registration. */
	TMultiMap<FString, TSharedPtr<FJsonObject>> CachedOutputSchemas;

	FDelegateHandle OnRefreshToolsHandle;
	FDelegateHandle OnGatherInstructionsHandle;
	FDelegateHandle OnToolsetRegisteredHandle;
	FDelegateHandle OnToolSearchEnabledChangedHandle;
};
