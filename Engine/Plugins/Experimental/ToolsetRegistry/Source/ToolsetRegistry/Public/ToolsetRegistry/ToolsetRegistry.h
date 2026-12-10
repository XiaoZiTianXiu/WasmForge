// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Misc/Variant.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/ScriptInterface.h"
#include "UObject/WeakInterfacePtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"
#include "ToolsetRegistry/ToolsetPermissionProvider.h"

#define UE_API TOOLSETREGISTRY_API

class FToolsetRegistryModule;
class UClass;
class UObject;

namespace UE::ToolsetRegistry
{

	struct FToolsetRegistryTestFactory;

	// Descriptor for a tool within a toolset.
	struct FToolDescriptor
	{
		FString ToolsetName;
		FString ToolName;

		UE_API static TValueOrError<FToolDescriptor, FString> FromString(
			const FString& ToolsetAndToolName, bool LogErrors = false);
	};

	// Registry for AI toolsets. It registers, unregisters, finds, and executes tools from toolsets.
	// Production code can use FToolsetRegistry::Get() or Create().
	// UToolsetRegistrySubsystem exposes the process-wide registry for backward compatibility.
	// Tests use FToolsetRegistryTestFactory::CreateForTesting().
	class FToolsetRegistry {
	public:
		UE_API ~FToolsetRegistry();

		// Returns the process-wide registry, or nullptr if the ToolsetRegistry module
		// is not loaded (e.g. cooked builds or shutdown-late code paths). Callers
		// that previously checked UToolsetRegistrySubsystem availability should
		// null-check this pointer instead.
		UE_API static FToolsetRegistry* Get();

		UE_API static TSharedRef<FToolsetRegistry> Create();

		// Add a pattern to the block-list. Any toolset or tool whose name matches the pattern
		// will be treated as non-existent. Patterns enclosed in forward slashes
		// (e.g., /^Fake.*/) are treated as regular expressions. All other patterns are matched
		// as case-insensitive substrings.
		// Block always takes precedence over the allow-list.
		UE_API void AddBlockedName(const FString& Name);

		// Remove a pattern from the block-list. No-op if the pattern is not present.
		UE_API void RemoveBlockedName(const FString& Name);

		// Returns the current block-list patterns.
		UE_API const TArray<FString>& GetBlockedNames() const;

		// Add a pattern to the allow-list. Any toolset or tool whose name does not match these
		// patterns will be treated as non-existent. Patterns enclosed in forward slashes
		// (e.g., /^Fake.*/) are treated as regular expressions. All other patterns are matched
		// as case-insensitive substrings.
		// Block always takes precedence over the allow-list.
		UE_API void AddAllowedName(const FString& Name);

		// Remove a pattern from the allow-list. No-op if the pattern is not present.
		UE_API void RemoveAllowedName(const FString& Name);

		// Returns the current allow-list patterns.
		UE_API const TArray<FString>& GetAllowedNames() const;

		// Register a toolset handler. Returns true if registration was successful.
		UE_API bool RegisterToolset(TSharedPtr<FToolset> ToolsetHandler);

		// Unregister a toolset handler. Returns true if unregistration was successful.
		UE_API bool UnregisterToolset(TSharedPtr<FToolset> ToolsetHandler);

		// Register a toolset handler and record it as belonging to PluginName
		UE_API bool RegisterToolsetForPlugin(
			FName PluginName, TSharedPtr<FToolset> ToolsetHandler);

		// Unregister every toolset that was previously registered for PluginName
		UE_API void UnregisterToolsetsForPlugin(FName PluginName);

		// Find a registered toolset handler by name, and optionally log errors.
		UE_API TSharedPtr<FToolset> Find(
			const FString& ToolsetName, bool LogErrors = false, FString* ErrorMessage = nullptr);

		/// Execute a tool from a registered toolset handler.
		///
		/// @param ToolName Fully-qualified "ToolsetName.ToolName" of the tool to execute.
		/// @param JsonInput JSON object of the tool's input parameters.
		/// @param Context Optional per-call context handed to the owning toolset.
		/// @returns A future holding the tool's JSON result, or an error string if the tool could
		///   not be executed (for example, no such tool) or reported a failure.
		UE_API TFuture<TValueOrError<FString, FString>> ExecuteTool(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context = {});

		/// Execute a tool from a registered toolset handler.
		///
		/// @param ToolDescriptor Toolset and tool names of the tool to execute.
		/// @param JsonInput JSON object of the tool's input parameters.
		/// @param Context Optional per-call context handed to the owning toolset.
		/// @returns A future holding the tool's JSON result, or an error string if the tool could
		///   not be executed (for example, no such tool) or reported a failure.
		UE_API TFuture<TValueOrError<FString, FString>> ExecuteTool(
			const FToolDescriptor& ToolDescriptor, const FString& JsonInput,
			FToolCallContext Context = {});

