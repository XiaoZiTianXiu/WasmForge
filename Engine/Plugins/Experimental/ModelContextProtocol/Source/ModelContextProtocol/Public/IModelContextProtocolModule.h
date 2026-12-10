// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModelContextProtocol.h"
#include "Modules/ModuleManager.h"

class FModelContextProtocolServer;
class IAnalyticsProviderET;
struct FAnalyticsEventAttribute;
struct IModelContextProtocolResourceProvider;
struct IModelContextProtocolTool;

#define UE_API MODELCONTEXTPROTOCOL_API


class IModelContextProtocolModule : public IModuleInterface
{
public:

	[[nodiscard]] UE_API static IModelContextProtocolModule* Get();
	[[nodiscard]] UE_API static IModelContextProtocolModule& GetChecked();

	/** Returns current list of registered tools being served */
	virtual const TArray<TSharedRef<IModelContextProtocolTool>>& GetTools() const = 0;

	/**
	 * Find tool by name (case-insensitive)
	 * @see IModelContextProtocolTool::GetName
	 */
	[[nodiscard]] virtual TSharedPtr<IModelContextProtocolTool> FindTool(const FString& ToolName) const = 0;

	/**
	 * Add tool to server, ensuring no tool is already registered by the same name (case-insensitive).
	 * Note: Tool providers *should* listen for OnRefreshTools to re-add tools. 
	 * @see IModelContextProtocolTool::GetName
	 * @return true if the tool was successfully registered, false if there is already a tool by this name being served.
	 */
	virtual bool AddTool(const TSharedRef<IModelContextProtocolTool>& Tool) = 0;

	/**
	 * Remove Tool from server (by pointer)
	 * @param Tool	The tool to remove
	 * @return true if Tool was found and removed from the collection, false if Tool wasn't found in the collection.
	 */	
	virtual bool RemoveTool(const TSharedRef<IModelContextProtocolTool>& Tool) = 0;

	DECLARE_MULTICAST_DELEGATE(FOnRefreshTools);
	
	/**
	 * @return	A multicast delegate which is executed whenever the ModelContextProtocol.RefreshTools console command is run to release all current
	 *			tools and rebuild tool registrations.
	 */
	virtual FOnRefreshTools& OnRefreshTools() = 0;

	/**
	 * Called by ModelContextProtocol.RefreshTools console command. Releases all currently registered tools and broadcasts OnRefreshTools for tool
	 * providers to re-add tools.
	 */
	virtual void RefreshTools() = 0;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnGatherInstructions, TArray<FString>& /*OutInstructions*/);

	/**
	 * @return	A multicast delegate which is executed on each MCP initialize request. Listeners add their own model instructions, which the server
	 *			joins into the initialize result's `instructions` field. Clients receive the instructions once, at initialize.
	 *			initialize is also served while an editor modal dialog is open or a slow task runs, so listeners can run inside either:
	 *			only gather text, and don't open dialogs or change editor state.
	 */
	virtual FOnGatherInstructions& OnGatherInstructions() = 0;

	/** Broadcasts OnGatherInstructions and returns the model instructions that every listener adds. */
	[[nodiscard]] virtual TArray<FString> GatherInstructions() const = 0;

	/** Returns the MCP server instance, or nullptr if not created. */
	[[nodiscard]] virtual FModelContextProtocolServer* GetServer() = 0;

	// `Server` affix here disambiguates from other subsystems on this facade (tools, resources, analytics).

	/** Creates and starts the MCP HTTP server on the specified port and URL path. Callers resolve the port and path explicitly (typically via UE::ModelContextProtocol::GetServerPortNumber / GetServerUrlPath) so configured settings are never silently bypassed. */
	virtual void StartServer(uint32 Port, const FString& UrlPath) = 0;

	/** Starts the server if enabled by settings or the command line, leaving a running server untouched. Applications using bAutoStartServerExternallyManaged need to call this by themselves. */
	virtual void AutoStartServer() = 0;

	/** Stops and destroys the MCP HTTP server. */
	virtual void StopServer() = 0;

	/**
	 * Sets the analytics provider used to record MCP telemetry events.
	 * A strong reference to the provider is held until a new or null provider is set.
	 * @param AnalyticsProvider The provider to use, or nullptr to clear.
	 */
	virtual void SetAnalyticsProvider(const TSharedPtr<IAnalyticsProviderET>& AnalyticsProvider) = 0;

	/**
	 * @return The currently installed analytics provider, or nullptr if none is set.
	 */
	[[nodiscard]] virtual TSharedPtr<IAnalyticsProviderET> GetAnalyticsProvider() const = 0;

	/**
	 * Sets the namespace prepended (with "." separator) to all MCP analytics event names.
	 * Default is "ModelContextProtocol". Pass an empty string to emit events without a prefix.
	 */
	virtual void SetAnalyticsEventNamespace(const FString& Namespace) = 0;

	/**
	 * @return A copy of the current analytics event namespace.
	 *         Returned by value so callers don't hold a reference across racing Set calls.
	 */
	[[nodiscard]] virtual FString GetAnalyticsEventNamespace() const = 0;

	/**
	 * Records an MCP analytics event via the currently installed provider. No-op if no provider is set.
	 * The event name is prepended with the namespace returned by GetAnalyticsEventNamespace.
	 */
	virtual void RecordAnalyticsEvent(const FString& EventName, const TArray<FAnalyticsEventAttribute>& Attributes) = 0;

	/**
	 * Returns current list of registered resource providers.
	 * @see AddResourceProvider, FindResourceProvider
	 */
	virtual const TArray<TSharedRef<IModelContextProtocolResourceProvider>>& GetResourceProviders() const = 0;

	/**
	 * Add a resource provider.
	 * Subsequent MCP resources/list commands will call upon this provider to list resources in response.
	 * @param ResourceProvider The provider to register.
	 */
	virtual void AddResourceProvider(const TSharedRef<IModelContextProtocolResourceProvider>& ResourceProvider) = 0;

	/**
	 * Remove / deregister resource provider.
	 * @param ResourceProvider The provider to remove / de-register.
	 * @return true if ResourceProvider was found and deregistered, false if ResourceProvider wasn't registered.
	 */	
	virtual bool RemoveResourceProvider(const TSharedRef<IModelContextProtocolResourceProvider>& ResourceProvider) = 0;
};

#undef UE_API
