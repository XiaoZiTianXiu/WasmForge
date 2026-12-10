// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::ForeignContent
{
	// Discover a foreign engine's Content/ dir and remap the /Engine/ mount point
	// to it, so LoadPackage and AssetRegistry scans can resolve /Engine/* packages
	// when this binary has no Engine/Content/ directory of its own (i.e. an
	// exported standalone UnrealConsole install). Discovery order:
	//   1. AssetInput hint (a filesystem path that lives under some .../Engine/Content/)
	//   2. Explicit -enginedir=<path> on the command line
	//   3. Walk up from -projectdir= looking for a sibling Engine/Content
	//
	// No-op when this binary already has its own Engine/Content/ next to it
	// (in-tree dev builds, full-engine standalone installs).
	//
	// Safe to call repeatedly: remapping to the same target is a no-op; remapping
	// to a different target unregisters the previous foreign mount first.
	void MaybeRemapEngineMountPoint(const FString& AssetInput = FString());

	// Re-mount /Game/ to the foreign project's Content/ dir (FPaths::ProjectContentDir(),
	// resolved from -projectdir=). Companion to MaybeRemapEngineMountPoint for the project's
	// own content.
	//
	// The /Game mount is registered once, lazily, by FLongPackagePathsSingleton, which
	// captures FPaths::ProjectContentDir() at construction. A compiled-in project module's
	// static initializer can construct that singleton before main() applies -projectdir=,
	// freezing /Game to a binary-relative default. In-tree that default coincides with the
	// real project tree (so it works); in a relocated standalone export it points into the
	// export's contentless tree and every /Game/* load fails. Unlike /Engine, nothing else
	// corrects it.
	//
	// No-op when this binary has its own Engine/Content/ (in-tree / full-engine builds, which
	// already resolve /Game correctly) and when -projectdir= is absent. Idempotent.
	void MaybeRemapGameMountPoint();

	// Discover a plugin's .uplugin by name in <project>/Plugins/ and <engine>/Plugins/
	// (fast path on conventional layouts, BFS fallback) and register its
	// /<PluginName>/ content mount.
	//
	// Returns true on success — including the case where the plugin has no
	// Content dir (pure-module plugins). Returns false only when the .uplugin
	// itself can't be located. Idempotent: re-mounting the same plugin is a
	// cheap cache hit.
	//
	// OutMountedPlugins, if non-null, gets the plugin name appended when this
	// call actually registers a new mount (skipped on cache hit / no-Content
	// plugins). Used by the daemon's `mount-plugin` response.
	bool TryMountPluginByName(const FString& PluginName, FString& OutError,
		TArray<FString>* OutMountedPlugins = nullptr);

	// Record that a plugin's content was mounted through some other mechanism
	// (e.g. UnrealConsole's startup IPluginManager pass, which calls
	// FPackageName::RegisterMountPoint directly). Updates the positive cache
	// so subsequent TryMountPluginByName calls for this name short-circuit
	// rather than running BFS discovery. Does NOT call RegisterMountPoint
	// itself — the caller is responsible for that.
	void MarkPluginMounted(const FString& PluginName, const FString& AbsContentDir);
}
