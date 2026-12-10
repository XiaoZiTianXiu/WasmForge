// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCoreCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FMetaHumanCoreCustomVersion::GUID(0x9A529652, 0xB6F785F7, 0x4B868FB5, 0x744F83E3);

// Register the custom version with core
FCustomVersionRegistration GRegisterMetaHumanCustomVersion(FMetaHumanCoreCustomVersion::GUID, FMetaHumanCoreCustomVersion::LatestVersion, TEXT("MetaHumanCoreVer"));
