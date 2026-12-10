// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IHttpRequest.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Install/UnrealCanvasRemoteCatalog.h"

class FArchive;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnInstallFinished, bool /*bSuccess*/, FText /*Reason*/);

namespace UE::UnrealCanvasBridge
{
	/**
	 * Drives the bootstrap extractor as a child process and reports progress.
	 *
	 * Holds the install lock for the whole run so two editors on one machine cannot
	 * extract and prune against each other. It does not delete anything itself —
	 * pruning happens inside the bootstrap, under this lock.
	 */
	class UNREALCANVASBRIDGE_API FUnrealCanvasInstaller
	{
	public:
		FUnrealCanvasInstaller() = default;
		~FUnrealCanvasInstaller();

		/**
		 * Non-copyable: ProcessHandle, the two pipe handles and LockDirPath are raw
		 * resources released in the destructor. A shallow memberwise copy would
		 * double-close the OS handles, and — worse for correctness — both copies would
		 * delete the same lock directory, so one copy going out of scope would release
		 * the install lock while the other copy's install is still running, defeating
		 * the whole-run mutual exclusion this class exists to provide.
		 *
		 * Non-movable as a consequence, which is deliberate: the module owns exactly
		 * one of these as a direct member for the editor's lifetime.
		 */
		FUnrealCanvasInstaller(const FUnrealCanvasInstaller&) = delete;
		FUnrealCanvasInstaller& operator=(const FUnrealCanvasInstaller&) = delete;

		/**
		 * Launch the bootstrap for the manifest's running-platform asset.
		 *
		 * @param ActiveVersionFolder Folder name of the build this editor is running,
		 *        passed to the bootstrap as --protect so retention can never evict a
		 *        binary that is currently in use. Empty when nothing is running yet.
		 * @return False when already installing, the interpreter or zip is missing, or
		 *         another editor holds the install lock.
		 *
		 * NOTE: for an immediate rejection (missing asset, missing bootstrap, missing
		 * zip, or a lock held by another editor) this broadcasts OnInstallFinished
		 * SYNCHRONOUSLY before returning false. A caller must not assume the delegate
		 * always arrives later from Tick(). The one exception is "already installing",
		 * which returns false WITHOUT broadcasting — broadcasting there would tear
		 * down a still-running install's lock.
		 */
		bool BeginInstall(const FUnrealCanvasReleaseInfo& Manifest, const FString& ActiveVersionFolder);

		/**
		 * Download a build from the build server, then install it exactly as BeginInstall
		 * would: the same bootstrap verifies the zip against the manifest's sha256,
		 * extracts and prunes under the same lock. The download goes to a
		 * ".download-*.zip" file in the install root that is deleted however the install
		 * ends. On success the installed build also gets the fetched manifest, as its
		 * the release manifest, and the manifest's Lore library beside the server when
		 * one is pinned for this platform. A Lore failure is logged, never fatal.
		 *
		 * Same contract as BeginInstall for rejections, including the synchronous
		 * OnInstallFinished broadcast and the silent "already installing" false.
		 */
		bool BeginRemoteInstall(const FUnrealCanvasRemoteManifest& Manifest, const FString& ActiveVersionFolder);

		/** Supplies the build folder running right now, read when the bootstrap launches
		 *  so --protect names the build in use then, not the one running when a download
		 *  that took minutes began. Unbound: the folder passed to Begin*Install. */
		void SetActiveVersionFolderProvider(TFunction<FString()> Provider) { ActiveVersionFolderProvider = MoveTemp(Provider); }

		/** Stop a BeginRemoteInstall that is still downloading its zip; it finishes as a
		 *  failure. A bootstrap already running is left to finish, since killing it
		 *  mid-rename only leaves staging behind, and so is the optional Lore step that
		 *  follows a successful install. */
		void CancelRemoteInstall(const FText& Reason);

		/** The zip URL of the remote install in progress, or empty. */
		FString GetPendingRemoteZipUrl() const { return PendingRemote.IsSet() ? PendingRemote->ZipUrl : FString(); }

		/** The store the remote install in progress was listed by, or empty. Not a prefix
		 *  of its zip URL when that store's index names a download_base. */
		FString GetPendingRemoteStoreUrl() const { return PendingRemote.IsSet() ? PendingRemote->StoreUrl : FString(); }

		/** The latest install failed only because another editor holds the lock. */
		bool DidLastInstallFailOnLock() const { return bLastFailureWasLockHeld; }

		/** True from BeginInstall/BeginRemoteInstall returning true until OnInstallFinished,
		 *  through the download, the bootstrap and the Lore step. */
		bool IsInstalling() const { return ProcessHandle.IsValid() || HttpRequest.IsValid(); }

		/** 0..1. Parsed from the bootstrap's progress lines (UE::UnrealCanvas::ExternalNames::InstallProgressTag). */
		float GetProgress() const { return Progress; }

