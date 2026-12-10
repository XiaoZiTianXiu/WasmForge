// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#include "TelemetryUtils.h"
#include "TelemetryRouter.h"

IMPLEMENT_MODULE( FTelemetryUtils, TelemetryUtils );

FTelemetryUtils::FTelemetryUtils()
{
}

FTelemetryUtils::~FTelemetryUtils()
{
}

void FTelemetryUtils::StartupModule()
{
    Router = MakeUnique<FTelemetryRouter>();
}

void FTelemetryUtils::ShutdownModule()
{
    Router.Reset();
}
