// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SuspendCounter.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Sequencer
{
/** Increments FSuspendCounter for the lifetime of the instance.*/
class FScopedSuspension : public FNoncopyable
{
public:
	
	explicit FScopedSuspension(FSuspendCounter& InCounter UE_LIFETIMEBOUND)
		: Counter(&InCounter)
	{
		Counter->Increment();
	}
	
	FScopedSuspension(FScopedSuspension&& InOther)
		: Counter(InOther.Counter)
	{
		InOther.Counter = nullptr;
	}
	
	~FScopedSuspension()
	{
		if (Counter)
		{
			Counter->Decrement();
		}
	}
	
private:
	
	FSuspendCounter* Counter;
};
}