		FText GetProgressMessage() const { return ProgressMessage; }

		/** Poll the child process; call from a Slate active timer or module tick. */
		void Tick();

		/** NOTE: several BeginInstall rejection paths broadcast this synchronously,
		 *  before BeginInstall returns false — see BeginInstall's comment. Do not
		 *  assume this only ever fires later, from Tick(). */
		FOnInstallFinished& OnInstallFinished() { return OnInstallFinishedDelegate; }

		/** The version the latest BeginInstall installs, and the build folder it protected
		 *  (the one running when it started, empty when none was). Kept after the install
		 *  finishes, so an OnInstallFinished handler can read them whichever panel started it. */
		const FString& GetLastInstallVersion() const { return LastInstallVersion; }
		const FString& GetLastProtectedVersionFolder() const { return LastProtectedVersionFolder; }

		/** Engine-bundled interpreter: Engine/Binaries/ThirdParty/Python3/<Platform>/python[.exe].
		 *  Empty when absent, which should not happen in a complete engine tree. */
		static FString GetBundledPythonPath();

		/** <PluginDir>/Binaries/<BootstrapScriptName> */
		static FString GetBootstrapScriptPath();

		/** <PluginDir>/Binaries/<Asset.Zip>, the server package a manifest entry names.
		 *  Empty when the plugin cannot be found. */
		static FString GetPackageZipPath(const FUnrealCanvasPlatformAsset& Asset);

	private:
		void Finish(bool bSuccess, const FText& Reason);
		void DrainOutput();

		/** Broadcast a failure and return false unless the interpreter and script exist. */
		bool CheckBootstrapPresent();

		/** Take the whole-run install lock, or broadcast why not and return false. */
		bool AcquireLock();

		/** Run the bootstrap on ZipPath. The lock must already be held. */
		bool LaunchBootstrap(const FString& ZipPath, const FString& Sha256);

		/** Stream Url into Path. Completion runs OnComplete on the game thread. */
		bool StartDownload(const FString& Url, const FString& Path, float ActivityTimeoutSeconds,
			void (FUnrealCanvasInstaller::*OnComplete)(FHttpRequestPtr, FHttpResponsePtr, bool));

		void HandleZipDownloaded(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected);
		void HandleLoreDownloaded(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected);

		/** Bootstrap succeeded for a remote build: place its manifest, then its Lore. */
		void FinishRemoteInstall();

		/** Drop the request in flight, if any, without running its completion. */
		void CancelDownload();

		/** Delete ".download-*" files in the install root that a killed editor left. */
		static void SweepStaleDownloads(const FString& InstallRoot);

		/** Stamp LockToken and this pid into the lock's owner marker. Rewriting it is
		 *  also the heartbeat, since liveness is read from the marker's timestamp. */
		bool WriteLockOwner();

		/** Refresh the owner marker if the interval has elapsed. Called while the child
		 *  runs so a long install is never mistaken for a dead one. */
		void HeartbeatLock();

		/** Release the lock, but only if it is still stamped with LockToken. */
		void ReleaseLock();

		FProcHandle ProcessHandle;
		void* ReadPipe = nullptr;
		void* WritePipe = nullptr;

		/** Version being installed; recorded in the install state on success. */
		FString PendingVersion;
		FString PendingSha256;

		FString LastInstallVersion;
		FString LastProtectedVersionFolder;

		/** Set for the duration of a BeginRemoteInstall; unset for a Binaries install. */
		TOptional<FUnrealCanvasRemoteManifest> PendingRemote;

		/** The download in flight, and the file it streams into. */
		FHttpRequestPtr HttpRequest;
		TSharedPtr<FArchive> DownloadArchive;

		TFunction<FString()> ActiveVersionFolderProvider;
		bool bLastFailureWasLockHeld = false;

		/** Temp files this install owns, deleted in Finish. */
		FString DownloadedZipPath;
		FString LorePartPath;

		/** Partial line carried across Tick calls, since pipe reads split arbitrarily. */
		FString PendingOutput;

		/** Tail of the child's output, shown on the failure card. */
		FString OutputTail;

		/** Held lock, or empty when this instance does not hold it. A directory rather
		 *  than a file so that acquisition is atomic — see BeginInstall. */
		FString LockDirPath;

		/** Identifies THIS acquisition. The path alone cannot: if another editor judged
		 *  our lock stale and re-created one at the same path, releasing by path would
		 *  strip a live holder's lock. Checked before every release. */
		FString LockToken;

		/** FPlatformTime::Seconds() of the last owner-marker write. */
		double LastHeartbeatSeconds = 0.0;

		float Progress = 0.0f;
		FText ProgressMessage;

		FOnInstallFinished OnInstallFinishedDelegate;
	};
}
