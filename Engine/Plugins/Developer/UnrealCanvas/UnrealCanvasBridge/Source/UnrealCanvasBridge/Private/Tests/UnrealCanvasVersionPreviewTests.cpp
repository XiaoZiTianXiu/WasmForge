// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Install/UnrealCanvasReleaseManifest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasVersionManager.h"

namespace UE::UnrealCanvasBridge::Tests
{
	/** Writes a build folder that discovery accepts: a server binary plus a
	 *  six-line version file whose last line is Channel. */
	void WriteBuild(const FString& BuildsRoot, const FString& Folder, const FString& CommitDate, const FString& Channel)
	{
		const FString FolderPath = FPaths::Combine(BuildsRoot, Folder);
		IFileManager::Get().MakeDirectory(*FolderPath, true);
		FFileHelper::SaveStringToFile(FString(), *GetServerExecutablePath(FolderPath));

		const FString VersionFile = FString::Printf(TEXT("%s\nsubject\n%s\n%s\nmain\n%s\n"),
			*Folder, *CommitDate, *Private::UNREALCANVAS_SERVER_MIN_VERSION.ToString(), *Channel);
		FFileHelper::SaveStringToFile(VersionFile, *FPaths::Combine(FolderPath, UE::UnrealCanvas::ExternalNames::VersionFileName));
	}

