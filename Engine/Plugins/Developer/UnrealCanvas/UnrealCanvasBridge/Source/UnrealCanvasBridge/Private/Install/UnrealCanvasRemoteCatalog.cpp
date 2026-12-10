// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasRemoteCatalog.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Regex.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasRemoteCatalog"

namespace UE::UnrealCanvasBridge
{
	namespace
	{
		constexpr int32 SupportedIndexSchema = 1;

		/** index.json and manifests are a few KB; a server that takes longer than this
		 *  is treated as unreachable rather than left to stall the version list. */
		constexpr float SmallFileTimeoutSeconds = 10.0f;

		constexpr int32 MaxBranchSlugLength = 40;

		/** The describe output every non-release version starts with:
		 *  v<semver>-<commits>-g<hex sha>, with the sha's length pinned by the publisher. */
		const TCHAR* DescribePattern = TEXT("v[0-9]+\\.[0-9]+\\.[0-9]+-[0-9]+-g[0-9a-f]{10,40}");

		/** Whole-string match. OutGroups receives capture groups 1..NumGroups. */
		bool MatchesWhole(const FString& Pattern, const FString& Text, TArray<FString>* OutGroups = nullptr, int32 NumGroups = 0)
		{
			const FRegexPattern RegexPattern(FString::Printf(TEXT("^%s$"), *Pattern));
			FRegexMatcher Matcher(RegexPattern, Text);
			if (!Matcher.FindNext())
			{
				return false;
			}
			if (OutGroups)
			{
				OutGroups->Reset();
				for (int32 Group = 1; Group <= NumGroups; ++Group)
				{
					OutGroups->Add(Matcher.GetCaptureGroup(Group));
				}
			}
			return true;
		}

		struct FKnownChannel
		{
			const TCHAR* Key;
			EUnrealCanvasRemoteChannel Channel;
		};

		bool IsLowerHexSha256(const FString& Value)
		{
			return MatchesWhole(TEXT("[0-9a-f]{64}"), Value);
		}

		bool IsBranchSlug(const FString& Slug)
		{
			return Slug.Len() <= MaxBranchSlugLength && MatchesWhole(TEXT("[a-z0-9]+(-[a-z0-9]+)*"), Slug);
		}

		/** Version shape, folder and manifest path for one entry, checked as a unit: the
		 *  version names the install folder, and path and manifest become a URL. */
		bool ValidateEntryShape(FUnrealCanvasRemoteBuild& Build, const TSharedPtr<FJsonObject>& Entry)
		{
			const FString Describe = DescribePattern;
			const FString& Version = Build.Version;

			if (!IsSafeRelativeSubpath(Version))
			{
				return false;
			}

			FString ExpectedPath;
			switch (Build.Channel)
			{
			case EUnrealCanvasRemoteChannel::Release:
				if (Build.bIsPreviewBuild || !MatchesWhole(TEXT("v[0-9]+\\.[0-9]+\\.[0-9]+"), Version))
				{
					return false;
				}
				ExpectedPath = FString::Printf(TEXT("release/%s/"), *Version);
				break;

			case EUnrealCanvasRemoteChannel::Dev:
				if (Build.bIsPreviewBuild || !MatchesWhole(Describe, Version))
				{
					return false;
				}
				ExpectedPath = FString::Printf(TEXT("dev/%s/"), *Version);
				break;

			case EUnrealCanvasRemoteChannel::Preview:
				if (!Build.bIsPreviewBuild || !MatchesWhole(Describe + TEXT("-preview"), Version))
				{
					return false;
				}
				ExpectedPath = FString::Printf(TEXT("preview/%s/"), *Version);
				break;

			case EUnrealCanvasRemoteChannel::Pr:
			{
				int32 PrNumber = 0;
				TArray<FString> Groups;
				if (!Build.bIsPreviewBuild
					|| !Entry->TryGetNumberField(TEXT("pr"), PrNumber) || PrNumber <= 0
					|| !MatchesWhole(Describe + TEXT("-pr([1-9][0-9]*)-preview"), Version, &Groups, 1)
					|| Groups.Num() != 1 || !Groups[0].Equals(FString::FromInt(PrNumber), ESearchCase::CaseSensitive))
				{
					return false;
				}
				Build.PrNumber = PrNumber;
				ExpectedPath = FString::Printf(TEXT("pr/%d/%s/"), PrNumber, *Version);
				break;
			}

			case EUnrealCanvasRemoteChannel::Branch:
			{
				// The slug is matched by construction, not by a second regex over the
				// version: "-preview" may legitimately end a slug, so only the entry's own
				// build_channel can say whether the suffix is the channel marker.
				FString Slug;
				TArray<FString> Groups;
				if (!Entry->TryGetStringField(TEXT("branch_slug"), Slug) || !IsBranchSlug(Slug)
					|| !MatchesWhole(FString::Printf(TEXT("(%s)-br-(.+)"), *Describe), Version, &Groups, 2)
					|| Groups.Num() != 2
					|| !Groups[1].Equals(Build.bIsPreviewBuild ? Slug + TEXT("-preview") : Slug, ESearchCase::CaseSensitive))
				{
					return false;
				}
				Build.BranchSlug = Slug;
				ExpectedPath = FString::Printf(TEXT("branch/%s/%s/"), *Slug, *Version);
				break;
			}
			}

			return Build.Path.Equals(ExpectedPath, ESearchCase::CaseSensitive)
				&& Build.ManifestPath.Equals(ExpectedPath + UE::UnrealCanvas::ExternalNames::ReleaseManifestName, ESearchCase::CaseSensitive);
		}

