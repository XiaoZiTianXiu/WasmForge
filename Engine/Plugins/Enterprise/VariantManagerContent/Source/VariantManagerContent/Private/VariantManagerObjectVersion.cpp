// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariantManagerObjectVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FVariantManagerObjectVersion::GUID(0x24BB7AF3, 0x56464F83, 0x1F2F2DC2, 0x49AD96FF);

// Register the custom version with core
FCustomVersionRegistration GRegisterVariantManagerCustomVersion(FVariantManagerObjectVersion::GUID, FVariantManagerObjectVersion::LatestVersion, TEXT("VariantManagerObjectVer"));