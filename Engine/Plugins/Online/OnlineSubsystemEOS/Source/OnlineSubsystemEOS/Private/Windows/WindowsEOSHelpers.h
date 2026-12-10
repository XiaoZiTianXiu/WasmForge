// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EOS_SDK

#include "EOSHelpers.h"

class FWindowsEOSHelpers : public FEOSHelpers
{
public:
	virtual ~FWindowsEOSHelpers() = default;

	virtual IEOSPlatformHandlePtr CreatePlatform(EOS_Platform_Options& PlatformOptions) override;
};

using FPlatformEOSHelpers = FWindowsEOSHelpers;

#endif // WITH_EOS_SDK