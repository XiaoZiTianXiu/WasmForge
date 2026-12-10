// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundSubmixCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FSoundSubmixCustomVersion::GUID(0x79D25301, 0x47AF41F8, 0xADCF10E7, 0x97415C16);

// Register the custom version with core
FCustomVersionRegistration GSoundSubmixCustomVersion(FSoundSubmixCustomVersion::GUID, FSoundSubmixCustomVersion::LatestVersion, TEXT("SoundSubmixVer"));
