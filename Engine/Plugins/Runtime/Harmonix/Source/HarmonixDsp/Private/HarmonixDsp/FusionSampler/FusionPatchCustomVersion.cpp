// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "FusionPatchCustomVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FFusionPatchCustomVersion::GUID(TEXT("4588AE1F-FC5B-4510-8703-A79221038375"));

FCustomVersionRegistration GRegisterFusionPatchCustomVersion(FFusionPatchCustomVersion::GUID, FFusionPatchCustomVersion::LatestVersion, TEXT("FusionPatchVer"));