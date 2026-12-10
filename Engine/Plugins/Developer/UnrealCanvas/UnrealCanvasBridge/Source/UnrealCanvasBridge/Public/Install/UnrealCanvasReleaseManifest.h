// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

namespace UE::UnrealCanvasBridge
{
	/** One platform's entry in the release manifest. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasPlatformAsset
	{
		/** Depot filename, constant across releases (e.g. "<ServerName>-windows-x64.zip"). */
		FString Zip;

		/** Lowercase hex sha256 of the zip, 64 chars. Validated at parse time. */
		FString Sha256;

		/** Version-stamped release asset name the zip came from. Traceability only. */
		FString SourceAsset;

		/** Zip size in bytes. */
		int64 Size = 0;
	};

	/** One platform's entry for a Stage-2 asset. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasAssetPlatform
	{
		/** Upstream download URL. Anonymously fetchable, by manifest policy. */
		FString Url;

		/** Lowercase hex sha256 of the download, 64 chars. Validated at parse time. */
		FString Sha256;

		/** Download size in bytes. Shown at consent time and used to weight progress. */
		int64 Size = 0;

		/** Install path relative to the item's root. Never absolute, never contains "..". */
		FString Dest;

		/** Archive kind only. Read from the nested "extract" object, flattened here
		 *  because nothing outside parsing cares that the two travel together. */
		int32 StripComponents = 0;
		TArray<FString> Keep;
	};

	/** One downloadable Stage-2 asset: ffmpeg, an AI model, and so on. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasAssetItem
	{
		/** Stable identifier. This is what --only names, and what consent records. */
		FString Id;

		/** Shown in the consent dialog. */
		FString Label;
		FString Summary;

		/** Id of the FUnrealCanvasAssetGroup the consent dialog offers this item in.
		 *  Empty in manifests that predate groups, where the item is a choice of its own. */
		FString Group;

		/** SPDX expression, shown in the consent dialog. Empty when the manifest names none. */
		FString License;

		/** Page holding the license text, which the consent dialog links. Always https:
		 *  the parser drops any other value rather than hand the OS a scheme to launch. */
		FString LicenseUrl;

		/** "local" (under the Assets root) or "shared" (under the AI models root). */
		FString Scope;

		/** "file" (download in place) or "archive" (download and extract). */
		FString Kind;

		/** Keyed by platform, or by the single key "all" when one download serves
		 *  every platform. Mixing "all" with a specific key is rejected at parse. */
		TMap<FString, FUnrealCanvasAssetPlatform> Platforms;

		/** Descriptor for the given platform, falling back to the "all" entry.
		 *  Null when this item is not offered on that platform. */
		const FUnrealCanvasAssetPlatform* FindPlatform(const FString& PlatformKey) const;
	};

	/** Stage-2 items offered as one choice: everything one feature needs, such as a
	 *  model's weights and the code that runs them. */
	struct FUnrealCanvasAssetGroup
	{
		FString Id;
		FString Label;
		FString Summary;

		/** Page about the feature, which the consent dialog links. Empty when the manifest
		 *  names none. Always https, as an item's LicenseUrl is. */
		FString InfoUrl;
	};

	/** Parsed release manifest. Only schema 1 is accepted. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasReleaseInfo
	{
		/** git describe output at build time, e.g. "v0.9.0". Names the install folder. */
		FString Version;

		/** Server Cargo semver, e.g. "0.9.0". Checked against the plugin's
		 *  supported range before an install is offered. */
		FString ServerVersion;

		/** ISO 8601 commit date. */
		FString CommitDate;

		/** Keyed by platform: "windows-x64", "macos-arm64", "linux-x64". */
		TMap<FString, FUnrealCanvasPlatformAsset> Platforms;

		/** Optional Stage-2 downloads offered alongside the server. Empty when the
		 *  manifest carries no "assets" block, which every release up to v0.9.0
		 *  does — an absent block is valid, not a parse failure. */
		TArray<FUnrealCanvasAssetItem> Assets;

		/** The "assets" block's groups, in manifest order. Empty in manifests that predate them. */
		TArray<FUnrealCanvasAssetGroup> AssetGroups;

		/** Asset for the given platform key, or nullptr when the manifest omits it. */
		const FUnrealCanvasPlatformAsset* FindPlatform(const FString& PlatformKey) const;

		/** Stage-2 item by id, or nullptr. */
		const FUnrealCanvasAssetItem* FindAsset(const FString& Id) const;

		/** Stage-2 group by id, or nullptr. */
		const FUnrealCanvasAssetGroup* FindAssetGroup(const FString& Id) const;
	};

	/** Manifest platform key for the running platform, or empty on an unsupported one. */
	UNREALCANVASBRIDGE_API FString GetRunningPlatformKey();

	/**
	 * Filename of the server binary inside a build folder: ServerExeName on
	 * Windows, ServerName everywhere else.
	 *
	 * Lives beside GetRunningPlatformKey deliberately. These two were the whole
	 * non-Windows gate: the platform key decided whether an install was ever
	 * offered, and two copies of this filename decided whether the result was
	 * discovered afterwards. Keeping them adjacent means adding a platform is one
	 * edit in one file rather than three that must agree. The bootstrap's
	 * SERVER_BINARY_NAMES is the fourth copy, on the Python side.
	 */
	UNREALCANVASBRIDGE_API const TCHAR* GetServerExecutableName();

	/**
	 * <VersionFolderPath>/<ServerName>[.exe].
	 *
	 * Both version discovery and the launcher resolve the binary through this, so
	 * they cannot disagree about what makes a folder a build.
	 */
	UNREALCANVASBRIDGE_API FString GetServerExecutablePath(const FString& VersionFolderPath);

	/**
	 * True when Path is safe both to append to a trusted root AND to interpolate into
	 * a quoted child-process argument: non-empty, not absolute, no drive letter, no
	 * ".." component, no quote or backtick character, and no control characters.
	 *
	 * Every manifest-derived string that reaches FPaths::Combine has to clear this
	 * bar, not just asset dests. FPaths::Combine DISCARDS the root when the second
	 * operand is absolute, so an unchecked value does not merely escape the root, it
	 * replaces it.
	 *
	 * The quote rule is the other half, and it is not optional: these same strings end
	 * up inside quoted arguments on a command line that Windows hands to the child to
	 * re-split, where one quote injects arbitrary further arguments. See the
	 * implementation for why that defeats the sha256 pin.
	 */
	UNREALCANVASBRIDGE_API bool IsSafeRelativeSubpath(const FString& Path);

	/**
	 * True when Id is usable as an asset selection token: non-empty, and made only of
	 * ASCII alphanumerics, '-', '_' or '.'.
	 *
	 * An allowlist rather than IsSafeRelativeSubpath, because an id is not a path and
	 * has to clear a different bar in both directions. It must reject the comma, since
	 * ids are joined with commas into a single --only value and an embedded comma
	 * would silently split one selection into two. And it must reject the quote for
	 * the same reason IsSafeRelativeSubpath does — --only is a quoted argument on a
	 * command line the child re-splits, and every path-taking option precedes it, so
	 * an injected --local-root would override the confined one.
	 */
	UNREALCANVASBRIDGE_API bool IsSafeAssetId(const FString& Id);

	/** Parse and validate a manifest. Unset on malformed JSON, a schema other than
	 *  1, a missing required field, or a digest that is not 64 hex characters. */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasReleaseInfo> ParseReleaseManifest(const FString& Json);

	/** <PluginDir>/Binaries/<ReleaseManifestName>. Empty when the plugin is not found. */
	UNREALCANVASBRIDGE_API FString GetReleaseManifestPath();

	/** Read and parse the manifest beside the plugin binaries. Unset when the file
	 *  is absent — that means "no Perforce channel", which is not an error. */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasReleaseInfo> LoadReleaseManifest();

	/** <VersionFolderPath>/<ReleaseManifestName> when that build carries its own manifest
	 *  (every build downloaded from a build server does), else GetReleaseManifestPath(). */
	UNREALCANVASBRIDGE_API FString GetBuildManifestPath(const FString& VersionFolderPath);

	/**
	 * The manifest describing the build in VersionFolderPath: its own copy when it has
	 * one, else the Binaries manifest (builds from a share, and installs that predate
	 * per-build manifests). Use this, not LoadReleaseManifest, for anything about a
	 * build that is already installed, so a downloaded build never borrows another
	 * build's ffmpeg or asset list.
	 */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasReleaseInfo> LoadBuildManifest(const FString& VersionFolderPath);
}
