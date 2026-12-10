// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasVersionManager.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"  // for LogUnrealCanvasBridge and the release line
#include "Install/UnrealCanvasInstallDecision.h"  // for IsUnderRoot
#include "Install/UnrealCanvasInstallState.h"  // for GetInstallRoot
#include "Install/UnrealCanvasReleaseManifest.h"  // for GetServerExecutablePath
#include "HAL/FileManager.h"
#include "Misc/Char.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasVersionManager"

namespace UE::UnrealCanvasVersion::Private
{
	/** Per-group cap for the release, main and preview channels, which grow without
	 *  bound between prunes; PR and branch groups are already small by retention. */
	constexpr int32 MaxRemoteBuildsPerGroup = 10;

	// Effective sort key: committer date when available, otherwise mtime.
	// Keeps sort deterministic when a mixed set of new (commit-dated) and old
	// (mtime-only) packages coexist in the same builds folder — older builds
	// just keep their previous behavior until they're re-packaged or backfilled.
	static FDateTime EffectiveSortTime(const FUnrealCanvasVersionInfo& V)
	{
		return V.CommitTime == FDateTime{} ? V.ModifiedTime : V.CommitTime;
	}

	// The release workflow names a release exactly vX.Y.Z. Every other build carries
	// a git describe suffix (-N-g<sha>, -dirty) or is not tagged at all.
	static bool IsReleaseVersion(const FString& Version)
	{
		if (!Version.StartsWith(TEXT("v"), ESearchCase::CaseSensitive))
		{
			return false;
		}

		TArray<FString> Parts;
		Version.RightChop(1).ParseIntoArray(Parts, TEXT("."), /*InCullEmpty=*/false);
		if (Parts.Num() != 3)
		{
			return false;
		}
		for (const FString& Part : Parts)
		{
			if (Part.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Char : Part)
			{
				if (!FChar::IsDigit(Char))
				{
					return false;
				}
			}
		}
		return true;
	}
}

FUnrealCanvasVersionInfo FUnrealCanvasVersionInfo::MakeGroupHeader(const FText& Label)
{
	FUnrealCanvasVersionInfo Header;
	Header.bIsGroupHeader = true;
	Header.CommitMessage = Label.ToString();
	return Header;
}

FUnrealCanvasVersionInfo FUnrealCanvasVersionInfo::MakeRemote(const UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild& Build)
{
	FUnrealCanvasVersionInfo Info;
	Info.bIsRemote = true;
	Info.FolderName = Build.Version;
	Info.Version = Build.Version;
	Info.CommitMessage = Build.CommitSubject;
	Info.CommitTime = Build.CommitTime;
	Info.UnrealCanvasServerVersion = Build.ServerVersion;
	Info.Branch = Build.Branch;
	Info.bIsPreview = Build.bIsPreviewBuild;
	Info.bIsReleaseBranch = Build.Branch.StartsWith(TEXT("release/"));
	Info.Remote = Build;
	return Info;
}

