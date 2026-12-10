// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteControlObjectVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FRemoteControlObjectVersion::GUID(0x83E2C5C2, 0x364D11EB, 0x90A93CDF, 0xFB2CA371);

// Register the custom version with core
FCustomVersionRegistration GRegisterRemoteControlCustomVersion(FRemoteControlObjectVersion::GUID, FRemoteControlObjectVersion::LatestVersion, TEXT("RemoteControlObjectVer"));