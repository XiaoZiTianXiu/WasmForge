// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/Delegate.h"
#include "Interfaces/IHttpRequest.h"
#include "Internationalization/Text.h"
#include "Misc/DateTime.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Install/UnrealCanvasReleaseManifest.h"

namespace UE::UnrealCanvasBridge
{
	/** The index.json channel key an entry was listed under. */
	enum class EUnrealCanvasRemoteChannel : uint8
	{
		Release,
		Dev,
		Preview,
		Pr,
		Branch,
	};

	UNREALCANVASBRIDGE_API const TCHAR* LexToString(EUnrealCanvasRemoteChannel Channel);

	/** One complete build listed in the store's index.json, validated at parse time. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasRemoteBuild
	{
		EUnrealCanvasRemoteChannel Channel = EUnrealCanvasRemoteChannel::Dev;

		/** The build's version, which is also its install folder name. Matches its
		 *  channel's version shape, so it is a safe path segment. */
		FString Version;

		/** Store-relative folder ("dev/<version>/") and manifest path, both validated
		 *  against the exact shape the version and channel imply. */
		FString Path;
		FString ManifestPath;

		/** build_channel == "preview". Installed, such a build is a preview build to
		 *  version discovery as well. */
		bool bIsPreviewBuild = false;

		FString Branch;
		FString BranchSlug;
		int32 PrNumber = 0;
		FString CommitSubject;

		/** Parsed to UTC. Zero when the index carried no parseable date. */
		FDateTime CommitTime;
		FDateTime ReleasedAt;

		FString ServerVersion;
		TArray<FString> Platforms;
		TArray<FString> LorePlatforms;

