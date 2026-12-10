// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Timespan.h"

namespace UGSCore
{

class FTelemetryStopwatch
{
public:
	FTelemetryStopwatch(const FString& InAction, const FString& InProject);
	~FTelemetryStopwatch();

	FTimespan Stop(const FString& InResult);
	FTimespan GetElapsed() const;

private:
	const FString Action;
	const FString Project;
	const FDateTime StartTime;
	FString Result;
	FDateTime EndTime;
};

class FTelemetryWriter
{
public:
	FTelemetryWriter(const FString& InSqlConnectionString, const FString& InLogFileName);
	~FTelemetryWriter();
};

} // namespace UGSCore
