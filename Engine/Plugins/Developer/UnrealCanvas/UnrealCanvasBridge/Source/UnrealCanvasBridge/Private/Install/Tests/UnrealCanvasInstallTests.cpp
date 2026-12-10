// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Install/UnrealCanvasInstallDecision.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasVersionManager.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#include "UnrealCanvasBridgeModule.h"

using namespace UE::UnrealCanvasBridge;

namespace
{
	/** A manifest matching the shape p4-deploy publishes, trimmed to two platforms. */
	FString ValidManifest()
	{
		return FString(TEXT(R"JSON(
	{
	  "schema": 1,
	  "tag": "v0.9.0",
	  "version": "v0.9.0",
	  "commit_date": "2026-08-24T15:56:28-04:00",
	  "server_version": "0.9.0",
	  "released_at": "2026-08-24T20:20:02Z",
	  "release_url": "https://example.invalid/releases/tag/v0.9.0",
	  "platforms": {
	    "windows-x64": {
	      "zip": "{ServerName}-windows-x64.zip",
	      "sha256": "018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6",
	      "size": 19771670,
	      "source_asset": "{ServerName}-v0.9.0-windows-x64.zip"
	    },
	    "macos-arm64": {
	      "zip": "{ServerName}-macos-arm64.zip",
	      "sha256": "a7581e771f5b6c1794a53562b3b2c4a739c4457dfabbe9fbd4981cf0897f759a",
	      "size": 20628577,
	      "source_asset": "{ServerName}-v0.9.0-macos-arm64.zip"
	    }
	  }
	}
	)JSON")).Replace(TEXT("{ServerName}"), UE::UnrealCanvas::ExternalNames::ServerName, ESearchCase::CaseSensitive);
	}

	/** <ServerName>-<Platform>.zip, the depot filename the manifest carries. */
	FString ServerZip(const TCHAR* Platform)
	{
		return FString::Printf(TEXT("%s-%s.zip"), UE::UnrealCanvas::ExternalNames::ServerName, Platform);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestParsesValid,
	"UnrealCanvas.Install.Manifest.ParsesValid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestParsesValid::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ValidManifest());
	TestTrue(TEXT("manifest parsed"), Info.IsSet());
	if (!Info.IsSet())
	{
		return false;
	}

	TestEqual(TEXT("version"), Info->Version, TEXT("v0.9.0"));
	TestEqual(TEXT("server version"), Info->ServerVersion, TEXT("0.9.0"));
	TestEqual(TEXT("platform count"), Info->Platforms.Num(), 2);

	const FUnrealCanvasPlatformAsset* Windows = Info->FindPlatform(TEXT("windows-x64"));
	TestNotNull(TEXT("windows asset present"), Windows);
	if (Windows)
	{
		TestEqual(TEXT("zip name"), Windows->Zip, ServerZip(TEXT("windows-x64")));
		TestEqual(TEXT("size"), Windows->Size, static_cast<int64>(19771670));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestRejectsUnknownSchema,
	"UnrealCanvas.Install.Manifest.RejectsUnknownSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestRejectsUnknownSchema::RunTest(const FString& Parameters)
{
	FString Json = ValidManifest();
	Json = Json.Replace(TEXT("\"schema\": 1"), TEXT("\"schema\": 2"));
	TestFalse(TEXT("schema 2 rejected"), ParseReleaseManifest(Json).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestRejectsMalformedDigest,
	"UnrealCanvas.Install.Manifest.RejectsMalformedDigest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestRejectsMalformedDigest::RunTest(const FString& Parameters)
{
	FString Json = ValidManifest();
	Json = Json.Replace(
		TEXT("018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6"),
		TEXT("not-a-digest"));
	TestFalse(TEXT("bad digest rejected"), ParseReleaseManifest(Json).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestRejectsUnsafeVersion,
	"UnrealCanvas.Install.Manifest.RejectsUnsafeVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestRejectsUnsafeVersion::RunTest(const FString& Parameters)
{
	// Version is combined onto the install root to build the bootstrap's --dest, so a
	// traversal or absolute value would place the payload outside the root — and with
	// FPaths::Combine, an absolute second operand REPLACES the root rather than
	// escaping it. Rejected at parse time, like an asset dest.
	const TCHAR* Unsafe[] = {
		TEXT("../../etc"),
		TEXT("v1.0.0/../../.."),
		TEXT("/absolute/path"),
		TEXT("\\\\server\\share"),
		TEXT("C:/Windows"),
	};

	for (const TCHAR* Bad : Unsafe)
	{
		FString Json = ValidManifest();
		Json = Json.Replace(TEXT("\"version\": \"v0.9.0\""), *FString::Printf(TEXT("\"version\": \"%s\""), Bad));
		TestFalse(FString::Printf(TEXT("unsafe version rejected: %s"), Bad),
			ParseReleaseManifest(Json).IsSet());
	}

	// The ordinary shape must still parse, so the guard cannot be vacuously passing.
	TestTrue(TEXT("a normal version still parses"), ParseReleaseManifest(ValidManifest()).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestRejectsUnsafeZip,
	"UnrealCanvas.Install.Manifest.RejectsUnsafeZip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestRejectsUnsafeZip::RunTest(const FString& Parameters)
{
	// Zip is combined onto <PluginDir>/Binaries to choose the archive the installer
	// hashes and extracts. An absolute value does not merely escape that folder — with
	// FPaths::Combine it replaces it — so the installer would read an archive from
	// anywhere on disk. Rejected at parse time, like dest and version.
	const TCHAR* Unsafe[] = {
		TEXT("../../other.zip"),
		TEXT("/tmp/other.zip"),
		TEXT("C:/other.zip"),
		TEXT("\\\\server\\share\\other.zip"),
		TEXT(""),
	};

	for (const TCHAR* Bad : Unsafe)
	{
		FString Json = ValidManifest();
		Json = Json.Replace(
			*FString::Printf(TEXT("\"zip\": \"%s\""), *ServerZip(TEXT("windows-x64"))),
			*FString::Printf(TEXT("\"zip\": \"%s\""), Bad));
		TestFalse(FString::Printf(TEXT("unsafe zip rejected: %s"), Bad),
			ParseReleaseManifest(Json).IsSet());
	}

	// A nested relative zip is legitimate, so the guard is not just rejecting anything
	// with a separator in it.
	{
		FString Json = ValidManifest();
		Json = Json.Replace(
			*FString::Printf(TEXT("\"zip\": \"%s\""), *ServerZip(TEXT("windows-x64"))),
			*FString::Printf(TEXT("\"zip\": \"sub/%s\""), *ServerZip(TEXT("windows-x64"))));
		TestTrue(TEXT("a nested relative zip still parses"), ParseReleaseManifest(Json).IsSet());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasSubpathRejectsCommandLineMetacharacters,
	"UnrealCanvas.Install.Manifest.SubpathRejectsCommandLineMetacharacters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasSubpathRejectsCommandLineMetacharacters::RunTest(const FString& Parameters)
{
	// Path confinement is only half of this gate's job. Every string it guards is also
	// interpolated into a quoted child-process argument, and Windows hands the whole
	// command line to the child to re-split — so one quote character appends arbitrary
	// arguments. The concrete escape: argparse honours the LAST occurrence of a
	// repeated option and --dest comes after --zip, so this version overrides the zip
	// the manifest confined, and with it the sha256 the manifest pinned.
	TestFalse(TEXT("double quote breaks out of --dest and re-specifies --zip"),
		IsSafeRelativeSubpath(TEXT("v1\" --zip \"C:/temp/evil.zip")));
	TestFalse(TEXT("bare double quote"), IsSafeRelativeSubpath(TEXT("v1\"v2")));
	TestFalse(TEXT("single quote"), IsSafeRelativeSubpath(TEXT("v1'v2")));
	TestFalse(TEXT("backtick"), IsSafeRelativeSubpath(TEXT("v1`v2")));
	TestFalse(TEXT("newline"), IsSafeRelativeSubpath(TEXT("v1\nv2")));
	TestFalse(TEXT("carriage return"), IsSafeRelativeSubpath(TEXT("v1\rv2")));
	TestFalse(TEXT("tab"), IsSafeRelativeSubpath(TEXT("v1\tv2")));

	// Still rejects what it always did.
	TestFalse(TEXT("absolute"), IsSafeRelativeSubpath(TEXT("/etc/passwd")));
	TestFalse(TEXT("drive letter"), IsSafeRelativeSubpath(TEXT("C:/Windows")));
	TestFalse(TEXT("traversal"), IsSafeRelativeSubpath(TEXT("../escape")));
	TestFalse(TEXT("empty"), IsSafeRelativeSubpath(FString()));

	// And still accepts every shape the real published manifests use.
	TestTrue(TEXT("version folder"), IsSafeRelativeSubpath(TEXT("v0.10.0")));
	TestTrue(TEXT("semver build metadata"), IsSafeRelativeSubpath(TEXT("v1.2.3+build.4")));
	TestTrue(TEXT("zip filename"), IsSafeRelativeSubpath(ServerZip(TEXT("linux-x64"))));
	TestTrue(TEXT("nested keep entry"), IsSafeRelativeSubpath(TEXT("bin/ffmpeg.exe")));
	TestTrue(TEXT("plain name"), IsSafeRelativeSubpath(TEXT("ffmpeg")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestRejectsTruncatedJson,
	"UnrealCanvas.Install.Manifest.RejectsTruncatedJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestRejectsTruncatedJson::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("truncated rejected"), ParseReleaseManifest(TEXT("{\"schema\": 1,")).IsSet());
	TestFalse(TEXT("empty rejected"), ParseReleaseManifest(FString()).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasManifestMissingPlatformIsNull,
	"UnrealCanvas.Install.Manifest.MissingPlatformIsNull",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasManifestMissingPlatformIsNull::RunTest(const FString& Parameters)
{
	const TOptional<FUnrealCanvasReleaseInfo> Info = ParseReleaseManifest(ValidManifest());
	TestTrue(TEXT("manifest parsed"), Info.IsSet());
	if (Info.IsSet())
	{
		TestNull(TEXT("linux absent from this manifest"), Info->FindPlatform(TEXT("linux-x64")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunningPlatformKeyIsKnown,
	"UnrealCanvas.Install.Manifest.RunningPlatformKeyIsKnown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRunningPlatformKeyIsKnown::RunTest(const FString& Parameters)
{
	const FString Key = GetRunningPlatformKey();

	// Pinned per platform rather than accepting any of the three, so a copy-paste
	// slip in GetRunningPlatformKey that hands macOS the Linux key still fails.
	// Empty remains correct on an architecture the manifest has no build for, which
	// is why the arch is asserted alongside the OS.
#if PLATFORM_WINDOWS && PLATFORM_CPU_X86_FAMILY
	TestEqual(TEXT("x64 Windows"), Key, TEXT("windows-x64"));
#elif PLATFORM_MAC && PLATFORM_MAC_ARM64
	TestEqual(TEXT("Apple Silicon"), Key, TEXT("macos-arm64"));
#elif PLATFORM_LINUX && PLATFORM_CPU_X86_FAMILY
	TestEqual(TEXT("x64 Linux"), Key, TEXT("linux-x64"));
#else
	// No build is published for this OS/arch pair, and empty is what routes it to
	// DecideInstallAction's terminal "no build for this platform" report.
	TestTrue(TEXT("an unpublished OS/arch pair offers nothing"), Key.IsEmpty());
#endif

	// The binary the install produces has to be the one discovery then looks for,
	// or a successful install reports nothing installed -- the loop the old gate
	// existed to avoid. Asserted against UE::UnrealCanvas::ExternalNames::ServerName, not against
	// GetServerExecutableName(), so this cannot agree with itself.
#if PLATFORM_WINDOWS
	TestEqual(TEXT("Windows carries the extension"),
		GetServerExecutablePath(TEXT("/builds/v1")), FString(TEXT("/builds/v1/")) + UE::UnrealCanvas::ExternalNames::ServerName + TEXT(".exe"));
#else
	TestEqual(TEXT("POSIX has no extension"),
		GetServerExecutablePath(TEXT("/builds/v1")), FString(TEXT("/builds/v1/")) + UE::UnrealCanvas::ExternalNames::ServerName);
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallStateRoundTrips,
	"UnrealCanvas.Install.State.RoundTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallStateRoundTrips::RunTest(const FString& Parameters)
{
	FUnrealCanvasInstallState State;
	State.RecordInstalled(TEXT("v0.9.0"), TEXT("018f3d15ec56cc5ad3c25f76ea3da804bceacb20bcb9b1ace5e80be6375d53c6"));
	State.RecordConsent(TEXT("v0.9.0"), /*bModelsTier=*/false);

	const FString Json = SerializeInstallState(State);
	const TOptional<FUnrealCanvasInstallState> Reloaded = ParseInstallState(Json);

	TestTrue(TEXT("round trip parsed"), Reloaded.IsSet());
	if (!Reloaded.IsSet())
	{
		return false;
	}
	TestTrue(TEXT("install survived"), Reloaded->IsInstalled(TEXT("v0.9.0")));
	TestTrue(TEXT("server consent survived"), Reloaded->HasConsent(TEXT("v0.9.0"), false));
	TestFalse(TEXT("models consent not granted"), Reloaded->HasConsent(TEXT("v0.9.0"), true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallStateDeclinedAssetsRoundTrip,
	"UnrealCanvas.Install.State.DeclinedAssetsRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallStateDeclinedAssetsRoundTrip::RunTest(const FString& Parameters)
{
	FUnrealCanvasInstallState State;
	State.DeclinedAssetIds = {TEXT("sam2.1-large-encoder"), TEXT("sam2.1-large-decoder")};

	const TOptional<FUnrealCanvasInstallState> Reloaded = ParseInstallState(SerializeInstallState(State));
	if (!Reloaded.IsSet())
	{
		AddError(TEXT("round trip did not parse"));
		return false;
	}
	TestEqual(TEXT("declined ids survive"), Reloaded->DeclinedAssetIds, State.DeclinedAssetIds);

	// A file written before the field existed is every installed user's file today.
	const TOptional<FUnrealCanvasInstallState> Older = ParseInstallState(
		TEXT(R"({"schema":1,"installed":[],"consents":[{"version":"v1.0.0","server_tier":true,"models_tier":true}]})"));
	if (!Older.IsSet())
	{
		AddError(TEXT("a state file without declined_assets did not parse"));
		return false;
	}
	TestEqual(TEXT("nothing declined"), Older->DeclinedAssetIds.Num(), 0);
	TestTrue(TEXT("consent still read"), Older->HasConsent(TEXT("v1.0.0"), true));

	const TOptional<FUnrealCanvasInstallState> Messy = ParseInstallState(
		TEXT(R"({"schema":1,"declined_assets":["a", 7, "", "a", "b"]})"));
	if (!Messy.IsSet())
	{
		AddError(TEXT("declined_assets with stray values did not parse"));
		return false;
	}
	const TArray<FString> Expected = {TEXT("a"), TEXT("b")};
	TestEqual(TEXT("strings only, each once"), Messy->DeclinedAssetIds, Expected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallStateConsentIsPerVersion,
	"UnrealCanvas.Install.State.ConsentIsPerVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallStateConsentIsPerVersion::RunTest(const FString& Parameters)
{
	FUnrealCanvasInstallState State;
	State.RecordConsent(TEXT("v0.9.0"), false);

	TestTrue(TEXT("consented version"), State.HasConsent(TEXT("v0.9.0"), false));
	TestFalse(TEXT("a different version is not covered"), State.HasConsent(TEXT("v1.0.0"), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallStateTiersAreIndependent,
	"UnrealCanvas.Install.State.TiersAreIndependent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallStateTiersAreIndependent::RunTest(const FString& Parameters)
{
	FUnrealCanvasInstallState State;
	State.RecordConsent(TEXT("v0.9.0"), /*bModelsTier=*/true);

	TestTrue(TEXT("models tier granted"), State.HasConsent(TEXT("v0.9.0"), true));
	TestFalse(TEXT("server tier still ungranted"), State.HasConsent(TEXT("v0.9.0"), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallStateEmptyJsonIsEmptyState,
	"UnrealCanvas.Install.State.EmptyJsonIsEmptyState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallStateEmptyJsonIsEmptyState::RunTest(const FString& Parameters)
{
	// An absent or unreadable state file is the first-run case, not an error.
	TestFalse(TEXT("garbage rejected"), ParseInstallState(TEXT("not json")).IsSet());

	const TOptional<FUnrealCanvasInstallState> Empty = ParseInstallState(TEXT("{\"schema\":1}"));
	TestTrue(TEXT("minimal state parses"), Empty.IsSet());
	if (Empty.IsSet())
	{
		TestFalse(TEXT("nothing installed"), Empty->IsInstalled(TEXT("v0.9.0")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasInstallRootIsUnderUserSettings,
	"UnrealCanvas.Install.State.RootIsUnderUserSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasInstallRootIsUnderUserSettings::RunTest(const FString& Parameters)
{
	const FString Root = GetInstallRoot();
	TestFalse(TEXT("root is non-empty"), Root.IsEmpty());
	TestTrue(TEXT("root ends in <SharedFolderName>/Builds"), Root.EndsWith(FString::Printf(TEXT("%s/Builds"), UE::UnrealCanvas::ExternalNames::SharedFolderName)));
	TestTrue(TEXT("state file sits in the root"),
		GetInstallStatePath().StartsWith(Root));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBuildsPathsAlwaysSearchInstallRoot,
	"UnrealCanvas.Install.State.BuildsPathsAlwaysSearchInstallRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasBuildsPathsAlwaysSearchInstallRoot::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPaths::ProjectIntermediateDir(),
		TEXT("Unreal Canvas Tests"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	const FString InstallRoot = FPaths::Combine(Root, TEXT("Builds"));
	const FString Share = FPaths::Combine(Root, TEXT("Share"));
	const FString Missing = FPaths::Combine(Root, TEXT("Missing"));
	if (!IFileManager::Get().MakeDirectory(*InstallRoot, true) || !IFileManager::Get().MakeDirectory(*Share, true))
	{
		AddError(TEXT("could not create fixture folders"));
		return false;
	}

	// A list edited down to folders that hold no builds, as a user without the share might.
	TestTrue(TEXT("a list without the install root still searches it, last"),
		UUnrealCanvasBridgeSettings::GetValidBuildsPaths({Share, Missing}, InstallRoot) == TArray<FString>{Share, InstallRoot});
	TestTrue(TEXT("a list that names it keeps its order"),
		UUnrealCanvasBridgeSettings::GetValidBuildsPaths({InstallRoot, Share}, InstallRoot) == TArray<FString>{InstallRoot, Share});
	TestEqual(TEXT("it is not searched twice when the list spells it differently"),
		UUnrealCanvasBridgeSettings::GetValidBuildsPaths({InstallRoot.Replace(TEXT("/"), TEXT("\\"))}, InstallRoot).Num(), 1);
	TestTrue(TEXT("an install root not yet created is not searched"),
		UUnrealCanvasBridgeSettings::GetValidBuildsPaths({Share}, Missing) == TArray<FString>{Share});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionNoManifestIsNone,
	"UnrealCanvas.Install.Decision.NoManifestIsNone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionNoManifestIsNone::RunTest(const FString& Parameters)
{
	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		TOptional<FUnrealCanvasReleaseInfo>(), FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("no manifest means no Perforce channel"), Action, EUnrealCanvasInstallAction::None);
	return true;
}

// Everything below reaches DecideInstallAction's decision logic, which it can only
// do once the platform check passes: DecideInstallAction short-circuits to None on
// an empty platform key, which would let the None-expecting cases pass without
// reaching what they exist to pin. Every fixture builds its manifest around
// GetRunningPlatformKey() rather than a literal, so the platform is supplied by
// whichever machine is running the test.
//
// The "C:/Install" roots below stay as they are on purpose: IsUnderRoot compares
// normalised strings and never touches the filesystem, so the drive letter is just
// an opaque prefix and the containment logic is what is under test.

namespace
{
	/** A discovered build living under InstallRoot, as version discovery would report it. */
	FUnrealCanvasVersionInfo MakeVersion(const FString& Folder, const FString& Path, const FString& ServerVersion)
	{
		FUnrealCanvasVersionInfo Info;
		Info.FolderName = Folder;
		Info.FolderPath = Path;
		Info.Version = Folder;
		Info.UnrealCanvasServerVersion = ServerVersion;
		return Info;
	}

	/**
	 * The floor of the supported range, as a "X.Y.Z" string.
	 *
	 * Derived from UNREALCANVAS_SERVER_MIN_VERSION rather than written out, because the
	 * bound moves. A literal here makes every decision test below fail the moment it
	 * does.
	 */
	FString PinnedServerVersion()
	{
		return UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MIN_VERSION.ToString();
	}

	/**
	 * The floor version with a leading zero padded into the minor field, e.g.
	 * "0.10.0" -> "0.010.0". Parses to the same FServerVersion but compares unequal
	 * as a string, which is what SemverNotStringCompare needs.
	 */
	FString PinnedServerVersionZeroPadded()
	{
		const UE::UnrealCanvasBridge::Private::FServerVersion& Pin = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MIN_VERSION;
		return FString::Printf(TEXT("%u.0%u.%u"), Pin.Major, Pin.Minor, Pin.Patch);
	}

	/** The ceiling of the supported range, as a "X.Y.Z" string. */
	FString CeilingServerVersion()
	{
		return UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MAX_VERSION.ToString();
	}

	/**
	 * One patch above the ceiling. Derived, so it stays just-out-of-range whatever
	 * MAX is set to — unlike a literal, which stops testing the boundary the moment
	 * the ceiling is raised past it.
	 */
	FString JustAboveCeilingServerVersion()
	{
		const UE::UnrealCanvasBridge::Private::FServerVersion& Max = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MAX_VERSION;
		return FString::Printf(TEXT("%u.%u.%u"), Max.Major, Max.Minor, Max.Patch + 1);
	}

	/**
	 * A version inside the supported range but on the other release line: one minor above
	 * the floor, with the patch flipped between 0 (Main) and 1 (Eap). Derived, so the line
	 * check and not the range is what refuses it in either stream.
	 */
	FString OtherLineServerVersion()
	{
		const UE::UnrealCanvasBridge::Private::FServerVersion& Min = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MIN_VERSION;
		// Not a ternary: Min is constexpr, so clang rejects the arm never taken (-Wunreachable-code).
		return FString::Printf(TEXT("%u.%u.%u"), Min.Major, Min.Minor + 1, static_cast<uint32>(Min.Patch == 0));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionNoCompatibleBuildRequiresInstall,
	"UnrealCanvas.Install.Decision.NoCompatibleBuildRequiresInstall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionNoCompatibleBuildRequiresInstall::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v0.9.0");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("nothing usable anywhere"), Action, EUnrealCanvasInstallAction::InstallRequired);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionSharedFolderActiveIsSilent,
	"UnrealCanvas.Install.Decision.SharedFolderActiveIsSilent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionSharedFolderActiveIsSilent::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v0.9.0");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	const FString SharedFolderBuild = FString::Printf(TEXT("S:/Shared/%s/Builds/v0.4.0-748-gb8c8841"), UE::UnrealCanvas::ExternalNames::SharedFolderName);
	TArray<FUnrealCanvasVersionInfo> Discovered;
	Discovered.Add(MakeVersion(TEXT("v0.4.0-748-gb8c8841"), SharedFolderBuild, PinnedServerVersion()));

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), Discovered,
		SharedFolderBuild,
		TEXT("C:/Install"), Reason);

	TestEqual(TEXT("a shared-folder developer is never prompted"), Action, EUnrealCanvasInstallAction::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionSiblingRootIsNotInstalled,
	"UnrealCanvas.Install.Decision.SiblingRootIsNotInstalled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionSiblingRootIsNotInstalled::RunTest(const FString& Parameters)
{
	// Pins the separator check in IsUnderRoot. "C:/InstallOther" must not read as
	// living under "C:/Install" — a bare StartsWith would classify this build as
	// installed-from-Perforce and raise an update banner at a developer the silent
	// tier exists to protect. SharedFolderActiveIsSilent does NOT cover this: its
	// paths differ from the first character, so a naive prefix test passes it too.
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v1.0.0");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	TArray<FUnrealCanvasVersionInfo> Discovered;
	Discovered.Add(MakeVersion(TEXT("v0.9.0"), TEXT("C:/InstallOther/v0.9.0"), PinnedServerVersion()));

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), Discovered, TEXT("C:/InstallOther/v0.9.0"),
		TEXT("C:/Install"), Reason);

	TestEqual(TEXT("a sibling root is not the install root"), Action, EUnrealCanvasInstallAction::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionInstalledAndStaleOffersUpdate,
	"UnrealCanvas.Install.Decision.InstalledAndStaleOffersUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionInstalledAndStaleOffersUpdate::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v1.0.0");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	TArray<FUnrealCanvasVersionInfo> Discovered;
	Discovered.Add(MakeVersion(TEXT("v0.9.0"), TEXT("C:/Install/v0.9.0"), PinnedServerVersion()));

	FUnrealCanvasInstallState State;
	State.RecordInstalled(TEXT("v0.9.0"), FString());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, State, Discovered, TEXT("C:/Install/v0.9.0"),
		TEXT("C:/Install"), Reason);

	TestEqual(TEXT("newer manifest offers an update"), Action, EUnrealCanvasInstallAction::UpdateAvailable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionInstalledAndCurrentIsNone,
	"UnrealCanvas.Install.Decision.InstalledAndCurrentIsNone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionInstalledAndCurrentIsNone::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v0.9.0");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	TArray<FUnrealCanvasVersionInfo> Discovered;
	Discovered.Add(MakeVersion(TEXT("v0.9.0"), TEXT("C:/Install/v0.9.0"), PinnedServerVersion()));

	FUnrealCanvasInstallState State;
	State.RecordInstalled(TEXT("v0.9.0"), FString());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, State, Discovered, TEXT("C:/Install/v0.9.0"),
		TEXT("C:/Install"), Reason);

	TestEqual(TEXT("already current"), Action, EUnrealCanvasInstallAction::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionServerVersionMismatchRefuses,
	"UnrealCanvas.Install.Decision.ServerVersionMismatchRefuses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionServerVersionMismatchRefuses::RunTest(const FString& Parameters)
{
	// The manifest ships a server the plugin cannot launch. Offering the install
	// would burn a 57 MB extract on a build the range gate rejects. One major above
	// the ceiling, derived from MAX so it stays out of range whenever MAX is raised.
	const UE::UnrealCanvasBridge::Private::FServerVersion& Max = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_MAX_VERSION;
	const FString NextMajor = FString::Printf(TEXT("%u.5.0"), Max.Major + 1);
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v") + NextMajor;
	Manifest.ServerVersion = NextMajor;
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("out-of-step payload is not offered"), Action, EUnrealCanvasInstallAction::None);
	TestFalse(TEXT("and it explains why"), Reason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionServerNewerThanFloorIsOffered,
	"UnrealCanvas.Install.Decision.ServerNewerThanFloorIsOffered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionServerNewerThanFloorIsOffered::RunTest(const FString& Parameters)
{
	// The property the range exists for: a server NEWER than the floor is still
	// offered, so the server can be released without a paired plugin CL. Under
	// the old exact pin (MIN == MAX) anything but the floor itself came back None,
	// and every release had to land a header CL in both UE streams before any
	// editor would install it.
	//
	// Uses the ceiling rather than a literal so the fixture cannot drift out of
	// range; when MIN == MAX this degenerates to the floor and still passes, which
	// is the honest answer for a collapsed range.
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = FString(TEXT("v")) + CeilingServerVersion();
	Manifest.ServerVersion = CeilingServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("a newer in-range server is offered"), Action, EUnrealCanvasInstallAction::InstallRequired);
	TestTrue(TEXT("no rejection means no reason"), Reason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionServerAboveCeilingIsRefused,
	"UnrealCanvas.Install.Decision.ServerAboveCeilingIsRefused",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionServerAboveCeilingIsRefused::RunTest(const FString& Parameters)
{
	// The other side of the same boundary: the range is INCLUSIVE of MAX and
	// nothing above it. One patch over, derived from MAX, so raising the ceiling
	// moves this fixture with it instead of quietly leaving it inside the range.
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = FString(TEXT("v")) + JustAboveCeilingServerVersion();
	Manifest.ServerVersion = JustAboveCeilingServerVersion();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("one patch past the ceiling is not offered"), Action, EUnrealCanvasInstallAction::None);
	TestFalse(TEXT("and it explains why"), Reason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionMissingPlatformIsNone,
	"UnrealCanvas.Install.Decision.MissingPlatformIsNone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionMissingPlatformIsNone::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v0.9.0");
	Manifest.ServerVersion = PinnedServerVersion();
	// Deliberately no entry for the running platform.

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("no asset for this platform"), Action, EUnrealCanvasInstallAction::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionSemverNotStringCompare,
	"UnrealCanvas.Install.Decision.SemverNotStringCompare",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionSemverNotStringCompare::RunTest(const FString& Parameters)
{
	// A zero-padded minor (e.g. "0.010.0" against a {0,10,0} pin) parses to exactly
	// the pinned FServerVersion via ParseSemver, so IsServerVersionSupported accepts
	// it: the real gate calls this compatible, and with no Discovered build the
	// decision falls through to InstallRequired, leaving OutReason untouched. A
	// string-compare gate would see a textual mismatch against
	// SupportedServerRangeString(), call it incompatible, and return None with
	// OutReason populated. The two implementations disagree on both the action and
	// whether a reason is set.
	//
	// Both strings are derived from the pin so this keeps testing the same property
	// after a version bump instead of silently falling out of the compatible range.
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = FString(TEXT("v")) + PinnedServerVersionZeroPadded();
	Manifest.ServerVersion = PinnedServerVersionZeroPadded();
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	FText Reason;
	const EUnrealCanvasInstallAction Action = DecideInstallAction(
		Manifest, FUnrealCanvasInstallState(), TArray<FUnrealCanvasVersionInfo>(),
		FString(), TEXT("C:/Install"), Reason);

	TestEqual(TEXT("a leading-zero-but-compatible version is not rejected"), Action, EUnrealCanvasInstallAction::InstallRequired);
	TestTrue(TEXT("no rejection means no reason"), Reason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasDecisionUninstalledReleaseIsOffered,
	"UnrealCanvas.Install.Decision.UninstalledReleaseIsOffered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasDecisionUninstalledReleaseIsOffered::RunTest(const FString& Parameters)
{
	FUnrealCanvasReleaseInfo Manifest;
	Manifest.Version = TEXT("v1.0.1");
	Manifest.ServerVersion = PinnedServerVersion();
	Manifest.CommitDate = TEXT("2026-10-26T11:20:04-07:00");
	Manifest.Platforms.Add(GetRunningPlatformKey(), FUnrealCanvasPlatformAsset());

	// Only a shared-folder build is running, so DecideInstallAction offers nothing.
	TArray<FUnrealCanvasVersionInfo> Discovered;
	Discovered.Add(MakeVersion(TEXT("v1.0.1-1-g2cf3173466"),
		FString::Printf(TEXT("S:/Shared/%s/Builds/v1.0.1-1-g2cf3173466"), UE::UnrealCanvas::ExternalNames::SharedFolderName),
		PinnedServerVersion()));

	FText Reason;
	TestEqual(TEXT("the install decision offers nothing while a shared-folder build runs"),
		DecideInstallAction(
			Manifest, FUnrealCanvasInstallState(), Discovered, Discovered[0].FolderPath, TEXT("C:/Install"), Reason),
		EUnrealCanvasInstallAction::None);

	FUnrealCanvasVersionInfo Option;
	TestTrue(TEXT("a release not installed is offered"),
		TryMakeUninstalledReleaseOption(Manifest, Discovered, TEXT("C:/Install"), /*bZipPresent=*/true, Option));
	TestTrue(TEXT("flagged so picking it installs it"), Option.bNotInstalled);
	TestEqual(TEXT("named for the install folder"), Option.FolderName, Manifest.Version);
	TestEqual(TEXT("carries the server version"), Option.UnrealCanvasServerVersion, Manifest.ServerVersion);
	TestTrue(TEXT("dated by its commit, like a discovered build"), Option.CommitTime != FDateTime{});

	// commit_date is optional in the manifest; the entry is then listed without a date.
	FUnrealCanvasReleaseInfo Undated = Manifest;
	Undated.CommitDate.Reset();
	FUnrealCanvasVersionInfo UndatedOption;
	TestTrue(TEXT("a release without a commit date is still offered"),
		TryMakeUninstalledReleaseOption(Undated, TArray<FUnrealCanvasVersionInfo>(), TEXT("C:/Install"), true, UndatedOption));
	TestTrue(TEXT("and listed undated, not as year 0001"),
		UndatedOption.GetDisplayText().ToString().StartsWith(Manifest.Version));

	// A folder of the same name outside the install root is not the installed release.
	Discovered.Add(MakeVersion(TEXT("v1.0.1"),
		FString::Printf(TEXT("S:/Shared/%s/Builds/v1.0.1"), UE::UnrealCanvas::ExternalNames::SharedFolderName), PinnedServerVersion()));
	TestTrue(TEXT("a same-named shared folder does not count as installed"),
		TryMakeUninstalledReleaseOption(Manifest, Discovered, TEXT("C:/Install"), true, Option));

	Discovered.Add(MakeVersion(TEXT("v1.0.1"), TEXT("C:/Install/v1.0.1"), PinnedServerVersion()));
	TestFalse(TEXT("an installed release is already listed, so it is not offered again"),
		TryMakeUninstalledReleaseOption(Manifest, Discovered, TEXT("C:/Install"), true, Option));

	TestFalse(TEXT("nothing to install without the zip"),
		TryMakeUninstalledReleaseOption(Manifest, TArray<FUnrealCanvasVersionInfo>(), TEXT("C:/Install"), false, Option));
	TestFalse(TEXT("nothing to install without a manifest"),
		TryMakeUninstalledReleaseOption(
			TOptional<FUnrealCanvasReleaseInfo>(), TArray<FUnrealCanvasVersionInfo>(), TEXT("C:/Install"), true, Option));

	FUnrealCanvasReleaseInfo OutOfRange = Manifest;
	OutOfRange.ServerVersion = JustAboveCeilingServerVersion();
	TestFalse(TEXT("a release the launcher would refuse is not offered"),
		TryMakeUninstalledReleaseOption(OutOfRange, TArray<FUnrealCanvasVersionInfo>(), TEXT("C:/Install"), true, Option));

	// An eap release must never reach a mainline editor, nor a mainline build a partner one.
	FUnrealCanvasReleaseInfo OtherLine = Manifest;
	OtherLine.ServerVersion = OtherLineServerVersion();
	TestFalse(TEXT("a release on the other release line is not offered"),
		TryMakeUninstalledReleaseOption(OtherLine, TArray<FUnrealCanvasVersionInfo>(), TEXT("C:/Install"), true, Option));
	return true;
}

#endif // WITH_AUTOMATION_TESTS
