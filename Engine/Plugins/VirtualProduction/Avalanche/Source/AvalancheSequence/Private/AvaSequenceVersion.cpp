// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaSequenceVersion.h"
#include "Serialization/CustomVersion.h"

const FGuid FAvaSequenceVersion::GUID(0xD3B4C40C, 0xD15A4DA1, 0xADF25940, 0xB2C65167);

FCustomVersionRegistration GRegisterAvaSequenceVersion(FAvaSequenceVersion::GUID
	, FAvaSequenceVersion::LatestVersion
	, TEXT("AvalancheSequenceVersion"));
