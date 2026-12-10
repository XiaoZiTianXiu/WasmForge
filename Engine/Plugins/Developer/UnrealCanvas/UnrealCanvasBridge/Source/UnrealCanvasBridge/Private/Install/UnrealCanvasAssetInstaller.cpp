// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasAssetInstaller.h"

#include "Install/UnrealCanvasInstaller.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasInstall"

namespace UE::UnrealCanvasBridge
{
	/**
	 * Point the child interpreter at a CA bundle, so its HTTPS downloads verify.
	 *
	 * The engine's bundled Linux Python is built with OPENSSLDIR=/, so its default
	 * trust paths are "//cert.pem" and "//certs" -- neither of which exists on any
	 * distribution. It imports ssl happily and then loads ZERO CA certificates, so
	 * every download fails CERTIFICATE_VERIFY_FAILED. There is no certifi in the
	 * bundle to fall back on. Stage 1 never noticed because it only reads a local
	 * zip; Stage 2 is the first thing here to touch the network.
	 *
	 * Set in this process rather than the child's, because UE exposes no per-child
	 * environment (neither CreateProc overload nor FProcessStartInfo carries one)
	 * and children inherit ours.
	 *
	 * Engine/Content/Certificates/ThirdParty/cacert.pem is used in preference to
	 * anything on the host: it is the store the editor's own SSL module already
	 * trusts, so this grants the runner no more trust than the editor has, and it
	 * does not depend on where a given distribution files its certificates.
	 *
	 * Never overwrites an existing value -- a CI image or a user behind a corporate
	 * MITM proxy has already set this deliberately, and replacing it would break the
	 * downloads this exists to fix. Left alone on Windows, where the bundled
	 * interpreter resolves certificates without help; there is no reason to perturb
	 * the one platform this path already works on.
	 */
	static void EnsureChildCertificateEnvironment()
	{
#if !PLATFORM_WINDOWS
		const TCHAR* CertFileVar = TEXT("SSL_CERT_FILE");
		if (!FPlatformMisc::GetEnvironmentVariable(CertFileVar).IsEmpty())
		{
			return;
		}

		const FString CaBundle = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::EngineContentDir(), TEXT("Certificates"), TEXT("ThirdParty"), TEXT("cacert.pem")));

		if (!FPaths::FileExists(CaBundle))
		{
			// Downloads will fail verification, but say so here rather than leaving
			// the user to decode a CERTIFICATE_VERIFY_FAILED from the child.
			UE_LOGF(LogUnrealCanvasInstall, Warning,
				"[UnrealCanvasInstall] No CA bundle at %ls, and SSL_CERT_FILE is unset. The engine's "
				"bundled Python trusts no certificates by default, so downloads will fail to "
				"verify. Set SSL_CERT_FILE to a CA bundle to work around this.",
				*CaBundle);
			return;
		}

		FPlatformMisc::SetEnvironmentVar(CertFileVar, *CaBundle);
		UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Set SSL_CERT_FILE for child downloads: %ls", *CaBundle);
