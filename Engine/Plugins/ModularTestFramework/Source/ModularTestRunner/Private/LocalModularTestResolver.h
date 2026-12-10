// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModularTestResolver.h"
#include "Templates/UnrealTemplate.h"

#if WITH_MODULAR_TEST_RUNNER

class FLocalModularTestResolver : public IModularTestResolver
{
public:
	virtual int32 GetPriority() const override { return 0; }
	virtual void ResolvePluginTestConfigs(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedConfigResult>)> OnComplete, TFunction<bool()> IsCancelled = {}, const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {}) override;
	virtual void ResolvePlugins(TConstArrayView<FModularTestUnresolvedPluginRef> PluginsToResolve, TFunction<void(TArray<FModularTestResolvedPluginResult>)> OnComplete, TFunction<bool()> IsCancelled = {}, const TOptional<EModularTestResolutionPreference>& ResolutionPreference = {}) override;
	virtual void UnloadPlugins(TConstArrayView<TSharedRef<IModularTestResolvedPluginHandle>> PluginsToUnload, TFunction<void(TArray<FModularTestUnloadPluginResult>)> OnComplete) override;
};

#endif // WITH_MODULAR_TEST_RUNNER