		FDateTime ParseDate(const TSharedPtr<FJsonObject>& Entry, const TCHAR* Field)
		{
			FString Text;
			FDateTime Parsed;
			if (Entry->TryGetStringField(Field, Text) && FDateTime::ParseIso8601(*Text, Parsed))
			{
				return Parsed;
			}
			return FDateTime();
		}

		bool ParseEntry(EUnrealCanvasRemoteChannel Channel, const TSharedPtr<FJsonObject>& Entry, FUnrealCanvasRemoteBuild& OutBuild)
		{
			FString BuildChannel;
			if (!Entry.IsValid()
				|| !Entry->TryGetStringField(TEXT("version"), OutBuild.Version)
				|| !Entry->TryGetStringField(TEXT("path"), OutBuild.Path)
				|| !Entry->TryGetStringField(TEXT("manifest"), OutBuild.ManifestPath)
				|| !Entry->TryGetStringField(TEXT("build_channel"), BuildChannel)
				|| !Entry->TryGetStringField(TEXT("server_version"), OutBuild.ServerVersion)
				|| !Entry->TryGetStringArrayField(TEXT("platforms"), OutBuild.Platforms))
			{
				return false;
			}
			const bool bStable = BuildChannel.Equals(TEXT("stable"), ESearchCase::CaseSensitive);
			const bool bPreview = BuildChannel.Equals(TEXT("preview"), ESearchCase::CaseSensitive);
			if (!bStable && !bPreview)
			{
				return false;
			}

			OutBuild.Channel = Channel;
			OutBuild.bIsPreviewBuild = bPreview;
			if (!ValidateEntryShape(OutBuild, Entry))
			{
				return false;
			}

			Entry->TryGetStringField(TEXT("branch"), OutBuild.Branch);
			Entry->TryGetStringField(TEXT("commit_subject"), OutBuild.CommitSubject);
			Entry->TryGetStringArrayField(TEXT("lore"), OutBuild.LorePlatforms);
			OutBuild.CommitTime = ParseDate(Entry, TEXT("commit_date"));
			OutBuild.ReleasedAt = ParseDate(Entry, TEXT("released_at"));
			return true;
		}

		/** Unreserved URL characters only, so the result has no query, fragment,
		 *  percent-escape, userinfo or whitespace for a server to reinterpret. */
		bool IsPlainHttpsUrl(const FString& Url)
		{
			return MatchesWhole(TEXT("https://[A-Za-z0-9.-]+(:[0-9]+)?/[A-Za-z0-9._~/-]+"), Url);
		}

