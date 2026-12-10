// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ForeignContentMount.h"
#include "UE59DaemonSecurity.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogForeignContentMount, Log, All);

namespace UE::ForeignContent
{
	// If Input contains a filesystem path that lives under some <X>/Engine/Content/
	// directory, return that content dir. Input may be a bare path OR a full
	// command line containing a path argument (e.g. "-run=Foo -AssetPath=/x/Engine/Content/...");
	static bool TryGetSourceEngineContentDir(const FString& Input, FString& OutContentDir)
	{
		FString Norm = Input;
		Norm.ReplaceInline(TEXT("\\"), TEXT("/"));
		const FString Marker(TEXT("/Engine/Content/"));
		const int32 Idx = Norm.Find(Marker, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (Idx == INDEX_NONE)
		{
			return false;
		}
		int32 PathStart = Idx;
		while (PathStart > 0)
		{
			const TCHAR C = Norm[PathStart - 1];
			if (C == TEXT('=') || C == TEXT(' ') || C == TEXT('\t')
				|| C == TEXT('"') || C == TEXT('\''))
			{
				break;
			}
			--PathStart;
		}
		OutContentDir = Norm.Mid(PathStart, Idx + Marker.Len() - PathStart);
		return true;
	}

	// Track the foreign /Engine/ mount we've registered (if any) so a daemon
	// running multiple requests across different engine trees can unregister the
	// previous mount before registering a new one. Empty == no foreign mount.
	static FString GRemappedEngineContent;

	// Names we've confirmed don't exist anywhere reachable. Short-circuits
	// future fast-path probes too — there's no point checking conventional
	// layouts again for a name we've already proven absent. Cleared whenever
	// the foreign engine mount changes (the "not found" result was relative
	// to the previous engine tree's plugin layout).
	static TSet<FString> GMissingPluginNames;

	// Walk up from StartDir checking for an `Engine/Content` subdirectory at
	// each level (StartDir/Engine/Content first, then StartDir/.., etc.). For
	// a project at `<root>/Samples/Games/Lyra`, the StartDir-relative probe
	// fails three times and the loop matches `<root>/Engine/Content` on the
	// fourth iteration (when Cur reaches `<root>`).
	static bool TryWalkUpForEngineContent(const FString& StartDir, FString& OutEngineContent)
	{
		FString Cur = FPaths::ConvertRelativePathToFull(StartDir);
		while (!Cur.IsEmpty())
		{
			const FString Candidate = FPaths::Combine(Cur, TEXT("Engine"), TEXT("Content")) + TEXT("/");
			if (FPaths::DirectoryExists(Candidate))
			{
				OutEngineContent = Candidate;
				return true;
			}
			const FString Parent = FPaths::GetPath(Cur);
			if (Parent == Cur)
			{
				return false;
			}
			Cur = Parent;
		}
		return false;
	}

	// See header comment for discovery order.
	static FString DiscoverForeignEngineContentDir(const FString& AssetInput)
	{
		FString Result;
		if (!AssetInput.IsEmpty() && TryGetSourceEngineContentDir(AssetInput, Result))
		{
			return Result;
		}
		FString Override;
		if (FParse::Value(FCommandLine::Get(), TEXT("enginedir="), Override, false))
		{
			// Verify the Content subdir actually exists before returning a path
			// that the caller will register as a mount. -enginedir= pointing at
			// a wrong/incomplete location would otherwise produce a registered
			// mount that resolves nowhere on disk and silently fails every load.
			const FString Candidate = FPaths::Combine(Override, TEXT("Content")) + TEXT("/");
			if (FPaths::DirectoryExists(Candidate))
			{
				return Candidate;
			}
			UE_LOGF(LogForeignContentMount, Warning,
				"-enginedir=%ls has no Content/ subdirectory; falling through to -projectdir= walk-up.",
				*Override);
		}
		FString ProjectDir;
		if (FParse::Value(FCommandLine::Get(), TEXT("projectdir="), ProjectDir, false))
		{
			if (TryWalkUpForEngineContent(ProjectDir, Result))
			{
				return Result;
			}
		}
		return FString();
	}

	void MaybeRemapEngineMountPoint(const FString& AssetInput)
	{
		const FString OwnEngineContent = FPaths::ConvertRelativePathToFull(FPaths::EngineContentDir());
		if (FPaths::DirectoryExists(OwnEngineContent))
		{
			return; // in-tree or fully-deployed standalone — nothing to do
		}

		const FString SourceEngineContent = DiscoverForeignEngineContentDir(AssetInput);
		if (SourceEngineContent.IsEmpty())
		{
			return;
		}
		// Normalize the candidate path so the equality check against the cached
		// GRemappedEngineContent is valid. Canonical form:
		// absolute, no "..", no "//", with a single trailing "/".
		FString DesiredAbs = FPaths::ConvertRelativePathToFull(SourceEngineContent);
		FPaths::CollapseRelativeDirectories(DesiredAbs);
		FPaths::RemoveDuplicateSlashes(DesiredAbs);
		if (!DesiredAbs.EndsWith(TEXT("/")))
		{
			DesiredAbs += TEXT("/");
		}
		if (!FPaths::DirectoryExists(DesiredAbs))
		{
			// Registering a mount that resolves nowhere would silently fail every load; leave the
			// original in place and surface why instead. Guards the asset-path-hint discovery branch,
			// which (unlike -enginedir=) does not validate the directory before returning it.
			UE_LOGF(LogForeignContentMount, Warning,
				"Engine content dir %ls does not exist; leaving /Engine/ unchanged.", *DesiredAbs);
			return;
		}
		if (DesiredAbs.Equals(GRemappedEngineContent, ESearchCase::IgnoreCase))
		{
			return; // already mapped to this engine tree
		}

		if (!GRemappedEngineContent.IsEmpty())
		{
			// Subsequent remap — unregister our previous (Removable) mount.
			FPackageName::UnRegisterMountPoint(TEXT("/Engine/"), GRemappedEngineContent);
		}
		UE_LOGF(LogForeignContentMount, Display, "Remapping /Engine/ to %ls", *DesiredAbs);
		// Register and cache the same string. FPackageName normalizes inputs
		// via TryNormalizePaths (relative→absolute, trailing-slash handling,
		// separator style) before hash-keying the mount, so register/unregister
		// don't strictly need byte-for-byte equality — but keeping them
		// identical avoids paying the normalize cost twice and makes the
		// lifecycle easier to follow at the call site.
		FPackageName::RegisterMountPoint(TEXT("/Engine/"), DesiredAbs);
		GRemappedEngineContent = DesiredAbs;
		// The "plugin not found" negative cache was populated relative to the
		// previous engine tree's plugin layout; a fresh remap may reveal
		// plugins that previously failed lookup. Clear so subsequent
		// TryMountPluginByName calls re-walk under the new engine root.
		GMissingPluginNames.Reset();
	}

	// Track the foreign /Game/ mount we've registered (if any), mirroring
	// GRemappedEngineContent for re-remap idempotency.
	static FString GRemappedGameContent;

	void MaybeRemapGameMountPoint()
	{
		const FString OwnEngineContent = FPaths::ConvertRelativePathToFull(FPaths::EngineContentDir());
		if (FPaths::DirectoryExists(OwnEngineContent))
		{
			return; // in-tree or fully-deployed standalone — /Game already resolves correctly
		}

		FString ProjectDir;
		if (!FParse::Value(FCommandLine::Get(), TEXT("projectdir="), ProjectDir, false))
		{
			return; // no foreign project to point /Game at
		}

		// FPaths::ProjectContentDir() already reflects -projectdir= (SetOverrideProjectDir
		// runs before this). Normalize to the same canonical form as the /Engine remap.
		FString DesiredAbs = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
		FPaths::CollapseRelativeDirectories(DesiredAbs);
		FPaths::RemoveDuplicateSlashes(DesiredAbs);
		if (!DesiredAbs.EndsWith(TEXT("/")))
		{
			DesiredAbs += TEXT("/");
		}
		if (!FPaths::DirectoryExists(DesiredAbs))
		{
			// Registering a mount that resolves nowhere would silently fail every
			// load; leave the original in place and surface why instead.
			UE_LOGF(LogForeignContentMount, Warning,
				"Project content dir %ls does not exist; leaving /Game/ unchanged.", *DesiredAbs);
			return;
		}
		if (DesiredAbs.Equals(GRemappedGameContent, ESearchCase::IgnoreCase))
		{
			return; // already remapped to this project
		}

		if (!GRemappedGameContent.IsEmpty())
		{
			FPackageName::UnRegisterMountPoint(TEXT("/Game/"), GRemappedGameContent);
		}
		UE_LOGF(LogForeignContentMount, Display, "Remapping /Game/ to %ls", *DesiredAbs);
		// A later RegisterMountPoint for an existing root replaces the root's
		// resolution and takes the highest mount order (FLongPackagePathsSingleton::
		// InsertMountPoint), so this wins over the stale mount the package-paths
		// singleton froze before -projectdir= was applied — the same mechanism the
		// /Engine remap above relies on.
		FPackageName::RegisterMountPoint(TEXT("/Game/"), DesiredAbs);
		GRemappedGameContent = DesiredAbs;
	}

	// PluginName -> absolute Content dir. Used to short-circuit re-mount attempts
	// (a daemon call to `mount-plugin Lyra` after a previous one is a no-op).
	static TMap<FString, FString> GPluginMounts;

	// Conventional .uplugin layouts. Probed in order before falling back to a
	// recursive walk. The {N} token is replaced with the plugin name.
	static const TCHAR* const GConventionalRelPaths[] = {
		TEXT("Plugins/{N}/{N}.uplugin"),
		TEXT("Plugins/Runtime/{N}/{N}.uplugin"),
		TEXT("Plugins/Editor/{N}/{N}.uplugin"),
		TEXT("Plugins/GameFeatures/{N}/{N}.uplugin"),
	};

	// Build the list of directories to search for plugins: <projectdir>/ and
	// the foreign engine root (if known). We compute this once at the top of
	// TryMountPluginByName and pass it through the recursive walk.
	static TArray<FString> GetPluginSearchBases()
	{
		TArray<FString> Bases;
		FString ProjectDir;
		if (FParse::Value(FCommandLine::Get(), TEXT("projectdir="), ProjectDir, false))
		{
			Bases.AddUnique(FPaths::ConvertRelativePathToFull(ProjectDir));
		}
		FString EngineDir;
		if (FParse::Value(FCommandLine::Get(), TEXT("enginedir="), EngineDir, false))
		{
			Bases.AddUnique(FPaths::ConvertRelativePathToFull(EngineDir));
		}
		if (!GRemappedEngineContent.IsEmpty())
		{
			// Added even when -enginedir= was specified: DiscoverForeignEngineContentDir lets an
			// asset-path-derived engine win over -enginedir=, so the mounted /Engine/ may not be
			// the one -enginedir= points at, and plugin search must cover the actually-mounted tree.
			FString EngineContentNoSlash = GRemappedEngineContent;
			if (EngineContentNoSlash.EndsWith(TEXT("/")) || EngineContentNoSlash.EndsWith(TEXT("\\")))
			{
				EngineContentNoSlash.LeftChopInline(1);
			}
			Bases.AddUnique(FPaths::GetPath(EngineContentNoSlash));
		}
		return Bases;
	}

	// Subdirs we never descend into when looking for a .uplugin file. These are
	// the well-known internal subdirs of a plugin: assets, code, build artifacts.
	// Pruning them turns an 18s exhaustive walk of a large project's tree into ~1s
	// for missing-plugin lookups (the BFS otherwise descends into thousands of
	// Content/ and Source/ subtrees that can't possibly hold another .uplugin).
	static bool ShouldDescendIntoForPluginSearch(const FString& Subdir)
	{
		static const TCHAR* const ExcludedNames[] = {
			TEXT("Content"), TEXT("Source"), TEXT("Intermediate"),
			TEXT("Binaries"), TEXT("Saved"), TEXT("DerivedDataCache"),
			TEXT("Resources"), TEXT("Config"), TEXT("Shaders"),
		};
		for (const TCHAR* Name : ExcludedNames)
		{
			if (Subdir.Equals(Name, ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		return true;
	}

	// BFS walker for one .uplugin file by name. Visits all dirs at depth 0, then
	// depth 1, etc., returning the moment a match is found. For a daemon's
	// typical workload (1–10 unique plugin lookups in a session), this is
	// dramatically cheaper than building a full bulk index up front: most
	// engine plugins are reachable at depth 2–3, so a typical found-plugin
	// walk visits ~few-thousand directories (≈100ms wall-clock) instead of
	// exhaustively walking the entire Plugins tree (~30s on a large project).
	// Bails after MaxDepth levels to bound cost on pathological trees, and
	// skips known plugin-internal subdirs (Content/Source/etc.) that can't
	// possibly hold another .uplugin.
	static FString FindUPluginBFS(const FString& PluginName, const TArray<FString>& Bases)
	{
		static constexpr int32 MaxDepth = 8;
		const FString WantedFile = PluginName + TEXT(".uplugin");

		TArray<FString> Frontier;
		for (const FString& Base : Bases)
		{
			const FString PluginsRoot = FPaths::Combine(Base, TEXT("Plugins"));
			if (FPaths::DirectoryExists(PluginsRoot))
			{
				Frontier.Add(PluginsRoot);
			}
		}

		for (int32 Depth = 0; Depth < MaxDepth && Frontier.Num() > 0; ++Depth)
		{
			TArray<FString> NextFrontier;
			NextFrontier.Reserve(Frontier.Num() * 4);
			for (const FString& Dir : Frontier)
			{
				const FString Candidate = FPaths::Combine(Dir, WantedFile);
				if (FPaths::FileExists(Candidate))
				{
					return Candidate;
				}
				TArray<FString> Subdirs;
				IFileManager::Get().FindFiles(Subdirs, *(Dir / TEXT("*")), /*Files*/false, /*Directories*/true);
				for (const FString& Sub : Subdirs)
				{
					if (ShouldDescendIntoForPluginSearch(Sub))
					{
						NextFrontier.Add(Dir / Sub);
					}
				}
			}
			Frontier = MoveTemp(NextFrontier);
		}
		return FString();
	}

	// Find the .uplugin file for a plugin by name. Fast path: probe conventional
	// layouts (single FileExists per pattern). Slow path: BFS walk with first-match
	// return — pays its own walk cost per unique name, but each found plugin
	// short-circuits before exhausting the tree.
	static FString FindUPluginFor(const FString& PluginName, const TArray<FString>& Bases)
	{
		if (GMissingPluginNames.Contains(PluginName))
		{
			return FString();
		}
		// Fast path — common for plugins in canonical layouts (most engine + GameFeature plugins).
		for (const FString& Base : Bases)
		{
			for (const TCHAR* Rel : GConventionalRelPaths)
			{
				FString Cand = FPaths::Combine(Base, FString(Rel).Replace(TEXT("{N}"), *PluginName));
				if (FPaths::FileExists(Cand))
				{
					return Cand;
				}
			}
		}
		// Slow path — targeted BFS, returns on first match.
		const double T0 = FPlatformTime::Seconds();
		FString Found = FindUPluginBFS(PluginName, Bases);
		const double ElapsedMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		if (!Found.IsEmpty())
		{
			UE_LOGF(LogForeignContentMount, Display,
				"BFS walk for %ls.uplugin: found in %.0fms (%ls)",
				*PluginName, ElapsedMs, *Found);
			return Found;
		}
		UE_LOGF(LogForeignContentMount, Display,
			"BFS walk for %ls.uplugin: not found (%.0fms)",
			*PluginName, ElapsedMs);
		GMissingPluginNames.Add(PluginName);
		return FString();
	}

	// Record a PluginName -> AbsContentDir association in GPluginMounts so a repeat mount of the
	// same plugin short-circuits (see the idempotency check at the top of TryMountPluginByName).
	void MarkPluginMounted(const FString& PluginName, const FString& AbsContentDir)
	{
		if (PluginName.IsEmpty())
		{
			return;
		}
		GPluginMounts.Add(PluginName, AbsContentDir);
	}

	// Mount a single plugin's Content dir. Dep plugins are NOT walked here —
	// UnrealConsole's startup eager-mounts every content-bearing plugin
	// IPluginManager discovers, so the common case is that dependencies are
	// already mounted by the time anything hits this path. Eager dep parsing
	// here was expensive at large-project scale because most engine plugins
	// live in non-canonical subdirs (Plugins/FX/Niagara,
	// Plugins/Experimental/Foo, ...) that miss our fast-path patterns and
	// trigger full-index walks.
	bool TryMountPluginByName(const FString& PluginName, FString& OutError,
		TArray<FString>* OutMountedPlugins)
	{
		if (PluginName.IsEmpty())
		{
			OutError = TEXT("empty plugin name");
			return false;
		}
		// UE 5.9: names reach here from daemon and MCP clients; a path or a reserved root (Engine, Game, Script)
		// would probe outside the plugin folders or replace an engine mount point
		if (!UE::UnrealConsole::Security::IsAllowedPluginName(PluginName, &OutError))
		{
			return false;
		}
		if (GPluginMounts.Contains(PluginName))
		{
			return true; // idempotent
		}
		const TArray<FString> Bases = GetPluginSearchBases();
		if (Bases.Num() == 0)
		{
			OutError = TEXT("no plugin search base (need -projectdir= or -enginedir=)");
			return false;
		}

		const FString UPluginPath = FindUPluginFor(PluginName, Bases);
		if (UPluginPath.IsEmpty())
		{
			OutError = TEXT("plugin not found");
			return false;
		}

		const FString ContentDir = FPaths::Combine(FPaths::GetPath(UPluginPath), TEXT("Content")) + TEXT("/");
		if (!FPaths::DirectoryExists(ContentDir))
		{
			// Pure-module plugin (no Content dir). Treat as success — there's
			// nothing to mount and any /Script/<Plugin>.* references are a
			// separate problem handled elsewhere. Record an empty-string
			// sentinel so the Contains() check above short-circuits future
			// calls; otherwise we re-walk the .uplugin search every time.
			UE_LOGF(LogForeignContentMount, Verbose,
				"Plugin %ls has no Content dir; nothing to mount", *PluginName);
			GPluginMounts.Add(PluginName, FString());
			return true;
		}

		const FString MountRoot = FString::Printf(TEXT("/%s/"), *PluginName);
		const FString Abs = FPaths::ConvertRelativePathToFull(ContentDir);
		UE_LOGF(LogForeignContentMount, Display, "Mounted %ls -> %ls", *MountRoot, *Abs);
		// Register and cache the same absolute form. FPackageName normalizes
		// register/unregister inputs internally, so this isn't strictly
		// required for correctness, but keeping them identical avoids the
		// asymmetric register-relative/cache-absolute pattern that's easy to
		// misread when reasoning about the mount lifecycle.
		FPackageName::RegisterMountPoint(MountRoot, Abs);
		GPluginMounts.Add(PluginName, Abs);
		if (OutMountedPlugins)
		{
			OutMountedPlugins->Add(PluginName);
		}
		return true;
	}
}
