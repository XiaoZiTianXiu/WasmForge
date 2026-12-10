// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/DelegateCombinations.h"
#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasChildProcess.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Internationalization/Text.h"

/**
 * Stage-2 outcome.
 *
 * @param bSuccess True when every selected item installed, and also when there was
 *        nothing to install. False is never fatal: Unreal Canvas runs without its optional
 *        components, so a caller reports Reason and carries on rather than
 *        treating this as an install failure.
 * @param Reason   Empty on success; otherwise the non-fatal wording from
 *        DescribeAssetExitCode.
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAssetInstallFinished, bool /*bSuccess*/, FText /*Reason*/);

namespace UE::UnrealCanvasBridge
{
	/**
	 * Drives install-assets.py, the Stage-2 runner that ships inside the release zip.
	 *
	 * Stage 2 is optional and networked: it downloads ffmpeg and the AI models from
	 * upstream URLs pinned by the manifest. It is deliberately NOT sequenced ahead of
	 * the server launch. Nothing about launching the server depends on these
	 * items, they are resolved lazily at the point a node needs them, and a model
	 * download is large enough that blocking the editor's Unreal Canvas panel behind it
	 * would be the wrong trade.
	 *
	 * Takes no install lock. install-assets.py holds a per-item lock of its own
	 * (see acquire_item_lock), so two editors racing on the same item serialise
	 * inside the runner rather than here. That differs from FUnrealCanvasInstaller, which
	 * must hold a whole-run lock because the bootstrap it drives also prunes.
	 * The runner uses OS-held flock/msvcrt byte locks, not age-based leases:
	 * its 60-second wait limits the contender, not the holder's download duration.
	 * No acquire-side stale sweep or plugin heartbeat is needed for Stage 2.
	 */
	class UNREALCANVASBRIDGE_API FUnrealCanvasAssetInstaller
	{
	public:
		FUnrealCanvasAssetInstaller() = default;

		/**
		 * Non-copyable, because FUnrealCanvasChildProcess is: it owns a process handle and
		 * two pipe handles that its destructor releases. Non-movable as a consequence,
		 * which is deliberate -- the module holds exactly one of these as a direct
		 * member for the editor's lifetime.
		 */
		FUnrealCanvasAssetInstaller(const FUnrealCanvasAssetInstaller&) = delete;
		FUnrealCanvasAssetInstaller& operator=(const FUnrealCanvasAssetInstaller&) = delete;

		/**
		 * Launch the runner for the installable subset of SelectedIds.
		 *
		 * @param SelectedIds Ids the user consented to. Filtered against the manifest
		 *        and the running platform, so passing every id in the manifest is the
		 *        normal case rather than a shortcut.
		 * @return False when a run is already in flight, when nothing in the selection
		 *         is installable here, when the runner is missing from the extracted
		 *         build, or when the launch itself failed.
		 *
		 * NOTE: like FUnrealCanvasInstaller::BeginInstall, the rejections that are not
		 * "already running" broadcast OnAssetInstallFinished SYNCHRONOUSLY before
		 * returning false. "Nothing to install" broadcasts success, since a caller
		 * that consented to items none of which apply here has nothing to fix.
		 */
		bool BeginInstall(
			const FUnrealCanvasReleaseInfo& Manifest,
			const TArray<FString>& SelectedIds,
			const FUnrealCanvasAssetInvocationParams& Params);

		bool IsInstalling() const { return Child.IsRunning(); }

		/** 0..1 from the runner's progress lines (UE::UnrealCanvas::ExternalNames::InstallProgressTag). */
		float GetProgress() const { return Child.GetProgress(); }

		FText GetProgressMessage() const { return Child.GetProgressMessage(); }

		/** The items of the current run, or of the last one once it has finished, so
		 *  the panel can still show what failed. Empty before any run. */
		const TArray<FUnrealCanvasAssetDownloadItem>& GetDownloadItems() const { return DownloadItems; }

		/** Poll the child process; call from the module tick. */
		void Tick();

		/** NOTE: several BeginInstall rejection paths broadcast this synchronously,
		 *  before BeginInstall returns false -- see BeginInstall's comment. */
		FOnAssetInstallFinished& OnAssetInstallFinished() { return OnAssetInstallFinishedDelegate; }

	private:
		void Finish(bool bSuccess, const FText& Reason);

		/** Labels for the ids the runner named as failed, for the partial wording. */
		TArray<FString> GatherFailedLabels() const;

		FUnrealCanvasChildProcess Child;

		/** The filtered selection this run was launched for, with labels and sizes.
		 *  Snapshotted rather than re-derived at exit, because the manifest on disk
		 *  can change under a long download. */
		TArray<FUnrealCanvasAssetDownloadItem> DownloadItems;
		/** DownloadItems' ids, the candidates for ParseFailedAssetIds. */
		TArray<FString> PendingIds;
		/** At most one entry per selected id, independent of download log volume. */
		TArray<FString> FailedIds;

		FOnAssetInstallFinished OnAssetInstallFinishedDelegate;
	};
}
