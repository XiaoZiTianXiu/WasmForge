// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "IModularTestResolver.h"
#include "ModularTestConfig.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

/**
 * Basic IModularTestResolvedPluginHandle implementation that simply stores the resolved name.
 * Suitable for resolvers that have no additional clean-up to perform when the handle is destroyed.
 */
class FBasicModularTestResolvedPluginHandle : public IModularTestResolvedPluginHandle
{
public:
	FBasicModularTestResolvedPluginHandle(FString InName, TWeakPtr<IModularTestResolver> InResolver)
		: ResolvedName(MoveTemp(InName))
		, Resolver(MoveTemp(InResolver))
	{}

	virtual const FString& GetResolvedName() const override { return ResolvedName; }
	virtual TSharedPtr<IModularTestResolver> GetResolver() const override { return Resolver.Pin(); }

private:
	FString ResolvedName;
	TWeakPtr<IModularTestResolver> Resolver;
};

/**
 * Basic IModularTestResolvedConfigHandle implementation that simply stores the resolved name, parent name, and config.
 * Suitable for resolvers that have no additional clean-up to perform when the handle is destroyed.
 */
class FBasicModularTestResolvedConfigHandle : public IModularTestResolvedConfigHandle
{
public:
	FBasicModularTestResolvedConfigHandle(FString InName, FString InParentName, FModularTestConfig InConfig, TWeakPtr<IModularTestResolver> InResolver)
		: ResolvedName(MoveTemp(InName))
		, ParentName(MoveTemp(InParentName))
		, Config(MoveTemp(InConfig))
		, Resolver(MoveTemp(InResolver))
	{}

	virtual const FString& GetResolvedName() const override { return ResolvedName; }
	virtual const FString& GetParentName() const override { return ParentName; }
	virtual const FModularTestConfig& GetTestConfig() const override { return Config; }
	virtual TSharedPtr<IModularTestResolver> GetResolver() const override { return Resolver.Pin(); }

private:
	FString ResolvedName;
	FString ParentName;
	FModularTestConfig Config;
	TWeakPtr<IModularTestResolver> Resolver;
};
