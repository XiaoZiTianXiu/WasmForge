// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetRegistryManifest.h"

class UObject;

#if WITH_EDITOR

namespace UE::ToolsetRegistry
{
	/// Bakes editor-only toolset metadata for the toolsets in ModuleName into a UToolsetRegistryManifest.
	///
	/// Walks the currently-registered toolsets, keeps those whose backing UClass lives in
	/// /Script/<ModuleName>, and captures the JSON schema + the metadata atoms that don't survive
	/// cook (function/parameter tooltips, parameter defaults, WorldContext param overrides). The
	/// module can belong to a plugin or to the engine.
	///
	/// Only toolsets explicitly registered via UToolsetRegistry::RegisterToolsetClass at bake
	/// time are included; unregistered UToolsetDefinition subclasses (e.g. test fixtures that
	/// were never registered, abstract intermediates) are omitted, matching what the live
	/// editor exposes to MCP.
	///
	/// Returns nullptr when the registry isn't available or no matching toolsets are registered.
	UToolsetRegistryManifest* BakeManifestForModule(
		FName ModuleName, UObject* Outer);

	/// Bakes (or returns cached) per-module manifest
	UToolsetRegistryManifest* GetOrBakeManifestForModule(FName ModuleName);
}

#endif // WITH_EDITOR
