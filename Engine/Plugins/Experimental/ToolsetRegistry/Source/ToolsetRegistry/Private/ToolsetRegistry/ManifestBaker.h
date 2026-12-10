// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetRegistryManifest.h"

class UClass;
class UFunction;

#if WITH_METADATA
namespace UE::ToolsetRegistry
{
	/// Bakes a single UFunction into an FToolsetToolManifestEntry. Captures the per-function
	/// JSON schema and the per-parameter atoms (default value, world-context param name).
	/// Reads UFunction reflection metadata, which only exists in metadata-enabled builds;
	/// otherwise, the returned entry will be empty. Used by FToolsetManifestBaker and
	/// metadata-enabled programs, and by test helpers that build entries from arbitrary fixture
	/// UFunctions. Does NOT check AICallable.
	FToolsetToolManifestEntry BakeEntryForToolFunction(UFunction* Function);

	/// Bakes a single UToolsetDefinition subclass into an FToolsetManifestEntry by walking its
	/// AICallable UFunctions and reading their metadata. Same metadata-only semantics as
	/// BakeEntryForToolFunction; returns an empty entry (no Tools) if the class has no
	/// AICallable functions.
	TOOLSETREGISTRY_API FToolsetManifestEntry BakeEntryForToolsetClass(UClass* Class);

	/// The classes the manifest for ModuleName bakes: registered, non-abstract IToolsetProvider
	/// classes in /Script/<ModuleName>, ordered by toolset name. Empty when none are registered or
	/// the registry is not available.
	TOOLSETREGISTRY_API TArray<UClass*> CollectToolsetClassesForModule(FName ModuleName);
}
#endif
