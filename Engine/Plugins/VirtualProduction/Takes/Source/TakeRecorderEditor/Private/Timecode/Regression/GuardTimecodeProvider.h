// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Engine.h"
#include "Engine/TimecodeProvider.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtrTemplates.h"

namespace UE::TakeRecorder
{
/** Overrides the engine's timecode provider for the lifetime of the instance. */
class FGuardTimecodeProvider
	: public FNoncopyable	// We don't expect any copying
{
	TStrongObjectPtr<UTimecodeProvider> RestoreProvider = nullptr;
public:

	explicit FGuardTimecodeProvider(UTimecodeProvider* Override)
	{
		if (GEngine)
		{
			RestoreProvider.Reset(GEngine->GetTimecodeProvider());
			GEngine->SetTimecodeProvider(Override);
		}
	}

	~FGuardTimecodeProvider()
	{
		if (GEngine)
		{
			GEngine->SetTimecodeProvider(RestoreProvider.Get());
		}
	}
};
}

