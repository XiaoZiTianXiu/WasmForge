// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Features/IModularFeatures.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "ModularTestConfig.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"

#define UE_API MODULARTESTRESOLVER_API

class IModularTestResolver;

/** If a resolver can handle multiple methods of resolution, then this specifies which one is preferred (but a resolver may ignore it) */
enum class EModularTestResolutionPreference : uint8
{
	/** Prefer resolving the tests against what is available locally (eg, finding local plugin data via source control) */
	Local,
	/** Prefer resolving the tests against what is available remotely (eg, downloading remote plugin data via a CDN) */
	Remote,
};

template <typename T>
struct TModularTestResolutionResult
{
	/** The Verse path or plugin name that was resolved. */
	FModularTestUnresolvedPluginRef UnresolvedName;

	/** The resolved handle on success, or error information on failure. */
	TValueOrError<TSharedRef<T>, FText> HandleOrError;

	/** Retain an unclaimed error only if no lower-priority resolver handles this input. */
	bool bAllowFallback = false;
};

/**
 * Handle to a fully resolved (downloaded and installed) plugin, ready for use by the ModularTestFramework.
 * Concrete implementations may perform clean-up when the handle is destroyed.
 */
class IModularTestResolvedPluginHandle
{
public:
	virtual ~IModularTestResolvedPluginHandle() = default;

	/** Get the resolved name of the plugin that was queried. */
	virtual const FString& GetResolvedName() const = 0;

	/** Get the resolver that produced this handle, or null if that resolver has since been destroyed. */
	virtual TSharedPtr<IModularTestResolver> GetResolver() const = 0;
};
using FModularTestResolvedPluginResult = TModularTestResolutionResult<IModularTestResolvedPluginHandle>;

/**
 * Handle to a resolved test configuration, returned by IModularTestResolver::ResolvePluginTestConfigs.
 * Concrete implementations may perform clean-up when the handle is destroyed.
 */
class IModularTestResolvedConfigHandle
{
public:
	virtual ~IModularTestResolvedConfigHandle() = default;

	/** Get the resolved name of the plugin that was queried. */
	virtual const FString& GetResolvedName() const = 0;

	/** Get name of the plugin that specifies the config, which may or may not be a real plugin name (eg, it may be a synthesized name). */
	virtual const FString& GetParentName() const = 0;

	/** Get the parsed test configuration for this parent plugin. */
	virtual const FModularTestConfig& GetTestConfig() const = 0;

	/** Get the resolver that produced this handle, or null if that resolver has since been destroyed. */
	virtual TSharedPtr<IModularTestResolver> GetResolver() const = 0;
};
using FModularTestResolvedConfigResult = TModularTestResolutionResult<IModularTestResolvedConfigHandle>;

struct FModularTestUnloadPluginResult
{
	/** The plugin handle that was requested to be unloaded. */
	TSharedRef<IModularTestResolvedPluginHandle> Handle;

	/** The plugin name that was unloaded on success, or error information on failure. */
	TValueOrError<FString, FText> UnloadedNameOrError;
};

/**
 * Extension point for plugin resolvers.
 *
 * Register via IModularFeatures::Get().RegisterModularFeature() in StartupModule.
 *
 * Multiple resolvers may be registered simultaneously. The framework runs them in descending priority order (a waterfall).
 * Each resolver receives only the inputs not yet handled by a higher-priority resolver.
 * Resolvers for which IsEnabled() returns false are skipped and never take part in the waterfall.
 *
 * Concrete resolvers must be allocated via MakeShared, since resolved handles retain a TWeakPtr back to
 * their resolver (via TSharedFromThis) so callers can reach it without extending its lifetime.
 */
class IModularTestResolver : public IModularFeature, public TSharedFromThis<IModularTestResolver>
{
public:
	static UE_API const FName FeatureName;

	virtual ~IModularTestResolver() = default;

	/**
	 * Whether this resolver currently participates in the waterfall.
	 * Disabled resolvers are skipped entirely and never receive inputs.
	 */
	virtual bool IsEnabled() const { return true; }

