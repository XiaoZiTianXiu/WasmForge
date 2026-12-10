// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLinkOAuthHandle.h"
#include "StructUtils/InstancedStruct.h"
#include "DataLinkOAuthInstance.generated.h"

USTRUCT()
struct FDataLinkNodeOAuthInstance
{
	GENERATED_BODY()

	DATALINKOAUTH_API ~FDataLinkNodeOAuthInstance();

	void StopListening();

	FDataLinkOAuthHandle ListenHandle;

	UPROPERTY()
	int32 ListenPort = 0;

	UPROPERTY()
	FInstancedStruct SharedData;
};
