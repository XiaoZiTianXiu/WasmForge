// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/NotNull.h"
#include "Misc/Optional.h"
#include "UObject/Object.h"

#include "ToolsetRegistry/ToolAccessMode.h"
#include "ToolsetRegistry/ToolsetJsonSchemaProperty.h"

#include "ToolsetRegistryManifest.generated.h"

USTRUCT()
struct FToolsetToolManifestEntry
{
	GENERATED_BODY()

	// NAME_None when the tool has no world-context parameter.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FName WorldContextParamName;

	// Per-function JSON schema (the {name, description, inputSchema, outputSchema} object).
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FToolsetJsonSchemaProperty JsonSchema;

	// Parameter names whose C++ default is null/None/empty. Dispatch lets the agent pass
	// null for these without raising a converter error.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	TSet<FName> NullableParams;

	// True when the source function carries meta=(AIRuntimeCallable). Tools without this
	// flag are editor-only and must not be registered when loading the manifest at cooked
	// runtime.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	bool bRuntimeCallable = false;

	// Authority the tool exercises, from meta=(AIAccessMode=...).
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	EToolAccessMode AccessMode = EToolAccessMode::Execute;

	// True when the tool runs on the object its "instance" argument names rather than on the
	// toolset's dispatch target (see IToolsetProvider::UsesInstanceArgument).
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	bool bTakesInstanceArgument = false;
};

USTRUCT()
struct FToolsetManifestEntry
{
	GENERATED_BODY()

	// The native UToolsetDefinition subclass this toolset wraps. Used at runtime to resolve
	// the CDO for ProcessEvent and to look up UFunctions via FindFunctionByName.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FSoftClassPath ToolsetClass;

	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FString Description;

	// Toolset-level schema (what the agent sees as the catalog entry for this toolset).
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FToolsetJsonSchemaProperty JsonSchema;

	// Keyed by UFunction name.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	TMap<FName, FToolsetToolManifestEntry> Tools;
};

UCLASS(MinimalAPI)
class UToolsetRegistryManifest : public UObject
{
	GENERATED_BODY()

public:
	// The module whose /Script/ package holds every toolset in Toolsets.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	FName ModuleName;

	// Keyed by FToolset::GetToolsetName.
	UPROPERTY(VisibleAnywhere, Category = "Toolset Registry Manifest")
	TMap<FName, FToolsetManifestEntry> Toolsets;

#if WITH_EDITOR
	//~ Begin UObject Interface
	virtual void OnCookEvent(UE::Cook::ECookEvent CookEvent, UE::Cook::FCookEventContext& CookContext) override;
	//~ End UObject Interface
#endif
};

namespace UE::ToolsetRegistry
{
	/// Returns whether ParamName on OwningFunction is allowed to receive null at dispatch.
	bool IsBakedParamNullable(const UFunction* OwningFunction, FName ParamName);

	/// Returns the module that keys ToolsetClass's cooked manifest: Module for a class in
	/// /Script/Module, whether the module belongs to a plugin or to the engine. NAME_None for a
	/// class outside /Script/ (Blueprint or Python), which cannot register in a cooked build.
	TOOLSETREGISTRY_API FName GetManifestModuleForClass(TNotNull<const UClass*> ToolsetClass);

	/// Removes tools without bRuntimeCallable from Entry and rewrites its catalog JSON to
	/// match. ToolsetName is the qualified "QualifierName.ClassName" the catalog uses.
	TOOLSETREGISTRY_API void FilterEntryToRuntimeCallable(FToolsetManifestEntry& Entry, const FString& ToolsetName);
}

#if WITH_EDITOR
namespace UE::ToolsetRegistry::Private
{
	/// Cooked builds carry a manifest for every module that registers a toolset with runtime-callable
	/// tools. Call on every registration of ToolsetClass, including re-registration after its class
	/// is reinstanced, since the reinstanced class may have gained runtime-callable tools.
	void ReportIfRuntimeToolset(TNotNull<const UClass*> ToolsetClass);
}
#endif
