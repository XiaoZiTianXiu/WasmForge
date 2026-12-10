// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Internationalization/Text.h"

namespace UE::UnrealCanvasBridge
{
	/** Exit codes install-assets.py returns. Mirrors the git-side contract. */
	namespace EUnrealCanvasAssetExit
	{
		constexpr int32 Ok = 0;
		constexpr int32 DigestMismatch = 2;
		constexpr int32 ManifestMalformed = 3;
		constexpr int32 DownloadFailed = 4;
		constexpr int32 DiskFailed = 5;
		constexpr int32 Partial = 6;
		constexpr int32 Usage = 64;
	}

	/** Everything the Stage-2 command line needs that is not in the manifest.
	 *  Grouped so the roots cannot be passed in the wrong order. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasAssetInvocationParams
	{
		/** Names <BuildsRoot>/<VersionFolder>/Scripts/install-assets.py. */
		FString BuildsRoot;
		FString VersionFolder;

		/** <PluginDir>/Binaries/<ReleaseManifestName>. The script re-reads it. */
		FString ManifestPath;

		/** Where "local" scope items land. */
		FString LocalRoot;

		/** Where "shared" scope items land. Empty lets the script apply its own
		 *  <local-root>/AIModels default, so the two cannot drift apart. */
		FString SharedRoot;

