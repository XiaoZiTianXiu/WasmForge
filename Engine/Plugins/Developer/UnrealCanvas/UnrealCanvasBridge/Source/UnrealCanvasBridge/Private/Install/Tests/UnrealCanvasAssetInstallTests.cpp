// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasChildProcess.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

using namespace UE::UnrealCanvasBridge;

namespace
{
	/** The v0.9.0 manifest exactly as it sits in the depot at
	 *  UnrealCanvasBridge/Binaries/<ReleaseManifestName>. It carries no "assets" block,
	 *  which is the back-compat case this feature must never break. */
	FString LiveDepotManifest()
	{
		return FString(TEXT(R"JSON(
	{
	  "commit_date": "2026-08-24T15:56:28-04:00",
	  "platforms": {
	    "linux-x64": {
	      "sha256": "65085dc9e1f40d0ca7608e75442420ba5bc12948a09bbe2b087418a4935f9440",
	      "size": 16709527,
	      "source_asset": "{ServerName}-v0.9.0-linux-x64.zip",
	      "zip": "{ServerName}-linux-x64.zip"
	    },
	    "macos-arm64": {
	      "sha256": "a7581e771f5b6c1794a53562b3b2c4a739c4457dfabbe9fbd4981cf0897f759a",
	      "size": 20628577,
	      "source_asset": "{ServerName}-v0.9.0-macos-arm64.zip",
	      "zip": "{ServerName}-macos-arm64.zip"
	    },
	    "windows-x64": {
	      "sha256": "018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6",
	      "size": 19771670,
	      "source_asset": "{ServerName}-v0.9.0-windows-x64.zip",
	      "zip": "{ServerName}-windows-x64.zip"
	    }
	  },
	  "release_url": "https://example.invalid/releases/tag/v0.9.0",
	  "released_at": "2026-08-24T20:20:02Z",
	  "schema": 1,
	  "server_version": "0.9.0",
	  "tag": "v0.9.0",
	  "version": "v0.9.0"
	}
	)JSON")).Replace(TEXT("{ServerName}"), UE::UnrealCanvas::ExternalNames::ServerName, ESearchCase::CaseSensitive);
	}

	/** A well-formed archive item, in the shape scripts/assets/manifest.json seeds. */
	const TCHAR* GFfmpegItem = TEXT(R"JSON(
	{
	  "id": "ffmpeg",
	  "label": "FFmpeg (video processing)",
	  "summary": "Required by the video nodes.",
	  "scope": "local",
	  "kind": "archive",
	  "platforms": {
	    "windows-x64": {
	      "url": "https://example.invalid/ffmpeg-8.1.2.zip",
	      "sha256": "a7581e771f5b6c1794a53562b3b2c4a739c4457dfabbe9fbd4981cf0897f759a",
	      "size": 115000000,
	      "dest": "ffmpeg",
	      "extract": {"strip_components": 1, "keep": ["bin/ffmpeg.exe"]}
	    }
	  }
	}
	)JSON");

	/** A well-formed file item served by one download on every platform. */
	const TCHAR* GSam2Item = TEXT(R"JSON(
	{
	  "id": "sam2_encoder",
	  "label": "SAM2 image segmentation",
	  "scope": "shared",
	  "kind": "file",
	  "platforms": {
	    "all": {
	      "url": "https://example.invalid/encoder.onnx",
	      "sha256": "65085dc9e1f40d0ca7608e75442420ba5bc12948a09bbe2b087418a4935f9440",
	      "size": 152000000,
	      "dest": "SAM2/sam2.1_onnx/encoder.onnx"
	    }
	  }
	}
	)JSON");

	/** Wraps an assets block in an otherwise-valid schema-1 manifest. */
	FString ManifestWithAssets(const FString& AssetsBlock)
	{
		return FString::Printf(TEXT(R"JSON(
		{
		  "schema": 1,
		  "version": "v1.0.0",
		  "server_version": "1.0.0",
		  "platforms": {
		    "windows-x64": {
		      "zip": "%s-windows-x64.zip",
		      "sha256": "018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6"
		    }
		  },
		  "assets": %s
		}
		)JSON"), UE::UnrealCanvas::ExternalNames::ServerName, *AssetsBlock);
	}

	FString ManifestWithItems(const FString& ItemsJson)
	{
		return ManifestWithAssets(FString::Printf(TEXT(R"({"items": [%s]})"), *ItemsJson));
	}

	/** The good ffmpeg item with one substring swapped, so each negative test
	 *  states exactly what it broke instead of restating the whole item. */
	FString FfmpegItemWith(const FString& Search, const FString& Replace)
	{
		return FString(GFfmpegItem).Replace(*Search, *Replace);
	}

	/** Every negative case asserts the same thing: the whole manifest is refused. */
	bool ParsesAtAll(const FString& Json)
	{
		return ParseReleaseManifest(Json).IsSet();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsAbsentBlockStillParses,
	"UnrealCanvas.Install.Assets.Manifest.AbsentBlockStillParses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsAbsentBlockStillParses::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(LiveDepotManifest());
	TestTrue(TEXT("live depot manifest still parses"), Info.IsSet());
	if (!Info.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("no assets"), Info->Assets.Num(), 0);
	TestEqual(TEXT("platforms untouched"), Info->Platforms.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRoundTripItem,
	"UnrealCanvas.Install.Assets.Manifest.RoundTripItem",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRoundTripItem::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ManifestWithItems(GFfmpegItem));
	TestTrue(TEXT("parsed"), Info.IsSet());
	if (!Info.IsSet() || Info->Assets.Num() != 1)
	{
		return false;
	}

	const FUnrealCanvasAssetItem& Item = Info->Assets[0];
	TestEqual(TEXT("id"), Item.Id, TEXT("ffmpeg"));
	TestEqual(TEXT("label"), Item.Label, TEXT("FFmpeg (video processing)"));
	TestEqual(TEXT("summary"), Item.Summary, TEXT("Required by the video nodes."));
	TestEqual(TEXT("scope"), Item.Scope, TEXT("local"));
	TestEqual(TEXT("kind"), Item.Kind, TEXT("archive"));

	const FUnrealCanvasAssetPlatform* Windows = Item.FindPlatform(TEXT("windows-x64"));
	TestNotNull(TEXT("windows descriptor"), Windows);
	if (!Windows)
	{
		return false;
	}

	TestEqual(TEXT("url"), Windows->Url, TEXT("https://example.invalid/ffmpeg-8.1.2.zip"));
	TestEqual(TEXT("size"), Windows->Size, static_cast<int64>(115000000));
	TestEqual(TEXT("dest"), Windows->Dest, TEXT("ffmpeg"));
	TestEqual(TEXT("strip components"), Windows->StripComponents, 1);
	TestEqual(TEXT("keep count"), Windows->Keep.Num(), 1);
	if (Windows->Keep.Num() == 1)
	{
		TestEqual(TEXT("keep entry"), Windows->Keep[0], TEXT("bin/ffmpeg.exe"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsEmptyItemsIsValid,
	"UnrealCanvas.Install.Assets.Manifest.EmptyItemsIsValid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsEmptyItemsIsValid::RunTest(const FString& Parameters)
{
	// The git side ships an empty items list whenever a release has no assets, so
	// an empty block must be as acceptable as an absent one.
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ManifestWithAssets(TEXT(R"({"items": []})")));
	TestTrue(TEXT("parsed"), Info.IsSet());
	if (Info.IsSet())
	{
		TestEqual(TEXT("no assets"), Info->Assets.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectUnsafeId,
	"UnrealCanvas.Install.Assets.Manifest.RejectUnsafeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectUnsafeId::RunTest(const FString& Parameters)
{
	// Ids are joined with commas into the quoted --only argument of the asset runner's
	// command line. Two distinct hazards, so two distinct classes of rejection.
	const TCHAR* Original = TEXT("\"id\": \"ffmpeg\"");

	// 1. Quote injection. Every path-taking option (--manifest, --local-root,
	//    --shared-root) precedes --only, and argparse honours the last occurrence, so
	//    an injected root overrides the confined one the plugin passed.
	TestFalse(TEXT("quote escapes --only and re-specifies --local-root"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original,
			TEXT("\"id\": \"x\\\" --local-root \\\"C:/evil\"")))));
	TestFalse(TEXT("bare double quote"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"a\\\"b\"")))));

	// 2. The comma that does the joining: an embedded one silently splits a single
	//    selection into two tokens.
	TestFalse(TEXT("comma splits one id into two selection tokens"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"ffmpeg,sam2\"")))));

	TestFalse(TEXT("space"), ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"a b\"")))));
	TestFalse(TEXT("empty"), ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"\"")))));

	// The ids real manifests actually use must still pass.
	TestTrue(TEXT("plain id"), ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"ffmpeg\"")))));
	TestTrue(TEXT("dashes, dots and underscores"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"id\": \"depth-anything_v2.1\"")))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectEscapingKeep,
	"UnrealCanvas.Install.Assets.Manifest.RejectEscapingKeep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectEscapingKeep::RunTest(const FString& Parameters)
{
	// Keep entries are combined onto <Root>/<Dest> by DeriveFfmpegPath to build the
	// ffmpeg path handed to the server as a binary to execute. Validating Dest is
	// not sufficient: FPaths::Combine discards everything before an absolute operand,
	// so an absolute keep entry replaces the validated prefix outright.
	const TCHAR* Original = TEXT("\"keep\": [\"bin/ffmpeg.exe\"]");

	TestFalse(TEXT("posix absolute"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"/bin/ffmpeg\"]")))));
	TestFalse(TEXT("windows drive"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"C:/Windows/System32/ffmpeg.exe\"]")))));
	TestFalse(TEXT("parent traversal"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"../../Windows/System32/ffmpeg.exe\"]")))));
	TestFalse(TEXT("backslash traversal"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"..\\\\escape\\\\ffmpeg.exe\"]")))));
	TestFalse(TEXT("empty entry"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"\"]")))));
	TestFalse(TEXT("one bad entry among good ones poisons the item"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original,
			TEXT("\"keep\": [\"bin/ffmpeg.exe\", \"../../escape\"]")))));

	TestTrue(TEXT("a nested relative keep entry is still fine"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(Original, TEXT("\"keep\": [\"bin/sub/ffmpeg.exe\"]")))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectMalformedItems,
	"UnrealCanvas.Install.Assets.Manifest.RejectMalformedItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectMalformedItems::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("missing id"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"id\""), TEXT("\"not_id\"")))));
	TestFalse(TEXT("missing label"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"label\""), TEXT("\"not_label\"")))));
	TestFalse(TEXT("missing platforms"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"platforms\""), TEXT("\"not_platforms\"")))));
	TestFalse(TEXT("unknown scope"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"local\""), TEXT("\"everywhere\"")))));
	TestFalse(TEXT("unknown kind"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"archive\""), TEXT("\"venv\"")))));
	TestFalse(TEXT("unknown platform key"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"windows-x64\""), TEXT("\"windows-arm64\"")))));
	TestFalse(TEXT("assets block is not an object"),
		ParsesAtAll(ManifestWithAssets(TEXT("\"ffmpeg\""))));
	TestFalse(TEXT("assets block has no items array"),
		ParsesAtAll(ManifestWithAssets(TEXT("{}"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectBadDigest,
	"UnrealCanvas.Install.Assets.Manifest.RejectBadDigest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectBadDigest::RunTest(const FString& Parameters)
{
	const FString GoodDigest = TEXT("a7581e771f5b6c1794a53562b3b2c4a739c4457dfabbe9fbd4981cf0897f759a");

	TestFalse(TEXT("too short"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(GoodDigest, GoodDigest.LeftChop(1)))));
	TestFalse(TEXT("non-hex"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(GoodDigest, GoodDigest.LeftChop(1) + TEXT("z")))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectEscapingDest,
	"UnrealCanvas.Install.Assets.Manifest.RejectEscapingDest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectEscapingDest::RunTest(const FString& Parameters)
{
	// FPaths::Combine discards the root when the second operand is absolute, so an
	// absolute dest would silently install outside the asset root.
	TestFalse(TEXT("posix absolute"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"/etc/passwd\"")))));
	TestFalse(TEXT("windows drive"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"C:/Windows/System32\"")))));
	TestFalse(TEXT("parent traversal"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"../escape/config\"")))));
	TestFalse(TEXT("backslash traversal"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"..\\\\escape\"")))));
	TestFalse(TEXT("empty"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"\"")))));

	TestTrue(TEXT("a nested relative dest is still fine"),
		ParsesAtAll(ManifestWithItems(FfmpegItemWith(TEXT("\"dest\": \"ffmpeg\""), TEXT("\"dest\": \"tools/ffmpeg\"")))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectDuplicateIds,
	"UnrealCanvas.Install.Assets.Manifest.RejectDuplicateIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectDuplicateIds::RunTest(const FString& Parameters)
{
	// --only names items by id, so two items sharing one would make the selection
	// ambiguous at the point where it is far too late to ask.
	const FString Items = FString::Printf(TEXT("%s, %s"), GFfmpegItem, GFfmpegItem);
	TestFalse(TEXT("duplicate ids rejected"), ParsesAtAll(ManifestWithItems(Items)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsPlatformResolution,
	"UnrealCanvas.Install.Assets.Manifest.PlatformResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsPlatformResolution::RunTest(const FString& Parameters)
{
	const FString Items = FString::Printf(TEXT("%s, %s"), GFfmpegItem, GSam2Item);
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ManifestWithItems(Items));
	TestTrue(TEXT("parsed"), Info.IsSet());
	if (!Info.IsSet() || Info->Assets.Num() != 2)
	{
		return false;
	}

	const FUnrealCanvasAssetItem* Ffmpeg = Info->FindAsset(TEXT("ffmpeg"));
	const FUnrealCanvasAssetItem* Sam2 = Info->FindAsset(TEXT("sam2_encoder"));
	TestNotNull(TEXT("ffmpeg found by id"), Ffmpeg);
	TestNotNull(TEXT("sam2 found by id"), Sam2);
	TestNull(TEXT("unknown id"), Info->FindAsset(TEXT("nope")));
	if (!Ffmpeg || !Sam2)
	{
		return false;
	}

	TestNotNull(TEXT("ffmpeg offered on windows"), Ffmpeg->FindPlatform(TEXT("windows-x64")));
	TestNull(TEXT("ffmpeg not offered on linux"), Ffmpeg->FindPlatform(TEXT("linux-x64")));

	// One "all" download stands in for every platform.
	TestNotNull(TEXT("sam2 on windows via all"), Sam2->FindPlatform(TEXT("windows-x64")));
	TestNotNull(TEXT("sam2 on linux via all"), Sam2->FindPlatform(TEXT("linux-x64")));

	// GetRunningPlatformKey() returns empty on an unsupported platform. Falling
	// through to "all" there would offer downloads the plugin cannot install for.
	TestNull(TEXT("empty key offers nothing, even with all"), Sam2->FindPlatform(FString()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectAllMixedWithSpecific,
	"UnrealCanvas.Install.Assets.Manifest.RejectAllMixedWithSpecific",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectAllMixedWithSpecific::RunTest(const FString& Parameters)
{
	// With both keys present the chosen descriptor would depend on TMap iteration
	// order, so the manifest is refused rather than resolved arbitrarily.
	const FString Mixed = FString(GSam2Item).Replace(
		TEXT("\"platforms\": {"),
		TEXT("\"platforms\": { \"windows-x64\": {\"url\": \"https://example.invalid/w.onnx\", "
			"\"sha256\": \"018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6\", "
			"\"size\": 1, \"dest\": \"w.onnx\"},"));

	TestFalse(TEXT("all mixed with a specific key is rejected"), ParsesAtAll(ManifestWithItems(Mixed)));
	return true;
}

namespace
{
	/** Both sample items, so selection and ordering have something to choose from. */
	TOptional<FUnrealCanvasReleaseInfo> TwoItemManifest()
	{
		return ParseReleaseManifest(ManifestWithItems(FString::Printf(TEXT("%s, %s"), GFfmpegItem, GSam2Item)));
	}

	FUnrealCanvasAssetInvocationParams SampleParams()
	{
		FUnrealCanvasAssetInvocationParams Params;
		Params.BuildsRoot = TEXT("/home/u/Data/Builds");
		Params.VersionFolder = TEXT("v1.0.0");
		Params.ManifestPath = FString(TEXT("/plugin/Binaries/")) + UE::UnrealCanvas::ExternalNames::ReleaseManifestName;
		Params.LocalRoot = TEXT("/home/u/Data/Assets");
		Params.SharedRoot = TEXT("/mnt/team/AIModels");
		Params.PlatformKey = TEXT("windows-x64");
		return Params;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanFilterSelection,
	"UnrealCanvas.Install.Assets.Plan.FilterSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanFilterSelection::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	// Caller order is reversed on purpose: --only must come out in manifest order
	// so it round-trips against the git-side filter_selection.
	const TArray<FString> Reversed = {TEXT("sam2_encoder"), TEXT("ffmpeg")};
	const TArray<FString> Filtered = FilterSelection(*Info, Reversed, TEXT("windows-x64"));
	TestEqual(TEXT("count"), Filtered.Num(), 2);
	if (Filtered.Num() == 2)
	{
		TestEqual(TEXT("manifest order, not caller order"), Filtered[0], TEXT("ffmpeg"));
		TestEqual(TEXT("manifest order, not caller order"), Filtered[1], TEXT("sam2_encoder"));
	}

	const TArray<FString> WithUnknown = {TEXT("ffmpeg"), TEXT("no_such_item")};
	TestEqual(TEXT("unknown ids are dropped"),
		FilterSelection(*Info, WithUnknown, TEXT("windows-x64")).Num(), 1);

	// ffmpeg is windows-only; sam2 is served by "all". Anything surviving the
	// filter is something we expect to find on disk afterwards.
	const TArray<FString> Both = {TEXT("ffmpeg"), TEXT("sam2_encoder")};
	const TArray<FString> OnLinux = FilterSelection(*Info, Both, TEXT("linux-x64"));
	TestEqual(TEXT("platform-less items are dropped"), OnLinux.Num(), 1);
	if (OnLinux.Num() == 1)
	{
		TestEqual(TEXT("only the all-platform item survives"), OnLinux[0], TEXT("sam2_encoder"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanBuildsCommandLine,
	"UnrealCanvas.Install.Assets.Plan.BuildsCommandLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanBuildsCommandLine::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	const TArray<FString> Both = {TEXT("ffmpeg"), TEXT("sam2_encoder")};
	const FUnrealCanvasAssetInvocation Invocation = BuildAssetInvocation(*Info, Both, SampleParams());

	TestFalse(TEXT("not skipped"), Invocation.bSkip);
	TestTrue(TEXT("script comes from the extracted build"),
		Invocation.ScriptPath.EndsWith(TEXT("v1.0.0/Scripts/install-assets.py")));

	TestTrue(TEXT("manifest arg"),
		Invocation.Args.Contains(FString::Printf(TEXT("--manifest \"/plugin/Binaries/%s\""), UE::UnrealCanvas::ExternalNames::ReleaseManifestName)));
	TestTrue(TEXT("local root arg"),
		Invocation.Args.Contains(TEXT("--local-root \"/home/u/Data/Assets\"")));
	TestTrue(TEXT("shared root arg"),
		Invocation.Args.Contains(TEXT("--shared-root \"/mnt/team/AIModels\"")));
	TestTrue(TEXT("only arg is manifest-ordered"),
		Invocation.Args.Contains(TEXT("--only \"ffmpeg,sam2_encoder\"")));

	// Passed explicitly rather than letting the script auto-detect, since the two
	// must agree and this side is the one gated to Windows.
	TestTrue(TEXT("platform arg"), Invocation.Args.Contains(TEXT("--platform \"windows-x64\"")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanSkipsAndQuotes,
	"UnrealCanvas.Install.Assets.Plan.SkipsAndQuotes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanSkipsAndQuotes::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	// Never spawn a process to install nothing: it wastes seconds and puts a
	// confusing no-op run in the log.
	const FUnrealCanvasAssetInvocation Empty = BuildAssetInvocation(*Info, TArray<FString>(), SampleParams());
	TestTrue(TEXT("empty selection skips"), Empty.bSkip);
	TestTrue(TEXT("empty selection builds no args"), Empty.Args.IsEmpty());

	const TArray<FString> OnlyWindowsItem = {TEXT("ffmpeg")};
	FUnrealCanvasAssetInvocationParams Linux = SampleParams();
	Linux.PlatformKey = TEXT("linux-x64");
	TestTrue(TEXT("nothing installable on this platform skips"),
		BuildAssetInvocation(*Info, OnlyWindowsItem, Linux).bSkip);

	// An empty shared root lets install-assets.py apply its own
	// <local-root>/AIModels default, so the two defaults cannot drift apart.
	FUnrealCanvasAssetInvocationParams NoShared = SampleParams();
	NoShared.SharedRoot.Empty();
	TestFalse(TEXT("no --shared-root token when the setting is empty"),
		BuildAssetInvocation(*Info, OnlyWindowsItem, NoShared).Args.Contains(TEXT("--shared-root")));

	// UserSettingsDir with a space is the common Windows case.
	FUnrealCanvasAssetInvocationParams Spaced = SampleParams();
	Spaced.LocalRoot = TEXT("C:/Users/Jane Doe/Data/Assets");
	TestTrue(TEXT("paths with spaces are quoted"),
		BuildAssetInvocation(*Info, OnlyWindowsItem, Spaced).Args.Contains(
			TEXT("--local-root \"C:/Users/Jane Doe/Data/Assets\"")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanExitCodes,
	"UnrealCanvas.Install.Assets.Plan.ExitCodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanExitCodes::RunTest(const FString& Parameters)
{
	const TArray<FString> Labels = {TEXT("FFmpeg (video processing)")};

	TestTrue(TEXT("success is silent"),
		DescribeAssetExitCode(EUnrealCanvasAssetExit::Ok, Labels).IsEmpty());

	const TArray<int32> FailureCodes = {
		EUnrealCanvasAssetExit::DigestMismatch,
		EUnrealCanvasAssetExit::ManifestMalformed,
		EUnrealCanvasAssetExit::DownloadFailed,
		EUnrealCanvasAssetExit::DiskFailed,
		EUnrealCanvasAssetExit::Partial,
		EUnrealCanvasAssetExit::Usage,
		99};

	TSet<FString> Seen;
	for (const int32 Code : FailureCodes)
	{
		const FString Text = DescribeAssetExitCode(Code, Labels).ToString();
		TestFalse(FString::Printf(TEXT("exit %d has text"), Code), Text.IsEmpty());
		TestFalse(FString::Printf(TEXT("exit %d text is distinct"), Code), Seen.Contains(Text));
		Seen.Add(Text);
	}

	// A Stage-2 digest mismatch is an upstream download, not the user's
	// workspace. Sending them to p4 sync would send them to fix something that
	// is not broken. Stage 1's exit 2 says the opposite, correctly.
	TestFalse(TEXT("digest mismatch does not blame the workspace"),
		DescribeAssetExitCode(EUnrealCanvasAssetExit::DigestMismatch, Labels).ToString().Contains(TEXT("p4 sync")));

	TestTrue(TEXT("partial failure names the items"),
		DescribeAssetExitCode(EUnrealCanvasAssetExit::Partial, Labels).ToString().Contains(
			TEXT("FFmpeg (video processing)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanDerivesFfmpegPath,
	"UnrealCanvas.Install.Assets.Plan.DerivesFfmpegPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanDerivesFfmpegPath::RunTest(const FString& Parameters)
{
	const FString LocalRoot = TEXT("/home/u/Data/Assets");
	const FString SharedRoot = TEXT("/mnt/team/AIModels");

	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	// dest ("ffmpeg") joined with the keep entry ("bin/ffmpeg.exe"), never
	// hardcoded, so a manifest change cannot silently desync the launch argument.
	const FString Derived = DeriveFfmpegPath(*Info, LocalRoot, SharedRoot, TEXT("windows-x64"));
	TestEqual(TEXT("derived from dest + keep"),
		Derived, FString(TEXT("/home/u/Data/Assets/ffmpeg/bin/ffmpeg.exe")));

	TestTrue(TEXT("nothing on a platform ffmpeg is not offered for"),
		DeriveFfmpegPath(*Info, LocalRoot, SharedRoot, TEXT("linux-x64")).IsEmpty());

	// GetRunningPlatformKey() returns empty on an unsupported platform.
	TestTrue(TEXT("nothing for an empty platform key"),
		DeriveFfmpegPath(*Info, LocalRoot, SharedRoot, FString()).IsEmpty());

	const TOptional<FUnrealCanvasReleaseInfo> NoFfmpeg = ParseReleaseManifest(ManifestWithItems(GSam2Item));
	TestTrue(TEXT("nothing when ffmpeg is not in the manifest"),
		NoFfmpeg.IsSet() && DeriveFfmpegPath(*NoFfmpeg, LocalRoot, SharedRoot, TEXT("windows-x64")).IsEmpty());

	// An archive that keeps no ffmpeg binary gives us nothing to point the server
	// at. Better no argument than one aimed at a directory.
	const FString NoKeep = FfmpegItemWith(TEXT("\"keep\": [\"bin/ffmpeg.exe\"]"), TEXT("\"keep\": [\"bin/ffprobe.exe\"]"));
	const TOptional<FUnrealCanvasReleaseInfo> Probed = ParseReleaseManifest(ManifestWithItems(NoKeep));
	TestTrue(TEXT("nothing when keep lists no ffmpeg binary"),
		Probed.IsSet() && DeriveFfmpegPath(*Probed, LocalRoot, SharedRoot, TEXT("windows-x64")).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanResolvesSharedRoot,
	"UnrealCanvas.Install.Assets.Plan.ResolvesSharedRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanResolvesSharedRoot::RunTest(const FString& Parameters)
{
	const FString LocalRoot = TEXT("/home/u/Data/Assets");
	const FString SharedRoot = TEXT("/mnt/team/AIModels");

	// The whole point of the shared scope: models land under the AI models root, not
	// in the per-user tree.
	const FString SharedFfmpeg = FfmpegItemWith(TEXT("\"scope\": \"local\""), TEXT("\"scope\": \"shared\""));
	const TOptional<FUnrealCanvasReleaseInfo> Shared = ParseReleaseManifest(ManifestWithItems(SharedFfmpeg));
	if (!Shared.IsSet())
	{
		AddError(TEXT("shared-scope fixture failed to parse"));
		return false;
	}

	TestEqual(TEXT("shared scope uses the shared root"),
		DeriveFfmpegPath(*Shared, LocalRoot, SharedRoot, TEXT("windows-x64")),
		FString(TEXT("/mnt/team/AIModels/ffmpeg/bin/ffmpeg.exe")));

	// BuildAssetInvocation omits --shared-root when the setting is empty, which makes
	// install-assets.py write to <local-root>/AIModels. Returning empty here instead
	// would have this side looking for the file somewhere the runner never wrote it,
	// which is exactly the case that arrives the moment models are shipped as shared.
	TestEqual(TEXT("empty shared root mirrors the runner's <local-root>/AIModels default"),
		DeriveFfmpegPath(*Shared, LocalRoot, FString(), TEXT("windows-x64")),
		FString(TEXT("/home/u/Data/Assets/AIModels/ffmpeg/bin/ffmpeg.exe")));

	TestTrue(TEXT("nothing when neither root is known"),
		DeriveFfmpegPath(*Shared, FString(), FString(), TEXT("windows-x64")).IsEmpty());

	// A local-scope item never reaches the shared root, however it is set.
	const TOptional<FUnrealCanvasReleaseInfo> Local = ParseReleaseManifest(ManifestWithItems(GFfmpegItem));
	TestTrue(TEXT("local scope ignores the shared root"),
		Local.IsSet() && DeriveFfmpegPath(*Local, LocalRoot, SharedRoot, TEXT("windows-x64"))
			.StartsWith(LocalRoot));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanResolvesAIModelsRoot,
	"UnrealCanvas.Install.Assets.Plan.ResolvesAIModelsRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanResolvesAIModelsRoot::RunTest(const FString& Parameters)
{
	const FString LocalRoot = TEXT("/home/u/Data/Assets");
	const FString ConfiguredPath = TEXT("/mnt/team/AIModels");

	// No share configured, so the server has to be told about the local tree
	// or it looks on a shared folder this machine does not have. Even before Stage 2
	// has created it, so models downloaded while the server runs are found there.
	const FUnrealCanvasAIModelsRoot Local = ResolveAIModelsRoot(FString(), LocalRoot);
	TestEqual(TEXT("with nothing configured, the local tree is the root"),
		Local.Source, EUnrealCanvasAIModelsRootSource::LocalAssets);
	TestEqual(TEXT("the root is where Stage 2 writes"), Local.Path, FPaths::Combine(LocalRoot, TEXT("AIModels")));

	const FString SharedFfmpeg = FfmpegItemWith(TEXT("\"scope\": \"local\""), TEXT("\"scope\": \"shared\""));
	const TOptional<FUnrealCanvasReleaseInfo> Shared = ParseReleaseManifest(ManifestWithItems(SharedFfmpeg));
	TestTrue(TEXT("server root and runner default cannot drift apart"),
		Shared.IsSet() && Local.Path == ResolveAssetRoot(Shared->Assets[0], LocalRoot, FString()));

	const FUnrealCanvasAIModelsRoot Configured = ResolveAIModelsRoot(ConfiguredPath, LocalRoot);
	TestEqual(TEXT("a configured path beats the local tree"),
		Configured.Source, EUnrealCanvasAIModelsRootSource::Configured);
	TestEqual(TEXT("the configured path is passed through"), Configured.Path, ConfiguredPath);

	TestEqual(TEXT("no local root means nothing to fall back to"),
		ResolveAIModelsRoot(FString(), FString()).Source, EUnrealCanvasAIModelsRootSource::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanSelectsOnlyDownloads,
	"UnrealCanvas.Install.Assets.Plan.SelectsOnlyDownloads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanSelectsOnlyDownloads::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	const FString Root = FPaths::Combine(FPaths::ProjectIntermediateDir(),
		TEXT("Unreal Canvas Tests"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };

	FUnrealCanvasAssetInvocationParams Params = SampleParams();
	Params.LocalRoot = FPaths::Combine(Root, TEXT("Assets"));
	Params.SharedRoot = FPaths::Combine(Root, TEXT("AIModels"));
	const TArray<FString> Both = {TEXT("ffmpeg"), TEXT("sam2_encoder")};
	const TArray<FString> Sam2Only = {TEXT("sam2_encoder")};
	const FString FfmpegSha = TEXT("a7581e771f5b6c1794a53562b3b2c4a739c4457dfabbe9fbd4981cf0897f759a");
	const FString Sam2Sha = TEXT("65085dc9e1f40d0ca7608e75442420ba5bc12948a09bbe2b087418a4935f9440");
	const FString FfmpegMarker = FPaths::Combine(Params.LocalRoot, UE::UnrealCanvas::ExternalNames::AssetMarkerFolderName, TEXT("ffmpeg.json"));
	const FString Sam2Dest = FPaths::Combine(Params.SharedRoot, TEXT("SAM2/sam2.1_onnx/encoder.onnx"));
	const FString Sam2Marker = FPaths::Combine(Params.SharedRoot, UE::UnrealCanvas::ExternalNames::AssetMarkerFolderName, TEXT("sam2_encoder.json"));

	TestTrue(TEXT("nothing on disk downloads everything"),
		SelectAssetsToDownload(*Info, Both, Params) == Both);

	// An archive's destination is a directory, and the runner trusts its marker for it.
	TestTrue(TEXT("ffmpeg fixture written"),
		IFileManager::Get().MakeDirectory(*FPaths::Combine(Params.LocalRoot, TEXT("ffmpeg")), true)
		&& FFileHelper::SaveStringToFile(
			FString::Printf(TEXT(R"({"version": "v1.0.0", "sha256": "%s"})"), *FfmpegSha.ToUpper()), *FfmpegMarker));
	TestTrue(TEXT("the pinned payload the runner wrote needs no download, whatever the digest's case"),
		SelectAssetsToDownload(*Info, Both, Params) == Sam2Only);

	// The share case: a model someone else put there, which the runner never overwrites.
	TestTrue(TEXT("model fixture written"), FFileHelper::SaveStringToFile(TEXT("not the pinned model"), *Sam2Dest));
	TestEqual(TEXT("a file the runner did not write needs no download"),
		SelectAssetsToDownload(*Info, Both, Params).Num(), 0);

	TestTrue(TEXT("older marker written"), FFileHelper::SaveStringToFile(
		TEXT(R"({"version": "v0.9.0", "sha256": "0000000000000000000000000000000000000000000000000000000000000000"})"),
		*Sam2Marker));
	TestTrue(TEXT("an older payload the runner wrote is replaced"),
		SelectAssetsToDownload(*Info, Both, Params) == Sam2Only);

	TestTrue(TEXT("digestless marker written"),
		FFileHelper::SaveStringToFile(TEXT(R"({"version": "v1.0.0"})"), *Sam2Marker));
	TestTrue(TEXT("a marker with no digest counts as different, as it does in the runner"),
		SelectAssetsToDownload(*Info, Both, Params) == Sam2Only);

	// The bytes on disk are still not the model: the marker is trusted rather than
	// hashing multi-gigabyte files to decide whether to ask.
	TestTrue(TEXT("matching marker written"), FFileHelper::SaveStringToFile(
		FString::Printf(TEXT(R"({"version": "v1.0.0", "sha256": "%s"})"), *Sam2Sha), *Sam2Marker));
	TestEqual(TEXT("a marker matching the pin means nothing to ask about"),
		SelectAssetsToDownload(*Info, Both, Params).Num(), 0);

	FUnrealCanvasAssetInvocationParams NoRoots = Params;
	NoRoots.LocalRoot.Reset();
	NoRoots.SharedRoot.Reset();
	TestTrue(TEXT("no root to look in leaves the decision to the runner"),
		SelectAssetsToDownload(*Info, Both, NoRoots) == Both);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanTracksDownloadItems,
	"UnrealCanvas.Install.Assets.Plan.TracksDownloadItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanTracksDownloadItems::RunTest(const FString& Parameters)
{
	using EState = FUnrealCanvasAssetDownloadItem::EState;

	const TOptional<FUnrealCanvasReleaseInfo> Info = TwoItemManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	const TArray<FString> Reversed = {TEXT("sam2_encoder"), TEXT("ffmpeg")};
	const TArray<FUnrealCanvasAssetDownloadItem> Fresh = MakeDownloadItems(*Info, Reversed, TEXT("windows-x64"));
	if (Fresh.Num() != 2)
	{
		AddError(TEXT("expected both items"));
		return false;
	}
	TestEqual(TEXT("the runner's order, not the caller's"), Fresh[0].Id, TEXT("ffmpeg"));
	TestEqual(TEXT("labels come from the manifest"), Fresh[0].Label, TEXT("FFmpeg (video processing)"));
	TestEqual(TEXT("sizes come from this platform's descriptor"), Fresh[1].Size, static_cast<int64>(152000000));
	TestTrue(TEXT("nothing has started"), Fresh[0].State == EState::Waiting && Fresh[1].State == EState::Waiting);
	TestEqual(TEXT("items not offered here are left out"),
		MakeDownloadItems(*Info, Reversed, TEXT("linux-x64")).Num(), 1);

	// Run figures as the runner computes them, over 267 MB: ffmpeg is 115 MB of it.
	TArray<FUnrealCanvasAssetDownloadItem> Items = Fresh;
	ApplyDownloadProgress(Items, 0.0f, TEXT("Starting FFmpeg (video processing)"));
	TestTrue(TEXT("a started item is downloading"), Items[0].State == EState::Downloading);
	ApplyDownloadProgress(Items, 0.20f, TEXT("Downloading FFmpeg (video processing)"));
	TestEqual(TEXT("its share of the run's bytes"), Items[0].Progress, 0.464f, 0.01f);
	ApplyDownloadProgress(Items, 0.43f, TEXT("Installed FFmpeg (video processing)"));
	TestTrue(TEXT("an installed item is done"), Items[0].State == EState::Installed && Items[0].Progress == 1.0f);
	ApplyDownloadProgress(Items, 0.71f, TEXT("Downloading SAM2 image segmentation"));
	TestTrue(TEXT("the next item is downloading"), Items[1].State == EState::Downloading);
	TestEqual(TEXT("less the bytes of the items already done"), Items[1].Progress, 0.49f, 0.01f);
	ApplyDownloadProgress(Items, 1.0f, TEXT("Installed"));
	TestTrue(TEXT("the runner's last line settles the rest"), Items[1].State == EState::Installed);
	FinishDownloadItems(Items, {}, true);
	TestTrue(TEXT("a clean run leaves them installed"),
		Items[0].State == EState::Installed && Items[1].State == EState::Installed);

	// Polled lines: a poll can miss one, and an item already on disk reports nothing.
	Items = Fresh;
	ApplyDownloadProgress(Items, 0.1f, TEXT("Downloading FFmpeg (video processing)"));
	ApplyDownloadProgress(Items, 0.5f, TEXT("Downloading SAM2 image segmentation"));
	TestTrue(TEXT("a missed Installed line is implied by the next item"), Items[0].State == EState::Installed);
	Items = Fresh;
	ApplyDownloadProgress(Items, 0.0f, TEXT("Starting SAM2 image segmentation"));
	TestTrue(TEXT("an item the runner never started was passed over"), Items[0].State == EState::Skipped);
	ApplyDownloadProgress(Items, 0.5f, TEXT("Installing"));
	TestTrue(TEXT("a line naming no item changes nothing"), Items[1].State == EState::Downloading);

	// Failures come from the runner's error lines, which the installer applies itself.
	Items = Fresh;
	ApplyDownloadProgress(Items, 0.1f, TEXT("Downloading FFmpeg (video processing)"));
	Items[0].State = EState::Failed;
	ApplyDownloadProgress(Items, 0.1f, TEXT("Downloading FFmpeg (video processing)"));
	ApplyDownloadProgress(Items, 0.2f, TEXT("Starting SAM2 image segmentation"));
	TestTrue(TEXT("progress never clears a failure"), Items[0].State == EState::Failed);
	FinishDownloadItems(Items, {TEXT("sam2_encoder")}, false);
	TestTrue(TEXT("ids the runner named as failed are failed"), Items[1].State == EState::Failed);

	Items = Fresh;
	ApplyDownloadProgress(Items, 0.1f, TEXT("Downloading FFmpeg (video processing)"));
	FinishDownloadItems(Items, {}, false);
	TestTrue(TEXT("a run that stopped early failed what it had not finished"),
		Items[0].State == EState::Failed && Items[1].State == EState::Failed);
	Items = Fresh;
	FinishDownloadItems(Items, {}, true);
	TestTrue(TEXT("a clean run that reported nothing had nothing to do"),
		Items[0].State == EState::Skipped && Items[1].State == EState::Skipped);

	// The lines carry labels, and nothing makes two items' labels differ.
	const FString Sam2Decoder = FString(GSam2Item)
		.Replace(TEXT("sam2_encoder"), TEXT("sam2_decoder"))
		.Replace(TEXT("encoder.onnx"), TEXT("decoder.onnx"));
	const TOptional<FUnrealCanvasReleaseInfo> SameLabels = ParseReleaseManifest(
		ManifestWithItems(FString::Printf(TEXT("%s, %s"), GSam2Item, *Sam2Decoder)));
	Items = SameLabels.IsSet()
		? MakeDownloadItems(*SameLabels, {TEXT("sam2_encoder"), TEXT("sam2_decoder")}, TEXT("windows-x64"))
		: TArray<FUnrealCanvasAssetDownloadItem>();
	if (Items.Num() != 2)
	{
		AddError(TEXT("expected two items sharing a label"));
		return false;
	}
	ApplyDownloadProgress(Items, 0.0f, TEXT("Starting SAM2 image segmentation"));
	ApplyDownloadProgress(Items, 0.5f, TEXT("Installed SAM2 image segmentation"));
	ApplyDownloadProgress(Items, 0.5f, TEXT("Starting SAM2 image segmentation"));
	TestTrue(TEXT("a shared label goes to the first item not yet settled"),
		Items[0].State == EState::Installed && Items[1].State == EState::Downloading);
	ApplyDownloadProgress(Items, 1.0f, TEXT("Installed SAM2 image segmentation"));
	TestTrue(TEXT("and each item ends on its own line"), Items[1].State == EState::Installed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanParsesFailedIds,
	"UnrealCanvas.Install.Assets.Plan.ParsesFailedIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanParsesFailedIds::RunTest(const FString& Parameters)
{
	const TArray<FString> Selected = {TEXT("ffmpeg"), TEXT("sam2_encoder")};

	const FString Output =
		TEXT("Downloading ffmpeg\n")
		TEXT("error: sam2_encoder: sha256 mismatch\n")
		TEXT("done\n");

	const TArray<FString> Failed = ParseFailedAssetIds(Output, Selected);
	TestEqual(TEXT("only the reported id"), Failed.Num(), 1);
	if (Failed.Num() == 1)
	{
		TestEqual(TEXT("the reported id"), Failed[0], TEXT("sam2_encoder"));
	}

	// Manifest order, so the partial-failure wording reads the same way the consent
	// dialog listed the items.
	const FString BothFailed =
		TEXT("error: sam2_encoder: disk write failed\nerror: ffmpeg: download failed\n");
	const TArray<FString> BothIds = ParseFailedAssetIds(BothFailed, Selected);
	TestEqual(TEXT("both reported"), BothIds.Num(), 2);
	if (BothIds.Num() == 2)
	{
		TestEqual(TEXT("selection order, not output order"), BothIds[0], TEXT("ffmpeg"));
	}

	// An id inside a reason is not a failure of its own, or one bad download would
	// be reported as several.
	TestEqual(TEXT("an id mentioned inside another item's reason is not a failure"),
		ParseFailedAssetIds(
			TEXT("error: sam2_encoder: could not write next to ffmpeg: read-only\n"),
			Selected).Num(),
		1);

	TestEqual(TEXT("an id that was not selected is not attributed to this run"),
		ParseFailedAssetIds(TEXT("error: depth_anything: download failed\n"), Selected).Num(), 0);

	TestEqual(TEXT("prose mentioning an id is not a failure report"),
		ParseFailedAssetIds(TEXT("retrying ffmpeg after a transient error\n"), Selected).Num(), 0);

	// Repeated reports must not double-count: the labels feed a comma-joined list.
	TestEqual(TEXT("a twice-reported id appears once"),
		ParseFailedAssetIds(
			TEXT("error: ffmpeg: download failed\nerror: ffmpeg: giving up\n"), Selected).Num(),
		1);

	TestEqual(TEXT("clean output reports nothing"),
		ParseFailedAssetIds(TEXT("all done\n"), Selected).Num(), 0);
	TestEqual(TEXT("empty output reports nothing"),
		ParseFailedAssetIds(FString(), Selected).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasChildProcessProgressParse,
	"UnrealCanvas.Install.Assets.ChildProcess.ProgressParse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasChildProcessProgressParse::RunTest(const FString& Parameters)
{
	FUnrealCanvasChildProcess Child;
	const FString Tag = UE::UnrealCanvas::ExternalNames::InstallProgressTag;

	// Pipe reads split wherever they like, so a progress line arriving in two
	// chunks must still produce exactly one update.
	Child.AppendOutput(Tag + TEXT(" progr"));
	TestEqual(TEXT("nothing yet from a partial line"), Child.GetProgress(), 0.0f);

	Child.AppendOutput(TEXT("ess 42 Downloading ffmpeg\n"));
	TestEqual(TEXT("progress"), Child.GetProgress(), 0.42f);
	TestEqual(TEXT("message"), Child.GetProgressMessage().ToString(), TEXT("Downloading ffmpeg"));

	Child.AppendOutput(TEXT("some stderr prose\n") + Tag + TEXT(" progress 100 Done\n"));
	TestEqual(TEXT("final progress"), Child.GetProgress(), 1.0f);
	TestTrue(TEXT("non-progress output is kept for the failure card"),
		Child.GetOutputTail().Contains(TEXT("some stderr prose")));
	TestFalse(TEXT("progress lines stay out of the tail"),
		Child.GetOutputTail().Contains(Tag));

	// Out-of-range percentages clamp rather than driving the bar past its ends.
	Child.AppendOutput(Tag + TEXT(" progress 900 Overshoot\n"));
	TestEqual(TEXT("clamped"), Child.GetProgress(), 1.0f);

	// install-assets.py in older server builds still writes the legacy tag.
	Child.AppendOutput(FString(UE::UnrealCanvas::ExternalNames::LegacyInstallProgressTag) + TEXT(" progress 55 Legacy\n"));
	TestEqual(TEXT("legacy tag progress"), Child.GetProgress(), 0.55f);
	TestFalse(TEXT("legacy progress lines stay out of the tail"),
		Child.GetOutputTail().Contains(UE::UnrealCanvas::ExternalNames::LegacyInstallProgressTag));

	// One read can hold a whole small item; its lines must not collapse into the last.
	TArray<FString> Lines;
	Child.OnProgressLine().BindLambda([&Lines](float Progress, const FString& Message)
	{
		Lines.Add(FString::Printf(TEXT("%.2f %s"), Progress, *Message));
	});
	Child.AppendOutput(FString::Printf(TEXT("%s progress 10 Starting A\n%s progress 20 Installed A\n%s progress 20\n"),
		*Tag, *Tag, *Tag));
	TestTrue(TEXT("every progress line is reported, in order"), Lines == TArray<FString>{
		TEXT("0.10 Starting A"), TEXT("0.20 Installed A"), TEXT("0.20 ")});
	Child.OnProgressLine().Unbind();

	Child.Reset();
	TestEqual(TEXT("reset clears progress"), Child.GetProgress(), 0.0f);
	TestTrue(TEXT("reset clears the tail"), Child.GetOutputTail().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetFfmpegLaunchArgument,
	"UnrealCanvas.Install.Assets.Launch.FfmpegArgument",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetFfmpegLaunchArgument::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Private;

	const TOptional<FUnrealCanvasReleaseInfo> Manifest = TwoItemManifest();
	if (!Manifest.IsSet())
	{
		AddError(TEXT("fixture manifest failed to parse"));
		return false;
	}

	const FString Root = FPaths::Combine(FPaths::ProjectIntermediateDir(),
		TEXT("Unreal Canvas Tests"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	const FString Path = DeriveFfmpegPath(*Manifest, Root, FString(), TEXT("windows-x64"));
	TestFalse(TEXT("derived path is non-empty"), Path.IsEmpty());
	TestTrue(TEXT("not installed means no argument"), BuildFfmpegArgument(Path, true).IsEmpty());
	TestTrue(TEXT("empty path means no argument"), BuildFfmpegArgument(FString(), true).IsEmpty());

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	TestTrue(TEXT("directory is not an executable file"),
		BuildFfmpegArgument(FPaths::GetPath(Path), true).IsEmpty());
	if (!FFileHelper::SaveStringToFile(TEXT("test executable placeholder"), *Path))
	{
		AddError(TEXT("could not create installed ffmpeg fixture"));
		return false;
	}

	const FServerVersion OldVersion{0, 10, 0};
	const FServerVersion NewVersion{0, 12, 0};
	TestTrue(TEXT("0.10.0 is no longer wire-compatible"), !IsServerVersionSupported(OldVersion));
	TestTrue(TEXT("0.19.0 prints its events under the old prefix"), !IsServerVersionSupported(FServerVersion{0, 19, 0}));
	// A RANGE, not a pin: a server release must not need an engine change
	// here, so every version on this stream's release line up to MAX is in. A
	// main build (x.y.0) and an eap release (x.y.z, z above 0) are each listed
	// only by the stream on their line -- see UNREALCANVAS_SERVER_RELEASE_LINE in
	// UnrealCanvasBridgeModule.h.
	const bool bTakesEap = UNREALCANVAS_SERVER_RELEASE_LINE == EUnrealCanvasServerReleaseLine::Eap;
	TestEqual(TEXT("0.20.0 is wire-compatible on the main line"), IsServerVersionSupported(FServerVersion{0, 20, 0}), !bTakesEap);
	TestEqual(TEXT("a main build is listed only on the main line"), IsServerVersionSupported(FServerVersion{0, 21, 0}), !bTakesEap);
	TestEqual(TEXT("a main release needs no plugin CL"), IsServerVersionSupported(FServerVersion{0, 22, 0}), !bTakesEap);
	TestEqual(TEXT("an eap release is listed only on the eap line"), IsServerVersionSupported(FServerVersion{0, 21, 1}), bTakesEap);
	TestEqual(TEXT("an eap patch release needs no plugin CL"), IsServerVersionSupported(FServerVersion{0, 21, 2}), bTakesEap);
	TestEqual(TEXT("1.0.0 is a non-breaking bump on the main line"), IsServerVersionSupported(FServerVersion{1, 0, 0}), !bTakesEap);
	TestEqual(TEXT("1.0.1 is a non-breaking bump on the eap line"), IsServerVersionSupported(FServerVersion{1, 0, 1}), bTakesEap);
	TestFalse(TEXT("the range has a ceiling"), IsServerVersionSupported(FServerVersion{2, 0, 0}));
	TestFalse(TEXT("the ceiling holds on the eap line"), IsServerVersionSupported(FServerVersion{2, 0, 1}));
	TestTrue(TEXT("old server gets no unknown flag"),
		BuildFfmpegArgument(Path, OldVersion.IsAtLeast(0, 12, 0)).IsEmpty());
	TestEqual(TEXT("installed manifest-derived path with spaces is quoted"),
		BuildFfmpegArgument(Path, NewVersion.IsAtLeast(0, 12, 0)),
		FString::Printf(TEXT(" --ffmpeg-path \"%s\""), *Path));
	TestTrue(TEXT("root cannot break quoting"),
		BuildFfmpegArgument(Path + TEXT("\" --port 9999"), true).IsEmpty());
	TestTrue(TEXT("root cannot insert a newline"),
		BuildFfmpegArgument(Path + TEXT("\n"), true).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetFailuresSurviveLongOutput,
	"UnrealCanvas.Install.Assets.ChildProcess.FailuresSurviveLongOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetFailuresSurviveLongOutput::RunTest(const FString& Parameters)
{
	const TArray<FString> Selected = {TEXT("ffmpeg"), TEXT("sam2_encoder"),
		TEXT("sam2_decoder"), TEXT("sam2_small_encoder"), TEXT("sam2_small_decoder"),
		TEXT("depth_anything"), TEXT("dexined")};
	TArray<FString> Failed;
	FUnrealCanvasChildProcess Child;
	Child.OnOutputLine().BindLambda([&](const FString& Line)
	{
		for (const FString& Id : ParseFailedAssetIds(Line, Selected))
		{
			Failed.AddUnique(Id);
		}
	});
	Child.AppendOutput(TEXT("error: ff"));
	TestEqual(TEXT("partial report is not delivered"), Failed.Num(), 0);
	Child.AppendOutput(TEXT("mpeg: download failed\r\n"));
	for (int32 Index = 0; Index < 200; ++Index)
	{
		Child.AppendOutput(TEXT("Downloading model: another large chunk completed successfully\n"));
	}
	TestFalse(TEXT("early failure fell out of diagnostic tail"),
		Child.GetOutputTail().Contains(TEXT("error: ffmpeg")));
	TestTrue(TEXT("diagnostics remain bounded"), Child.GetOutputTail().Len() <= OutputTailLimit);
	TestTrue(TEXT("early failure retained separately"), Failed.Contains(TEXT("ffmpeg")));
	Child.AppendOutput(TEXT("error: dexined: checksum mismatch\nerror: dexined: giving up\n"));
	Child.AppendOutput(TEXT("error: not_selected: ignored\n"));
	TestEqual(TEXT("only selected failures, once each"), Failed.Num(), 2);
	TestTrue(TEXT("late failure retained too"), Failed.Contains(TEXT("dexined")));

	Child.Reset();
	Failed.Reset();
	Child.AppendOutput(TEXT("error: sam2_encoder: new run\n"));
	TestEqual(TEXT("binding survives reset, no stale failures"), Failed.Num(), 1);
	TestTrue(TEXT("new run's failure"), Failed.Contains(TEXT("sam2_encoder")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetMultiGigabyteModels,
	"UnrealCanvas.Install.Assets.Plan.MultiGigabyteModels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetMultiGigabyteModels::RunTest(const FString& Parameters)
{
	FString Items = GFfmpegItem;
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Items += TEXT(",") + FString(GSam2Item)
			.Replace(TEXT("sam2_encoder"), *FString::Printf(TEXT("model_%d"), Index))
			.Replace(TEXT("152000000"), TEXT("1500000000"));
	}
	const TOptional<FUnrealCanvasReleaseInfo> Manifest = ParseReleaseManifest(ManifestWithItems(Items));
	if (!Manifest.IsSet())
	{
		AddError(TEXT("multi-GB fixture failed to parse"));
		return false;
	}

	TArray<FString> Selected;
	int64 TotalBytes = 0;
	for (const FUnrealCanvasAssetItem& Item : Manifest->Assets)
	{
		Selected.Add(Item.Id);
		const FUnrealCanvasAssetPlatform* Platform = Item.FindPlatform(TEXT("windows-x64"));
		if (!Platform)
		{
			AddError(TEXT("missing fixture platform"));
			return false;
		}
		TotalBytes += Platform->Size;
		if (Item.Scope == TEXT("shared"))
		{
			TestEqual(TEXT("each model routes to the configured shared root"),
				ResolveAssetRoot(Item, TEXT("/local"), TEXT("/shared")), FString(TEXT("/shared")));
			TestEqual(TEXT("empty shared setting uses runner default"),
				ResolveAssetRoot(Item, TEXT("/local"), FString()), FString(TEXT("/local/AIModels")));
		}
	}
	TestEqual(TEXT("seven installable items"), FilterSelection(*Manifest, Selected, TEXT("windows-x64")).Num(), 7);
	TestEqual(TEXT("running total does not overflow 32 bits"), TotalBytes, int64(9115000000));
	TestTrue(TEXT("multi-GB total uses GiB units"),
		FText::AsMemory(static_cast<uint64>(TotalBytes)).ToString().Contains(TEXT("GiB")));
	TestTrue(TEXT("all seven items passed in manifest order"),
		BuildAssetInvocation(*Manifest, Selected, SampleParams()).Args.Contains(
			TEXT("--only \"ffmpeg,model_0,model_1,model_2,model_3,model_4,model_5\"")));
	return true;
}

namespace
{
	const TCHAR* GSam2LicenseUrl = TEXT("https://example.invalid/sam2/blob/0123456789abcdef0123456789abcdef01234567/LICENSE");
	const TCHAR* GDepthCardUrl = TEXT("https://example.invalid/depth/blob/89abcdef0123456789abcdef0123456789abcdef/README.md");
	const TCHAR* GDepthCodeLicenseUrl = TEXT("https://example.invalid/depth-code/blob/fedcba9876543210fedcba9876543210fedcba98/LICENSE");
	const TCHAR* GSam2InfoUrl = TEXT("https://example.invalid/sam2/blob/0123456789abcdef0123456789abcdef01234567/README.md");

	/**
	 * Values a link field must not keep. The dialog hands a link to the OS to open, and
	 * the browser gets it on a command line, so anything but a plain https URL is dropped.
	 * Written as they sit inside a JSON string.
	 */
	TArray<FString> UnsafeLinkUrls()
	{
		return {
			TEXT("http://example.invalid/LICENSE"),
			TEXT("file:///C:/Windows/System32/calc.exe"),
			TEXT("javascript:alert(1)"),
			TEXT("https://"),
			TEXT("https://example.invalid/a b"),
			TEXT("https://example.invalid/a\\\" --new-window \\\"x"),
			TEXT("https://example.invalid/a'b"),
		};
	}

	/** A file item in the seed manifest's shape, with the fields a test varies. */
	FString GroupedItem(const TCHAR* Id, const TCHAR* Group, int32 Size, const TCHAR* LicenseUrl, const TCHAR* PlatformKey = TEXT("all"))
	{
		return FString::Printf(TEXT(R"JSON(
		{
		  "id": "%s",
		  "label": "%s label",
		  "summary": "%s summary",
		  "group": "%s",
		  "scope": "shared",
		  "kind": "file",
		  "license": "Apache-2.0",
		  "license_url": "%s",
		  "platforms": {
		    "%s": {
		      "url": "https://example.invalid/%s.bin",
		      "sha256": "65085dc9e1f40d0ca7608e75442420ba5bc12948a09bbe2b087418a4935f9440",
		      "size": %d,
		      "dest": "Models/%s.bin"
		    }
		  }
		}
		)JSON"), Id, Id, Id, Group, LicenseUrl, PlatformKey, Id, Size, Id);
	}

	const TCHAR* GSeedGroups = TEXT(R"JSON(
		{"id": "sam2-large", "label": "SAM 2.1 large segmentation", "summary": "The Segmentation node's default size.",
		 "info_url": "https://example.invalid/sam2/blob/0123456789abcdef0123456789abcdef01234567/README.md"},
		{"id": "da3-base", "label": "Depth Anything 3 Base"}
	)JSON");

	/**
	 * Groups interleaved in the manifest, as nothing on the git side forbids it, plus
	 * the cases a row has to survive: an item with no group, one naming a group the
	 * manifest does not define, and one with no descriptor for windows-x64.
	 */
	TOptional<FUnrealCanvasReleaseInfo> GroupedManifest()
	{
		const FString Items = FString::Join(TArray<FString>{
			GroupedItem(TEXT("sam2-large-encoder"), TEXT("sam2-large"), 800, GSam2LicenseUrl),
			GroupedItem(TEXT("da3-weights"), TEXT("da3-base"), 500, GDepthCardUrl, TEXT("windows-x64")),
			GroupedItem(TEXT("sam2-large-decoder"), TEXT("sam2-large"), 16, GSam2LicenseUrl),
			GroupedItem(TEXT("dexined"), TEXT(""), 45, GDepthCardUrl),
			GroupedItem(TEXT("stray"), TEXT("no-such-group"), 3, GDepthCardUrl),
			GroupedItem(TEXT("da3-code"), TEXT("da3-base"), 23, GDepthCodeLicenseUrl, TEXT("windows-x64")),
			GroupedItem(TEXT("da3-linux"), TEXT("da3-base"), 7, GDepthCardUrl, TEXT("linux-x64")),
		}, TEXT(","));
		return ParseReleaseManifest(ManifestWithAssets(
			FString::Printf(TEXT(R"({"groups": [%s], "items": [%s]})"), GSeedGroups, *Items)));
	}

	TArray<FString> AllAssetIds(const FUnrealCanvasReleaseInfo& Manifest)
	{
		TArray<FString> Ids;
		for (const FUnrealCanvasAssetItem& Item : Manifest.Assets)
		{
			Ids.Add(Item.Id);
		}
		return Ids;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsParsesGroupsAndLicenses,
	"UnrealCanvas.Install.Assets.Manifest.ParsesGroupsAndLicenses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsParsesGroupsAndLicenses::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = GroupedManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("grouped manifest did not parse"));
		return false;
	}

	if (Info->AssetGroups.Num() != 2)
	{
		AddError(FString::Printf(TEXT("expected 2 groups, got %d"), Info->AssetGroups.Num()));
		return false;
	}
	TestEqual(TEXT("manifest order"), Info->AssetGroups[0].Id, TEXT("sam2-large"));
	TestEqual(TEXT("group label"), Info->AssetGroups[0].Label, TEXT("SAM 2.1 large segmentation"));
	TestEqual(TEXT("group summary"), Info->AssetGroups[0].Summary, TEXT("The Segmentation node's default size."));
	TestEqual(TEXT("summary is optional"), Info->AssetGroups[1].Summary, FString());
	TestEqual(TEXT("group page"), Info->AssetGroups[0].InfoUrl, FString(GSam2InfoUrl));
	TestEqual(TEXT("the page is optional"), Info->AssetGroups[1].InfoUrl, FString());
	TestTrue(TEXT("found by id"), Info->FindAssetGroup(TEXT("da3-base")) == &Info->AssetGroups[1]);
	TestTrue(TEXT("an unknown id finds nothing"), Info->FindAssetGroup(TEXT("no-such-group")) == nullptr);

	const FUnrealCanvasAssetItem* Encoder = Info->FindAsset(TEXT("sam2-large-encoder"));
	if (Encoder == nullptr)
	{
		AddError(TEXT("encoder item missing"));
		return false;
	}
	TestEqual(TEXT("item group"), Encoder->Group, TEXT("sam2-large"));
	TestEqual(TEXT("item license"), Encoder->License, TEXT("Apache-2.0"));
	TestEqual(TEXT("item license page"), Encoder->LicenseUrl, FString(GSam2LicenseUrl));

	// Neither field is required: every release before groups lacks both.
	const TOptional<FUnrealCanvasReleaseInfo> Older = TwoItemManifest();
	if (!Older.IsSet() || Older->Assets.Num() != 2)
	{
		AddError(TEXT("manifest without groups did not parse"));
		return false;
	}
	TestEqual(TEXT("no groups"), Older->AssetGroups.Num(), 0);
	TestEqual(TEXT("no group on the item"), Older->Assets[0].Group, FString());
	TestEqual(TEXT("no license page on the item"), Older->Assets[0].LicenseUrl, FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsLicenseUrlIsHttpsOnly,
	"UnrealCanvas.Install.Assets.Manifest.LicenseUrlIsHttpsOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsLicenseUrlIsHttpsOnly::RunTest(const FString& Parameters)
{
	// The manifest still parses: a missing link must not cost the user the install.
	for (const FString& Url : UnsafeLinkUrls())
	{
		const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ManifestWithItems(
			GroupedItem(TEXT("item"), TEXT(""), 1, *Url)));
		if (!Info.IsSet() || Info->Assets.Num() != 1)
		{
			AddError(FString::Printf(TEXT("manifest with license_url %s did not parse"), *Url));
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s is dropped"), *Url), Info->Assets[0].LicenseUrl, FString());
	}

	const FString Kept = TEXT("https://example.invalid/blob/0123/LICENSE?plain=1#L1");
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ManifestWithItems(
		GroupedItem(TEXT("item"), TEXT(""), 1, *Kept)));
	TestTrue(TEXT("parsed"), Info.IsSet() && Info->Assets.Num() == 1);
	if (Info.IsSet() && Info->Assets.Num() == 1)
	{
		TestEqual(TEXT("a plain https page is kept"), Info->Assets[0].LicenseUrl, Kept);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsInfoUrlIsHttpsOnly,
	"UnrealCanvas.Install.Assets.Manifest.InfoUrlIsHttpsOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsInfoUrlIsHttpsOnly::RunTest(const FString& Parameters)
{
	const FString Item = GroupedItem(TEXT("item"), TEXT("g"), 1, GSam2LicenseUrl);
	auto WithInfoUrl = [&Item](const FString& Url)
	{
		return ParseReleaseManifest(ManifestWithAssets(FString::Printf(
			TEXT(R"({"groups": [{"id": "g", "label": "G", "info_url": "%s"}], "items": [%s]})"), *Url, *Item)));
	};

	// As for a license page, the group and its items survive a link the dialog cannot open.
	for (const FString& Url : UnsafeLinkUrls())
	{
		const TOptional<FUnrealCanvasReleaseInfo> Info = WithInfoUrl(Url);
		if (!Info.IsSet() || Info->AssetGroups.Num() != 1)
		{
			AddError(FString::Printf(TEXT("manifest with info_url %s did not parse"), *Url));
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s is dropped"), *Url), Info->AssetGroups[0].InfoUrl, FString());
	}

	const FString Kept = TEXT("https://example.invalid/blob/0123/README.md?plain=1#usage");
	const TOptional<FUnrealCanvasReleaseInfo> Info = WithInfoUrl(Kept);
	TestTrue(TEXT("parsed"), Info.IsSet() && Info->AssetGroups.Num() == 1);
	if (Info.IsSet() && Info->AssetGroups.Num() == 1)
	{
		TestEqual(TEXT("a plain https page is kept"), Info->AssetGroups[0].InfoUrl, Kept);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetsRejectMalformedGroups,
	"UnrealCanvas.Install.Assets.Manifest.RejectMalformedGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetsRejectMalformedGroups::RunTest(const FString& Parameters)
{
	// Present but malformed means the deploy wrote something this plugin does not
	// understand, as for items.
	const FString Item = GroupedItem(TEXT("item"), TEXT("g"), 1, GSam2LicenseUrl);
	auto WithGroups = [&Item](const TCHAR* Groups)
	{
		return ManifestWithAssets(FString::Printf(TEXT(R"({"groups": %s, "items": [%s]})"), Groups, *Item));
	};

	TestTrue(TEXT("a well-formed group parses"), ParsesAtAll(WithGroups(TEXT(R"([{"id": "g", "label": "G"}])"))));
	TestFalse(TEXT("groups is not a list"), ParsesAtAll(WithGroups(TEXT(R"({"id": "g", "label": "G"})"))));
	TestFalse(TEXT("a group is not an object"), ParsesAtAll(WithGroups(TEXT(R"(["g"])"))));
	TestFalse(TEXT("a group has no label"), ParsesAtAll(WithGroups(TEXT(R"([{"id": "g"}])"))));
	TestFalse(TEXT("a group has an empty id"), ParsesAtAll(WithGroups(TEXT(R"([{"id": "", "label": "G"}])"))));
	TestFalse(TEXT("two groups share an id"),
		ParsesAtAll(WithGroups(TEXT(R"([{"id": "g", "label": "G"}, {"id": "g", "label": "H"}])"))));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanMakesChoices,
	"UnrealCanvas.Install.Assets.Plan.MakesChoices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanMakesChoices::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = GroupedManifest();
	if (!Info.IsSet())
	{
		AddError(TEXT("grouped manifest did not parse"));
		return false;
	}

	const TArray<FUnrealCanvasAssetChoice> Choices = MakeAssetChoices(*Info, AllAssetIds(*Info), TEXT("windows-x64"));
	if (Choices.Num() != 4)
	{
		AddError(FString::Printf(TEXT("expected 4 choices, got %d"), Choices.Num()));
		return false;
	}

	// The encoder and decoder share a row though another group's item sits between them.
	TestEqual(TEXT("first row is the group of the first item"), Choices[0].Id, TEXT("sam2-large"));
	TestEqual(TEXT("row label is the group's"), Choices[0].Label, TEXT("SAM 2.1 large segmentation"));
	const TArray<FString> Sam2Ids = {TEXT("sam2-large-encoder"), TEXT("sam2-large-decoder")};
	TestEqual(TEXT("both halves of the model in one row"), Choices[0].ItemIds, Sam2Ids);
	TestEqual(TEXT("row size adds its items up"), Choices[0].Size, int64(816));

	const TArray<FString> DepthIds = {TEXT("da3-weights"), TEXT("da3-code")};
	TestEqual(TEXT("second row"), Choices[1].Id, TEXT("da3-base"));
	TestEqual(TEXT("an item with no descriptor for the platform is left out"), Choices[1].ItemIds, DepthIds);
	TestEqual(TEXT("a group with no summary has none"), Choices[1].Summary, FString());
	TestEqual(TEXT("a row links its group's page"), Choices[0].InfoUrl, FString(GSam2InfoUrl));
	TestEqual(TEXT("a group with no page has none"), Choices[1].InfoUrl, FString());

	TestEqual(TEXT("an item with no group is a row of its own"), Choices[2].Id, TEXT("dexined"));
	TestEqual(TEXT("labelled by the item"), Choices[2].Label, TEXT("dexined label"));
	TestEqual(TEXT("with the item's summary"), Choices[2].Summary, TEXT("dexined summary"));
	TestEqual(TEXT("and no page, which only a group names"), Choices[2].InfoUrl, FString());
	TestEqual(TEXT("an unknown group is a row of its own too"), Choices[3].Id, TEXT("stray"));

	// Only what is missing is offered, so a row can hold part of its group.
	const TArray<FString> DecoderOnly = {TEXT("sam2-large-decoder"), TEXT("no-such-item")};
	const TArray<FUnrealCanvasAssetChoice> Partial = MakeAssetChoices(*Info, DecoderOnly, TEXT("windows-x64"));
	TestEqual(TEXT("one row"), Partial.Num(), 1);
	if (Partial.Num() == 1)
	{
		TestEqual(TEXT("still the group's row"), Partial[0].Label, TEXT("SAM 2.1 large segmentation"));
		TestEqual(TEXT("holding only the missing item"), Partial[0].ItemIds.Num(), 1);
		TestEqual(TEXT("sized by it alone"), Partial[0].Size, int64(16));
	}

	TestEqual(TEXT("an unsupported platform has no rows"),
		MakeAssetChoices(*Info, AllAssetIds(*Info), FString()).Num(), 0);

	// An item of its own takes its id as the row's, and nothing stops a group from
	// having the same one; the group's items still get a row of their own.
	const FString Items = FString::Join(TArray<FString>{
		GroupedItem(TEXT("sam2-large"), TEXT(""), 5, GSam2LicenseUrl),
		GroupedItem(TEXT("sam2-large-encoder"), TEXT("sam2-large"), 800, GSam2LicenseUrl),
	}, TEXT(","));
	const TOptional<FUnrealCanvasReleaseInfo> Clashing = ParseReleaseManifest(ManifestWithAssets(
		FString::Printf(TEXT(R"({"groups": [%s], "items": [%s]})"), GSeedGroups, *Items)));
	if (!Clashing.IsSet())
	{
		AddError(TEXT("manifest with a clashing id did not parse"));
		return false;
	}
	const TArray<FUnrealCanvasAssetChoice> Apart = MakeAssetChoices(*Clashing, AllAssetIds(*Clashing), TEXT("windows-x64"));
	TestEqual(TEXT("a group and an item of the same id are two rows"), Apart.Num(), 2);
	if (Apart.Num() == 2)
	{
		TestEqual(TEXT("the item's own row holds only it"), Apart[0].ItemIds.Num(), 1);
		TestEqual(TEXT("the group's row has the group's label"), Apart[1].Label, TEXT("SAM 2.1 large segmentation"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasAssetPlanRemembersDeclinedChoices,
	"UnrealCanvas.Install.Assets.Plan.RemembersDeclinedChoices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasAssetPlanRemembersDeclinedChoices::RunTest(const FString& Parameters)
{
	FUnrealCanvasAssetChoice Sam2;
	Sam2.Id = TEXT("sam2-large");
	Sam2.ItemIds = {TEXT("encoder"), TEXT("decoder")};

	FUnrealCanvasAssetChoice Depth;
	Depth.Id = TEXT("da3-base");
	Depth.ItemIds = {TEXT("weights"), TEXT("code")};

	TestTrue(TEXT("declined when every item was"),
		WasChoiceDeclined(Sam2, {TEXT("encoder"), TEXT("decoder")}));
	TestFalse(TEXT("an item the group gained since is not declined yet"),
		WasChoiceDeclined(Sam2, {TEXT("encoder")}));
	TestFalse(TEXT("a row with no items was never declined"),
		WasChoiceDeclined(FUnrealCanvasAssetChoice(), {TEXT("encoder")}));

	TArray<FString> Declined = {TEXT("not-offered"), TEXT("encoder")};
	UpdateDeclinedAssetIds(Declined, {Sam2, Depth}, {TEXT("encoder"), TEXT("decoder")});

	TestTrue(TEXT("an item the dialog did not offer keeps its standing"), Declined.Contains(TEXT("not-offered")));
	TestFalse(TEXT("ticking a row takes its items off the list"), Declined.Contains(TEXT("encoder")));
	TestFalse(TEXT("all of them"), Declined.Contains(TEXT("decoder")));
	TestTrue(TEXT("unticking a row puts its items on it"), Declined.Contains(TEXT("weights")) && Declined.Contains(TEXT("code")));

	UpdateDeclinedAssetIds(Declined, {Depth}, {});
	TestEqual(TEXT("declining again adds nothing twice"), Declined.Num(), 3);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
