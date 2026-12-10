// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMXControlConsoleMainStreamObjectVersion.h"

#include "Serialization/CustomVersion.h"

const FGuid FDMXControlConsoleMainStreamObjectVersion::GUID(0x6C3BE9C2, 0x4D818685, 0x4D93ABAE, 0x9AF3C0BA);

// Register the custom version with core
FCustomVersionRegistration GRegisterDMXControlConsoleMainStreamObjectVersion(FDMXControlConsoleMainStreamObjectVersion::GUID, FDMXControlConsoleMainStreamObjectVersion::LatestVersion, TEXT("DMXControlConsoleMainStreamObjectVersion"));
