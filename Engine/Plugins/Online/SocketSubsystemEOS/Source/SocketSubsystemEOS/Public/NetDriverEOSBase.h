// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NetDriverEOS.h"
#include "NetDriverEOSBase.generated.h"

class ISocketSubsystem;

UCLASS(Transient, Config=Engine)
class UE_DEPRECATED(5.6, "UNetDriverEOSBase is deprecated, please use UNetDriverEOS") SOCKETSUBSYSTEMEOS_API UNetDriverEOSBase
	: public UNetDriverEOS
{
	GENERATED_BODY()

public:
};