FText FUnrealCanvasVersionInfo::GetDisplayText() const
{
	if (bIsGroupHeader)
	{
		return FText::FromString(CommitMessage);
	}
	// Date column leads so the user can scan the (date-sorted) dropdown vertically.
	// Source of the date: CommitTime when available (parsed from the version file
	// line 3), else ModifiedTime — mirrors the EffectiveSortTime fallback used by
	// SortVersions, so the date shown always matches the sort key.
	const FDateTime SortKeyUtc = CommitTime == FDateTime{} ? ModifiedTime : CommitTime;

	// CommitTime is normalized to UTC by FDateTime::ParseIso8601, and IFileManager
	// returns UTC mtimes. Convert to local for display so a late-evening commit
	// doesn't show tomorrow's date for the user.
	const FTimespan LocalOffset = FDateTime::Now() - FDateTime::UtcNow();
	const FDateTime SortKeyLocal = SortKeyUtc + LocalOffset;

	// Release-branch and QA-Approved are the two actionable tags. Release-branch
	// wins display priority because it's both rarer and the direct answer to
	// "which build is the demo build" - QA-approved gets the suffix when the
	// build is QA-approved but not from a release branch. The prior tag-based
	// (Release)/(Dev) classification was dropped because `git describe`'s
	// "v0.4.0-N-gHASH" was being labeled Release even though it's a dev build
	// N commits past the tag; release-branch detection is unambiguous.
	// No date at all only for a Perforce release whose manifest carries none; showing
	// the zero date would read as year 0001.
	const FString DateStr = SortKeyUtc == FDateTime{} ? FString() : SortKeyLocal.ToString(TEXT("%Y/%m/%d  "));
	if (bIsRemote)
	{
		if (Remote.IsSet() && Remote->Channel == UE::UnrealCanvasBridge::EUnrealCanvasRemoteChannel::Pr)
		{
			return FText::Format(LOCTEXT("RemotePrDisplay", "PR #{0}: {1}  (Download)"),
				FText::AsNumber(Remote->PrNumber, &FNumberFormattingOptions::DefaultNoGrouping()),
				FText::FromString(CommitMessage.Left(60)));
		}
		return FText::Format(LOCTEXT("RemoteDisplay", "{0}{1}  (Download)"), FText::FromString(DateStr), FText::FromString(Version));
	}
	if (bIsPreview)
	{
		return FText::FromString(FString::Printf(TEXT("%s%s  (Preview)"), *DateStr, *Version));
	}
	if (bNotInstalled)
	{
		return FText::FromString(FString::Printf(TEXT("%s%s  (Not installed)"), *DateStr, *Version));
	}
	if (bIsUnreleased)
	{
		return FText::FromString(FString::Printf(TEXT("%s%s  (Unreleased)"), *DateStr, *Version));
	}
	if (bIsReleaseBranch)
	{
		return FText::FromString(FString::Printf(TEXT("%s%s  (Release)"), *DateStr, *Version));
	}
	if (bIsQAApproved)
	{
		return FText::FromString(FString::Printf(TEXT("%s%s  (QA Approved)"), *DateStr, *Version));
	}
	return FText::FromString(FString::Printf(TEXT("%s%s"), *DateStr, *Version));
}

FText FUnrealCanvasVersionInfo::GetTooltip() const
{
	if (bIsGroupHeader)
	{
		return FText::GetEmpty();
	}
	if (bIsRemote)
	{
		FString RemoteTooltip = FString::Printf(TEXT("%s\nNot installed: picking it downloads it from the build server."), *Version);
		if (!Branch.IsEmpty())
		{
			RemoteTooltip += FString::Printf(TEXT("\nBranch: %s"), *Branch);
		}
		if (!CommitMessage.IsEmpty())
		{
			RemoteTooltip += TEXT("\n") + CommitMessage;
		}
		return FText::FromString(RemoteTooltip);
	}

	// Branch on top so users can see which release line the build came from
	// (e.g., "release/uefest-tab-demo") even when there's no commit message.
	FString Tooltip;
	if (bIsPreview)
	{
		Tooltip = TEXT("Preview build - experimental functionality, may be unstable");
	}
	else if (bNotInstalled)
	{
		Tooltip = TEXT("The release included with the plugin. Pick it to install it and run it.");
	}
	else if (bIsUnreleased)
	{
		Tooltip = TEXT("Not released yet - listed because Show Preview and Unreleased Builds is on");
	}
	else if (bIsReleaseBranch && !Branch.IsEmpty())
	{
		Tooltip = FString::Printf(TEXT("Release branch: %s"), *Branch);
	}

	if (!CommitMessage.IsEmpty())
	{
		if (!Tooltip.IsEmpty())
		{
			Tooltip += TEXT("\n");
		}
		Tooltip += CommitMessage;
	}

	if (!Tooltip.IsEmpty())
	{
		return FText::FromString(Tooltip);
	}
	if (bIsQAApproved)
	{
		return FText::FromString(TEXT("QA approved build - tested and verified"));
	}
	return FText::FromString(TEXT("Development build"));
}

void FUnrealCanvasVersionManager::DiscoverVersions(const TArray<FString>& BuildsPaths, bool bIncludePreviewBuilds)
{
	DiscoverAndOutputVersions(BuildsPaths, bIncludePreviewBuilds, Versions);
}

void FUnrealCanvasVersionManager::DiscoverAndOutputVersions(const TArray<FString>& BuildsPaths, bool bIncludePreviewBuilds, TArray<FUnrealCanvasVersionInfo>& OutVersions) const
{
	OutVersions.Empty();
	// SeenFolders dedups folder names across multiple builds paths in O(1) per
	// check instead of the O(n) linear scan it replaced — relevant once a host
	// accumulates more than a few hundred deployed builds.
	TSet<FString> SeenFolders;
	for (const FString& BuildsPath : BuildsPaths)
	{
		DiscoverVersionsFrom(BuildsPath, bIncludePreviewBuilds, OutVersions, SeenFolders);
	}
	SortVersions(OutVersions);
}

