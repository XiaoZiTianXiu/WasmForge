// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXPixelMappingMainStreamObjectVersion.h"

#include "Serialization/CustomVersion.h"


const FGuid FDMXPixelMappingMainStreamObjectVersion::GUID(0x75A7B683, 0x4F4C7E28, 0xDDE54885, 0x85323940);

// Register the custom version with core
FCustomVersionRegistration GRegisterDMXPixelMappingMainStreamCustomVersion(FDMXPixelMappingMainStreamObjectVersion::GUID, FDMXPixelMappingMainStreamObjectVersion::LatestVersion, TEXT("DMXMainStreamObjectVer"));