	FUnrealCanvasVersionInfo MakeVersion(const FString& Folder, const FDateTime& CommitTime, bool bIsPreview)
	{
		FUnrealCanvasVersionInfo Info;
		Info.FolderName = Folder;
		Info.Version = Folder;
		Info.CommitTime = CommitTime;
		Info.bIsPreview = bIsPreview;
		return Info;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasVersionPreviewHiddenUnlessOptedIn,
	"UnrealCanvas.Version.Preview.HiddenUnlessOptedIn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasVersionPreviewHiddenUnlessOptedIn::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests;

	const FString BuildsRoot = FPaths::Combine(FPaths::ProjectIntermediateDir(),
		TEXT("Unreal Canvas Tests"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*BuildsRoot, false, true); };

	// Release-shaped names, so the release line's unreleased rule leaves the stable build alone.
	WriteBuild(BuildsRoot, TEXT("v1.0.1"), TEXT("2026-10-01T00:00:00Z"), TEXT("stable"));
	WriteBuild(BuildsRoot, TEXT("v1.0.1-2-gabcdef0123"), TEXT("2026-10-05T00:00:00Z"), TEXT("preview"));

	FUnrealCanvasVersionManager Manager;
	Manager.DiscoverVersions({ BuildsRoot }, /*bIncludePreviewBuilds=*/false);
	TestEqual(TEXT("opted out: only the stable build is discovered"), Manager.GetVersions().Num(), 1);
	TestNull(TEXT("opted out: preview build is not findable for a pin"), Manager.FindVersion(TEXT("v1.0.1-2-gabcdef0123")));

	Manager.DiscoverVersions({ BuildsRoot }, /*bIncludePreviewBuilds=*/true);
	TestEqual(TEXT("opted in: both builds are discovered"), Manager.GetVersions().Num(), 2);
	const FUnrealCanvasVersionInfo* Preview = Manager.FindVersion(TEXT("v1.0.1-2-gabcdef0123"));
	TestTrue(TEXT("opted in: preview build is flagged"), Preview && Preview->bIsPreview);
	if (Manager.GetVersions().Num() == 2)
	{
		TestFalse(TEXT("opted in: preview sorts after the stable build despite being newer"),
			Manager.GetVersions()[0].bIsPreview);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasVersionPreviewLatestPrefersStable,
	"UnrealCanvas.Version.Preview.LatestPrefersStable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasVersionPreviewLatestPrefersStable::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests;

	FUnrealCanvasVersionManager Manager;
	Manager.SetVersions({
		MakeVersion(TEXT("preview-new"), FDateTime(2026, 10, 5), /*bIsPreview=*/true),
		MakeVersion(TEXT("stable-old"), FDateTime(2026, 10, 1), /*bIsPreview=*/false),
	});
	const FUnrealCanvasVersionInfo* Latest = Manager.GetLatestVersion();
	TestTrue(TEXT("a newer preview build does not win Latest"), Latest && Latest->FolderName == TEXT("stable-old"));

	Manager.SetVersions({ MakeVersion(TEXT("preview-only"), FDateTime(2026, 10, 5), /*bIsPreview=*/true) });
	Latest = Manager.GetLatestVersion();
	TestTrue(TEXT("a preview build is the fallback when nothing else exists"), Latest && Latest->FolderName == TEXT("preview-only"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasVersionUnreleasedHiddenOnReleaseLine,
	"UnrealCanvas.Version.Unreleased.HiddenOnReleaseLineUnlessOptedIn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasVersionUnreleasedHiddenOnReleaseLine::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests;

	const FString BuildsRoot = FPaths::Combine(FPaths::ProjectIntermediateDir(),
		TEXT("Unreal Canvas Tests"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*BuildsRoot, false, true); };

	// A release, then builds named the ways a non-release is: a shared-folder build of the
	// release branch, an untagged one and a two-part tag.
	const TArray<FString> NotReleases = {TEXT("v1.0.1-1-g2cf3173466"), TEXT("dev-build"), TEXT("v1.0")};
	WriteBuild(BuildsRoot, TEXT("v1.0.1"), TEXT("2026-10-01T00:00:00Z"), TEXT("stable"));
	WriteBuild(BuildsRoot, NotReleases[0], TEXT("2026-10-05T00:00:00Z"), TEXT("stable"));
	WriteBuild(BuildsRoot, NotReleases[1], TEXT("2026-10-03T00:00:00Z"), TEXT("stable"));
	WriteBuild(BuildsRoot, NotReleases[2], TEXT("2026-10-02T00:00:00Z"), TEXT("stable"));

	// Only the Eap line gets its builds as Perforce releases; elsewhere every build is a
	// regular one, as before.
	const bool bReleaseLine = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_RELEASE_LINE
		== UE::UnrealCanvasBridge::Private::EUnrealCanvasServerReleaseLine::Eap;

	FUnrealCanvasVersionManager Manager;
	Manager.DiscoverVersions({ BuildsRoot }, /*bIncludePreviewBuilds=*/false);
	TestEqual(TEXT("opted out: the release line lists only the release"),
		Manager.GetVersions().Num(), bReleaseLine ? 1 : 4);
	TestNotNull(TEXT("opted out: the release is listed"), Manager.FindVersion(TEXT("v1.0.1")));
	for (const FString& Folder : NotReleases)
	{
		TestTrue(*FString::Printf(TEXT("opted out: %s is listed only off the release line"), *Folder),
			(Manager.FindVersion(Folder) != nullptr) == !bReleaseLine);
	}

	Manager.DiscoverVersions({ BuildsRoot }, /*bIncludePreviewBuilds=*/true);
	TestEqual(TEXT("opted in: every build is listed"), Manager.GetVersions().Num(), 4);
	const FUnrealCanvasVersionInfo* Release = Manager.FindVersion(TEXT("v1.0.1"));
	TestTrue(TEXT("opted in: the release is never flagged"), Release && !Release->bIsUnreleased);
	for (const FString& Folder : NotReleases)
	{
		const FUnrealCanvasVersionInfo* Build = Manager.FindVersion(Folder);
		TestTrue(*FString::Printf(TEXT("opted in: %s is flagged only on the release line"), *Folder),
			Build && Build->bIsUnreleased == bReleaseLine);
	}
	const FUnrealCanvasVersionInfo* Latest = Manager.GetLatestVersion();
	TestTrue(TEXT("opted in: the newest unreleased build takes part in Latest"),
		Latest && Latest->FolderName == NotReleases[0]);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
