// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GenePoolAssetCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FGenePoolAssetCustomVersion::GUID(0xFB64E148, 0x2E284BF7, 0xA9117759, 0x1FE5C6CE);

// Register the custom version with core
FCustomVersionRegistration GRegisterGenePoolAssetCustomVersion(FGenePoolAssetCustomVersion::GUID, FGenePoolAssetCustomVersion::LatestVersion, TEXT("GenePoolAssetVer"));
