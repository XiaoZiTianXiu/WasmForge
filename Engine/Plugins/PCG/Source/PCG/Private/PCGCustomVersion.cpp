// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FPCGCustomVersion::GUID(0x2763920D, 0x0F784B39, 0x986E4BB3, 0xA88D666D);

// Register the custom version with core
FCustomVersionRegistration GRegisterPCGCustomVersion(FPCGCustomVersion::GUID, FPCGCustomVersion::LatestVersion, TEXT("PCGBaseVer"));