		const TCHAR* GetLoreTriple(const FString& PlatformKey)
		{
			if (PlatformKey == TEXT("windows-x64"))
			{
				return TEXT("x86_64-pc-windows-msvc");
			}
			if (PlatformKey == TEXT("macos-arm64"))
			{
				return TEXT("aarch64-apple-darwin");
			}
			if (PlatformKey == TEXT("linux-x64"))
			{
				return TEXT("x86_64-unknown-linux-gnu");
			}
			return nullptr;
		}
	}

	const TCHAR* LexToString(EUnrealCanvasRemoteChannel Channel)
	{
		switch (Channel)
		{
		case EUnrealCanvasRemoteChannel::Release: return TEXT("release");
		case EUnrealCanvasRemoteChannel::Dev: return TEXT("dev");
		case EUnrealCanvasRemoteChannel::Preview: return TEXT("preview");
		case EUnrealCanvasRemoteChannel::Pr: return TEXT("pr");
		case EUnrealCanvasRemoteChannel::Branch: return TEXT("branch");
		}
		return TEXT("unknown");
	}

	TOptional<FUnrealCanvasRemoteIndex> ParseRemoteIndex(const FString& Json, FString* OutError)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			if (OutError)
			{
				*OutError = TEXT("index.json is not valid JSON");
			}
			return {};
		}

		int32 Schema = 0;
		if (!Root->TryGetNumberField(TEXT("schema"), Schema) || Schema != SupportedIndexSchema)
		{
			if (OutError)
			{
				*OutError = FString::Printf(TEXT("index.json has schema %d; this plugin reads schema %d"),
					Schema, SupportedIndexSchema);
			}
			return {};
		}

		const TSharedPtr<FJsonObject>* Channels = nullptr;
		if (!Root->TryGetObjectField(TEXT("channels"), Channels) || !Channels || !Channels->IsValid())
		{
			if (OutError)
			{
				*OutError = TEXT("index.json has no channels");
			}
			return {};
		}

		FUnrealCanvasRemoteIndex Index;

		// Refused rather than ignored when malformed: falling back to the store would
		// request zips from a host that was never meant to serve them.
		if (Root->HasField(TEXT("download_base")))
		{
			if (!Root->TryGetStringField(TEXT("download_base"), Index.DownloadBaseUrl)
				|| Index.DownloadBaseUrl.EndsWith(TEXT("/"))
				|| !IsPlainHttpsUrl(Index.DownloadBaseUrl))
			{
				if (OutError)
				{
					*OutError = TEXT("index.json has a download_base that is not a plain https:// URL");
				}
				return {};
			}
		}

		// A channel key this list does not name is a newer channel, which an older
		// plugin skips by design rather than refusing the whole index.
		static const FKnownChannel KnownChannels[] =
		{
			{ TEXT("release"), EUnrealCanvasRemoteChannel::Release },
			{ TEXT("dev"), EUnrealCanvasRemoteChannel::Dev },
			{ TEXT("preview"), EUnrealCanvasRemoteChannel::Preview },
			{ TEXT("pr"), EUnrealCanvasRemoteChannel::Pr },
			{ TEXT("branch"), EUnrealCanvasRemoteChannel::Branch },
		};

		for (const FKnownChannel& Known : KnownChannels)
		{
			const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
			if (!(*Channels)->TryGetArrayField(Known.Key, Entries) || !Entries)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Entries)
			{
				FUnrealCanvasRemoteBuild Build;
				if (Value.IsValid() && Value->Type == EJson::Object && ParseEntry(Known.Channel, Value->AsObject(), Build))
				{
					Index.Builds.Add(MoveTemp(Build));
				}
				else
				{
					++Index.DroppedEntries;
				}
			}
		}

		if (Index.DroppedEntries > 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] index.json: left out %d entr%ls that failed validation.",
				Index.DroppedEntries, Index.DroppedEntries == 1 ? TEXT("y") : TEXT("ies"));
		}
		return Index;
	}

	TArray<FUnrealCanvasRemoteBuild> FilterRemoteBuilds(
		const TArray<FUnrealCanvasRemoteBuild>& Builds,
		const FString& PlatformKey,
		bool bIncludePreviewBuilds)
	{
		using namespace UE::UnrealCanvasBridge::Private;

		TArray<FUnrealCanvasRemoteBuild> Result;
		if (PlatformKey.IsEmpty())
		{
			return Result;
		}
		for (const FUnrealCanvasRemoteBuild& Build : Builds)
		{
			if (!Build.IsOfferedAutomatically() && !bIncludePreviewBuilds)
			{
				continue;
			}
			if (!Build.Platforms.Contains(PlatformKey))
			{
				continue;
			}
			if (Build.ServerVersion.IsEmpty() || !IsServerVersionSupported(ParseSemver(Build.ServerVersion)))
			{
				continue;
			}
			Result.Add(Build);
		}
		return Result;
	}

	const FUnrealCanvasRemoteBuild* FindNewestOfferedBuild(const TArray<FUnrealCanvasRemoteBuild>& Builds)
	{
		const FUnrealCanvasRemoteBuild* Newest = nullptr;
		for (const FUnrealCanvasRemoteBuild& Build : Builds)
		{
			if (Build.IsOfferedAutomatically() && (!Newest || Build.CommitTime > Newest->CommitTime))
			{
				Newest = &Build;
			}
		}
		return Newest;
	}

	FString MakeStoreUrl(const FString& StoreUrl, const FString& RelativePath)
	{
		if (!IsSafeRelativeSubpath(RelativePath) || RelativePath.StartsWith(TEXT("/")))
		{
			return FString();
		}
		const FString Url = FString::Printf(TEXT("%s/%s"), *StoreUrl, *RelativePath);
		return IsPlainHttpsUrl(Url) ? Url : FString();
	}

	FString MakeDownloadUrl(
		const FString& StoreUrl,
		const FString& DownloadBaseUrl,
		const FUnrealCanvasRemoteBuild& Build,
		const FString& ZipName)
	{
		if (DownloadBaseUrl.IsEmpty())
		{
			return MakeStoreUrl(StoreUrl, Build.Path + ZipName);
		}
		return MakeStoreUrl(DownloadBaseUrl, Build.Version / ZipName);
	}

	TOptional<FUnrealCanvasLoreAsset> ParseLoreAsset(const FString& ManifestJson, const FString& PlatformKey)
	{
		const TCHAR* Triple = GetLoreTriple(PlatformKey);
		if (!Triple)
		{
			return {};
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ManifestJson);
		const TSharedPtr<FJsonObject>* InternalAssets = nullptr;
		const TSharedPtr<FJsonObject>* Lore = nullptr;
		const TSharedPtr<FJsonObject>* Platforms = nullptr;
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()
			|| !Root->TryGetObjectField(TEXT("internal_assets"), InternalAssets)
			|| !(*InternalAssets)->TryGetObjectField(TEXT("lore"), Lore)
			|| !(*Lore)->TryGetObjectField(TEXT("platforms"), Platforms)
			|| !(*Platforms)->TryGetObjectField(PlatformKey, Entry))
		{
			return {};
		}

		FString LoreVersion;
		int64 SourceCl = 0;
		FUnrealCanvasLoreAsset Asset;
		FString Path;
		if (!(*Lore)->TryGetStringField(TEXT("version"), LoreVersion)
			|| !(*Lore)->TryGetNumberField(TEXT("source_cl"), SourceCl)
			|| !(*Entry)->TryGetStringField(TEXT("file"), Asset.File)
			|| !(*Entry)->TryGetStringField(TEXT("path"), Path)
			|| !(*Entry)->TryGetStringField(TEXT("sha256"), Asset.Sha256)
			|| !(*Entry)->TryGetNumberField(TEXT("size"), Asset.Size))
		{
			return {};
		}

		// Rebuilt from validated parts and compared, so no segment of the served path
		// is ever used unchecked.
		const bool bKnownFile = Asset.File == TEXT("lore.dll") || Asset.File == TEXT("liblore.dylib")
			|| Asset.File == TEXT("liblore.so");
		if (!bKnownFile
			|| !MatchesWhole(TEXT("[0-9A-Za-z][0-9A-Za-z._-]{0,63}"), LoreVersion) || LoreVersion.Contains(TEXT(".."))
			|| SourceCl <= 0
			|| !IsLowerHexSha256(Asset.Sha256)
			|| Asset.Size <= 0)
		{
			return {};
		}

		Asset.Path = FString::Printf(TEXT("thirdparty/lore/%s/cl%lld/%s/%s"), *LoreVersion, SourceCl, Triple, *Asset.File);
		if (Path != Asset.Path)
		{
			return {};
		}
		return Asset;
	}

	FString FUnrealCanvasRemoteCatalog::GetCachePath()
	{
		return FPaths::Combine(FPaths::GetPath(GetInstallRoot()), TEXT("artifactory-index.json"));
	}

	void FUnrealCanvasRemoteCatalog::Refresh(const FString& InStoreUrl)
	{
		if (PendingIndexRequest.IsValid())
		{
			PendingIndexRequest->OnProcessRequestComplete().Unbind();
			PendingIndexRequest->CancelRequest();
			PendingIndexRequest.Reset();
		}

		if (!InStoreUrl.Equals(StoreUrl, ESearchCase::CaseSensitive))
		{
			StoreUrl = InStoreUrl;
			Builds.Reset();
			DownloadBaseUrl.Reset();
			bHadLiveResponse = false;
			FailureReason = FText::GetEmpty();
			if (!StoreUrl.IsEmpty())
			{
				LoadCache(StoreUrl);
			}
		}

		const FString IndexUrl = StoreUrl.IsEmpty() ? FString() : MakeStoreUrl(StoreUrl, TEXT("index.json"));
		if (IndexUrl.IsEmpty())
		{
			Builds.Reset();
			DownloadBaseUrl.Reset();
			Status = StoreUrl.IsEmpty() ? EStatus::Off : EStatus::InvalidUrl;
			OnChangedDelegate.Broadcast();
			return;
		}

		Status = EStatus::Fetching;
		OnChangedDelegate.Broadcast();

		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(IndexUrl);
		Request->SetVerb(TEXT("GET"));
		Request->SetTimeout(SmallFileTimeoutSeconds);
		Request->OnProcessRequestComplete().BindSP(AsShared(), &FUnrealCanvasRemoteCatalog::HandleIndexResponse);
		PendingIndexRequest = Request;
		// A request failing its pre-checks completes synchronously inside ProcessRequest,
		// which has then already reported through HandleIndexResponse.
		if (!Request->ProcessRequest() && PendingIndexRequest == Request)
		{
			PendingIndexRequest.Reset();
			SetFailed(LOCTEXT("RequestNotStarted", "The request could not be started."));
		}
	}

	void FUnrealCanvasRemoteCatalog::HandleIndexResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected)
	{
		if (Request != PendingIndexRequest)
		{
			return;
		}
		PendingIndexRequest.Reset();

		if (!bConnected || !Response.IsValid())
		{
			SetFailed(LOCTEXT("Unreachable", "The server could not be reached."));
			return;
		}
		if (Response->GetResponseCode() != 200)
		{
			SetFailed(FText::Format(LOCTEXT("HttpStatus", "The server answered HTTP {0}."),
				FText::AsNumber(Response->GetResponseCode())));
			return;
		}

		const FString Json = Response->GetContentAsString();
		FString Error;
		TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(Json, &Error);
		if (!Index.IsSet())
		{
			SetFailed(FText::FromString(Error));
			return;
		}

		Builds = MoveTemp(Index->Builds);
		DownloadBaseUrl = MoveTemp(Index->DownloadBaseUrl);
		Status = EStatus::Live;
		bHadLiveResponse = true;
		CacheTime = FDateTime::UtcNow();
		FailureReason = FText::GetEmpty();
		SaveCache(Json);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasBridge] Read %d build(s) from %ls/index.json.", Builds.Num(), *StoreUrl);
		OnChangedDelegate.Broadcast();
	}

	void FUnrealCanvasRemoteCatalog::SetFailed(const FText& Reason)
	{
		FailureReason = Reason;
		// A failed refresh keeps whatever was listed before it, live or cached: that is
		// still the best answer to "what is on the server", but no longer a live one.
		Status = Builds.Num() > 0 ? EStatus::Cached : EStatus::Unavailable;
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Could not read %ls/index.json: %ls",
			*StoreUrl, *Reason.ToString());
		OnChangedDelegate.Broadcast();
	}

	bool FUnrealCanvasRemoteCatalog::LoadCache(const FString& ForStoreUrl)
	{
		FString CacheText;
		if (!FFileHelper::LoadFileToString(CacheText, *GetCachePath()))
		{
			return false;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CacheText);
		FString CachedUrl;
		FString CachedIndex;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()
			|| !Root->TryGetStringField(TEXT("store_url"), CachedUrl) || CachedUrl != ForStoreUrl
			|| !Root->TryGetStringField(TEXT("index"), CachedIndex))
		{
			return false;
		}

		TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(CachedIndex);
		if (!Index.IsSet())
		{
			return false;
		}
		Builds = MoveTemp(Index->Builds);
		DownloadBaseUrl = MoveTemp(Index->DownloadBaseUrl);
		Status = EStatus::Cached;
		CacheTime = IFileManager::Get().GetTimeStamp(*GetCachePath());
		return true;
	}

	void FUnrealCanvasRemoteCatalog::SaveCache(const FString& IndexJson) const
	{
		FString CacheText;
		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("store_url"), StoreUrl);
		Root->SetStringField(TEXT("index"), IndexJson);
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&CacheText);
		if (!FJsonSerializer::Serialize(Root, Writer))
		{
			return;
		}

		// Written aside and moved over, since several editors share this file and one
		// must never read another's half-written copy.
		const FString CachePath = GetCachePath();
		const FString TempPath = FString::Printf(TEXT("%s.%s.tmp"), *CachePath, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		if (FFileHelper::SaveStringToFile(CacheText, *TempPath))
		{
			if (!IFileManager::Get().Move(*CachePath, *TempPath, /*bReplace=*/true))
			{
				IFileManager::Get().Delete(*TempPath, /*RequireExists=*/false, /*EvenReadOnly=*/true);
			}
		}
	}

	FText FUnrealCanvasRemoteCatalog::GetStatusText() const
	{
		switch (Status)
		{
		case EStatus::Off:
			return LOCTEXT("StatusOff", "Not in use. Build Source is Local paths, or the server URL is not an https:// URL.");
		case EStatus::Fetching:
			return Builds.Num() > 0
				? FText::Format(LOCTEXT("StatusFetchingWithList", "Checking the server for new builds ({0} listed)."), FText::AsNumber(Builds.Num()))
				: LOCTEXT("StatusFetching", "Checking the server for builds.");
		case EStatus::Live:
			return FText::Format(LOCTEXT("StatusLive", "{0} build(s) on the server."), FText::AsNumber(Builds.Num()));
		case EStatus::Cached:
			return FText::Format(LOCTEXT("StatusCached", "Server unavailable: {0} Showing the {1} build(s) seen on {2}."),
				FailureReason, FText::AsNumber(Builds.Num()), FText::AsDate(CacheTime));
		case EStatus::Unavailable:
			return FText::Format(LOCTEXT("StatusUnavailable", "Server unavailable: {0}"), FailureReason);
		case EStatus::InvalidUrl:
			return FText::Format(LOCTEXT("StatusInvalidUrl",
				"The build server URL is not a plain https:// URL (letters, digits, '.', '-', '_', '~' and '/' only): {0}"),
				FText::FromString(StoreUrl));
		}
		return FText::GetEmpty();
	}

	void FUnrealCanvasRemoteCatalog::FetchManifest(const FUnrealCanvasRemoteBuild& Build, FOnRemoteManifestFetched Callback)
	{
		const FString ManifestUrl = StoreUrl.IsEmpty() ? FString() : MakeStoreUrl(StoreUrl, Build.ManifestPath);
		if (ManifestUrl.IsEmpty())
		{
			Callback.ExecuteIfBound({}, LOCTEXT("NoServer", "No build server is configured."));
			return;
		}

		const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(ManifestUrl);
		Request->SetVerb(TEXT("GET"));
		Request->SetTimeout(SmallFileTimeoutSeconds);
		PendingManifestRequests.Add(Request);

		TWeakPtr<FUnrealCanvasRemoteCatalog> WeakThis = AsWeak();
		const FString RequestStoreUrl = StoreUrl;
		const FString RequestDownloadBaseUrl = DownloadBaseUrl;
		Request->OnProcessRequestComplete().BindLambda(
			[WeakThis, Build, Callback, RequestStoreUrl, RequestDownloadBaseUrl](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bConnected)
		{
			const TSharedPtr<FUnrealCanvasRemoteCatalog> This = WeakThis.Pin();
			if (!This.IsValid())
			{
				return;
			}
			This->PendingManifestRequests.Remove(Req);

			if (!bConnected || !Response.IsValid())
			{
				Callback.ExecuteIfBound({}, LOCTEXT("ManifestUnreachable", "The build server could not be reached."));
				return;
			}
			if (Response->GetResponseCode() == 404)
			{
				// Pruned between the index read and this click: the one race the user can fix.
				Callback.ExecuteIfBound({}, LOCTEXT("ManifestGone", "This build is no longer on the server. Refresh the list."));
				return;
			}
			if (Response->GetResponseCode() != 200)
			{
				Callback.ExecuteIfBound({}, FText::Format(LOCTEXT("ManifestHttpStatus",
					"The build server answered HTTP {0} for this build's manifest."), FText::AsNumber(Response->GetResponseCode())));
				return;
			}

			FUnrealCanvasRemoteManifest Manifest;
			Manifest.Json = Response->GetContentAsString();
			TOptional<FUnrealCanvasReleaseInfo> Release = ParseReleaseManifest(Manifest.Json);
			if (!Release.IsSet() || !Release->Version.Equals(Build.Version, ESearchCase::CaseSensitive))
			{
				// The version names the install folder; a manifest disagreeing with its
				// index entry would install one build under another's name.
				Callback.ExecuteIfBound({}, LOCTEXT("ManifestInvalid",
					"This build's manifest on the server is invalid or does not match the build list."));
				return;
			}

			const FString PlatformKey = GetRunningPlatformKey();
			const FUnrealCanvasPlatformAsset* Asset = Release->FindPlatform(PlatformKey);
			Manifest.StoreUrl = RequestStoreUrl;
			Manifest.ZipUrl = Asset ? MakeDownloadUrl(RequestStoreUrl, RequestDownloadBaseUrl, Build, Asset->Zip) : FString();
			if (Manifest.ZipUrl.IsEmpty())
			{
				Callback.ExecuteIfBound({}, LOCTEXT("ManifestNoPlatform", "This build has no download for this platform."));
				return;
			}

			Manifest.Lore = ParseLoreAsset(Manifest.Json, PlatformKey);
			if (Manifest.Lore.IsSet())
			{
				Manifest.LoreUrl = MakeStoreUrl(RequestStoreUrl, Manifest.Lore->Path);
				if (Manifest.LoreUrl.IsEmpty())
				{
					Manifest.Lore.Reset();
				}
			}

			Manifest.Release = MoveTemp(Release.GetValue());
			Callback.ExecuteIfBound(Manifest, FText::GetEmpty());
		});

		// Same synchronous-completion case: the lambda above has already removed the
		// request and run the callback, which must run exactly once.
		if (!Request->ProcessRequest() && PendingManifestRequests.Contains(Request))
		{
			PendingManifestRequests.Remove(Request);
			Callback.ExecuteIfBound({}, LOCTEXT("ManifestNotStarted", "The download could not be started."));
		}
	}

	void FUnrealCanvasRemoteCatalog::Shutdown()
	{
		OnChangedDelegate.Clear();
		if (PendingIndexRequest.IsValid())
		{
			PendingIndexRequest->OnProcessRequestComplete().Unbind();
			PendingIndexRequest->CancelRequest();
			PendingIndexRequest.Reset();
		}
		for (const FHttpRequestPtr& Request : PendingManifestRequests)
		{
			Request->OnProcessRequestComplete().Unbind();
			Request->CancelRequest();
		}
		PendingManifestRequests.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