	/** Whether this resolver is ready to receive requests. MTF waits while any enabled resolver is not ready. */
	virtual bool IsReady() const { return true; }

	/**
	 * Priority of this resolver. Higher values run first in the waterfall.
	 * An input successfully resolved by a higher-priority resolver is not passed to lower ones.
	 */
	virtual int32 GetPriority() const = 0;

	/**
	 * Resolve inputs (Verse paths or plugin names) to their test configurations.
	 *
	 * Each returned handle identifies the parent plugin whose TestConfig covers the input.
	 * Inputs not owned by this resolver should be omitted, or returned as errors with bAllowFallback so lower-priority resolvers can try.
	 * OnComplete is called exactly once, either synchronously before this function returns or asynchronously on the game thread.
	 * Async implementations must copy PluginsToResolve before returning, as TConstArrayView does not extend the lifetime of its source.
	 *
	 * @param PluginsToResolve Plugins to resolve (may be Verse paths or plugin names).
	 * @param OnComplete Called with one handle/error per-handled input; unhandled inputs are omitted.
	 * @param IsCancelled Optional callback to report whether the resolver should cancel its resolution request, if possible. Cancellation does not imply rollback of shared resources already acquired.
	 * @param ResolutionPreference Optional request to favor a particular form of resolved content, for resolvers that can support multiple methods of resolution. A resolver may choose to ignore this request.
	 */
	virtual void ResolvePluginTestConfigs(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()> IsCancelled = {}, const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {}) { OnComplete({}); }

	/**
	 * Resolve and fully load a set of plugins (identified by Verse path or plugin name).
	 * @note If you override this function you MUST also override UnloadPlugins (even if a lower-priority resolver could handle the unload) as UnloadPlugins implementations ignore handles created by a different resolver.
	 *
	 * On success, GetResolvedName() on the returned handle resolves via IPluginManager::FindPlugin() and the plugin is already loaded and enabled.
	 * Inputs not owned by this resolver should be omitted, or returned as errors with bAllowFallback so lower-priority resolvers can try.
	 * OnComplete is called exactly once, either synchronously before this function returns or asynchronously on the game thread.
	 * Async implementations must copy PluginsToResolve before returning, as TConstArrayView does not extend the lifetime of its source.
	 *
	 * @param PluginsToResolve Plugins to resolve (may be Verse paths or plugin names).
	 * @param OnComplete Called with one handle/error per-handled input; unhandled inputs are omitted.
	 * @param IsCancelled Optional callback to report whether the resolver should cancel its resolution request, if possible. Cancellation does not imply rollback of shared resources already acquired.
	 * @param ResolutionPreference Optional request to favor a particular form of resolved content, for resolvers that can support multiple methods of resolution. A resolver may choose to ignore this request.
	 */
	virtual void ResolvePlugins(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled = {}, const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {}) { OnComplete({}); }

	/**
	 * Unload a set of plugins that were previously resolved by ResolvePlugins.
	 * 
	 * On success, the plugin will be fully unmounted and will require re-resolution to be used again. Any existing handles to it are effectively stale, but not invalidated.
	 * Inputs that were created by a different resolver should be omitted from the result array (not returned as errors).
	 * OnComplete is called exactly once, either synchronously before this function returns or asynchronously on the game thread.
	 * Async implementations must copy PluginsToUnload before returning, as TConstArrayView does not extend the lifetime of its source.
	 * 
	 * @param PluginsToUnload Plugin handles to unload (if created by this resolver).
	 * @param OnComplete Called with one plugin name/error per-handled input; inputs created by a different resolver are omitted.
	 */
	virtual void UnloadPlugins(TConstArrayView<TSharedRef<IModularTestResolvedPluginHandle>> PluginsToUnload, TFunction<void(TArray<FModularTestUnloadPluginResult>)> OnComplete) { OnComplete({}); }
};

#undef UE_API
