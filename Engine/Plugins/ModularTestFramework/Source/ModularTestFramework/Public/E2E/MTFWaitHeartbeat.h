// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Periodic liveness lines for blocking wait loops where neither Slate nor FTSTicker runs; the log write is the only live channel there.
class FMTFWaitHeartbeat
{
public:
	// A cap <= 0 declares the wait unbounded; callers must map their own "wait forever" sentinel onto it.
	MODULARTESTFRAMEWORK_API FMTFWaitHeartbeat(FStringView InWaitLabel, double InCapSeconds, double NowSeconds);

	// True when this call emitted a line.
	MODULARTESTFRAMEWORK_API bool Tick(double NowSeconds);

private:
	static constexpr double FirstEmitSeconds = 10.0;
	static constexpr double RepeatSeconds = 30.0;
	// Under this a heartbeat would land within seconds of the timeout log that already reports the same wait.
	static constexpr double MinInstrumentedCapSeconds = 30.0;

	FString WaitLabel;
	double CapSeconds = 0.0;
	double StartSeconds = 0.0;
	double NextEmitSeconds = 0.0;
	bool bEnabled = false;
};
