// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "IModularTestResolver.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

#ifndef MODULARTESTFRAMEWORK_API
#define MODULARTESTFRAMEWORK_API
#endif

class IPlugin;

namespace UE::MTF
{
	// Resolve through the registered providers, retaining their source/cooked policy.
	MODULARTESTFRAMEWORK_API void ResolvePlugins(const TArray<FModularTestUnresolvedPluginRef>& PluginNames, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled = {});

	MODULARTESTFRAMEWORK_API void TopoSortPlugins(
		TArray<FString>& InOutNames,
		const TSet<FString>& AllowedSet,
		TMap<FString, TSet<FString>>* OutFullDeps = nullptr);

	// What the mount planner needs to know about one plugin in a dependency graph.
	struct FMTFPluginMountFacts
	{
		bool bDiscovered = false;
		bool bEnabled = false;
		bool bMounted = false;
		bool bExplicitlyLoaded = false;

		// Why this host can never load the plugin, phrased to follow the plugin name; empty when it can.
		FString HostRefusalReason;

		// Non-optional dependencies that pass this host's reference-level platform/config/target gates.
		TArray<FString> RequiredDependencies;
	};

	struct FMTFDependencyMountStep
	{
		FString PluginName;

		// Empty means mount it; set means log the reason and continue without it.
		FString SkipReason;
	};

	struct FMTFDependencyMountPlan
	{
		// Leaf-first: every step's own dependencies appear earlier, except that a dependency cycle is broken
		// at the back edge, so members of a cycle mount in discovery order.
		TArray<FMTFDependencyMountStep> Steps;

		// Set when a dependency the root cannot do without is unavailable in this host.
		FString BlockingReason;

		// The dependency BlockingReason describes; empty when the plan is not blocked.
		FString BlockingPluginName;
	};

	// True when Plugin is ExplicitlyLoaded and declares an enabled dependency on ModularTestFramework - the
	// framework's own definition of "this is a test companion", independent of any specific runner or resolver.
	MODULARTESTFRAMEWORK_API bool IsTestCompanionPlugin(const IPlugin& Plugin);

	// What a host can do with a plugin, computed from descriptor facts before any mount attempt.
	enum class EMTFLoadabilityTier : uint8
	{
		// Eligible for an in-process mount, verified per-module at execute; shader-type registration is
		// content-correlated, so eligibility is not a guarantee.
		MountNow,

		// A required module declares a pre-Default loading phase; only boot-time enablement loads it safely.
		RelaunchWithChunk,

		// A required dependency only enables under a project boot.
		NeedsProjectBoot,

		// This host can never load it: not discovered, refused by the host's platform/program gates, missing
		// from this binary, or blocked by a dependency outside the project tree.
		Unavailable,
	};

	struct FMTFLoadabilityInfo
	{
		EMTFLoadabilityTier Tier = EMTFLoadabilityTier::MountNow;

		// Why the tier is not MountNow, phrased to follow the plugin name; empty for MountNow.
		FString ReasonText;

		FString RootPluginName;

		// The host composes relaunch arguments from these; the framework never emits launcher flags.
		bool bProjectTreeRoot = false;
		FString RootPluginBaseDir;
	};

	// Mounts nothing, but probing module availability registers plugin binaries directories as a side effect.
	MODULARTESTFRAMEWORK_API FMTFLoadabilityInfo ComputeLoadabilityTier(const FString& RootPluginName);

	// False when every module the loader would attempt for PluginName is Default-phase or later. A pre-Default
	// module loaded after engine init trips shader-type registration asserts, so it must ride boot enablement.
	MODULARTESTFRAMEWORK_API bool RequiresBootTimeLoad(const FString& PluginName, FString* OutEarlyModule = nullptr);

	// Phrases why this host can never load PluginName, e.g. a program host absent from its SupportedPrograms
	// list. Empty when the host can load it. The phrase follows the plugin name in a sentence.
	MODULARTESTFRAMEWORK_API FString GetHostRefusalReason(const FString& PluginName);

	MODULARTESTFRAMEWORK_API FMTFDependencyMountPlan PlanDependencyMounts(
		const FString& RootPluginName,
		TFunctionRef<FMTFPluginMountFacts(const FString&)> GetFacts);

