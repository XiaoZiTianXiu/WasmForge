// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/SavePackageUtilitiesCommandlet.h"

#include "CoreGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SavePackageUtilitiesCommandlet)

USavePackageUtilitiesCommandlet::USavePackageUtilitiesCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

int32 USavePackageUtilitiesCommandlet::Main(const FString& Params)
{
	UE_LOGF(LogCore, Error, "SavePackageUtilitiesCommandlet is no longer needed. Contact Epic if you need this functionality.");
	return 0;
}