void FUnrealCanvasVersionManager::DiscoverVersionsFrom(
	const FString& BuildsPath,
	bool bIncludePreviewBuilds,
	TArray<FUnrealCanvasVersionInfo>& OutVersions,
	TSet<FString>& InOutSeenFolders) const
{
	if (!FPaths::DirectoryExists(BuildsPath))
	{
		return;
	}

	IFileManager& FileManager = IFileManager::Get();
	TArray<FString> Folders;
	FileManager.FindFiles(Folders, *(BuildsPath / TEXT("*")), false, true);

	for (const FString& FolderName : Folders)
	{
		// Earlier paths win on duplicates, but only for folders that actually
		// produced a valid version — otherwise an invalid folder X in an earlier
		// path would shadow a valid X elsewhere. We Contains-check up front and
		// Add into the set only after the folder passes validation below.
		if (InOutSeenFolders.Contains(FolderName))
		{
			continue;
		}

		FUnrealCanvasVersionInfo Info;
		if (ReadVersionFolder(BuildsPath, FolderName, bIncludePreviewBuilds, Info))
		{
			InOutSeenFolders.Add(FolderName);
			OutVersions.Add(MoveTemp(Info));
		}
	}
}

bool FUnrealCanvasVersionManager::DiscoverPinnedVersion(
	const TArray<FString>& BuildsPaths,
	const FString& FolderName,
	bool bIncludePreviewBuilds)
{
	if (FolderName.IsEmpty())
	{
		return false;
	}
	for (const FString& BuildsPath : BuildsPaths)
	{
		FUnrealCanvasVersionInfo Info;
		if (ReadVersionFolder(BuildsPath, FolderName, bIncludePreviewBuilds, Info))
		{
			Versions.Reset();
			Versions.Add(MoveTemp(Info));
			return true;
		}
	}
	return false;
}

FString FUnrealCanvasVersionManager::ReadServerVersion(const FString& FolderPath) const
{
	FString Version, CommitMessage, ServerVersion, Branch, Channel;
	FDateTime CommitTime;
	ParseVersionFile(FolderPath / UE::UnrealCanvas::ExternalNames::VersionFileName, Version, CommitMessage, CommitTime, ServerVersion, Branch, Channel);
	return ServerVersion;
}