	// Brings RootPluginName's dependency graph up, mounting ExplicitlyLoaded dependencies on demand leaf-first.
	// False when a required dependency cannot come up: unloadable in this host, mount refused, or a module
	// that never loaded. OutBlockingReason then carries the real reason.
	MODULARTESTFRAMEWORK_API bool MountRequiredPlugins(
		const FString& RootPluginName,
		FString* OutBlockingReason = nullptr,
		const TCHAR* InLogContextPrefix = TEXT("[ModularTestRunner]"));

	// False if a module the loader would attempt for PluginName is not present in this binary (never built for
	// this target, or BuildId-stale). OutMissingModule names that module; empty means PluginName is absent.
	MODULARTESTFRAMEWORK_API bool AreRequiredModulesAvailable(
		const FString& PluginName,
		FString* OutMissingModule = nullptr);

	// Runs every registered IModularTestContentPreparer against Plugin, stopping at the first rejection
	// (OutError explains why). A resolver that mounts a plugin itself must also call this at its own
	// content-mount boundary - MountTestCompanions only calls it for a plugin it mounts itself.
	MODULARTESTFRAMEWORK_API bool PrepareTestCompanionContent(const IPlugin& Plugin, FString& OutError);

	// Runs every registered IModularTestContentPreparer's ReleaseTestCompanion against Plugin.
	MODULARTESTFRAMEWORK_API void ReleaseTestCompanionContent(const IPlugin& Plugin);

	// False if a module the loader should have loaded for a mounted PluginName is not actually loaded - the plugin
	// manager reports a mount as successful even when module loads fail. OutUnloadedModule names the first gap;
	// empty means PluginName is absent.
	MODULARTESTFRAMEWORK_API bool AreMountedModulesLoaded(
		const FString& PluginName,
		FString* OutUnloadedModule = nullptr);

	// Resolvers record why they intentionally skipped a companion, keyed by the caller's unresolved ref, so the
	// runner classifies not-resolved companions from data instead of re-deriving from a ref it cannot interpret.
	MODULARTESTFRAMEWORK_API void ResetCompanionSkipReasons();
	MODULARTESTFRAMEWORK_API void RecordCompanionSkipReason(const FString& UnresolvedRef, const FString& Reason);
	MODULARTESTFRAMEWORK_API bool FindCompanionSkipReason(const FString& UnresolvedRef, FString& OutReason);
	MODULARTESTFRAMEWORK_API TMap<FString, FString> GetCompanionSkipReasons();
	MODULARTESTFRAMEWORK_API void RemoveCompanionSkipReason(const FString& UnresolvedRef);

	// A resolver's own error for a companion it genuinely tried and failed to resolve, keyed the same way as the
	// skip reasons above but kept in a separate map: a failure is not a skip, and the runner logs them differently.
	MODULARTESTFRAMEWORK_API void ResetCompanionFailureReasons();
	MODULARTESTFRAMEWORK_API void RecordCompanionFailureReason(const FString& UnresolvedRef, const FString& Reason);
	MODULARTESTFRAMEWORK_API bool FindCompanionFailureReason(const FString& UnresolvedRef, FString& OutReason);
	MODULARTESTFRAMEWORK_API TMap<FString, FString> GetCompanionFailureReasons();

	// Clears a prior failure once its companion resolves successfully, so a later attempt in the same run
	// (eg a subsequent -TestDependencies batch) is never left classified by a stale, since-fixed failure.
	MODULARTESTFRAMEWORK_API void RemoveCompanionFailureReason(const FString& UnresolvedRef);

	MODULARTESTFRAMEWORK_API void MountTestCompanions(
		const TArray<FModularTestUnresolvedPluginRef>& CompanionNames,
		TFunction<void(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>)> OnComplete,
		TFunction<bool()> IsCancelled = {},
		const TCHAR* InLogContextPrefix = TEXT("[ModularTestRunner.Worker]"));

	MODULARTESTFRAMEWORK_API void UnmountTestCompanions(
		const TArray<TSharedRef<IModularTestResolvedPluginHandle>>& PluginsToUnload,
		TFunction<void(TArray<FString>, TArray<FModularTestUnloadPluginResult>)> OnComplete,
		TFunction<bool()> IsCancelled = {},
		const TCHAR* InLogContextPrefix = TEXT("[ModularTestRunner.Worker]"));
}
