// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
 
#pragma once
 
#include "TestDriver.h"
 
struct FTickForTime : public FTestPipeline::FStep
{
public:
	FTickForTime(const FTimespan InTimeToWaitMilliseconds)
		: TimeToWaitMilliseconds(InTimeToWaitMilliseconds)
	{
	}
 
	virtual EContinuance Tick(const IOnlineServicesPtr& OnlineSubsystem) override
	{
		double Now = FPlatformTime::Seconds();
 
		if (!bHasSetStartTime)
		{
			bHasSetStartTime = true;
			StartTime = Now;
			return EContinuance::ContinueStepping;
		}
 
		if (FTimespan::FromSeconds(Now - StartTime).GetTicks() >= TimeToWaitMilliseconds.GetTicks())
		{
			return EContinuance::Done;
		}
 
		return EContinuance::ContinueStepping;
	}
 
	virtual ~FTickForTime() = default;
 
protected:
	double StartTime;
	bool bHasSetStartTime = false;
	FTimespan TimeToWaitMilliseconds;
};