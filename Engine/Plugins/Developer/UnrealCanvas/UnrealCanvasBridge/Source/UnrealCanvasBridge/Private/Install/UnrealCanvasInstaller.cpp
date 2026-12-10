// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasInstaller.h"

#include "UnrealCanvasExternalNames.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Install/UnrealCanvasChildProcess.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Interfaces/IHttpResponse.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Internationalization.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "UnrealCanvasBlobHash.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasInstall"

// LogUnrealCanvasInstall, OutputTailLimit and ProgressPrefix all live in
// UnrealCanvasChildProcess.h and are defined once in UnrealCanvasChildProcess.cpp. This drain
// and that one share the wire format, so duplicating them here would both collide
// under a unity build and let the two copies drift apart.

namespace UE::UnrealCanvasBridge
{
	namespace
	{
		/** Retention window. The running version is protected on top of this. */
		constexpr int32 BuildsToKeep = 3;

		/** Liveness marker inside the lock directory: "<token>\n<pid>\n". */
		const TCHAR* LockOwnerFileName = TEXT("owner");

		/** How often the holder refreshes the owner marker while the child runs. */
		constexpr double LockHeartbeatSeconds = 30.0;

		/** Silence this long means the holder died. Deliberately a small multiple of the
		 *  heartbeat rather than a guess at the longest plausible install: because the
		 *  marker is refreshed while work is in flight, this no longer has to bound how
		 *  long an install may legitimately take. */
		constexpr double LockStaleSeconds = 300.0;

		/** Prefix of the zip a remote install streams into the install root. Not ".tmp-",
		 *  which the bootstrap reaps as a staging DIRECTORY on its own schedule. */
		const TCHAR* DownloadFilePrefix = TEXT(".download-");

		/** A download file this old belongs to an editor that died mid-download. */
		constexpr double StaleDownloadSeconds = 24.0 * 60.0 * 60.0;

		/** The zips are ~50 MB through a pre-signed redirect, so only silence is a failure:
		 *  a total timeout would fail a slow but healthy link. */
		constexpr float ZipActivityTimeoutSeconds = 60.0f;
		constexpr float LoreActivityTimeoutSeconds = 60.0f;
	}

