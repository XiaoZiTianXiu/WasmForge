// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FIoStoreScriptRunner.h"
#include "SIoStoreDependencyViewer.h"
#include "IoStoreLoader.h"
#include "IoStoreZenQuery.h"
#include "IoStoreConfigHelpers.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/MessageDialog.h"
#include "Misc/FileHelper.h"

FIoStoreScriptRunner::FIoStoreScriptRunner(TSharedPtr<SIoStoreDependencyViewer> InViewer,
	TSharedPtr<SWindow> InWindow,
	const FIoStoreScript& InScript)
	: Viewer(InViewer), Window(InWindow), Script(InScript)
{
	ZenExePath = FString();
	OidcExePath = FString();

	IoStoreConfig::FindZenExePath(ZenExePath);
	IoStoreConfig::FindOidcTokenExePath(OidcExePath, ZenExePath);

	// Script automation: auto-close progress dialogs so subsequent steps aren't blocked by a modal dialog.
	if (Viewer.IsValid())
	{
		Viewer->SetAutoCloseProgressDialogs(true);
	}

	UE_LOGF(LogTemp, Display, "IoStoreScriptRunner created with %d steps", Script.Steps.Num());
}

FIoStoreScriptRunner::~FIoStoreScriptRunner() = default;

void FIoStoreScriptRunner::RequestCancel()
{
	UE_LOGF(LogTemp, Warning, "Script execution cancelled by user");
	bCancelRequested = true;
}

bool FIoStoreScriptRunner::Tick(float DeltaTime)
{
	if (bIsFinished || !Viewer.IsValid())
	{
		return false;
	}

	if (bCancelRequested)
	{
		ExitCode = 2;
		bIsFinished = true;
		return false;
	}

	// Handle sleep-style wait
	if (bWaiting)
	{
		WaitRemaining -= DeltaTime;
		if (WaitRemaining <= 0.0f)
		{
			bWaiting = false;
			UE_LOGF(LogTemp, Display, "Wait completed, continuing script");
		}
		else
		{
			return true;
		}
	}

	// If we kicked off an async op on the previous tick, wait for it to drain
	if (bWaitingForOperation)
	{
		if (Viewer->IsOperationInProgress())
		{
			return true;  // still busy; keep ticking
		}
		// Operation finished - advance to next step
		bWaitingForOperation = false;
		CurrentStep++;
	}

	// Execute current step
	if (CurrentStep < Script.Steps.Num())
	{
		const FIoStoreScriptStep& Step = Script.Steps[CurrentStep];
		FString ErrorMessage;

		UE_LOGF(LogTemp, Display, "Executing script step %d/%d", CurrentStep + 1, Script.Steps.Num());

		if (!ExecuteStep(Step, ErrorMessage))
		{
			ShowErrorAndExit(ErrorMessage);
			return false;
		}

		// If this step kicked off an async op, bWaitingForOperation is set; Tick handles advancement.
		// Otherwise, advance immediately.
		if (!bWaitingForOperation)
		{
			CurrentStep++;
		}
		return true;
	}

	// All steps completed
	UE_LOGF(LogTemp, Display, "Script completed successfully");
	bIsFinished = true;
	ExitCode = 0;

	if (Window.IsValid())
	{
		Window->RequestDestroyWindow();
	}

	return false;
}

