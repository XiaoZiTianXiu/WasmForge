// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasBridgeSettings.h"  // for EUnrealCanvasVersionSelectionMode
#include "Install/UnrealCanvasRemoteCatalog.h"

/**
 * Represents a discovered Unreal Canvas server version in a builds folder.
 */
struct FUnrealCanvasVersionInfo
{
	/** Folder name (e.g., "48ebd36" or "v0.4.0-a1b2c3d") */
	FString FolderName;

	/** Full path to version folder */
	FString FolderPath;

	/** Version string from the version file (line 1) */
	FString Version;

	/** Commit message from the version file (line 2) */
	FString CommitMessage;

	/** Whether qa_approved.txt exists in the folder */
	bool bIsQAApproved = false;

	/** Whether this build came from a release branch (version file line 5
	 *  matches "release"). Sorted ahead of non-release builds and tagged
	 *  "(Release)" in the dropdown so users can find the demo build. */
	bool bIsReleaseBranch = false;

	/** File modification time of the server binary. Fallback sort key when
	 *  CommitTime is unset (older packages predate the commit-date line in
	 *  the version file) or for dirty builds. */
	FDateTime ModifiedTime;

	/** Committer date parsed from the version file line 3 (ISO 8601). Zero
	 *  (FDateTime{}) when the line is absent. Preferred over ModifiedTime for
	 *  sorting because mtime is unreliable on a network share. */
	FDateTime CommitTime;

	/** Server semver from the version file line 4 (empty on older
	 *  packages; DiscoverVersionsFrom drops empty/mismatched entries). */
	FString UnrealCanvasServerVersion;

	/** Git branch the build was produced from (version file line 5).
	 *  Empty on older packages predating the branch line. Drives the
	 *  bIsReleaseBranch classification. */
	FString Branch;

	/** Whether this build was deployed on the preview channel (version file
	 *  line 6 is "preview"). Preview builds carry experimental functionality and
	 *  are only discovered when the user opts in via Show Preview and Unreleased Builds. */
	bool bIsPreview = false;

	/** Not a release (line 1 is not exactly vX.Y.Z, as every shared-folder build of the
	 *  release branch is named vX.Y.Z-N-g<sha>) on a stream whose builds arrive as
	 *  Perforce releases, the Eap release line. Only discovered when the user opts in
	 *  via Show Preview and Unreleased Builds, so by default that stream runs what partners get. */
	bool bIsUnreleased = false;

	/** The Perforce release, listed in the panel's version dropdown before it is
	 *  installed. It has no folder yet; picking it installs it. Never discovered. */
	bool bNotInstalled = false;

	/** Listed by the build server and not installed: picking it downloads it first.
	 *  FolderPath is empty, and Remote holds the index entry. */
	bool bIsRemote = false;

	/** A non-selectable row naming the group of server builds below it. Only
	 *  GetDisplayText is meaningful; pickers ignore it. */
	bool bIsGroupHeader = false;

	/** Set when bIsRemote. */
	TOptional<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild> Remote;

	/** Header row for the dropdown. */
	static FUnrealCanvasVersionInfo MakeGroupHeader(const FText& Label);

	/** A not-yet-installed server build, labelled "(Download)". */
	static FUnrealCanvasVersionInfo MakeRemote(const UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild& Build);

	/** Display text for dropdown */
	FText GetDisplayText() const;

	/** Tooltip text (commit message for dev builds) */
	FText GetTooltip() const;
};

/**
 * Manages discovery, classification, and selection of Unreal Canvas server versions.
 */
class FUnrealCanvasVersionManager
{
public:
	/** Scan every supplied builds folder and aggregate available versions.
	 *  Folder names that appear in more than one path are deduplicated, with the
	 *  earlier path in the list winning. Preview builds, and on the Eap release
	 *  line builds that are not releases, are dropped unless bIncludePreviewBuilds
	 *  is set, so nothing downstream (dropdowns, Latest, pin resolution) can
	 *  surface one the user did not opt into. */
	void DiscoverVersions(const TArray<FString>& BuildsPaths, bool bIncludePreviewBuilds);

	/** Scan every supplied builds folder into a caller-owned array without
	 *  mutating this manager's state. Can be used in a background thread as walking the paths can be quite slow.
	 *  Publish the result with SetVersions() once back on the game thread. */
	void DiscoverAndOutputVersions(const TArray<FString>& BuildsPaths, bool bIncludePreviewBuilds, TArray<FUnrealCanvasVersionInfo>& OutVersions) const;

	/** Set the discovered version list */
	void SetVersions(TArray<FUnrealCanvasVersionInfo>&& InVersions) { Versions = MoveTemp(InVersions); }

	/** Build-server entries for the dropdown, with group headers, already filtered for
	 *  this platform, plugin and preview opt-in and with installed versions removed.
	 *  Empty in Local paths mode. Never consulted by resolution: only installed
	 *  builds launch. */
	void SetRemoteVersions(TArray<FUnrealCanvasVersionInfo>&& InRemoteVersions) { RemoteVersions = MoveTemp(InRemoteVersions); }
	const TArray<FUnrealCanvasVersionInfo>& GetRemoteVersions() const { return RemoteVersions; }