	FUnrealCanvasInstaller::~FUnrealCanvasInstaller()
	{
		CancelDownload();
		for (const FString* TempPath : { &DownloadedZipPath, &LorePartPath })
		{
			if (!TempPath->IsEmpty())
			{
				IFileManager::Get().Delete(**TempPath, /*RequireExists=*/false, /*EvenReadOnly=*/true);
			}
		}
		if (ProcessHandle.IsValid())
		{
			FPlatformProcess::TerminateProc(ProcessHandle);
			FPlatformProcess::CloseProc(ProcessHandle);
		}
		if (ReadPipe || WritePipe)
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		}
		// Same ownership check as any other release: an editor shutting down must not
		// delete a lock that was swept out from under it and retaken by someone else.
		ReleaseLock();
	}

	FString FUnrealCanvasInstaller::GetBundledPythonPath()
	{
#if defined(UE_PYTHON_DIR)
#if PLATFORM_WINDOWS
		const TCHAR* Executable = TEXT("python.exe");
#else
		const TCHAR* Executable = TEXT("bin/python3");
#endif
		// The engine's Python at the version this build uses (UE_PYTHON_DIR, from the Python3 module)
		FString PythonDir = UTF8_TO_TCHAR(UE_PYTHON_DIR);
		PythonDir.ReplaceInline(TEXT("{ENGINE_DIR}"), *FPaths::EngineDir(), ESearchCase::CaseSensitive);
		const FString Path = FPaths::Combine(PythonDir, Executable);
		return FPaths::FileExists(Path) ? Path : FString();
#else
		return FString();
#endif
	}

	FString FUnrealCanvasInstaller::GetBootstrapScriptPath()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealCanvasBridge"));
		if (!Plugin.IsValid())
		{
			return FString();
		}
		return FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries"), UE::UnrealCanvas::ExternalNames::BootstrapScriptName);
	}

	FString FUnrealCanvasInstaller::GetPackageZipPath(const FUnrealCanvasPlatformAsset& Asset)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealCanvasBridge"));
		if (!Plugin.IsValid())
		{
			return FString();
		}
		return FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries"), Asset.Zip);
	}

	bool FUnrealCanvasInstaller::BeginInstall(const FUnrealCanvasReleaseInfo& Manifest, const FString& ActiveVersionFolder)
	{
		if (IsInstalling())
		{
			return false;
		}

		// Set before anything can broadcast OnInstallFinished, so a handler always reads
		// the values of the install it is hearing about.
		LastInstallVersion = Manifest.Version;
		LastProtectedVersionFolder = ActiveVersionFolder;
		PendingRemote.Reset();
		bLastFailureWasLockHeld = false;

		const FString PlatformKey = GetRunningPlatformKey();
		const FUnrealCanvasPlatformAsset* Asset = Manifest.FindPlatform(PlatformKey);
		if (!Asset)
		{
			Finish(false, LOCTEXT("NoAsset", "The release manifest has no build for this platform."));
			return false;
		}

		if (!CheckBootstrapPresent())
		{
			return false;
		}

		const FString ZipPath = GetPackageZipPath(*Asset);
		if (!FPaths::FileExists(ZipPath))
		{
			// By far the most common real failure: the manifest is `text` and syncs
			// freely, the zips are `binary+S8` and are routinely filtered out of a
			// client view. Name the path so the user can fix their spec.
			Finish(false, FText::Format(
				LOCTEXT("ZipMissing",
					"The Unreal Canvas server package is missing:\n\n{0}\n\n"
					"It belongs to the plugin's Binaries folder. Verify your engine installation, or if you "
					"get the engine from source control, check that this folder is not filtered out."),
				FText::FromString(ZipPath)));
			return false;
		}

		if (!AcquireLock())
		{
			return false;
		}

		PendingVersion = Manifest.Version;
		return LaunchBootstrap(ZipPath, Asset->Sha256);
	}

	bool FUnrealCanvasInstaller::BeginRemoteInstall(const FUnrealCanvasRemoteManifest& Manifest, const FString& ActiveVersionFolder)
	{
		if (IsInstalling())
		{
			return false;
		}

		LastInstallVersion = Manifest.Release.Version;
		LastProtectedVersionFolder = ActiveVersionFolder;
		PendingRemote.Reset();
		bLastFailureWasLockHeld = false;

		const FUnrealCanvasPlatformAsset* Asset = Manifest.Release.FindPlatform(GetRunningPlatformKey());
		if (!Asset || Manifest.ZipUrl.IsEmpty() || !IsSafeRelativeSubpath(Manifest.Release.Version))
		{
			Finish(false, LOCTEXT("RemoteNoAsset", "This build has no download for this platform."));
			return false;
		}

		if (!CheckBootstrapPresent())
		{
			return false;
		}

		const FString InstallRoot = GetInstallRoot();
		IFileManager::Get().MakeDirectory(*InstallRoot, /*Tree=*/true);
		SweepStaleDownloads(InstallRoot);

		// Held across the download too: two editors fetching the same 50 MB into the
		// same root only to have one fail its rename helps nobody.
		if (!AcquireLock())
		{
			return false;
		}

		PendingRemote = Manifest;
		PendingVersion = Manifest.Release.Version;
		PendingSha256 = Asset->Sha256;
		Progress = 0.0f;
		ProgressMessage = FText::Format(LOCTEXT("Downloading", "Downloading Unreal Canvas {0}"),
			FText::FromString(PendingVersion));
		OutputTail.Empty();

		DownloadedZipPath = FPaths::Combine(InstallRoot, FString::Printf(TEXT("%s%s.zip"),
			DownloadFilePrefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Downloading %ls to %ls", *Manifest.ZipUrl, *DownloadedZipPath);
		if (!StartDownload(Manifest.ZipUrl, DownloadedZipPath, ZipActivityTimeoutSeconds, &FUnrealCanvasInstaller::HandleZipDownloaded))
		{
			Finish(false, LOCTEXT("DownloadNotStarted", "The Unreal Canvas download could not be started."));
			return false;
		}

		// False when the request already completed synchronously and failed, in which
		// case OnInstallFinished has been broadcast, as the BeginInstall contract says.
		return IsInstalling();
	}

	bool FUnrealCanvasInstaller::CheckBootstrapPresent()
	{
		const FString Python = GetBundledPythonPath();
		const FString Script = GetBootstrapScriptPath();
		if (Python.IsEmpty() || Script.IsEmpty() || !FPaths::FileExists(Script))
		{
			Finish(false, LOCTEXT("BootstrapMissing",
				"The Unreal Canvas install bootstrap is missing from the plugin's Binaries folder. "
				"Verify your engine installation, or get the folder again from source control."));
			return false;
		}
		return true;
	}

	bool FUnrealCanvasInstaller::AcquireLock()
	{
		const FString InstallRoot = GetInstallRoot();
		IFileManager::Get().MakeDirectory(*InstallRoot, /*Tree=*/true);

		// Whole-run lock: extraction and pruning must not interleave with another editor.
		//
		// A DIRECTORY, not a file, because acquisition has to be atomic. This codebase
		// deliberately supports concurrent editors, and a
		// FileExists-then-write pair lets two of them both see no lock and both proceed.
		// MakeDirectory fails when the directory already exists, on Windows and POSIX
		// alike, so create-or-fail is the acquisition test — there is no window between
		// checking and taking it. Nothing outside this class reads the lock (the
		// bootstrap script has no knowledge of it), so its on-disk shape is ours.
		const FString CandidateLockPath = FPaths::Combine(InstallRoot, UE::UnrealCanvas::ExternalNames::InstallLockFileName);

		// Stale sweep first: a crashed editor leaves the directory behind, and it must
		// be cleared before the acquire attempt rather than after a failed one, since a
		// failure is otherwise indistinguishable from a live holder.
		if (IFileManager::Get().DirectoryExists(*CandidateLockPath))
		{
			// Liveness is the owner marker's timestamp, which the holder rewrites every
			// LockHeartbeatSeconds — NOT the directory's, which is creation time and never
			// moves. Judging by the directory would delete the lock of any install that
			// simply ran longer than the threshold (slow disk, large payload, AV scanning)
			// and let a second editor extract into the same --dest concurrently. Fall back
			// to the directory only when the marker is absent, i.e. a half-created lock.
			const FString OwnerPath = FPaths::Combine(CandidateLockPath, LockOwnerFileName);
			const FDateTime LastBeat = IFileManager::Get().FileExists(*OwnerPath)
				? IFileManager::Get().GetTimeStamp(*OwnerPath)
				: IFileManager::Get().GetTimeStamp(*CandidateLockPath);

			if ((FDateTime::UtcNow() - LastBeat).GetTotalSeconds() >= LockStaleSeconds)
			{
				IFileManager::Get().DeleteDirectory(*CandidateLockPath, /*RequireExists=*/false, /*Tree=*/true);
			}
		}

		if (!IFileManager::Get().MakeDirectory(*CandidateLockPath, /*Tree=*/false))
		{
			// Either another editor holds it, or the root is not writable. Both mean we
			// must not run: proceeding without the lock is what the interlock exists to
			// prevent. LockDirPath stays empty so nothing releases someone else's lock.
			bLastFailureWasLockHeld = IFileManager::Get().DirectoryExists(*CandidateLockPath);
			Finish(false, LOCTEXT("LockHeld",
				"Another Unreal Editor on this machine is installing Unreal Canvas, or the Unreal Canvas "
				"install folder is not writable. Wait for any other install to finish, then retry."));
			return false;
		}

		LockDirPath = CandidateLockPath;
		LockToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		if (!WriteLockOwner())
		{
			// Without the marker there is no heartbeat and no proof of ownership, so this
			// lock could be swept as stale mid-install and released by whoever took it
			// next. Drop it and fail rather than run under a lock we cannot maintain.
			IFileManager::Get().DeleteDirectory(*LockDirPath, /*RequireExists=*/false, /*Tree=*/true);
			LockDirPath.Empty();
			LockToken.Empty();
			Finish(false, LOCTEXT("LockUnwritable",
				"The Unreal Canvas install lock could not be written. Check that the Unreal Canvas install "
				"folder is writable, then retry."));
			return false;
		}

		return true;
	}

	bool FUnrealCanvasInstaller::LaunchBootstrap(const FString& ZipPath, const FString& Sha256)
	{
		const FString Python = GetBundledPythonPath();
		const FString Script = GetBootstrapScriptPath();
		const FString InstallRoot = GetInstallRoot();

		PendingSha256 = Sha256;
		if (ActiveVersionFolderProvider)
		{
			LastProtectedVersionFolder = ActiveVersionFolderProvider();
		}
		Progress = 0.0f;
		ProgressMessage = LOCTEXT("Starting", "Starting install");
		OutputTail.Empty();
		PendingOutput.Empty();

		// The currently-running build must survive pruning even if it is the oldest.
		FString ProtectArg;
		if (!LastProtectedVersionFolder.IsEmpty())
		{
			ProtectArg = FString::Printf(TEXT(" --protect \"%s\""), *LastProtectedVersionFolder);
		}

		const FString Args = FString::Printf(
			TEXT("\"%s\" --zip \"%s\" --dest \"%s\" --expect-sha256 %s --keep %d%s"),
			*Script,
			*ZipPath,
			*FPaths::Combine(InstallRoot, PendingVersion),
			*Sha256,
			BuildsToKeep,
			*ProtectArg);

		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
		{
			// Without this, CreateProc would still launch the child with a null
			// WritePipe: it would run to completion invisibly, since DrainOutput
			// no-ops on a null ReadPipe — no progress, and no output on the
			// eventual failure card.
			// CreatePipe can fail *after* opening both handles (its SetHandleInformation
			// step), so close before nulling. ClosePipe null-checks each handle, so this
			// is safe in the case where nothing was opened.
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
			ReadPipe = WritePipe = nullptr;
			Finish(false, LOCTEXT("PipeFailed", "Could not create a pipe for the Unreal Canvas install bootstrap."));
			return false;
		}

		ProcessHandle = FPlatformProcess::CreateProc(
			*Python, *Args, /*bLaunchDetached=*/false, /*bLaunchHidden=*/true,
			/*bLaunchReallyHidden=*/true, nullptr, 0, nullptr, WritePipe);

		if (!ProcessHandle.IsValid())
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
			ReadPipe = WritePipe = nullptr;
			Finish(false, LOCTEXT("LaunchFailed", "Could not launch the Unreal Canvas install bootstrap."));
			return false;
		}

		UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Launched bootstrap: %ls %ls", *Python, *Args);
		return true;
	}

	// Below the pipe read, this is a verbatim duplicate of
	// FUnrealCanvasChildProcess::AppendOutput. The asset phase uses that class; this
	// bootstrap phase was never moved onto it. Any change to the progress wire format
	// must be made in BOTH places until it is. See the note on FUnrealCanvasChildProcess.
	void FUnrealCanvasInstaller::DrainOutput()
	{
		if (!ReadPipe)
		{
			return;
		}

		PendingOutput += FPlatformProcess::ReadPipe(ReadPipe);

		int32 NewlineIndex = INDEX_NONE;
		while (PendingOutput.FindChar(TEXT('\n'), NewlineIndex))
		{
			FString Line = PendingOutput.Left(NewlineIndex);
			PendingOutput.RightChopInline(NewlineIndex + 1, EAllowShrinking::No);
			Line.TrimEndInline();

			FString Remainder;
			if (TryGetProgressRemainder(Line, Remainder))
			{
				// "<InstallProgressTag> progress 42 Extracting"
				FString PercentToken;
				FString Message;
				if (!Remainder.Split(TEXT(" "), &PercentToken, &Message))
				{
					PercentToken = Remainder;
				}
				Progress = FMath::Clamp(FCString::Atoi(*PercentToken) / 100.0f, 0.0f, 1.0f);
				ProgressMessage = Message.IsEmpty()
					? LOCTEXT("Working", "Installing")
					: FText::FromString(Message);
			}
			else if (!Line.IsEmpty())
			{
				OutputTail += Line + TEXT("\n");
				if (OutputTail.Len() > OutputTailLimit)
				{
					OutputTail.RightChopInline(OutputTail.Len() - OutputTailLimit, EAllowShrinking::No);
				}
				UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] %ls", *Line);
			}
		}
	}

	void FUnrealCanvasInstaller::Tick()
	{
		if (HttpRequest.IsValid())
		{
			HeartbeatLock();
			return;
		}

		if (!ProcessHandle.IsValid())
		{
			return;
		}

		DrainOutput();

		if (FPlatformProcess::IsProcRunning(ProcessHandle))
		{
			HeartbeatLock();
			return;
		}

		int32 ReturnCode = -1;
		FPlatformProcess::GetProcReturnCode(ProcessHandle, &ReturnCode);
		FPlatformProcess::CloseProc(ProcessHandle);
		ProcessHandle.Reset();

		DrainOutput();
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		ReadPipe = WritePipe = nullptr;

		if (ReturnCode == 0)
		{
			FUnrealCanvasInstallState State = LoadInstallState();
			State.RecordInstalled(PendingVersion, PendingSha256);
			SaveInstallState(State);
			if (PendingRemote.IsSet())
			{
				FinishRemoteInstall();
				return;
			}
			Finish(true, FText::GetEmpty());
			return;
		}

		FText Reason;
		switch (ReturnCode)
		{
		case 2:
			Reason = PendingRemote.IsSet()
				? LOCTEXT("RemoteDigestMismatch",
					"The downloaded Unreal Canvas package failed its integrity check. Refresh the list and try again.")
				: LOCTEXT("DigestMismatch",
					"The Unreal Canvas server package failed its integrity check. The plugin's Binaries folder is incomplete. "
					"Verify your engine installation, or get the folder again from source control, and try again.");
			break;
		case 3:
			Reason = LOCTEXT("ZipVanished", "The Unreal Canvas server package was not found.");
			break;
		case 4:
			Reason = LOCTEXT("ExtractFailed",
				"Extracting the Unreal Canvas server package failed. Check free disk space and try again.");
			break;
		case 5:
			Reason = LOCTEXT("PlaceFailed",
				"The extracted Unreal Canvas build could not be moved into place. Another editor may be using it.");
			break;
		case 64:
			// The bootstrap rejected our own command line. That is a bug in this
			// plugin, not something the user's workspace can fix — say so, rather
			// than sending them to re-sync something that is fine.
			Reason = LOCTEXT("BadInvocation",
				"The Unreal Canvas installer was invoked incorrectly (internal error). "
				"Please report this with the log.");
			break;
		default:
			Reason = FText::Format(
				LOCTEXT("BootstrapFailed", "The Unreal Canvas install failed (exit code {0})."),
				FText::AsNumber(ReturnCode));
			break;
		}

		if (!OutputTail.IsEmpty())
		{
			Reason = FText::Format(FText::FromString(TEXT("{0}\n\n{1}")), Reason, FText::FromString(OutputTail));
		}
		Finish(false, Reason);
	}

	bool FUnrealCanvasInstaller::WriteLockOwner()
	{
		if (LockDirPath.IsEmpty() || LockToken.IsEmpty())
		{
			return false;
		}

		const FString Contents = FString::Printf(
			TEXT("%s\n%d\n"), *LockToken, FPlatformProcess::GetCurrentProcessId());
		if (!FFileHelper::SaveStringToFile(Contents, *FPaths::Combine(LockDirPath, LockOwnerFileName)))
		{
			return false;
		}

		LastHeartbeatSeconds = FPlatformTime::Seconds();
		return true;
	}

	void FUnrealCanvasInstaller::HeartbeatLock()
	{
		if (LockDirPath.IsEmpty() ||
			FPlatformTime::Seconds() - LastHeartbeatSeconds < LockHeartbeatSeconds)
		{
			return;
		}

		// Check ownership before refreshing, because a live holder CAN be evicted: the
		// acquire-side sweep reads the marker's age and deletes the directory as two
		// separate steps, so two editors that both judge a lock stale can have the
		// second delete the first's freshly created replacement and then create its own.
		//
		// That window cannot be closed with the directory primitives available here —
		// there is no atomic compare-and-delete — so instead of pretending it is shut,
		// detect the outcome. Noticing within one heartbeat turns "two bootstraps run to
		// completion against the same --dest, one failing its rename with a confusing
		// message" into "the evicted one stops and says why", which bounds the overlap
		// to LockHeartbeatSeconds rather than the whole install.
		FString Contents;
		const bool bStillOurs =
			FFileHelper::LoadFileToString(Contents, *FPaths::Combine(LockDirPath, LockOwnerFileName)) &&
			Contents.StartsWith(LockToken);

		if (!bStillOurs)
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning,
				"[UnrealCanvasInstall] Install lock at %ls was taken over by another editor; aborting this install.",
				*LockDirPath);

			CancelDownload();
			if (ProcessHandle.IsValid())
			{
				FPlatformProcess::TerminateProc(ProcessHandle);
				FPlatformProcess::CloseProc(ProcessHandle);
				ProcessHandle.Reset();
			}
			if (ReadPipe || WritePipe)
			{
				FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
				ReadPipe = WritePipe = nullptr;
			}

			// Finish -> ReleaseLock, whose token check leaves the new owner's lock alone.
			// The staging tree the killed child leaves behind is reclaimed by the
			// bootstrap's age-gated sweep on a later install.
			Finish(false, LOCTEXT("LockLost",
				"Another Unreal Editor took over the Unreal Canvas install. Wait for it to finish, then retry."));
			return;
		}

		// Best effort. One failed refresh is not worth aborting an extraction that is
		// already under way; only sustained failure lets the lock look stale, and the
		// ownership check on release still prevents us from freeing someone else's.
		WriteLockOwner();
	}

	void FUnrealCanvasInstaller::ReleaseLock()
	{
		if (LockDirPath.IsEmpty())
		{
			return;
		}

		// Release only a lock still stamped with OUR token. If another editor decided
		// ours was stale, deleted it and created its own at the identical path, deleting
		// by path alone would strip a live holder's lock and let a third editor in
		// behind it. Leaving a lock we no longer own is the safe error: its real owner
		// heartbeats it, and the stale sweep reclaims it if that owner dies.
		FString Contents;
		const bool bOurs =
			FFileHelper::LoadFileToString(Contents, *FPaths::Combine(LockDirPath, LockOwnerFileName)) &&
			Contents.StartsWith(LockToken);

		if (bOurs)
		{
			IFileManager::Get().DeleteDirectory(*LockDirPath, /*RequireExists=*/false, /*Tree=*/true);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning,
				"[UnrealCanvasInstall] Install lock at %ls is no longer ours; leaving it for its owner.",
				*LockDirPath);
		}

		LockDirPath.Empty();
		LockToken.Empty();
	}

	void FUnrealCanvasInstaller::Finish(bool bSuccess, const FText& Reason)
	{
		CancelDownload();
		for (FString* TempPath : { &DownloadedZipPath, &LorePartPath })
		{
			if (!TempPath->IsEmpty())
			{
				IFileManager::Get().Delete(**TempPath, /*RequireExists=*/false, /*EvenReadOnly=*/true);
				TempPath->Empty();
			}
		}
		PendingRemote.Reset();
		ReleaseLock();
		Progress = bSuccess ? 1.0f : Progress;
		OnInstallFinishedDelegate.Broadcast(bSuccess, Reason);
	}

	bool FUnrealCanvasInstaller::StartDownload(const FString& Url, const FString& Path, float ActivityTimeoutSeconds,
		void (FUnrealCanvasInstaller::*OnComplete)(FHttpRequestPtr, FHttpResponsePtr, bool))
	{
		FArchive* Writer = IFileManager::Get().CreateFileWriter(*Path);
		if (!Writer)
		{
			return false;
		}
		DownloadArchive = MakeShareable(Writer);

		// Expected size for the progress bar: the zip's from the manifest, or the Lore
		// library's once the zip is installed.
		int64 ExpectedBytes = 0;
		if (PendingRemote.IsSet())
		{
			if (!LorePartPath.IsEmpty() && PendingRemote->Lore.IsSet())
			{
				ExpectedBytes = PendingRemote->Lore->Size;
			}
			else if (const FUnrealCanvasPlatformAsset* Asset = PendingRemote->Release.FindPlatform(GetRunningPlatformKey()))
			{
				ExpectedBytes = Asset->Size;
			}
		}
		const bool bReportsProgress = LorePartPath.IsEmpty() && ExpectedBytes > 0;

		// Plain anonymous GET: the store serves zips as a 302 to a pre-signed URL, which
		// every platform's HTTP backend follows, and a credential header would be both
		// unnecessary and forwarded to that third-party host.
		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(Url);
		Request->SetVerb(TEXT("GET"));
		Request->SetActivityTimeout(ActivityTimeoutSeconds);
		Request->SetResponseBodyReceiveStream(DownloadArchive.ToSharedRef());
		// Raw this is safe: requests complete on the game thread, and CancelDownload,
		// called from the destructor and from Finish, unbinds before this object goes away.
		if (bReportsProgress)
		{
			Request->OnRequestProgress64().BindLambda([this, ExpectedBytes](FHttpRequestPtr, uint64 /*BytesSent*/, uint64 BytesReceived)
			{
				Progress = FMath::Clamp(static_cast<float>(static_cast<double>(BytesReceived) / ExpectedBytes), 0.0f, 1.0f);
				ProgressMessage = FText::Format(LOCTEXT("DownloadingProgress", "Downloading Unreal Canvas {0} ({1} of {2})"),
					FText::FromString(PendingVersion), FText::AsMemory(BytesReceived), FText::AsMemory(static_cast<uint64>(ExpectedBytes)));
			});
		}
		Request->OnProcessRequestComplete().BindRaw(this, OnComplete);
		HttpRequest = Request;

		// A request that fails its pre-checks completes synchronously, inside
		// ProcessRequest, before that returns false. The completion handler has then
		// already reset HttpRequest and finished (or moved on); reporting false as well
		// would have the caller finish the same install a second time.
		if (!Request->ProcessRequest() && HttpRequest == Request)
		{
			CancelDownload();
			return false;
		}
		return true;
	}

	void FUnrealCanvasInstaller::CancelDownload()
	{
		if (HttpRequest.IsValid())
		{
			const FHttpRequestPtr Request = MoveTemp(HttpRequest);
			HttpRequest.Reset();
			Request->OnProcessRequestComplete().Unbind();
			Request->OnRequestProgress64().Unbind();
			Request->CancelRequest();
		}
		if (DownloadArchive.IsValid())
		{
			DownloadArchive->Close();
			DownloadArchive.Reset();
		}
	}

	void FUnrealCanvasInstaller::HandleZipDownloaded(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected)
	{
		HttpRequest.Reset();
		if (DownloadArchive.IsValid())
		{
			// Flushed and closed before the bootstrap opens the file.
			DownloadArchive->Close();
			DownloadArchive.Reset();
		}

		const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
		if (!bConnected || Code != 200)
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning, "[UnrealCanvasInstall] Download of %ls failed: connected=%ls, HTTP %d",
				PendingRemote.IsSet() ? *PendingRemote->ZipUrl : TEXT(""), bConnected ? TEXT("yes") : TEXT("no"), Code);
			FText Reason;
			if (Code == 404)
			{
				Reason = LOCTEXT("ZipGone", "This build is no longer on the server. Refresh the list.");
			}
			else if (bConnected)
			{
				Reason = FText::Format(LOCTEXT("ZipHttpStatus",
					"The Unreal Canvas download failed: the server answered HTTP {0}."), FText::AsNumber(Code));
			}
			else
			{
				Reason = LOCTEXT("ZipUnreachable",
					"The Unreal Canvas download failed: the server could not be reached, or stopped responding.");
			}
			Finish(false, Reason);
			return;
		}

		UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Downloaded %lld bytes for %ls.",
			IFileManager::Get().FileSize(*DownloadedZipPath), *PendingVersion);
		LaunchBootstrap(DownloadedZipPath, PendingSha256);
	}

	void FUnrealCanvasInstaller::FinishRemoteInstall()
	{
		const FString BuildFolder = FPaths::Combine(GetInstallRoot(), PendingVersion);

		// After the bootstrap's rename, not inside its staging, so this is the one
		// non-atomic step: a crash here leaves a build whose LoadBuildManifest falls back
		// to the Binaries manifest, which on this stream does not exist. The server still
		// runs; only the per-build ffmpeg path and asset list are missing until reinstall.
		const FString ManifestPath = FPaths::Combine(BuildFolder, UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
		if (!FFileHelper::SaveStringToFile(PendingRemote->Json, *ManifestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning, "[UnrealCanvasInstall] Could not write %ls.", *ManifestPath);
		}

		if (!PendingRemote->Lore.IsSet())
		{
			Finish(true, FText::GetEmpty());
			return;
		}

		Progress = 0.95f;
		ProgressMessage = LOCTEXT("DownloadingLore", "Downloading the Lore library");
		LorePartPath = FPaths::Combine(BuildFolder, TEXT(".lore.part"));
		if (!StartDownload(PendingRemote->LoreUrl, LorePartPath, LoreActivityTimeoutSeconds, &FUnrealCanvasInstaller::HandleLoreDownloaded))
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning, "[UnrealCanvasInstall] Lore is unavailable for this build: the download could not start.");
			Finish(true, FText::GetEmpty());
		}
	}

	void FUnrealCanvasInstaller::HandleLoreDownloaded(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected)
	{
		HttpRequest.Reset();
		if (DownloadArchive.IsValid())
		{
			DownloadArchive->Close();
			DownloadArchive.Reset();
		}

		// Lore is optional at runtime and the server reports its absence itself, so
		// every failure here is a warning and the install still succeeds.
		const FUnrealCanvasLoreAsset& Lore = PendingRemote->Lore.GetValue();
		const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
		FString Problem;
		if (!bConnected || Code != 200)
		{
			Problem = FString::Printf(TEXT("HTTP %d"), Code);
		}
		else if (IFileManager::Get().FileSize(*LorePartPath) != Lore.Size)
		{
			Problem = TEXT("size mismatch");
		}
		else if (UnrealCanvasBlobHash::FromFileContents(LorePartPath) != Lore.Sha256)
		{
			Problem = TEXT("sha256 mismatch");
		}
		else if (!IFileManager::Get().Move(*FPaths::Combine(FPaths::GetPath(LorePartPath), Lore.File), *LorePartPath, /*bReplace=*/true))
		{
			Problem = TEXT("could not move it into place");
		}

		if (Problem.IsEmpty())
		{
			LorePartPath.Empty();
			UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Installed %ls beside %ls.", *Lore.File, UE::UnrealCanvas::ExternalNames::ServerName);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning, "[UnrealCanvasInstall] Lore is unavailable for this build: %ls", *Problem);
		}
		Finish(true, FText::GetEmpty());
	}

	void FUnrealCanvasInstaller::CancelRemoteInstall(const FText& Reason)
	{
		if (PendingRemote.IsSet() && HttpRequest.IsValid() && LorePartPath.IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Cancelling the download of %ls.", *PendingVersion);
			Finish(false, Reason);
		}
	}

	void FUnrealCanvasInstaller::SweepStaleDownloads(const FString& InstallRoot)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(InstallRoot, FString::Printf(TEXT("%s*"), DownloadFilePrefix)),
			/*Files=*/true, /*Directories=*/false);
		for (const FString& File : Files)
		{
			const FString Path = FPaths::Combine(InstallRoot, File);
			if ((FDateTime::UtcNow() - IFileManager::Get().GetTimeStamp(*Path)).GetTotalSeconds() >= StaleDownloadSeconds)
			{
				IFileManager::Get().Delete(*Path, /*RequireExists=*/false, /*EvenReadOnly=*/true);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