		// Iterate all registered toolsets.
		UE_API void ForEachToolset(
			TFunctionRef<void(const FString& Name, const FToolset& Toolset)> Callback) const;

		// The schemas of all registered toolsets, omitting any toolset that describes nothing at all.
		// A toolset that describes itself but declares no tools is still included, so a caller that
		// cares about tools should check ListToolNames rather than assume a non-empty schema has any.
		// Use ToJsonArrayString for a transport that needs the whole set as text.
		UE_API TArray<FToolsetJsonSchema> GetToolsetJsonSchemas() const;
		
		// Delegate to be called when the toolset registry changes.
		DECLARE_MULTICAST_DELEGATE(FOnToolsetRegistryChanged);

		// Get the delegate for toolset registry changes.
		FOnToolsetRegistryChanged& OnToolsetRegistered()
		{
			return OnToolsetRegistryChanged;
		}

		// Delegate that listeners bind to add their own model instructions.
		DECLARE_MULTICAST_DELEGATE_OneParam(FOnGatherInstructions, TArray<FString>& /*OutInstructions*/);

		// Get the delegate that gathers model instructions.
		FOnGatherInstructions& OnGatherInstructions()
		{
			return OnGatherInstructionsDelegate;
		}

		// Returns the model instructions that every OnGatherInstructions listener adds.
		UE_API TArray<FString> GatherInstructions() const;

		// Register a custom JSON converter. AcceptedObjectClass is the class of object references the converter accepts,
		// null for a converter of other property types. Returns true if registration was successful.
		UE_API bool RegisterConverter(TSharedPtr<FToolsetJsonConverter> JsonConverter, const UClass* AcceptedObjectClass = nullptr);

		// Unregister a custom JSON converter. Returns true if unregistration was successful.
		UE_API bool UnregisterConverter(TSharedPtr<FToolsetJsonConverter> JsonConverter);

		// Returns the converter that handles the property. When several accept it, the one registered for the most
		// derived object class wins, so a converter for a subclass takes a field from a converter for its base.
		// Equal or unrelated classes keep registration order.
		UE_API TSharedPtr<FToolsetJsonConverter> GetConverterForProperty(
			TNotNull<const FProperty*> Property);

		// Register a permission provider for toolsets to consult. The caller must keep the provider alive,
		// and must unregister it before letting it go (Garbage Collected providers are only dropped lazily).
		// Returns false if null or already registered.
		UE_API bool RegisterToolsetPermissionProvider(const TScriptInterface<IToolsetPermissionProvider>& Provider);

		// Unregister a previously registered permission provider. Returns false if it wasn't found.
		UE_API bool UnregisterToolsetPermissionProvider(const TScriptInterface<IToolsetPermissionProvider>& Provider);

		// Returns every live registered permission provider.
		UE_API TArray<TScriptInterface<IToolsetPermissionProvider>> GetToolsetPermissionProviders() const;

	private:
		UE_API FToolsetRegistry();

		// Calls SetNameFilters on every registered toolset, then broadcasts OnToolsetRegistryChanged.
		// Called after any change to BlockedNames or AllowedNames, or to permission providers.
		void ApplyFiltersToAllToolsets();

		// Retire the toolset who are behing unloaded
		void OnCleanupUnloadingObjects(TArrayView<UObject*> UnloadingObjects);

		// Live coding replaces a class whose reflected layout changed, leaving any toolset built
		// on the old class permanently invalid. Rebuilds those from their replacement classes.
		void OnReloadReinstancingComplete();

		// Keyed old to new, as IReload reports them. Only toolsets that are registered and have
		// gone invalid are rebuilt; a replaced class nobody registered stays unregistered.
		void ReplaceReinstancedToolsets(const TMap<UClass*, UClass*>& ReinstancedClasses);

		// Cleanup permission providers that were garbage collected without being unregistered.
		// Returns whether any were dropped.
		bool CleanupGarbageCollectedPermissionProviders();

		// Removes this registry's binding from the provider's OnPermissionsChanged even if already
		// marked for GC.
		void UnbindPermissionProvider(const TWeakInterfacePtr<IToolsetPermissionProvider>& Provider);

		friend struct FToolsetRegistryTestFactory;
		friend class ::FToolsetRegistryModule;

		// Block-list pattern strings.
		TArray<FString> BlockedNames;

		// Allow-list pattern strings.
		TArray<FString> AllowedNames;

		// The set of registered toolset handlers.
		TMap<FString, TSharedPtr<FToolset>> ToolsetHandlers;

		// Tracks which toolset names were registered for each plugin via
		// RegisterToolsetForPlugin. Used by UnregisterToolsetsForPlugin to undo a plugin's
		// registrations without the caller tracking names.
		TMap<FName, TArray<FString>> PluginToRegisteredToolsets;

