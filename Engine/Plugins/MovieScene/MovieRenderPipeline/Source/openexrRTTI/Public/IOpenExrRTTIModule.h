// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Modules/ModuleInterface.h"
#include "Containers/Map.h"
#include "Misc/StringFormatArg.h"
#include "Containers/UnrealString.h"

THIRD_PARTY_INCLUDES_START
#include "OpenEXR/ImfHeader.h"
THIRD_PARTY_INCLUDES_END


class IOpenExrRTTIModule : public IModuleInterface
{
public:
	virtual void AddFileMetadata(const TMap<FString, FStringFormatArg>& InMetadata, Imf::Header& InHeader) = 0;
};
