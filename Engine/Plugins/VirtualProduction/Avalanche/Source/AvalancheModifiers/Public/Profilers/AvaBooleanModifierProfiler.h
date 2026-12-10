// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Profilers/AvaGeometryModifierProfiler.h"

struct FAvaBooleanModifierSharedChannelInfo;

/** Modifier profiler used by boolean modifiers */
class FAvaBooleanModifierProfiler : public FAvaGeometryModifierProfiler
{
public:
	static inline const FName ChannelInfo = TEXT("ChannelInfo");

	//~ Begin FActorModifierCoreProfiler
	virtual void SetupProfilingStats() override;
	virtual void BeginProfiling() override;
	virtual void EndProfiling() override;
	virtual TSet<FName> GetMainProfilingStats() const override;
	//~ End FActorModifierCoreProfiler

	AVALANCHEMODIFIERS_API FAvaBooleanModifierSharedChannelInfo GetChannelInfo() const;
};