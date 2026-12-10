// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "UObject/Object.h"

#include "UToolsetRegistry.generated.h"

#define UE_API TOOLSETREGISTRY_API

// Blueprint-accessible wrapper to allow queries against the AI Toolset Registry.
UCLASS(MinimalAPI)
class UToolsetRegistry : public UObject
{
	GENERATED_BODY()

public:
	UE_API UToolsetRegistry(const FObjectInitializer& ObjectInitializer);

	UE_API virtual int32 GetFunctionCallspace(UFunction* Function, FFrame* Stack) override;

	// Whether the toolset registry is available. Returns false when the ToolsetRegistry
	// module isn't loaded (e.g. very-early-boot or shutdown-late call sites).
	UFUNCTION(BlueprintCallable, Category="ToolsetRegistry")
	static UE_API bool IsAvailable();

	// Register a class implementing IToolsetProvider as a toolset.
	UFUNCTION(BlueprintCallable, Category="ToolsetRegistry")
	static UE_API void RegisterToolsetClass(
		UPARAM(meta=(MustImplement="/Script/ToolsetCore.ToolsetProvider"))
		TSubclassOf<UObject> InToolsetClass);

	// Does nothing. A toolset gets cooked-runtime support when it registers with AIRuntimeCallable tools.
	UE_DEPRECATED(6.0, "Cooked-runtime support is inferred from registered toolsets with AIRuntimeCallable tools; remove this call.")
	UFUNCTION(BlueprintCallable, Category="ToolsetRegistry", meta=(DeprecatedFunction, DeprecationMessage="Cooked-runtime support is inferred from registered toolsets with AIRuntimeCallable tools; remove this call."))
	static UE_API void EnableCookedRuntimeSupport(FName PluginName);

	// Unregister a class implementing IToolsetProvider as a toolset.
	UFUNCTION(BlueprintCallable, Category="ToolsetRegistry")
	static UE_API void UnregisterToolsetClass(
		UPARAM(meta=(MustImplement="/Script/ToolsetCore.ToolsetProvider"))
		TSubclassOf<UObject> InToolsetClass);

 	// Return whether a toolset class is already registered.
	UFUNCTION(BlueprintPure, Category="ToolsetRegistry")
	static UE_API bool IsToolsetClassRegistered(
		UPARAM(meta=(MustImplement="/Script/ToolsetCore.ToolsetProvider"))
		TSubclassOf<UObject> InToolsetClass);

 	// Return whether a toolset is already registered by name.
	UFUNCTION(BlueprintPure, Category="ToolsetRegistry")
	static UE_API bool IsToolsetRegistered(const FString& InToolsetName);

	// Execute a registered tool given a toolset and tool name as if it was being executed by an
	// AI assistant. If successful, the result's value is a JSON string containing the tool's
	// return value. If a failure occurs, the result will contain an error.
	//
	// Pass the enclosing tool call as ParentCall to dispatch a sub-tool: it inherits the parent's
	// cancellation token. Null makes this a standalone call, which is not cancellable.
	UFUNCTION(BlueprintCallable, Category="ToolsetRegistry")
	static UE_API UAsyncFunctionResultString* ExecuteTool(
		const FString& ToolsetName, const FString& ToolName, const FString& JsonInput,
		UAsyncFunctionResult* ParentCall = nullptr);

	// Get toolset JSON schema for a toolset class.
	// Meant for use while testing.
	UFUNCTION(BlueprintPure, Category="ToolsetRegistry")
	static UE_API FString GetToolsetJsonSchema(
		UPARAM(meta=(MustImplement="/Script/ToolsetCore.ToolsetProvider"))
		TSubclassOf<UObject> InToolsetClass);

	// Get JSON schemas for all registered toolsets.
	UFUNCTION(BlueprintPure, Category="ToolsetRegistry")
	static UE_API FString GetAllToolsetJsonSchemas();
};

namespace UE::ToolsetRegistry
{
	// Callback slot installed by ToolsetRegistryEditor's StartupModule. Called with the toolset's
	// /Script/ module each time a toolset with AIRuntimeCallable tools registers, including
	// registrations that happened before the slot was installed.
	TOOLSETREGISTRY_API void SetRuntimeToolsetModuleCallback(TFunction<void(FName)> Callback);
}

#undef UE_API
