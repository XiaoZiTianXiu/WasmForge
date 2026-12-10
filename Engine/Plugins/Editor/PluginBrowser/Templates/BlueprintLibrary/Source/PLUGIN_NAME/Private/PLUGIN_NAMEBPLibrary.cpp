// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PLUGIN_NAMEBPLibrary.h"
#include "PLUGIN_NAME.h"

UPLUGIN_NAMEBPLibrary::UPLUGIN_NAMEBPLibrary(const FObjectInitializer& ObjectInitializer)
: Super(ObjectInitializer)
{

}

float UPLUGIN_NAMEBPLibrary::PLUGIN_NAMESampleFunction(float Param)
{
	return -1;
}

