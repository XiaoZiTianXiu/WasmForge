// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Build.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"



class FTimeWaitableSignal
{
public:
	FTimeWaitableSignal() : Event(FPlatformProcess::GetSynchEventFromPool(true))
	{ }

	~FTimeWaitableSignal()
	{
		Event->Trigger();
		FPlatformProcess::ReturnSynchEventToPool(Event);
	}

	void Wait()
	{
		Event->Wait();
	}

	void WaitAndReset()
	{
		Wait();
		Reset();
	}

	void Signal()
	{
		Event->Trigger();
	}

	void Reset()
	{
		Event->Reset();
	}

	bool IsSignaled()
	{
		return Event->Wait(0);
	}

	bool WaitTimeout(int32 MilliSeconds)
	{
		return Event->Wait(FTimespan::FromMilliseconds(MilliSeconds));
	}

	bool WaitTimeoutAndReset(int32 MilliSeconds)
	{
		if (MilliSeconds <= 0)
		{
			WaitAndReset();
			return true;
		}
		else
		{
			bool bGot = Event->Wait(FTimespan::FromMilliseconds(MilliSeconds));
			if (bGot)
			{
				Event->Reset();
			}
			return bGot;
		}
	}

private:
	FEvent* Event;

};
