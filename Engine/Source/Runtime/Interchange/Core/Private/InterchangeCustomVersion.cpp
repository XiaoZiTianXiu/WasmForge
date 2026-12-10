// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FInterchangeCustomVersion::GUID("92738C43-2988-4D9C-9A3D-9BBE6EFF9FC0");
FCustomVersionRegistration GRegisterInterchangeCustomVersion(FInterchangeCustomVersion::GUID, FInterchangeCustomVersion::LatestVersion, TEXT("InterchangeAssetImportDataVer"));