		/** Passed explicitly rather than letting the script auto-detect: the two
		 *  must agree, and this side is the one gated to Windows. */
		FString PlatformKey;
	};

	struct UNREALCANVASBRIDGE_API FUnrealCanvasAssetInvocation
	{
		/** Checked for existence before launching; it ships inside the release zip. */
		FString ScriptPath;

		/** Fully quoted, ready to hand to FUnrealCanvasChildProcess with the interpreter. */
		FString Args;

		/** Nothing to install. Launching a process to do nothing wastes seconds and
		 *  puts a confusing no-op run in the log. */
		bool bSkip = true;
	};

	/**
	 * Selected ids that are actually installable, in manifest order.
	 *
	 * Manifest order, not caller order, so --only round-trips against the git-side
	 * filter_selection. Ids absent from the manifest, and items with no descriptor
	 * for PlatformKey, are dropped.
	 */
	UNREALCANVASBRIDGE_API TArray<FString> FilterSelection(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FString& PlatformKey);

	/**
	 * Selected ids the runner would download, in the order given.
	 *
	 * Mirrors install-assets.py's install_item without hashing multi-gigabyte files:
	 * an item is kept when nothing is at its destination, or when the runner's own
	 * marker (<root>/<AssetMarkerFolderName>/<id>.json) records no digest, or one the manifest
	 * no longer pins. A destination holding the pinned payload needs no download, and
	 * neither does one with no marker, which the runner did not write and never
	 * overwrites. An item whose root cannot be known is kept, for the runner to
	 * decide. Checks the filesystem.
	 */
	UNREALCANVASBRIDGE_API TArray<FString> SelectAssetsToDownload(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FUnrealCanvasAssetInvocationParams& Params);

	/** One row of the consent dialog: the offered items of one group. */
	struct FUnrealCanvasAssetChoice
	{
		/** The group's id, or the item's own id for an item no known group holds. */
		FString Id;
		FString Label;
		FString Summary;

		/** The group's page about the feature. Empty for a group that names none, and
		 *  for an item no known group holds. */
		FString InfoUrl;

		/** In manifest order. */
		TArray<FString> ItemIds;

		/** The items' download sizes for the platform, added up. */
		int64 Size = 0;
	};

	/**
	 * Offered ids as the consent dialog's rows, in the order of each row's first item
	 * in the manifest.
	 *
	 * The items of one group share a row, so a user cannot tick half of what a feature
	 * needs to run. An item with no group, or one the manifest does not define, is a
	 * row of its own under the item's label. Ids absent from the manifest, and items
	 * with no descriptor for PlatformKey, are dropped.
	 */
	UNREALCANVASBRIDGE_API TArray<FUnrealCanvasAssetChoice> MakeAssetChoices(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& OfferedIds,
		const FString& PlatformKey);

	/** True when the user left every item of the choice unticked the last time it was offered. */
	UNREALCANVASBRIDGE_API bool WasChoiceDeclined(const FUnrealCanvasAssetChoice& Choice, const TArray<FString>& DeclinedIds);

	/**
	 * Fold one answer of the consent dialog into the ids the user declined: the items
	 * of a choice the answer leaves out are added, those of a choice it selects are
	 * removed. Items the dialog did not offer keep their standing, since the user said
	 * nothing about them.
	 *
	 * @param SelectedIds The item ids the user chose to download.
	 */
	UNREALCANVASBRIDGE_API void UpdateDeclinedAssetIds(
		TArray<FString>& DeclinedIds,
		const TArray<FUnrealCanvasAssetChoice>& Choices,
		const TArray<FString>& SelectedIds);

	/** One component of a Stage-2 run, as the panel's list of downloads shows it. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasAssetDownloadItem
	{
		enum class EState : uint8
		{
			/** The runner has not reached it yet. */
			Waiting,
			Downloading,
			Installed,
			/** Passed over by the runner: already on disk, a file it did not write, or
			 *  held by another editor's download. */
			Skipped,
			Failed,
		};

		FString Id;
		FString Label;
		int64 Size = 0;
		EState State = EState::Waiting;

		/** 0..1 of this item, while Downloading; 1 once Installed. */
		float Progress = 0.0f;
	};

	/** The installable items of a run, in manifest order, which is the runner's order. */
	UNREALCANVASBRIDGE_API TArray<FUnrealCanvasAssetDownloadItem> MakeDownloadItems(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FString& PlatformKey);

	/**
	 * Fold one of the runner's progress lines into the items, in the order it wrote
	 * them: Message is "Starting", "Downloading" or "Installed" followed by an item
	 * label, or the bare "Installed" the runner ends on. RunProgress is the runner's
	 * one 0..1 figure for the whole run, weighted by size over every item.
	 *
	 * The runner works through the items in order, which settles the ones before the
	 * current item, or all of them at the end: started means finished, never started
	 * means passed over, as an item already on disk reports nothing. Failures arrive
	 * separately, as "error: <id>:" lines (ParseFailedAssetIds), and are never
	 * overwritten here.
	 */
	UNREALCANVASBRIDGE_API void ApplyDownloadProgress(
		TArray<FUnrealCanvasAssetDownloadItem>& Items,
		float RunProgress,
		const FString& Message);

	/** Settle the items once the run has exited. One the runner's lines left
	 *  unsettled was cut short by the end of the run: installed or passed over if
	 *  the run succeeded, failed otherwise. */
	UNREALCANVASBRIDGE_API void FinishDownloadItems(
		TArray<FUnrealCanvasAssetDownloadItem>& Items,
		const TArray<FString>& FailedIds,
		bool bRunSucceeded);

	/** Build the Stage-2 command line. Pure: touches no filesystem. */
	UNREALCANVASBRIDGE_API FUnrealCanvasAssetInvocation BuildAssetInvocation(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FUnrealCanvasAssetInvocationParams& Params);

	/**
	 * Non-fatal reason text for a Stage-2 exit code.
	 *
	 * @param FailedLabels Item labels to name in the partial-failure wording.
	 * @return Empty on success. Never mentions p4 sync: a Stage-2 digest mismatch
	 *         is an upstream download, not the user's workspace.
	 */
	UNREALCANVASBRIDGE_API FText DescribeAssetExitCode(int32 ExitCode, const TArray<FString>& FailedLabels);

	/**
	 * Ids the runner reported as failed, read from the "error: <id>: <reason>" line
	 * it writes for every item it could not install.
	 *
	 * Exit code Partial says only that some item failed, so without this the
	 * partial-failure wording could name nothing or name every selected item, and
	 * both mislead. Scraping the runner's own report is the only signal available.
	 *
	 * @param Output       Child output, or one complete line. Call while draining
	 *                     and retain the ids, before the diagnostic tail is bounded.
	 * @param CandidateIds Ids that were selected. Anything else matching the line
	 *                     shape is not a failure this run can be held to.
	 * @return Selected ids named as failed, deduplicated, in CandidateIds order.
	 */
	UNREALCANVASBRIDGE_API TArray<FString> ParseFailedAssetIds(
		const FString& Output,
		const TArray<FString>& CandidateIds);

	/**
	 * Root an item installs under, applying the same default the runner applies.
	 *
	 * A "shared"-scope item with no SharedRoot resolves to <LocalRoot>/AIModels,
	 * because that is what install-assets.py does when --shared-root is absent, and
	 * BuildAssetInvocation omits the flag in exactly that case so the two cannot
	 * drift. Any path derived for a shared item has to apply the same default or it
	 * points somewhere the runner never wrote.
	 *
	 * @return Empty only when the root the item needs cannot be known at all.
	 */
	UNREALCANVASBRIDGE_API FString ResolveAssetRoot(
		const FUnrealCanvasAssetItem& Item,
		const FString& LocalRoot,
		const FString& SharedRoot);

	/** Where ResolveAIModelsRoot found the AI models root. */
	enum class EUnrealCanvasAIModelsRootSource : uint8
	{
		/** No root can be named; the server applies its own built-in default. */
		None,
		/** The first existing entry of the AI Models Search Paths setting. */
		Configured,
		/** <LocalRoot>/AIModels, where Stage-2 installs shared-scope models when
		 *  no search path exists. */
		LocalAssets,
	};

	UNREALCANVASBRIDGE_API const TCHAR* LexToString(EUnrealCanvasAIModelsRootSource Source);

	struct UNREALCANVASBRIDGE_API FUnrealCanvasAIModelsRoot
	{
		/** Empty when Source is None. */
		FString Path;
		EUnrealCanvasAIModelsRootSource Source = EUnrealCanvasAIModelsRootSource::None;
	};

	/**
	 * AI models root to hand the server as --ai-models-root.
	 *
	 * The configured path wins. Without one, Stage-2 installs shared-scope models
	 * under the runner's <LocalRoot>/AIModels default, so that directory is the
	 * root, even before an install has created it: the server then finds models
	 * downloaded while it runs, and never reaches for its built-in shared-folder
	 * default, which a machine with no share cannot load from. The server's own
	 * UE::UnrealCanvas::ExternalNames::AIModelsRootEnvVar is overridden too, since the runner would not install
	 * there; the search-paths setting is the one both follow.
	 *
	 * Pure: ConfiguredPath is expected to have been checked already, as
	 * GetFirstValidAIModelsPath does.
	 *
	 * @param ConfiguredPath UUnrealCanvasBridgeSettings::GetFirstValidAIModelsPath().
	 * @param LocalRoot      GetAssetsRoot(), the runner's --local-root.
	 */
	UNREALCANVASBRIDGE_API FUnrealCanvasAIModelsRoot ResolveAIModelsRoot(
		const FString& ConfiguredPath,
		const FString& LocalRoot);

	/**
	 * Installed ffmpeg executable, derived from the manifest rather than hardcoded
	 * so a manifest change cannot silently desync the launch argument.
	 *
	 * @return Empty when ffmpeg is not in the manifest, not offered on this
	 *         platform, or its archive keeps no ffmpeg binary.
	 */
	UNREALCANVASBRIDGE_API FString DeriveFfmpegPath(
		const FUnrealCanvasReleaseInfo& Manifest,
		const FString& LocalRoot,
		const FString& SharedRoot,
		const FString& PlatformKey);

	/** Quoted launch argument (including leading space), or empty for an absent
	 *  file, unsafe quoting, or a server without --ffmpeg-path support (pre-0.12.0).
	 *  Checks the filesystem: a derived path alone does not mean it was installed. */
	UNREALCANVASBRIDGE_API FString BuildFfmpegArgument(const FString& FfmpegPath, bool bServerSupportsFfmpegPath);
}