#endif
	}

	bool FUnrealCanvasAssetInstaller::BeginInstall(
		const FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& SelectedIds,
		const FUnrealCanvasAssetInvocationParams& Params)
	{
		if (IsInstalling())
		{
			return false;
		}

		// A run that never starts has no items, rather than the last run's.
		DownloadItems.Reset();
		PendingIds.Reset();

		const FUnrealCanvasAssetInvocation Invocation = BuildAssetInvocation(Manifest, SelectedIds, Params);
		if (Invocation.bSkip)
		{
			// Success, not failure: a user who consented to items that this platform's
			// manifest does not offer has nothing to fix, and Unreal Canvas is fully installed.
			Finish(true, FText::GetEmpty());
			return false;
		}

		if (!FPaths::FileExists(Invocation.ScriptPath))
		{
			// The runner ships inside the release zip, so its absence means the
			// extracted build is incomplete rather than that the user is missing a sync.
			Finish(false, FText::Format(
				LOCTEXT("AssetRunnerMissing",
					"Unreal Canvas's optional-component installer is missing from the installed build:\n\n{0}\n\n"
					"Unreal Canvas is installed and will run without them. Reinstalling Unreal Canvas restores it."),
				FText::FromString(Invocation.ScriptPath)));
			return false;
		}

		const FString Python = FUnrealCanvasInstaller::GetBundledPythonPath();
		if (Python.IsEmpty())
		{
			Finish(false, LOCTEXT("AssetPythonMissing",
				"The engine's bundled Python was not found, so Unreal Canvas's optional components "
				"cannot be installed. Unreal Canvas is installed and will run without them."));
			return false;
		}

		DownloadItems = MakeDownloadItems(Manifest, SelectedIds, Params.PlatformKey);
		PendingIds.Reset(DownloadItems.Num());
		for (const FUnrealCanvasAssetDownloadItem& Item : DownloadItems)
		{
			PendingIds.Add(Item.Id);
		}

		EnsureChildCertificateEnvironment();

		Child.Reset();
		FailedIds.Reset();
		Child.OnOutputLine().BindLambda([this](const FString& Line)
		{
			// Keep the existing runner contract; no coordinated protocol rollout
			// is required to preserve an early failure across multi-GB downloads.
			for (const FString& Id : ParseFailedAssetIds(Line, PendingIds))
			{
				FailedIds.AddUnique(Id);
				const int32 Index = PendingIds.IndexOfByKey(Id);
				if (DownloadItems.IsValidIndex(Index))
				{
					DownloadItems[Index].State = FUnrealCanvasAssetDownloadItem::EState::Failed;
				}
			}
		});
		Child.OnProgressLine().BindLambda([this](float RunProgress, const FString& Message)
		{
			ApplyDownloadProgress(DownloadItems, RunProgress, Message);
		});
		if (!Child.Launch(Python, Invocation.Args))
		{
			DownloadItems.Reset();
			PendingIds.Reset();
			Finish(false, LOCTEXT("AssetLaunchFailed",
				"Unreal Canvas's optional-component installer could not be started. "
				"Unreal Canvas is installed and will run without them."));
			return false;
		}

		UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] Launched asset runner: %ls %ls",
			*Python, *Invocation.Args);
		return true;
	}

	void FUnrealCanvasAssetInstaller::Tick()
	{
		int32 ExitCode = -1;
		if (!Child.PollForExit(ExitCode))
		{
			return;
		}

		const FText Reason = DescribeAssetExitCode(ExitCode, GatherFailedLabels());
		if (!Reason.IsEmpty() && !Child.GetOutputTail().IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasInstall, Warning, "[UnrealCanvasInstall] Asset runner exited %d:\n%ls",
				ExitCode, *Child.GetOutputTail());
		}

		// Reason drives success rather than the code, so a code this build does not
		// recognise is reported instead of being silently taken for a clean run.
		FinishDownloadItems(DownloadItems, FailedIds, Reason.IsEmpty());
		Finish(Reason.IsEmpty(), Reason);
	}

	TArray<FString> FUnrealCanvasAssetInstaller::GatherFailedLabels() const
	{
		TArray<FString> Labels;
		TArray<FString> AllLabels;
		Labels.Reserve(FailedIds.Num());
		AllLabels.Reserve(DownloadItems.Num());
		for (const FUnrealCanvasAssetDownloadItem& Item : DownloadItems)
		{
			AllLabels.Add(Item.Label);
			if (FailedIds.Contains(Item.Id))
			{
				Labels.Add(Item.Label);
			}
		}

		// A runner that exits before reporting any item still needs a useful
		// fallback. Log volume no longer causes this fallback to name successful items.
		return Labels.Num() > 0 ? Labels : AllLabels;
	}

	void FUnrealCanvasAssetInstaller::Finish(bool bSuccess, const FText& Reason)
	{
		OnAssetInstallFinishedDelegate.Broadcast(bSuccess, Reason);
	}
}

#undef LOCTEXT_NAMESPACE