bool FUnrealCanvasVersionManager::ReadVersionFolder(
	const FString& BuildsPath,
	const FString& FolderName,
	bool bIncludePreviewBuilds,
	FUnrealCanvasVersionInfo& OutInfo) const
{
	IFileManager& FileManager = IFileManager::Get();
	FString FolderPath = BuildsPath / FolderName;

	FString ServerExePath = UE::UnrealCanvasBridge::GetServerExecutablePath(FolderPath);
	if (!FPaths::FileExists(ServerExePath))
	{
		return false;  // Not a valid version folder
	}

	OutInfo.FolderName = FolderName;
	OutInfo.FolderPath = FolderPath;

	// Parse the version file (line 1: version, line 2: commit message,
	// line 3: ISO commit date, line 4: server semver, line 5: branch,
	// line 6: deploy channel).
	FString VersionFilePath = FolderPath / UE::UnrealCanvas::ExternalNames::VersionFileName;
	FString Channel;
	if (FPaths::FileExists(VersionFilePath))
	{
		ParseVersionFile(VersionFilePath, OutInfo.Version, OutInfo.CommitMessage, OutInfo.CommitTime, OutInfo.UnrealCanvasServerVersion, OutInfo.Branch, Channel);
	}
	else
	{
		// Fallback to folder name if no version file
		OutInfo.Version = FolderName;
	}

	// Preview is opt-in. Dropped here rather than filtered at display time so
	// the dropdowns, Latest, and pin resolution all agree that an un-opted
	// user has no such build. A pinned preview build therefore falls back to
	// Latest once the user opts back out.
	OutInfo.bIsPreview = Channel.Equals(TEXT("preview"), ESearchCase::IgnoreCase);
	if (OutInfo.bIsPreview && !bIncludePreviewBuilds)
	{
		UE_LOGF(LogUnrealCanvasBridge, Verbose,
			"[UnrealCanvasBridge] Skipping %ls - preview build and Show Preview and Unreleased Builds is off.",
			*FolderName);
		return false;
	}

	// A stream whose builds arrive as Perforce releases runs only releases unless the
	// user opts in the same way, so by default an internal user runs what partners
	// get rather than the newest shared-folder build of the release branch. Anything in
	// the install root came from a Perforce release, whatever it is named. A constexpr
	// branch, since a constant-false && fails static analysis on the other line.
	if constexpr (UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_RELEASE_LINE
		== UE::UnrealCanvasBridge::Private::EUnrealCanvasServerReleaseLine::Eap)
	{
		OutInfo.bIsUnreleased = !UE::UnrealCanvasVersion::Private::IsReleaseVersion(OutInfo.Version)
			&& !UE::UnrealCanvasBridge::IsUnderRoot(FolderPath, UE::UnrealCanvasBridge::GetInstallRoot());
	}
	if (OutInfo.bIsUnreleased && !bIncludePreviewBuilds)
	{
		UE_LOGF(LogUnrealCanvasBridge, Verbose,
			"[UnrealCanvasBridge] Skipping %ls - not a release and Show Preview and Unreleased Builds is off.",
			*FolderName);
		return false;
	}

	// Supported-range gate: drop builds whose server semver falls
	// outside the plugin's inclusive [MIN, MAX] range, plus empty line-4
	// (older packages — can't prove compatibility).
	const UE::UnrealCanvasBridge::Private::FServerVersion Discovered =
		UE::UnrealCanvasBridge::Private::ParseSemver(OutInfo.UnrealCanvasServerVersion);
	if (OutInfo.UnrealCanvasServerVersion.IsEmpty()
		|| !UE::UnrealCanvasBridge::Private::IsServerVersionSupported(Discovered))
	{
		UE_LOGF(LogUnrealCanvasBridge, Verbose,
			"[UnrealCanvasBridge] Skipping %ls — %ls=%ls, plugin supports %ls (inclusive).",
			*FolderName,
			UE::UnrealCanvas::ExternalNames::ServerName,
			OutInfo.UnrealCanvasServerVersion.IsEmpty() ? TEXT("<unset>") : *OutInfo.UnrealCanvasServerVersion,
			*UE::UnrealCanvasBridge::Private::SupportedServerRangeString());
		return false;
	}

	// Check for QA approval
	FString QAApprovedPath = FolderPath / TEXT("qa_approved.txt");
	OutInfo.bIsQAApproved = FPaths::FileExists(QAApprovedPath);

	// Branch-derived release classification — see IsReleaseBranch().
	OutInfo.bIsReleaseBranch = IsReleaseBranch(OutInfo.Branch);

	// Get modification time for sorting dev builds
	OutInfo.ModifiedTime = FileManager.GetTimeStamp(*ServerExePath);

	// Dirty builds (uncommitted local changes when packaged) carry the *prior*
	// commit's date, so the commit-date sort would lie about their age. Zero
	// CommitTime out so the sort falls back to mtime for those.
	if (OutInfo.Version.EndsWith(TEXT("-dirty")))
	{
		OutInfo.CommitTime = FDateTime{};
	}

	return true;
}

const FUnrealCanvasVersionInfo* FUnrealCanvasVersionManager::GetLatestVersion() const
{
	using namespace UE::UnrealCanvasVersion::Private;
	if (Versions.Num() == 0)
	{
		return nullptr;
	}

	// Two-pass: prefer the newest release-branch build when any exist, so the
	// demo build wins Latest even if a fresher dev build was uploaded after.
	// Falls back to overall newest when no release-branch builds are present
	// (keeps existing behavior for users not using release branches).
	// Preview builds compete only for the last-resort pick, so an opted-in
	// user stays on a regular build until they pin a preview one.
	const FUnrealCanvasVersionInfo* BestRelease = nullptr;
	const FUnrealCanvasVersionInfo* BestAny = nullptr;
	const FUnrealCanvasVersionInfo* BestPreview = nullptr;
	for (int32 i = 0; i < Versions.Num(); ++i)
	{
		const FUnrealCanvasVersionInfo& V = Versions[i];
		if (V.bIsPreview)
		{
			if (!BestPreview || EffectiveSortTime(V) > EffectiveSortTime(*BestPreview))
			{
				BestPreview = &V;
			}
			continue;
		}
		if (V.bIsReleaseBranch)
		{
			if (!BestRelease || EffectiveSortTime(V) > EffectiveSortTime(*BestRelease))
			{
				BestRelease = &V;
			}
		}
		if (!BestAny || EffectiveSortTime(V) > EffectiveSortTime(*BestAny))
		{
			BestAny = &V;
		}
	}
	if (BestRelease)
	{
		return BestRelease;
	}
	return BestAny ? BestAny : BestPreview;
}

