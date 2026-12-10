// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/EOSAuthLoginOptionsCommon.h"

#include "eos_ios.h"

namespace UE::Online
{

class FIOSEOSAuthLoginOptions : public FEOSAuthLoginOptionsCommon
{
public:
	FIOSEOSAuthLoginOptions(FIOSEOSAuthLoginOptions&&);
	FIOSEOSAuthLoginOptions& operator=(FIOSEOSAuthLoginOptions&&);

protected:
	FIOSEOSAuthLoginOptions() = default;

    static bool InitSystemAuthCredentialOptions(FIOSEOSAuthLoginOptions& Options);

private:
    EOS_IOS_Auth_CredentialsOptions CredentialsOptions = {};
};

using FPlatformEOSAuthLoginOptions = FIOSEOSAuthLoginOptions;
}