bool FIoStoreScriptRunner::ExecuteStep(const FIoStoreScriptStep& Step, FString& OutError)
{
	switch (Step.Action)
	{
		case EIoStoreScriptAction::LoadCloudBuild:
		{
			FString Namespace = Step.Params.FindRef(TEXT("namespace"));
			FString Bucket = Step.Params.FindRef(TEXT("bucket"));
			FString BuildId = Step.Params.FindRef(TEXT("buildId"));
			FString DownloadPath = Step.Params.FindRef(TEXT("downloadPath"));
			FString BuildName = Step.Params.FindRef(TEXT("buildName"));
			FString Changelist = Step.Params.FindRef(TEXT("changelist"));
			FString Platforms = Step.Params.FindRef(TEXT("platforms"));
			bool bPartial = Step.Params.FindRef(TEXT("partial")) == TEXT("true");

			if (Namespace.IsEmpty() || Bucket.IsEmpty() || BuildId.IsEmpty() || DownloadPath.IsEmpty())
			{
				OutError = TEXT("LoadCloudBuild requires: namespace, bucket, buildId, downloadPath");
				return false;
			}

			FString EffectiveBuildName = BuildName.IsEmpty() ? FString::Printf(TEXT("Script-%s"), *BuildId) : BuildName;
			FString EffectiveChangelist = Changelist;
			if (EffectiveChangelist.IsEmpty())
			{
				EffectiveChangelist = IoStoreConfig::ParseChangelistFromBuildName(EffectiveBuildName);
			}

			IoStoreZenQuery::FCloudBuild Build(EffectiveBuildName, BuildId, EffectiveChangelist, Bucket, Namespace, FDateTime::Now());
			FString ProxyUrl = IoStoreZenQuery::GetDefaultProxyUrl();

			FString ErrorMsg;
			if (!IoStoreZenQuery::DownloadBuild(ZenExePath, OidcExePath, ProxyUrl, Build, DownloadPath, bPartial, ErrorMsg))
			{
				OutError = FString::Printf(TEXT("Failed to download build: %s"), *ErrorMsg);
				return false;
			}

			IoStoreConfig::FCloudBuildConfig DlConfig;
			DlConfig.BuildName = EffectiveBuildName;
			DlConfig.BuildId = BuildId;
			DlConfig.Changelist = EffectiveChangelist;
			DlConfig.Namespace = Namespace;
			DlConfig.BucketId = Bucket;
			DlConfig.Host = ProxyUrl;
			DlConfig.bPartialDownload = bPartial;

			if (!Platforms.IsEmpty())
			{
				DlConfig.Platforms = Platforms;
			}
			else
			{
				TArray<FString> PlatformDirs = IoStoreConfig::ScanPlatformDirectories(DownloadPath);
				if (PlatformDirs.Num() > 0)
				{
					DlConfig.Platforms = FString::Join(PlatformDirs, TEXT(", "));
				}
			}

			IoStoreConfig::WriteDownloadIni(DownloadPath, DlConfig);

			FString DownloadIniPath = FPaths::Combine(DownloadPath, TEXT("download.ini"));
			IoStoreConfig::FCloudBuildConfig Config;
			if (!IoStoreConfig::ParseDownloadIni(DownloadIniPath, Config))
			{
				OutError = TEXT("Failed to parse generated download.ini");
				return false;
			}

			if (!Viewer->BeginLoadCloudBuild(Config))
			{
				OutError = TEXT("Failed to start cloud build load");
				return false;
			}

			bWaitingForOperation = true;
			return true;
		}

		case EIoStoreScriptAction::LoadCloudBuildIni:
		{
			FString IniPath = Step.Params.FindRef(TEXT("path"));
			if (IniPath.IsEmpty())
			{
				OutError = TEXT("LoadCloudBuildIni requires: path (to download.ini)");
				return false;
			}

			IoStoreConfig::FCloudBuildConfig Config;
			if (!IoStoreConfig::ParseDownloadIni(IniPath, Config))
			{
				OutError = FString::Printf(TEXT("Failed to parse download.ini: %s"), *IniPath);
				return false;
			}

			if (!Viewer->BeginLoadCloudBuild(Config))
			{
				OutError = FString::Printf(TEXT("Failed to start cloud build load from: %s"), *IniPath);
				return false;
			}

			bWaitingForOperation = true;
			return true;
		}

		case EIoStoreScriptAction::LoadDirectory:
		{
			FString DirectoryPath = Step.Params.FindRef(TEXT("path"));
			if (DirectoryPath.IsEmpty())
			{
				OutError = TEXT("LoadDirectory requires: path");
				return false;
			}

			if (!Viewer->BeginLoadFromDirectory(DirectoryPath))
			{
				OutError = TEXT("Failed to start directory load");
				return false;
			}

			bWaitingForOperation = true;
			return true;
		}

		case EIoStoreScriptAction::ListBuilds:
		{
			FString Namespace = Step.Params.FindRef(TEXT("namespace"));
			FString Filter = Step.Params.FindRef(TEXT("filter"));
			FString OutputPath = Step.Params.FindRef(TEXT("output"));

			if (Namespace.IsEmpty() || OutputPath.IsEmpty())
			{
				OutError = TEXT("ListBuilds requires: namespace, output");
				return false;
			}

			FString ProxyUrl = IoStoreZenQuery::GetDefaultProxyUrl();
			FString Bucket = Step.Params.FindRef(TEXT("bucket"));

			TArray<IoStoreZenQuery::FCloudBuild> Builds;
			FString JsonString, ErrorMsg;
			if (!IoStoreZenQuery::QueryBuildsToJson(ZenExePath, OidcExePath, ProxyUrl, Namespace, Bucket, /*MaxBuildsPerBucket=*/0, Builds, JsonString, ErrorMsg))
			{
				OutError = FString::Printf(TEXT("Failed to query builds: %s"), *ErrorMsg);
				return false;
			}

			if (!FFileHelper::SaveStringToFile(JsonString, *OutputPath))
			{
				OutError = FString::Printf(TEXT("Failed to write builds JSON to: %s"), *OutputPath);
				return false;
			}

			return true;
		}

		case EIoStoreScriptAction::Wait:
		{
			FString SecondsStr = Step.Params.FindRef(TEXT("seconds"));
			if (SecondsStr.IsEmpty())
			{
				OutError = TEXT("Wait requires: seconds");
				return false;
			}

			WaitRemaining = FCString::Atof(*SecondsStr);
			bWaiting = true;
			UE_LOGF(LogTemp, Display, "Waiting for %.1f seconds", WaitRemaining);
			return true;
		}

		case EIoStoreScriptAction::ExportAssets:
		{
			FString OutputPath = Step.Params.FindRef(TEXT("output"));
			if (OutputPath.IsEmpty())
			{
				OutError = TEXT("ExportAssets requires: output");
				return false;
			}

			if (!Viewer->BeginExportAssetsToJson(OutputPath))
			{
				OutError = TEXT("Failed to start assets export");
				return false;
			}

			bWaitingForOperation = true;
			return true;
		}

		case EIoStoreScriptAction::ExportDeps:
		{
			FString OutputPath = Step.Params.FindRef(TEXT("output"));
			FString RootPackage = Step.Params.FindRef(TEXT("root"));
			int32 Depth = -1;

			if (OutputPath.IsEmpty())
			{
				OutError = TEXT("ExportDeps requires: output");
				return false;
			}

			FString DepthStr = Step.Params.FindRef(TEXT("depth"));
			if (!DepthStr.IsEmpty())
			{
				Depth = FCString::Atoi(*DepthStr);
			}

			if (!Viewer->BeginExportDepsToJson(OutputPath, RootPackage, Depth))
			{
				OutError = TEXT("Failed to start deps export");
				return false;
			}

			bWaitingForOperation = true;
			return true;
		}

		case EIoStoreScriptAction::SelectAsset:
		{
			FString AssetName = Step.Params.FindRef(TEXT("name"));
			if (AssetName.IsEmpty())
			{
				OutError = TEXT("SelectAsset requires: name");
				return false;
			}

			Viewer->SelectAsset(AssetName);
			return true;
		}

		case EIoStoreScriptAction::Quit:
		{
			UE_LOGF(LogTemp, Display, "Script reached Quit action");
			bIsFinished = true;
			ExitCode = 0;
			if (Window.IsValid())
			{
				Window->RequestDestroyWindow();
			}
			return true;
		}

		default:
		{
			OutError = TEXT("Unknown action");
			return false;
		}
	}
}

void FIoStoreScriptRunner::ShowErrorAndExit(const FString& ErrorMessage)
{
	UE_LOGF(LogTemp, Error, "Script execution failed: %ls", *ErrorMessage);

	bIsFinished = true;
	ExitCode = 1;

	// Don't open a modal error dialog — the script is automated so no user is present to dismiss it.
	// Just close the main window to trigger clean shutdown.
	if (Window.IsValid())
	{
		Window->RequestDestroyWindow();
	}
}
