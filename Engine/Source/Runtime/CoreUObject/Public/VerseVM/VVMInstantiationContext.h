// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/ObjectMacros.h"

namespace Verse
{
struct FInstantiationContext
{
	UObject* Outer = nullptr;
	EObjectFlags Flags = RF_NoFlags;
	bool bCallInitInstanceFunctions{true};
	bool bModuleTopLevel{false};
};

struct FInstantiationScope
{
	COREUOBJECT_API static FInstantiationContext Context;
	FInstantiationContext OldContext;

	explicit FInstantiationScope(const FInstantiationContext& NewContext)
		: OldContext(Context)
	{
		Context = NewContext;
	}

	FInstantiationScope(const FInstantiationScope&) = delete;
	FInstantiationScope& operator=(const FInstantiationScope&) = delete;
	FInstantiationScope(FInstantiationScope&&) = delete;
	FInstantiationScope& operator=(FInstantiationScope&&) = delete;

	~FInstantiationScope()
	{
		Context = OldContext;
	}
};
} // namespace Verse
