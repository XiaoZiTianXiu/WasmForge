// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MetaHumanCoreTechLibVersion.h"
#include "Misc/EngineVersion.h"

#include "TitanVersion.h"


// Use FEngineVersion parsing features
static const FEngineVersion TitanLibVersionAsEngineVersion = FEngineVersion{ MHCTL_TITAN_MAJOR_VERSION, MHCTL_TITAN_MINOR_VERSION, MHCTL_TITAN_PATCH_VERSION, 0, TEXT("") };

FString FMetaHumanCoreTechLibVersion::GetMetaHumanCoreTechLibVersionString()
{
	return TitanLibVersionAsEngineVersion.ToString(EVersionComponent::Patch);
}

