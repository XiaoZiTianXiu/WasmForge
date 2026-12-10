// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SslCertificateManager.h"

#if WITH_SSL

// iOS uses the default SSL certificate manager (system certificate store via SecureTransport)
using FPlatformSslCertificateManager = FSslCertificateManager;

#endif
