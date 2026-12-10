// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#define UE_API METAHUMANCORETECHLIB_API


/** Version for TitanLib  */
struct FMetaHumanCoreTechLibVersion
{
	/** Returns the Titan Lib version as a string */
	static UE_API FString GetMetaHumanCoreTechLibVersionString();
};

#undef UE_API
