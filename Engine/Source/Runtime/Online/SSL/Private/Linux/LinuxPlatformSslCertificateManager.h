// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_SSL

// Linux uses the Unix SSL certificate manager implementation
#include "Unix/UnixPlatformSslCertificateManager.h"

#endif // WITH_SSL
