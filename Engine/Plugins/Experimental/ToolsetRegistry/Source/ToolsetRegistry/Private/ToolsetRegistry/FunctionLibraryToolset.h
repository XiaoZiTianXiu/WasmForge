// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Containers/Map.h"
#include "Dom/JsonObject.h"
#include "Misc/NotNull.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Templates/ValueOrError.h"
#include "UObject/Class.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"

#define UE_API TOOLSETREGISTRY_API

namespace UE::ToolsetRegistry
{
	class FObjectFunctionToolCall;

	// FToolset implementation driven by a baked FToolsetManifestEntry. The entry supplies
	// description, JSON schema, and per-param metadata; Entry.ToolsetClass resolves to the
	// IToolsetProvider implementer, of any base, only to look up UFunctions for
	// dispatch.
	class FFunctionLibraryToolset : public FToolset
	{
	public:

		UE_API explicit FFunctionLibraryToolset(FToolsetManifestEntry&& InEntry);

		// Builds the toolset for a provider class: baked from its metadata in the editor, looked up
		// in the plugin's cooked manifest otherwise. Returns null, having logged why, when the class
		// is not a usable toolset or describes no tools.
		[[nodiscard]] static UE_API TSharedPtr<FFunctionLibraryToolset> CreateForClass(
			TNotNull<UClass*> InToolsetClass);

		//~ Begin FToolset API
		// Returns the name of the toolset
		virtual FString GetToolsetName() const override
		{
			return ToolsetName;
		}

		// Returns the version of the toolset
		UE_API virtual FString GetToolsetVersion() const override;

		UE_API virtual bool IsValid() const override;
		//~End FToolset API

		// Returns the description of the toolset from the baked entry.
		virtual FString GetToolsetDescription() const override
		{
			return Entry.Description;
		}

		UE_API TArray<FString> GetToolNames() const;

		// Get qualified name for toolset class.
		static UE_API FString GetToolsetClassName(const UClass* InClass);

	protected:
		// Executes a tool with the given name and JSON input, returning a future with the JSON
		// output.
		UE_API virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context) override;

		// Returns the schema for the toolset, minus any tools the definition withholds.
		UE_API virtual FToolsetJsonSchema GetJsonSchemaInternal() const override;

		virtual const FToolsetManifestEntry* GetManifestEntry() const override
		{
			return &Entry;
		}

	private:
		// Baked metadata for this toolset. Drives description, schema, and per-tool atoms.
		FToolsetManifestEntry Entry;

		// Resolved from Entry.ToolsetClass at construction. Pin'd via TWeakObjectPtr so we
		// notice when live-coding reloads the class out from under us.
		TWeakObjectPtr<UClass> ToolsetClass;

		// Cached toolset name to allow unregistering even when the wrapped toolset class is no longer
		// available.
		FString ToolsetName;

		// Map of valid tool names to tool call objects.
		TMap<FString, TSharedPtr<FObjectFunctionToolCall>> Tools;

		// The object Tools is bound to, so a target that changed since the last call is noticed.
		TWeakObjectPtr<UObject> BoundDispatchTarget;

		// The object to dispatch tools on: the resolved instance under instance dispatch,
		// otherwise the class default object. Null when no instance exists yet.
		UE_API UObject* ResolveDispatchTarget() const;

		// Tool names withheld across every registered permission provider.
		UE_API TArray<FName> GetToolsToHide() const;

		// Build the Tools map from Entry.Tools, resolving each FName key to a UFunction* via
		// the toolset class.
		UE_API void GenerateToolCallObjects();
	};
}

#undef UE_API