		/** Release and dev builds are the only ones Latest may pick on its own. Every
		 *  other channel needs Show Preview Builds to be listed at all, and is only
		 *  ever installed because the user picked it. */
		bool IsOfferedAutomatically() const
		{
			return Channel == EUnrealCanvasRemoteChannel::Release || Channel == EUnrealCanvasRemoteChannel::Dev;
		}
	};

	/** A parsed index.json: every valid entry across all channels the plugin knows,
	 *  in index order (newest first within a channel). */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasRemoteIndex
	{
		TArray<FUnrealCanvasRemoteBuild> Builds;

		/** Entries the index listed that failed validation and were left out. */
		int32 DroppedEntries = 0;

		/** The index's download_base, without a trailing slash: where zips are served
		 *  from when that is not the store itself. Empty for a store that serves its
		 *  own zips. See MakeDownloadUrl. */
		FString DownloadBaseUrl;
	};

	/**
	 * Parse and validate index.json. Unset on malformed JSON or a schema other than 1.
	 * Unknown channel keys are ignored; an entry whose version, path or manifest does
	 * not match the shape its channel defines is dropped and counted, since those
	 * strings name the install folder and the download URL.
	 */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasRemoteIndex> ParseRemoteIndex(const FString& Json, FString* OutError = nullptr);

	/**
	 * The builds this editor may list: offered for PlatformKey, with a server
	 * version this plugin supports, and from a release or dev channel unless
	 * bIncludePreviewBuilds. Order is preserved.
	 */
	UNREALCANVASBRIDGE_API TArray<FUnrealCanvasRemoteBuild> FilterRemoteBuilds(
		const TArray<FUnrealCanvasRemoteBuild>& Builds,
		const FString& PlatformKey,
		bool bIncludePreviewBuilds);

	/** The release or dev build with the newest commit date, or nullptr. Never a
	 *  preview, PR or branch build, whatever the filter let through. */
	UNREALCANVASBRIDGE_API const FUnrealCanvasRemoteBuild* FindNewestOfferedBuild(const TArray<FUnrealCanvasRemoteBuild>& Builds);

	/**
	 * "<StoreUrl>/<RelativePath>", or empty when the result is not a plain https URL
	 * made of unreserved characters. Every URL this plugin requests is built here, so
	 * a hostile index or setting cannot point a download at a query, a fragment, a
	 * parent folder or another scheme.
	 */
	UNREALCANVASBRIDGE_API FString MakeStoreUrl(const FString& StoreUrl, const FString& RelativePath);

	/**
	 * The URL of one of Build's zips, or empty when it is not a URL MakeStoreUrl accepts.
	 * A store that serves its own zips keeps them beside the manifest:
	 * "<StoreUrl>/<Build.Path><ZipName>". A store whose index names a download_base
	 * holds only the index and manifests, and its zips are the files of a release
	 * named after the version: "<DownloadBaseUrl>/<Build.Version>/<ZipName>".
	 */
	UNREALCANVASBRIDGE_API FString MakeDownloadUrl(
		const FString& StoreUrl,
		const FString& DownloadBaseUrl,
		const FUnrealCanvasRemoteBuild& Build,
		const FString& ZipName);

	/** The Lore library a manifest's internal_assets block pins for one platform. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasLoreAsset
	{
		/** Store-relative path, rebuilt from the validated fields rather than trusted. */
		FString Path;

		/** One of the library names the server loads from beside its executable. */
		FString File;

		FString Sha256;
		int64 Size = 0;
	};

	/** Unset when the manifest has no Lore for PlatformKey or its descriptor fails
	 *  validation. Never an error: Lore is optional at runtime. */
	UNREALCANVASBRIDGE_API TOptional<FUnrealCanvasLoreAsset> ParseLoreAsset(const FString& ManifestJson, const FString& PlatformKey);

	/** A build's manifest, fetched and checked against its index entry. */
	struct UNREALCANVASBRIDGE_API FUnrealCanvasRemoteManifest
	{
		FUnrealCanvasReleaseInfo Release;

		/** The bytes as served, kept so the installed build carries exactly them. */
		FString Json;

		/** The store the manifest was fetched from. */
		FString StoreUrl;

		/** MakeDownloadUrl for the running platform's zip. */
		FString ZipUrl;

		TOptional<FUnrealCanvasLoreAsset> Lore;

		/** <StoreUrl>/<Lore.Path>; empty when Lore is unset. */
		FString LoreUrl;
	};

	DECLARE_MULTICAST_DELEGATE(FOnRemoteCatalogChanged);

	/** Exactly one of Manifest or Error is meaningful: Manifest when set, Error otherwise. */
	DECLARE_DELEGATE_TwoParams(FOnRemoteManifestFetched, const TOptional<FUnrealCanvasRemoteManifest>& /*Manifest*/, const FText& /*Error*/);

	/**
	 * The build server's catalog: index.json fetched over anonymous HTTPS, with the
	 * last good copy kept on disk so an offline editor still lists what it saw last.
	 *
	 * Only plain file GETs are made. This store answers its storage API with 403 to
	 * anonymous callers, and plain reads need no credentials, so none are ever sent.
	 * Requests complete on the game thread, and every completion holds only a weak
	 * pointer, so a catalog torn down mid-request is never touched.
	 */
	class UNREALCANVASBRIDGE_API FUnrealCanvasRemoteCatalog : public TSharedFromThis<FUnrealCanvasRemoteCatalog>
	{
	public:
		enum class EStatus : uint8
		{
			/** No store URL: Local paths mode, or an unusable URL. No request is made. */
			Off,
			Fetching,
			/** Builds come from a response received this session. */
			Live,
			/** The server could not be read; builds come from the disk cache. */
			Cached,
			/** The server could not be read and there is no cache for this URL. */
			Unavailable,
			/** A build server is selected, but its URL is not a plain https URL MakeStoreUrl accepts. */
			InvalidUrl,
		};

		/** Fetch <StoreUrl>/index.json, replacing any fetch in flight. An empty
		 *  StoreUrl clears the catalog and makes no request. Before the first response,
		 *  the disk cache for this URL (if any) is loaded so the list is never empty
		 *  just because the network is slow. */
		void Refresh(const FString& StoreUrl);

		/** Cancel requests in flight and drop every listener. Call on module shutdown. */
		void Shutdown();

		/** Validated builds across every channel, unfiltered. */
		const TArray<FUnrealCanvasRemoteBuild>& GetBuilds() const { return Builds; }

		const FString& GetStoreUrl() const { return StoreUrl; }

		EStatus GetStatus() const { return Status; }

		/** One line for the settings page: where the list came from, or why it is empty. */
		FText GetStatusText() const;

		/** Fired on the game thread whenever GetBuilds() or GetStatus() changes. */
		FOnRemoteCatalogChanged& OnChanged() { return OnChangedDelegate; }

		/** Fetch and validate Build's manifest from the current store. The callback runs
		 *  on the game thread, possibly synchronously when validation fails up front. */
		void FetchManifest(const FUnrealCanvasRemoteBuild& Build, FOnRemoteManifestFetched Callback);

		/** <UserSettingsDir>/<SharedFolderName>/artifactory-index.json. A sibling of the install
		 *  root, since everything inside it is a candidate build folder. */
		static FString GetCachePath();

	private:
		void HandleIndexResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected);
		bool LoadCache(const FString& ForStoreUrl);
		void SaveCache(const FString& IndexJson) const;
		void SetFailed(const FText& Reason);

		FString StoreUrl;
		/** FUnrealCanvasRemoteIndex::DownloadBaseUrl of the index Builds came from. */
		FString DownloadBaseUrl;
		TArray<FUnrealCanvasRemoteBuild> Builds;
		EStatus Status = EStatus::Off;
		FText FailureReason;
		/** When the listed builds were last read from the server, this session or a
		 *  previous one (the cache file's time). */
		FDateTime CacheTime;
		bool bHadLiveResponse = false;
		FHttpRequestPtr PendingIndexRequest;
		TArray<FHttpRequestPtr> PendingManifestRequests;
		FOnRemoteCatalogChanged OnChangedDelegate;
	};
}
