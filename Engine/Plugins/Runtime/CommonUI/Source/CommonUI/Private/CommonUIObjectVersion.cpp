// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CommonUIObjectVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid ECommonUIObjectVersion::Guid = FGuid(0x4288211B, 0x454816C6, 0x1A7667B2, 0x507A2A00);
FCustomVersionRegistration GCommonUIModuleVersion(ECommonUIObjectVersion::Guid, ECommonUIObjectVersion::LatestVersion, TEXT("CommonUI"));