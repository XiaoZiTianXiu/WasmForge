// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Containers/Ticker.h"

#include "Interfaces/IHttpRequest.h"

#define UE_API FAB_API

namespace BpiLib
{
	class IBpiLib;
}

typedef TSharedPtr<class IBuildInstaller, ESPMode::ThreadSafe> IBuildInstallerPtr;

enum class FAB_API EFabDownloadType
{
	// Download asset using HTTP
	HTTP,

	// Download asset using BuildPatchServices (for Unreal Engine Marketplace Assets)
	BuildPatchRequest,
	
	// Install plugin using BuildPatchServices (for Unreal Engine Marketplace Plugins)
	BuildPatchInstallRequest,

	// Install project using BuildPatchServices (for Unreal Engine projects)
	BuildPatchProjectRequest
};

struct FFabDownloadStats
{
	float PercentComplete = 0.0f;

	uint64 CompletedBytes = 0;
	uint64 TotalBytes = 0;

	uint64 DownloadStartedAt = 0;
	uint64 DownloadCompletedAt = 0;

	float DownloadSpeed = 0.0f;

	bool bIsSuccess = false;
	bool bIsCached = false;
	
	TArray<FString> DownloadedFiles;

	/** Why the download failed. Empty when it succeeded, or when the reason is not known. */
	FString Error;
};

class FFabDownloadRequest
{
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDownloadProgress, const FFabDownloadRequest*, const FFabDownloadStats&);
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDownloadComplete, const FFabDownloadRequest*, const FFabDownloadStats&);

private:
	UE_API FString GetFilenameFromURL(const FString& URL);

	UE_API void ExecuteHTTPRequest();

	static UE_API bool LoadBuildPatchServices();
	UE_API void ExecuteBuildPatchRequest();
	UE_API void ExecuteBuildPatchInstallRequest();
	UE_API void ExecuteBuildPatchProjectRequest();
	UE_API void OnPackManifestDownloaded(const FString& BaseURL);
	UE_API void OnPluginManifestDownloaded(const FString& BaseURL);
	UE_API void OnProjectManifestDownloaded(const FString& BaseURL);

	UE_API void StartDownload();

public:
	UE_API FFabDownloadRequest(const FString& AssetID, const FString& InDownloadURL, const FString& InDownloadLocation,
	                    EFabDownloadType InDownloadType = EFabDownloadType::HTTP);

	~FFabDownloadRequest() = default;

	UE_API void ExecuteRequest();
	UE_API void Cancel();

	/**
	 * Pauses a BuildPatchServices download, keeping what it staged. An HTTP download cannot pause.
	 *
	 * @return false if nothing is downloading, or the download cannot pause.
	 */
	UE_API bool Pause();

	/** @return false if the download is not paused. */
	UE_API bool Resume();

	bool IsPaused() const { return bIsPaused; }

	static UE_API void ShutdownBpsModule();

	const FFabDownloadStats& GetDownloadStats() { return DownloadStats; }

	FOnDownloadProgress& OnDownloadProgress() { return OnDownloadProgressDelegate; }
	FOnDownloadComplete& OnDownloadComplete() { return OnDownloadCompleteDelegate; }

private:
	FString AssetID;

	FString DownloadURL;

	FString DownloadLocation;

	EFabDownloadType DownloadType;

	FFabDownloadStats DownloadStats;

	FOnDownloadProgress OnDownloadProgressDelegate;
	FOnDownloadComplete OnDownloadCompleteDelegate;

	FHttpRequestPtr DownloadRequest;
	IBuildInstallerPtr BpsInstaller;

	bool bPendingCancel = false;
	bool bIsPaused = false;

	TArray<uint8> ManifestData;
	FTSTicker::FDelegateHandle BpsProgressTickerHandle;
	static UE_API FTSTicker::FDelegateHandle BpsTickerHandle;
	static UE_API TUniquePtr<BpiLib::IBpiLib> BuildPatchServices;

	friend class FFabDownloadQueue;
};

#undef UE_API
