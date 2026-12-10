// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Headless helpers for querying cloud builds and running zen.exe commands.
 * No Slate dependency - can be used in both GUI and CLI contexts.
 */
namespace IoStoreZenQuery
{
	/** Represents a cloud build entry returned from zen.exe builds list */
	struct FCloudBuild
	{
		FString BuildName;
		FString BuildId;
		FString Changelist;
		FString BucketId;
		FString Namespace;
		FDateTime CreatedAt;
		TArray<FString> Platforms;

		FCloudBuild() = default;
		FCloudBuild(const FString& InName, const FString& InBuildId, const FString& InCL,
			const FString& InBucket, const FString& InNamespace, const FDateTime& InDate)
			: BuildName(InName), BuildId(InBuildId), Changelist(InCL)
			, BucketId(InBucket), Namespace(InNamespace), CreatedAt(InDate) {}
	};

	/** Represents a namespace with its associated buckets */
	struct FCloudNamespace
	{
		FString Name;
		TArray<FString> Buckets;

		FCloudNamespace() = default;
		FCloudNamespace(const FString& InName) : Name(InName) {}
	};

	/** Default cloud proxy URL */
	inline const TCHAR* GetDefaultProxyUrl() { return TEXT("https://jupiter.devtools.epicgames.com"); }

	/** Serialize a FCloudBuild to a JSON object */
	TSharedPtr<FJsonObject> BuildToJsonObject(const FCloudBuild& Build);

	/**
	 * Called each poll iteration during a zen.exe command.
	 * @param NewOutput - New output captured since last call (may be empty if no new output)
	 * @param ElapsedSeconds - Seconds since the command was launched
	 */
	using FOutputCallback = TFunction<void(const FString& NewOutput, double ElapsedSeconds)>;

	/** Return true to cancel the in-progress zen.exe command */
	using FCancellationCheck = TFunction<bool()>;

	/**
	 * Run zen.exe with the given command arguments.
	 * Blocks until completion, timeout, or cancellation.
	 *
	 * @param ZenExePath - Full path to zen.exe
	 * @param Command - Arguments passed to zen.exe (not including zen.exe itself)
	 * @param OutResult - Captured stdout, capped at 50KB to prevent OOM on verbose commands
	 * @param TimeoutSeconds - Maximum wait time before force-terminating (default 2 hours)
	 * @param OnOutput - Optional callback invoked every poll iteration (for progress/Slate ticking)
	 * @param IsCancelled - Optional callback; if it returns true the process is terminated
	 * @return Exit code of zen.exe, or -1 on launch failure / timeout / cancellation
	 */
	int32 RunZenCommand(
		const FString& ZenExePath,
		const FString& Command,
		FString& OutResult,
		double TimeoutSeconds = 7200.0,
		FOutputCallback OnOutput = nullptr,
		FCancellationCheck IsCancelled = nullptr
	);

	/**
	 * Query all namespaces and their associated buckets.
	 * Runs: zen.exe builds list-namespaces --recursive ...
	 *
	 * @param ZenExePath - Full path to zen.exe
	 * @param OidcExePath - Full path to OidcToken.exe for authentication
	 * @param ProxyUrl - Cloud host URL
	 * @param OutNamespaces - Populated on success
	 * @param OutError - Error description if returns false
	 * @return true if at least one namespace was returned
	 */
	bool QueryNamespaces(
		const FString& ZenExePath,
		const FString& OidcExePath,
		const FString& ProxyUrl,
		TArray<FCloudNamespace>& OutNamespaces,
		FString& OutError
	);

	/**
	 * Query builds within a namespace across a set of buckets.
	 * Merges results by (BuildGroup, BuildId, Bucket) composite key.
	 * Results are sorted by CL number descending (newest first).
	 *
	 * @param ZenExePath - Full path to zen.exe
	 * @param OidcExePath - Full path to OidcToken.exe
	 * @param ProxyUrl - Cloud host URL
	 * @param Namespace - Namespace to query
	 * @param Buckets - Buckets to query (each generates a separate zen.exe call)
	 * @param MaxBuildsPerBucket - Per-bucket result cap passed to zen via options.max.
	 *                             0 = use zen's server default (~500). Pass a larger
	 *                             value to reach builds older than the most-recent 500.
	 * @param OutBuilds - Populated on success
	 * @param OutError - Error description if returns false
	 * @return true if at least one build was found
	 */
	bool QueryBuilds(
		const FString& ZenExePath,
		const FString& OidcExePath,
		const FString& ProxyUrl,
		const FString& Namespace,
		const TArray<FString>& Buckets,
		int32 MaxBuildsPerBucket,
		TArray<FCloudBuild>& OutBuilds,
		FString& OutError
	);

	/**
	 * Download a build from cloud storage to a local directory.
	 * Runs: zen.exe builds download ... --wildcard=<IoStore files> --clean --enable-scavenge
	 *
	 * @param ZenExePath - Full path to zen.exe
	 * @param OidcExePath - Full path to OidcToken.exe
	 * @param ProxyUrl - Cloud host URL
	 * @param Build - Build to download
	 * @param LocalPath - Local directory to download into
	 * @param bPartialDownload - If true, skip .ucas files (on-demand mode)
	 * @param OutError - Error description if returns false
	 * @param OnOutput - Optional progress callback (called every poll iteration)
	 * @param IsCancelled - Optional cancellation check
	 * @return true if download succeeded and .utoc files are present
	 */
	bool DownloadBuild(
		const FString& ZenExePath,
		const FString& OidcExePath,
		const FString& ProxyUrl,
		const FCloudBuild& Build,
		const FString& LocalPath,
		bool bPartialDownload,
		FString& OutError,
		FOutputCallback OnOutput = nullptr,
		FCancellationCheck IsCancelled = nullptr
	);

	/**
	 * Query builds in a namespace and serialize results to a JSON string.
	 * Handles bucket resolution: if BucketFilter is non-empty, queries only that bucket;
	 * otherwise queries all buckets in the namespace via QueryNamespaces.
	 *
	 * @param ZenExePath - Full path to zen.exe
	 * @param OidcExePath - Full path to OidcToken.exe
	 * @param ProxyUrl - Cloud host URL
	 * @param Namespace - Namespace to query
	 * @param BucketFilter - If non-empty, query only this bucket; otherwise discover all buckets
	 * @param MaxBuildsPerBucket - Per-bucket result cap. 0 = zen's server default (~500).
	 * @param OutBuilds - Populated with the raw build list (caller can filter/post-process)
	 * @param OutJsonString - Serialized JSON string with {"builds": [...]} format
	 * @param OutError - Error description if returns false
	 * @return true if at least one build was found
	 */
	bool QueryBuildsToJson(
		const FString& ZenExePath,
		const FString& OidcExePath,
		const FString& ProxyUrl,
		const FString& Namespace,
		const FString& BucketFilter,
		int32 MaxBuildsPerBucket,
		TArray<FCloudBuild>& OutBuilds,
		FString& OutJsonString,
		FString& OutError
	);
}
