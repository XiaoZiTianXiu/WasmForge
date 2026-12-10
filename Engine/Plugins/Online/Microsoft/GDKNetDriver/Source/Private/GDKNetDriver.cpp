// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GDKNetDriver.h"
#include "Misc/ConfigCacheIni.h"

UGDKNetDriver::UGDKNetDriver(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

int UGDKNetDriver::GetClientPort()
{
	// GDK requires clients to use the port that was specified in the networking manifest.
	int Port = 0;
	GConfig->GetInt(TEXT("URL"), TEXT("Port"), Port, GEngineIni);
	return Port;
}
