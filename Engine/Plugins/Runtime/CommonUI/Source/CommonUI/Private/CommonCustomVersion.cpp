// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CommonCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FCommonCustomVersion::GUID(0x925477b, 0x763d4001, 0x9d91d673, 0xb75b411);

// Register the custom version with core
FCustomVersionRegistration GRegisterCommonUICustomVersion(FCommonCustomVersion::GUID, FCommonCustomVersion::LatestVersion, TEXT("CommonUIVer"));
