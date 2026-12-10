// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/GenericPlatformAffinity.h"

class FWindowsPlatformAffinity : public FGenericPlatformAffinity
{
public:
	static EThreadPriority GetRenderingThreadPriority()
	{
		return TPri_AboveNormal;
	}

	static EThreadPriority GetRHIThreadPriority()
	{
		return TPri_AboveNormal;
	}

	static EThreadPriority GetGameThreadPriority()
	{
		return TPri_AboveNormal;
	}
};

typedef FWindowsPlatformAffinity FPlatformAffinityBase;
