// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothSharedConfigCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FChaosClothSharedConfigCustomVersion::GUID(0x5FBC6907, 0x55C840AE, 0x8E67F184, 0x5EFFF13F);

// Register the custom version with core
FCustomVersionRegistration GRegisterChaosClothSharedConfigCustomVersion(FChaosClothSharedConfigCustomVersion::GUID, FChaosClothSharedConfigCustomVersion::LatestVersion, TEXT("ChaosClothSharedConfigVer"));