const FUnrealCanvasVersionInfo* FUnrealCanvasVersionManager::ResolveActiveVersion(
	EUnrealCanvasVersionSelectionMode Mode,
	const FString& PinnedFolder) const
{
	switch (Mode)
	{
	case EUnrealCanvasVersionSelectionMode::Pinned:
		return PinnedFolder.IsEmpty() ? nullptr : FindVersion(PinnedFolder);
	case EUnrealCanvasVersionSelectionMode::Latest:
	default:
		return GetLatestVersion();
	}
}

const FUnrealCanvasVersionInfo* FUnrealCanvasVersionManager::FindVersion(const FString& FolderName) const
{
	for (const FUnrealCanvasVersionInfo& Version : Versions)
	{
		if (Version.FolderName == FolderName)
		{
			return &Version;
		}
	}
	return nullptr;
}

bool FUnrealCanvasVersionManager::ParseVersionFile(
	const FString& VersionFilePath,
	FString& OutVersion,
	FString& OutCommitMessage,
	FDateTime& OutCommitTime,
	FString& OutUnrealCanvasServerVersion,
	FString& OutBranch,
	FString& OutChannel) const
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *VersionFilePath))
	{
		return false;
	}

	if (Lines.Num() >= 1)
	{
		OutVersion = Lines[0].TrimStartAndEnd();
	}

	if (Lines.Num() >= 2)
	{
		OutCommitMessage = Lines[1].TrimStartAndEnd();
	}

	if (Lines.Num() >= 3)
	{
		const FString DateLine = Lines[2].TrimStartAndEnd();
		if (!DateLine.IsEmpty())
		{
			FDateTime Parsed;
			// ParseIso8601 handles offsets like "+00:00" and normalizes to UTC,
			// which is what we want for cross-machine sort stability.
			if (FDateTime::ParseIso8601(*DateLine, Parsed))
			{
				OutCommitTime = Parsed;
			}
			else
			{
				// Verbose so it doesn't spam on healthy runs but is available when
				// someone is debugging "why isn't this build sorting where I expect."
				UE_LOGF(LogUnrealCanvasBridge, Verbose,
					"[UnrealCanvasBridge] %ls: line 3 not parseable as ISO 8601 (%ls); falling back to file mtime for sort.",
					*VersionFilePath, *DateLine);
			}
		}
	}

	if (Lines.Num() >= 4)
	{
		// Bare "X.Y.Z" — DiscoverVersionsFrom exact-matches via ParseSemver.
		OutUnrealCanvasServerVersion = Lines[3].TrimStartAndEnd();
	}

	if (Lines.Num() >= 5)
	{
		// Git branch the build was produced from (e.g., "main",
		// "release/uefest-tab-demo"). Drives release-branch prioritization.
		OutBranch = Lines[4].TrimStartAndEnd();
	}

	if (Lines.Num() >= 6)
	{
		// "preview" or "stable"; absent on older packages, which are stable.
		OutChannel = Lines[5].TrimStartAndEnd();
	}

	return !OutVersion.IsEmpty();
}

bool FUnrealCanvasVersionManager::IsReleaseBranch(const FString& BranchName) const
{
	// Web frontend repo convention: release branches use the "release/" prefix
	// (e.g., "release/uefest-tab-demo"). Anything else - main, feature/*,
	// detached HEAD, or empty (older packages without line 5) is treated
	// as non-release, so we never promote a build whose origin we can't prove.
	return BranchName.StartsWith(TEXT("release/"));
}

void FUnrealCanvasVersionManager::SortVersions(TArray<FUnrealCanvasVersionInfo>& InOutVersions) const
{
	using namespace UE::UnrealCanvasVersion::Private;
	// Release-branch builds go to the top of the dropdown so a user looking
	// for the demo build doesn't have to scroll past unrelated dev builds.
	// Within each group (release / non-release) sort newest-first by commit
	// date - line 3 of the version file - falling back to file mtime when
	// absent. Mtime is unreliable on a network share (sync and manual recopies
	// rewrite it), so an old re-uploaded commit would otherwise outrank head.
	// Preview builds sink below both so an opted-in user still sees the regular
	// builds first.
	InOutVersions.Sort([](const FUnrealCanvasVersionInfo& A, const FUnrealCanvasVersionInfo& B)
	{
		if (A.bIsPreview != B.bIsPreview)
		{
			return B.bIsPreview;
		}
		if (A.bIsReleaseBranch != B.bIsReleaseBranch)
		{
			return A.bIsReleaseBranch;
		}
		return EffectiveSortTime(A) > EffectiveSortTime(B);
	});
}

