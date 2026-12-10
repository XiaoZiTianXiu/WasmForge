// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Install/UnrealCanvasRemoteCatalog.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasVersionManager.h"

using namespace UE::UnrealCanvasBridge;

namespace
{
	/** The store's index shape: real dev entries plus one entry per opt-in channel. */
	FString MakeValidIndex()
	{
		return FString(TEXT(R"JSON(
	{
	  "schema": 1,
	  "generated_at": "2026-10-27T12:23:57Z",
	  "channels": {
	    "release": [
	      { "version": "v0.20.0", "path": "release/v0.20.0/", "manifest": "release/v0.20.0/{ReleaseManifest}",
	        "build_channel": "stable", "branch": "", "commit_subject": "Release 0.20.0",
	        "commit_date": "2026-10-21T10:15:02-04:00", "released_at": "2026-10-21T15:03:44Z",
	        "server_version": "0.20.0", "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] }
	    ],
	    "dev": [
	      { "version": "v0.20.0-92-g665c2333a8", "path": "dev/v0.20.0-92-g665c2333a8/",
	        "manifest": "dev/v0.20.0-92-g665c2333a8/{ReleaseManifest}", "build_channel": "stable", "branch": "main",
	        "commit_subject": "Consolidate Tool Shelf personalities", "commit_date": "2026-10-27T08:11:49-04:00",
	        "released_at": "2026-10-27T12:23:39Z", "server_version": "0.20.0",
	        "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] },
	      { "version": "v0.20.0-91-gef340256d1", "path": "dev/v0.20.0-91-gef340256d1/",
	        "manifest": "dev/v0.20.0-91-gef340256d1/{ReleaseManifest}", "build_channel": "stable", "branch": "main",
	        "commit_subject": "Storage-API reads", "commit_date": "2026-10-27T08:10:39-04:00",
	        "released_at": "2026-10-27T12:17:47Z", "server_version": "0.20.0",
	        "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] }
	    ],
	    "preview": [
	      { "version": "v0.20.0-19-g5e6f7a8b9c-preview", "path": "preview/v0.20.0-19-g5e6f7a8b9c-preview/",
	        "manifest": "preview/v0.20.0-19-g5e6f7a8b9c-preview/{ReleaseManifest}", "build_channel": "preview",
	        "branch": "feature/new-inspector", "commit_date": "2026-10-28T16:20:00-04:00", "server_version": "0.20.0",
	        "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] }
	    ],
	    "pr": [
	      { "pr": 1316, "version": "v0.20.0-20-g7a1b2c3d4e-pr1316-preview",
	        "path": "pr/1316/v0.20.0-20-g7a1b2c3d4e-pr1316-preview/",
	        "manifest": "pr/1316/v0.20.0-20-g7a1b2c3d4e-pr1316-preview/{ReleaseManifest}", "build_channel": "preview",
	        "branch": "feature/remote-builds", "commit_subject": "Try a thing", "commit_date": "2026-10-23T09:48:11-04:00",
	        "server_version": "0.20.0", "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] }
	    ],
	    "branch": [
	      { "branch_slug": "experimental-canvas-prototype-ux",
	        "version": "v0.20.0-34-g0badc0ffee-br-experimental-canvas-prototype-ux-preview",
	        "path": "branch/experimental-canvas-prototype-ux/v0.20.0-34-g0badc0ffee-br-experimental-canvas-prototype-ux-preview/",
	        "manifest": "branch/experimental-canvas-prototype-ux/v0.20.0-34-g0badc0ffee-br-experimental-canvas-prototype-ux-preview/{ReleaseManifest}",
	        "build_channel": "preview", "branch": "experimental/canvas-prototype-UX", "commit_date": "2026-10-23T08:12:45-04:00",
	        "server_version": "0.20.0", "platforms": ["windows-x64", "macos-arm64", "linux-x64"], "lore": [] }
	    ],
	    "nightly": [ { "version": "anything" } ]
	  }
	}
	)JSON")).Replace(TEXT("{ReleaseManifest}"), UE::UnrealCanvas::ExternalNames::ReleaseManifestName, ESearchCase::CaseSensitive);
	}

	/** <Folder><ReleaseManifestName>, the manifest path an index entry must carry. */
	FString ManifestIn(const FString& Folder)
	{
		return Folder + UE::UnrealCanvas::ExternalNames::ReleaseManifestName;
	}

	/** One dev entry with the given fields substituted, for the rejection cases. */
	FString MakeDevIndex(const FString& Version, const FString& Path, const FString& Manifest,
		const FString& BuildChannel = TEXT("stable"), const FString& Channel = TEXT("dev"))
	{
		return FString::Printf(TEXT(R"JSON({"schema": 1, "channels": {"%s": [
			{"version": "%s", "path": "%s", "manifest": "%s", "build_channel": "%s",
			 "server_version": "0.20.0", "platforms": ["windows-x64", "macos-arm64", "linux-x64"]}]}})JSON"),
			*Channel, *Version, *Path, *Manifest, *BuildChannel);
	}

	int32 CountValidEntries(const FString& Json)
	{
		const TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(Json);
		return Index.IsSet() ? Index->Builds.Num() : -1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteIndexParsesValid,
	"UnrealCanvas.Install.RemoteCatalog.ParsesValidIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteIndexParsesValid::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(MakeValidIndex());
	if (!TestTrue(TEXT("index parsed"), Index.IsSet()))
	{
		return false;
	}

	// The unknown "nightly" channel is skipped, not counted as a dropped entry.
	TestEqual(TEXT("builds across known channels"), Index->Builds.Num(), 6);
	TestEqual(TEXT("dropped entries"), Index->DroppedEntries, 0);

	const FUnrealCanvasRemoteBuild* Pr = Index->Builds.FindByPredicate(
		[](const FUnrealCanvasRemoteBuild& Build) { return Build.Channel == EUnrealCanvasRemoteChannel::Pr; });
	if (TestNotNull(TEXT("pr entry"), Pr))
	{
		TestEqual(TEXT("pr number"), Pr->PrNumber, 1316);
		TestTrue(TEXT("pr is preview"), Pr->bIsPreviewBuild);
	}

	const FUnrealCanvasRemoteBuild* Branch = Index->Builds.FindByPredicate(
		[](const FUnrealCanvasRemoteBuild& Build) { return Build.Channel == EUnrealCanvasRemoteChannel::Branch; });
	if (TestNotNull(TEXT("branch entry"), Branch))
	{
		TestEqual(TEXT("branch slug"), Branch->BranchSlug, TEXT("experimental-canvas-prototype-ux"));
	}

	// The offset form must be compared in UTC: 08:11:49-04:00 is 12:11:49Z.
	TestEqual(TEXT("commit date normalized to UTC"), Index->Builds[1].CommitTime, FDateTime(2026, 10, 27, 12, 11, 49));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteIndexRejectsBadRoot,
	"UnrealCanvas.Install.RemoteCatalog.RejectsBadRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteIndexRejectsBadRoot::RunTest(const FString& Parameters)
{
	FString Error;
	TestFalse(TEXT("malformed JSON"), ParseRemoteIndex(TEXT("{\"schema\": 1, \"channels\": {"), &Error).IsSet());
	TestFalse(TEXT("schema 2"), ParseRemoteIndex(TEXT("{\"schema\": 2, \"channels\": {}}"), &Error).IsSet());
	TestTrue(TEXT("schema error names the schema"), Error.Contains(TEXT("2")));
	TestFalse(TEXT("no channels"), ParseRemoteIndex(TEXT("{\"schema\": 1}")).IsSet());
	TestEqual(TEXT("empty channels are fine"), CountValidEntries(TEXT("{\"schema\": 1, \"channels\": {}}")), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteIndexRejectsUnsafeEntries,
	"UnrealCanvas.Install.RemoteCatalog.RejectsUnsafeEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteIndexRejectsUnsafeEntries::RunTest(const FString& Parameters)
{
	const FString Good = TEXT("v0.20.0-92-g665c2333a8");
	TestEqual(TEXT("baseline entry accepted"),
		CountValidEntries(MakeDevIndex(Good, TEXT("dev/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("dev/v0.20.0-92-g665c2333a8/")))), 1);

	// The version is the install folder name and the path becomes a URL, so every one
	// of these must be refused rather than repaired.
	TestEqual(TEXT("traversal in version"),
		CountValidEntries(MakeDevIndex(TEXT("../../evil"), TEXT("dev/../../evil/"), ManifestIn(TEXT("dev/../../evil/")))), 0);
	TestEqual(TEXT("path outside its channel"),
		CountValidEntries(MakeDevIndex(Good, TEXT("release/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("release/v0.20.0-92-g665c2333a8/")))), 0);
	TestEqual(TEXT("path differing only in case"),
		CountValidEntries(MakeDevIndex(Good, TEXT("DEV/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("DEV/v0.20.0-92-g665c2333a8/")))), 0);
	TestEqual(TEXT("manifest elsewhere"),
		CountValidEntries(MakeDevIndex(Good, TEXT("dev/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("dev/other/")))), 0);
	TestEqual(TEXT("release-shaped name under dev"),
		CountValidEntries(MakeDevIndex(TEXT("v0.20.0"), TEXT("dev/v0.20.0/"), ManifestIn(TEXT("dev/v0.20.0/")))), 0);
	TestEqual(TEXT("short sha"),
		CountValidEntries(MakeDevIndex(TEXT("v0.20.0-92-g665c233"), TEXT("dev/v0.20.0-92-g665c233/"), ManifestIn(TEXT("dev/v0.20.0-92-g665c233/")))), 0);
	TestEqual(TEXT("quote in version"),
		CountValidEntries(MakeDevIndex(TEXT("v0.20.0-92-g665c2333a8\\\" --zip x"), TEXT("dev/x/"), ManifestIn(TEXT("dev/x/")))), 0);
	TestEqual(TEXT("dev build marked preview"),
		CountValidEntries(MakeDevIndex(Good, TEXT("dev/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("dev/v0.20.0-92-g665c2333a8/")), TEXT("preview"))), 0);
	TestEqual(TEXT("unknown build channel"),
		CountValidEntries(MakeDevIndex(Good, TEXT("dev/v0.20.0-92-g665c2333a8/"), ManifestIn(TEXT("dev/v0.20.0-92-g665c2333a8/")), TEXT("beta"))), 0);

	const FString PrVersion = TEXT("v0.20.0-20-g7a1b2c3d4e-pr1316-preview");
	const FString PrMismatch = FString::Printf(TEXT(R"JSON({"schema": 1, "channels": {"pr": [
		{"pr": 99, "version": "%s", "path": "pr/99/%s/", "manifest": "pr/99/%s/%s",
		 "build_channel": "preview", "server_version": "0.20.0", "platforms": ["linux-x64"]}]}})JSON"), *PrVersion, *PrVersion, *PrVersion, UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
	TestEqual(TEXT("pr number disagrees with version"), CountValidEntries(PrMismatch), 0);

	const FString BranchVersion = TEXT("v0.20.0-34-g0badc0ffee-br-exp-preview");
	const FString StableBranch = FString::Printf(TEXT(R"JSON({"schema": 1, "channels": {"branch": [
		{"branch_slug": "exp", "version": "%s", "path": "branch/exp/%s/", "manifest": "branch/exp/%s/%s",
		 "build_channel": "stable", "server_version": "0.20.0", "platforms": ["linux-x64"]}]}})JSON"), *BranchVersion, *BranchVersion, *BranchVersion, UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
	TestEqual(TEXT("-preview suffix on a stable branch build is read as part of its slug, which then mismatches"),
		CountValidEntries(StableBranch), 0);

	const TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(MakeDevIndex(TEXT("../x"), TEXT("dev/../x/"), ManifestIn(TEXT("dev/../x/"))));
	TestTrue(TEXT("a bad entry does not reject the index"), Index.IsSet());
	TestEqual(TEXT("and is counted"), Index.IsSet() ? Index->DroppedEntries : -1, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteFilterAndNewest,
	"UnrealCanvas.Install.RemoteCatalog.FilterAndNewest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteFilterAndNewest::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(MakeValidIndex());
	if (!TestTrue(TEXT("index parsed"), Index.IsSet()))
	{
		return false;
	}

	const TArray<FUnrealCanvasRemoteBuild> Stable = FilterRemoteBuilds(Index->Builds, TEXT("linux-x64"), /*bIncludePreviewBuilds=*/false);
	TestEqual(TEXT("release + dev only without the opt-in"), Stable.Num(), 3);

	const TArray<FUnrealCanvasRemoteBuild> All = FilterRemoteBuilds(Index->Builds, TEXT("linux-x64"), /*bIncludePreviewBuilds=*/true);
	TestEqual(TEXT("every channel with the opt-in"), All.Num(), 6);

	TestEqual(TEXT("unknown platform lists nothing"), FilterRemoteBuilds(Index->Builds, TEXT("linux-arm64"), true).Num(), 0);
	TestEqual(TEXT("no platform lists nothing"), FilterRemoteBuilds(Index->Builds, FString(), true).Num(), 0);

	// 0.20.1 is inside [MIN, MAX], but a nonzero patch is the eap release line, and this
	// stream takes only main-line (x.y.0) servers; see IsServerVersionSupported.
	TArray<FUnrealCanvasRemoteBuild> WrongLine = Index->Builds;
	for (FUnrealCanvasRemoteBuild& Build : WrongLine)
	{
		Build.ServerVersion = TEXT("0.20.1");
	}
	TestEqual(TEXT("an eap-line server is not this stream's"), FilterRemoteBuilds(WrongLine, TEXT("linux-x64"), true).Num(), 0);

	// The preview entry is the newest commit of all, and must still never be offered.
	const FUnrealCanvasRemoteBuild* Newest = FindNewestOfferedBuild(All);
	if (TestNotNull(TEXT("newest offered"), Newest))
	{
		TestEqual(TEXT("newest dev build wins"), Newest->Version, TEXT("v0.20.0-92-g665c2333a8"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteStoreUrl,
	"UnrealCanvas.Install.RemoteCatalog.StoreUrl",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteStoreUrl::RunTest(const FString& Parameters)
{
	const FString Store = TEXT("https://example.invalid/canvas-prototype");
	const FString ZipName = FString::Printf(TEXT("%s-linux-x64.zip"), UE::UnrealCanvas::ExternalNames::ServerName);
	TestEqual(TEXT("plain join"), MakeStoreUrl(Store, TEXT("dev/v0.20.0-92-g665c2333a8/") + ZipName),
		Store + TEXT("/dev/v0.20.0-92-g665c2333a8/") + ZipName);
	TestTrue(TEXT("parent folder"), MakeStoreUrl(Store, TEXT("dev/../../other/index.json")).IsEmpty());
	TestTrue(TEXT("absolute"), MakeStoreUrl(Store, TEXT("/etc/passwd")).IsEmpty());
	TestTrue(TEXT("query"), MakeStoreUrl(Store, TEXT("index.json?list")).IsEmpty());
	TestTrue(TEXT("http"), MakeStoreUrl(TEXT("http://example.invalid/x"), TEXT("index.json")).IsEmpty());
	TestTrue(TEXT("userinfo"), MakeStoreUrl(TEXT("https://user:pw@host/x"), TEXT("index.json")).IsEmpty());
	TestTrue(TEXT("space"), MakeStoreUrl(Store, TEXT("dev/a b.zip")).IsEmpty());

	UUnrealCanvasBridgeSettings* Settings = NewObject<UUnrealCanvasBridgeSettings>();
	Settings->BuildSource = EUnrealCanvasBuildSource::Artifactory;
	Settings->ArtifactoryServerUrl = TEXT("  https://example.invalid/canvas-prototype//  ");
	TestEqual(TEXT("trailing slashes and whitespace tolerated"), Settings->GetEffectiveStoreUrl(), Store);
	TestTrue(TEXT("a usable URL selects Artifactory"), Settings->UsesRemoteBuilds());
	Settings->ArtifactoryServerUrl = TEXT("http://example.invalid/canvas-prototype");
	TestTrue(TEXT("http is never used"), Settings->GetEffectiveStoreUrl().IsEmpty());
	TestFalse(TEXT("Artifactory without a usable URL falls back to local paths"), Settings->UsesRemoteBuilds());
	Settings->ArtifactoryServerUrl.Empty();
	TestFalse(TEXT("an empty URL falls back to local paths"), Settings->UsesRemoteBuilds());
	Settings->ArtifactoryServerUrl = Store;
	Settings->BuildSource = EUnrealCanvasBuildSource::LocalPaths;
	TestTrue(TEXT("Local paths makes no request"), Settings->GetEffectiveStoreUrl().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteLoreAsset,
	"UnrealCanvas.Install.RemoteCatalog.LoreAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteLoreAsset::RunTest(const FString& Parameters)
{
	auto MakeManifest = [](const FString& Path, const FString& File)
	{
		return FString::Printf(TEXT(R"JSON({"internal_assets": {"lore": {"version": "0.10.1-nightly", "source_cl": 58907967,
			"platforms": {"windows-x64": {"path": "%s", "file": "%s",
			"sha256": "5c04e8a1c14b8691c369055ce02542c089db842fab32975656c9960c21f6edcf", "size": 8912896}}}}})JSON"), *Path, *File);
	};

	const FString GoodPath = TEXT("thirdparty/lore/0.10.1-nightly/cl58907967/x86_64-pc-windows-msvc/lore.dll");
	const TOptional<FUnrealCanvasLoreAsset> Lore = ParseLoreAsset(MakeManifest(GoodPath, TEXT("lore.dll")), TEXT("windows-x64"));
	if (TestTrue(TEXT("valid Lore parsed"), Lore.IsSet()))
	{
		TestEqual(TEXT("path rebuilt"), Lore->Path, GoodPath);
		TestEqual(TEXT("size"), Lore->Size, static_cast<int64>(8912896));
	}

	TestFalse(TEXT("other platform has none"), ParseLoreAsset(MakeManifest(GoodPath, TEXT("lore.dll")), TEXT("linux-x64")).IsSet());
	TestFalse(TEXT("no internal_assets"), ParseLoreAsset(TEXT("{\"schema\": 1}"), TEXT("windows-x64")).IsSet());
	TestFalse(TEXT("path that does not match its fields"),
		ParseLoreAsset(MakeManifest(TEXT("thirdparty/lore/../../evil/lore.dll"), TEXT("lore.dll")), TEXT("windows-x64")).IsSet());
	TestFalse(TEXT("library name the server never loads"),
		ParseLoreAsset(MakeManifest(TEXT("thirdparty/lore/0.10.1-nightly/cl58907967/x86_64-pc-windows-msvc/evil.dll"), TEXT("evil.dll")), TEXT("windows-x64")).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteDropdownGroups,
	"UnrealCanvas.Install.RemoteCatalog.DropdownGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteDropdownGroups::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasRemoteIndex> Index = ParseRemoteIndex(MakeValidIndex());
	if (!TestTrue(TEXT("index parsed"), Index.IsSet()))
	{
		return false;
	}

	FUnrealCanvasVersionInfo Installed;
	Installed.FolderName = TEXT("v0.20.0-91-gef340256d1");
	const TArray<FUnrealCanvasVersionInfo> Rows = FUnrealCanvasVersionManager::BuildRemoteVersions(
		FilterRemoteBuilds(Index->Builds, TEXT("linux-x64"), /*bIncludePreviewBuilds=*/true), { Installed });

	TArray<FString> Shape;
	for (const FUnrealCanvasVersionInfo& Row : Rows)
	{
		Shape.Add(Row.bIsGroupHeader ? TEXT("# ") + Row.GetDisplayText().ToString() : Row.FolderName);
	}
	const TArray<FString> Expected =
	{
		TEXT("# Releases"), TEXT("v0.20.0"),
		TEXT("# Main"), TEXT("v0.20.0-92-g665c2333a8"),
		TEXT("# Previews"), TEXT("v0.20.0-19-g5e6f7a8b9c-preview"),
		TEXT("# Pull requests"), TEXT("v0.20.0-20-g7a1b2c3d4e-pr1316-preview"),
		TEXT("# Branch: experimental/canvas-prototype-UX"), TEXT("v0.20.0-34-g0badc0ffee-br-experimental-canvas-prototype-ux-preview"),
	};
	TestEqual(TEXT("groups in order, installed build left out"), FString::Join(Shape, TEXT("|")), FString::Join(Expected, TEXT("|")));

	const FUnrealCanvasVersionInfo* Pr = Rows.FindByPredicate([](const FUnrealCanvasVersionInfo& Row) { return Row.FolderName.Contains(TEXT("-pr1316-")); });
	if (TestNotNull(TEXT("pr row"), Pr))
	{
		TestTrue(TEXT("pr row is remote"), Pr->bIsRemote);
		TestTrue(TEXT("pr row is labelled by PR"), Pr->GetDisplayText().ToString().StartsWith(TEXT("PR #1316: ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRemoteDownloadBase,
	"UnrealCanvas.Install.RemoteCatalog.DownloadBase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRemoteDownloadBase::RunTest(const FString& Parameters)
{
	// The public release store's shape: manifests in the store, zips under download_base.
	auto MakeIndex = [](const FString& DownloadBaseField)
	{
		return FString::Printf(TEXT(R"JSON({"schema": 1, %s "channels": {"release": [
			{"version": "v0.24.0", "path": "release/v0.24.0/", "manifest": "release/v0.24.0/%s",
			 "build_channel": "stable", "commit_date": "2026-11-13T15:41:49-08:00", "released_at": "2026-11-14T00:07:15Z",
			 "server_version": "0.24.0", "platforms": ["windows-x64", "macos-arm64", "linux-x64"]}]}})JSON"),
			*DownloadBaseField, UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
	};

	const FString Store = TEXT("https://store.example.invalid/UnrealCanvas/main");
	const FString DownloadBase = TEXT("https://downloads.example.invalid/UnrealCanvas/releases/download");
	const FString ZipName = FString::Printf(TEXT("%s-linux-x64.zip"), UE::UnrealCanvas::ExternalNames::ServerName);

	const TOptional<FUnrealCanvasRemoteIndex> WithBase = ParseRemoteIndex(
		MakeIndex(FString::Printf(TEXT(R"JSON("download_base": "%s",)JSON"), *DownloadBase)));
	if (!TestTrue(TEXT("an index with a download_base parses"), WithBase.IsSet() && WithBase->Builds.Num() == 1))
	{
		return false;
	}
	TestEqual(TEXT("download_base is kept"), WithBase->DownloadBaseUrl, DownloadBase);
	TestEqual(TEXT("zips come from the release named after the version"),
		MakeDownloadUrl(Store, WithBase->DownloadBaseUrl, WithBase->Builds[0], ZipName),
		DownloadBase + TEXT("/v0.24.0/") + ZipName);
	TestEqual(TEXT("the manifest still comes from the store"),
		MakeStoreUrl(Store, WithBase->Builds[0].ManifestPath),
		Store + TEXT("/release/v0.24.0/") + UE::UnrealCanvas::ExternalNames::ReleaseManifestName);

	const TOptional<FUnrealCanvasRemoteIndex> WithoutBase = ParseRemoteIndex(MakeIndex(FString()));
	if (!TestTrue(TEXT("an index without a download_base parses"), WithoutBase.IsSet() && WithoutBase->Builds.Num() == 1))
	{
		return false;
	}
	TestTrue(TEXT("no download_base by default"), WithoutBase->DownloadBaseUrl.IsEmpty());
	TestEqual(TEXT("zips come from beside the manifest"),
		MakeDownloadUrl(Store, WithoutBase->DownloadBaseUrl, WithoutBase->Builds[0], ZipName),
		Store + TEXT("/release/v0.24.0/") + ZipName);

	TestTrue(TEXT("an unsafe zip name makes no URL"),
		MakeDownloadUrl(Store, DownloadBase, WithBase->Builds[0], TEXT("../other.zip")).IsEmpty());

	const TCHAR* BadBases[] =
	{
		TEXT(R"JSON("download_base": "http://downloads.example.invalid/releases",)JSON"),
		TEXT(R"JSON("download_base": "https://downloads.example.invalid/releases/",)JSON"),
		TEXT(R"JSON("download_base": "https://downloads.example.invalid/releases?x=1",)JSON"),
		TEXT(R"JSON("download_base": "https://user:pw@downloads.example.invalid/releases",)JSON"),
		TEXT(R"JSON("download_base": "",)JSON"),
		TEXT(R"JSON("download_base": 7,)JSON"),
	};
	for (const TCHAR* BadBase : BadBases)
	{
		TestFalse(FString::Printf(TEXT("refused: %s"), BadBase), ParseRemoteIndex(MakeIndex(BadBase)).IsSet());
	}

	UUnrealCanvasBridgeSettings* Settings = NewObject<UUnrealCanvasBridgeSettings>();
	TestNull(TEXT("the public store's URL is not a setting"),
		UUnrealCanvasBridgeSettings::StaticClass()->FindPropertyByName(TEXT("ReleasesServerUrl")));
	Settings->BuildSource = EUnrealCanvasBuildSource::LocalPaths;
	TestFalse(TEXT("the default URL alone makes no request"), Settings->UsesRemoteBuilds());
	Settings->BuildSource = EUnrealCanvasBuildSource::Releases;
	TestEqual(TEXT("Releases reads the releases server"),
		Settings->GetEffectiveStoreUrl(), FString(UE::UnrealCanvas::ExternalNames::PublicReleaseStoreUrl));
	TestFalse(TEXT("the public store URL is one MakeStoreUrl accepts"),
		MakeStoreUrl(Settings->GetEffectiveStoreUrl(), TEXT("index.json")).IsEmpty());
	Settings->ArtifactoryServerUrl = TEXT("https://example.invalid/canvas-prototype");
	TestEqual(TEXT("Releases ignores the Artifactory URL"),
		Settings->GetEffectiveStoreUrl(), FString(UE::UnrealCanvas::ExternalNames::PublicReleaseStoreUrl));
	TestTrue(TEXT("Releases lists the builds on its server"), Settings->UsesRemoteBuilds());
	TestFalse(TEXT("Releases downloads nothing the user did not ask for"), Settings->DownloadsBuildsAutomatically());
	Settings->BuildSource = EUnrealCanvasBuildSource::Artifactory;
	TestTrue(TEXT("Artifactory downloads on its own"), Settings->DownloadsBuildsAutomatically());
	Settings->ArtifactoryServerUrl.Reset();
	TestFalse(TEXT("Artifactory without a URL downloads nothing"), Settings->DownloadsBuildsAutomatically());
	Settings->BuildSource = EUnrealCanvasBuildSource::LocalPaths;
	TestFalse(TEXT("Local paths downloads nothing"), Settings->DownloadsBuildsAutomatically());
	Settings->BuildSource = EUnrealCanvasBuildSource::Artifactory;
	Settings->ArtifactoryServerUrl = TEXT("http://example.invalid/builds");
	TestFalse(TEXT("http is never used"), Settings->UsesRemoteBuilds());
	return true;
}

#endif // WITH_AUTOMATION_TESTS