		struct FRegisteredConverter
		{
			TSharedPtr<FToolsetJsonConverter> Converter;
			// The class of object references the converter accepts, null for a converter of other property types.
			TWeakObjectPtr<const UClass> AcceptedObjectClass;
		};

		// The index of the converter registered under Name, INDEX_NONE when there is none.
		int32 IndexOfConverter(const FString& Name) const;

		// The registered converters, in registration order.
		TArray<FRegisteredConverter> JsonConverters;

		// The set of registered permission providers.
		TArray<TWeakInterfacePtr<IToolsetPermissionProvider>> PermissionProviders;

		// Callbacks to be called when the toolset registry changes.
		FOnToolsetRegistryChanged OnToolsetRegistryChanged;

		// Callbacks that add model instructions.
		FOnGatherInstructions OnGatherInstructionsDelegate;
	};

	// Stateless forwarder that dispatches every call to FToolsetRegistry::Get()
	// Needed for backwards compatibility since UToolsetRegistrySubsystem used to expose FToolsetRegistry by value as a public variable
	//
	// New code should prefer calling FToolsetRegistry::Get() directly; this wrapper
	// exists to keep existing Subsystem->ToolsetRegistry.Method() call sites compiling.
	struct FToolsetRegistrySingletonHandle
	{
		// Implicit conversion so existing call sites that bind the subsystem field to a
		// local FToolsetRegistry& keep compiling
		operator FToolsetRegistry&() const { return *FToolsetRegistry::Get(); }

		void AddBlockedName(const FString& Name) const { FToolsetRegistry::Get()->AddBlockedName(Name); }
		void RemoveBlockedName(const FString& Name) const { FToolsetRegistry::Get()->RemoveBlockedName(Name); }
		const TArray<FString>& GetBlockedNames() const { return FToolsetRegistry::Get()->GetBlockedNames(); }
		void AddAllowedName(const FString& Name) const { FToolsetRegistry::Get()->AddAllowedName(Name); }
		void RemoveAllowedName(const FString& Name) const { FToolsetRegistry::Get()->RemoveAllowedName(Name); }
		const TArray<FString>& GetAllowedNames() const { return FToolsetRegistry::Get()->GetAllowedNames(); }
		bool RegisterToolset(TSharedPtr<FToolset> ToolsetHandler) const { return FToolsetRegistry::Get()->RegisterToolset(ToolsetHandler); }
		bool UnregisterToolset(TSharedPtr<FToolset> ToolsetHandler) const { return FToolsetRegistry::Get()->UnregisterToolset(ToolsetHandler); }
		bool RegisterToolsetForPlugin(FName PluginName, TSharedPtr<FToolset> ToolsetHandler) const { return FToolsetRegistry::Get()->RegisterToolsetForPlugin(PluginName, ToolsetHandler); }
		void UnregisterToolsetsForPlugin(FName PluginName) const { FToolsetRegistry::Get()->UnregisterToolsetsForPlugin(PluginName); }
		TSharedPtr<FToolset> Find(const FString& ToolsetName, bool LogErrors = false, FString* ErrorMessage = nullptr) const { return FToolsetRegistry::Get()->Find(ToolsetName, LogErrors, ErrorMessage); }
		TFuture<TValueOrError<FString, FString>> ExecuteTool(const FString& ToolName, const FString& JsonInput, FToolCallContext Context = {}) const { return FToolsetRegistry::Get()->ExecuteTool(ToolName, JsonInput, MoveTemp(Context)); }
		TFuture<TValueOrError<FString, FString>> ExecuteTool(const FToolDescriptor& ToolDescriptor, const FString& JsonInput, FToolCallContext Context = {}) const { return FToolsetRegistry::Get()->ExecuteTool(ToolDescriptor, JsonInput, MoveTemp(Context)); }
		void ForEachToolset(TFunctionRef<void(const FString& Name, const FToolset& Toolset)> Callback) const { FToolsetRegistry::Get()->ForEachToolset(Callback); }
		TArray<FToolsetJsonSchema> GetToolsetJsonSchemas() const { return FToolsetRegistry::Get()->GetToolsetJsonSchemas(); }
		FToolsetRegistry::FOnToolsetRegistryChanged& OnToolsetRegistered() const { return FToolsetRegistry::Get()->OnToolsetRegistered(); }
		bool RegisterConverter(TSharedPtr<FToolsetJsonConverter> JsonConverter, const UClass* AcceptedObjectClass = nullptr) const { return FToolsetRegistry::Get()->RegisterConverter(JsonConverter, AcceptedObjectClass); }
		bool UnregisterConverter(TSharedPtr<FToolsetJsonConverter> JsonConverter) const { return FToolsetRegistry::Get()->UnregisterConverter(JsonConverter); }
		TSharedPtr<FToolsetJsonConverter> GetConverterForProperty(TNotNull<const FProperty*> Property) const { return FToolsetRegistry::Get()->GetConverterForProperty(Property); }
	};

}

#undef UE_API