	/** The remote entry for a version, or nullptr. Headers never match. */
	const FUnrealCanvasVersionInfo* FindRemoteVersion(const FString& FolderName) const;

	/**
	 * Group, cap and label server builds for the dropdown: "Releases" and "Main" (newest
	 * 10 each), then, when the filter let them through, "Previews" (newest 10), "Pull
	 * requests" (newest build per PR) and one "Branch: <name>" group per branch. A build
	 * whose version is in InstalledVersions is left out, since it already lists as an
	 * installed build.
	 */
	static TArray<FUnrealCanvasVersionInfo> BuildRemoteVersions(
		const TArray<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild>& FilteredBuilds,
		const TArray<FUnrealCanvasVersionInfo>& InstalledVersions);

	/** Get all discovered versions, sorted newest-first by EffectiveSortTime (commit date from the version file line 3 if present, else mtime).
	 *  Builds from release branch will be prioritized before builds from development branches. */
	const TArray<FUnrealCanvasVersionInfo>& GetVersions() const { return Versions; }

	/** Latest build, preferring release-branch builds over non-release builds
	 *  so the demo build surfaces as the default Latest pick. Within each
	 *  bucket the newest EffectiveSortTime wins. Preview builds are only picked
	 *  when no other build exists: opting in makes them pinnable, it does not
	 *  silently move a Latest user onto experimental code. nullptr if no versions. */
	const FUnrealCanvasVersionInfo* GetLatestVersion() const;

	/**
	 * Single resolution entry point.
	 *   Latest -> GetLatestVersion().
	 *   Pinned -> FindVersion(PinnedFolder); returns nullptr if invalid/missing.
	 */
	const FUnrealCanvasVersionInfo* ResolveActiveVersion(
		EUnrealCanvasVersionSelectionMode Mode,
		const FString& PinnedFolder) const;

	/** Find a version by folder name */
	const FUnrealCanvasVersionInfo* FindVersion(const FString& FolderName) const;

	/** Set the version list to the one build in <FolderName>, from the first
	 *  builds path holding a valid copy, the same one DiscoverVersions would pick.
	 *  Reads that folder only, so a pinned version resolves without listing every
	 *  build. False (list untouched) when no path has a valid one. */
	bool DiscoverPinnedVersion(const TArray<FString>& BuildsPaths, const FString& FolderName, bool bIncludePreviewBuilds);

	/** The server semver in <FolderPath>/<VersionFileName>, read from disk
	 *  now rather than from the discovered list. Empty when the file has none. */
	FString ReadServerVersion(const FString& FolderPath) const;

private:
	TArray<FUnrealCanvasVersionInfo> Versions;
	TArray<FUnrealCanvasVersionInfo> RemoteVersions;

	/** Append every version under <BuildsPath> to <OutVersions>, skipping folder
	 *  names already present in <InOutSeenFolders> (so the first builds path wins
	 *  ties). Caller owns the set across multiple invocations within a single
	 *  DiscoverVersions call. */
	/** Read <BuildsPath>/<FolderName> into <OutInfo>. False when it is not a
	 *  version folder, or is a preview build or server version this plugin does
	 *  not take. */
	bool ReadVersionFolder(
		const FString& BuildsPath,
		const FString& FolderName,
		bool bIncludePreviewBuilds,
		FUnrealCanvasVersionInfo& OutInfo) const;

	void DiscoverVersionsFrom(
		const FString& BuildsPath,
		bool bIncludePreviewBuilds,
		TArray<FUnrealCanvasVersionInfo>& OutVersions,
		TSet<FString>& InOutSeenFolders) const;

	/** Parse the version file: (1) version required, (2) commit subject,
	 *  (3) ISO 8601 commit date, (4) server semver, (5) git branch,
	 *  (6) deploy channel. Out-params for lines 2-6 stay empty/zero when their
	 *  line is absent (older packages). */
	bool ParseVersionFile(
		const FString& VersionFilePath,
		FString& OutVersion,
		FString& OutCommitMessage,
		FDateTime& OutCommitTime,
		FString& OutUnrealCanvasServerVersion,
		FString& OutBranch,
		FString& OutChannel) const;

	/** Release branches use the "release/" name prefix on the web
	 *  frontend repo (e.g., "release/uefest-tab-demo"). Empty branch (older packages)
	 *  returns false — treat as non-release rather than guessing from the tag. */
	bool IsReleaseBranch(const FString& BranchName) const;

	/** Sort versions: release-branch builds first, then non-release builds,
	 *  then preview builds. Within each group the sort key is EffectiveSortTime
	 *  (commit date when available, else mtime), newest first. */
	void SortVersions(TArray<FUnrealCanvasVersionInfo>& InOutVersions) const;
};