const FUnrealCanvasVersionInfo* FUnrealCanvasVersionManager::FindRemoteVersion(const FString& FolderName) const
{
	return RemoteVersions.FindByPredicate([&FolderName](const FUnrealCanvasVersionInfo& Info)
	{
		return !Info.bIsGroupHeader && Info.FolderName == FolderName;
	});
}

TArray<FUnrealCanvasVersionInfo> FUnrealCanvasVersionManager::BuildRemoteVersions(
	const TArray<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild>& FilteredBuilds,
	const TArray<FUnrealCanvasVersionInfo>& InstalledVersions)
{
	using namespace UE::UnrealCanvasBridge;
	using namespace UE::UnrealCanvasVersion::Private;

	TSet<FString> Installed;
	for (const FUnrealCanvasVersionInfo& Info : InstalledVersions)
	{
		Installed.Add(Info.FolderName);
	}

	TArray<FUnrealCanvasVersionInfo> Result;
	auto AddGroup = [&Result](const FText& Label, const TArray<const FUnrealCanvasRemoteBuild*>& Group)
	{
		if (Group.Num() == 0)
		{
			return;
		}
		Result.Add(FUnrealCanvasVersionInfo::MakeGroupHeader(Label));
		for (const FUnrealCanvasRemoteBuild* Build : Group)
		{
			Result.Add(FUnrealCanvasVersionInfo::MakeRemote(*Build));
		}
	};
	auto Collect = [&FilteredBuilds, &Installed](EUnrealCanvasRemoteChannel Channel, int32 Cap)
	{
		TArray<const FUnrealCanvasRemoteBuild*> Group;
		for (const FUnrealCanvasRemoteBuild& Build : FilteredBuilds)
		{
			if (Build.Channel == Channel && !Installed.Contains(Build.Version) && Group.Num() < Cap)
			{
				Group.Add(&Build);
			}
		}
		return Group;
	};

	AddGroup(LOCTEXT("GroupReleases", "Releases"), Collect(EUnrealCanvasRemoteChannel::Release, MaxRemoteBuildsPerGroup));
	AddGroup(LOCTEXT("GroupMain", "Main"), Collect(EUnrealCanvasRemoteChannel::Dev, MaxRemoteBuildsPerGroup));
	AddGroup(LOCTEXT("GroupPreviews", "Previews"), Collect(EUnrealCanvasRemoteChannel::Preview, MaxRemoteBuildsPerGroup));

	// The index lists each channel newest first, so the first build seen per PR is its newest.
	TArray<const FUnrealCanvasRemoteBuild*> PullRequests;
	TSet<int32> SeenPrs;
	for (const FUnrealCanvasRemoteBuild* Build : Collect(EUnrealCanvasRemoteChannel::Pr, MAX_int32))
	{
		bool bAlreadySeen = false;
		SeenPrs.Add(Build->PrNumber, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			PullRequests.Add(Build);
		}
	}
	AddGroup(LOCTEXT("GroupPullRequests", "Pull requests"), PullRequests);

	// One group per branch, the branch with the newest build first.
	TArray<FString> BranchOrder;
	TMap<FString, TArray<const FUnrealCanvasRemoteBuild*>> BranchGroups;
	for (const FUnrealCanvasRemoteBuild* Build : Collect(EUnrealCanvasRemoteChannel::Branch, MAX_int32))
	{
		if (!BranchGroups.Contains(Build->BranchSlug))
		{
			BranchOrder.Add(Build->BranchSlug);
		}
		BranchGroups.FindOrAdd(Build->BranchSlug).Add(Build);
	}
	BranchOrder.Sort([&BranchGroups](const FString& A, const FString& B)
	{
		return BranchGroups[A][0]->CommitTime > BranchGroups[B][0]->CommitTime;
	});
	for (const FString& Slug : BranchOrder)
	{
		const TArray<const FUnrealCanvasRemoteBuild*>& Group = BranchGroups[Slug];
		const FString& BranchName = Group[0]->Branch.IsEmpty() ? Slug : Group[0]->Branch;
		AddGroup(FText::Format(LOCTEXT("GroupBranch", "Branch: {0}"), FText::FromString(BranchName)), Group);
	}

	return Result;
}

#undef LOCTEXT_NAMESPACE
