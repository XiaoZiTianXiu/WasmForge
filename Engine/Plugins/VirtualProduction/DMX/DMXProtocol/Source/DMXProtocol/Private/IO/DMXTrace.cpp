// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IO/DMXTrace.h"

#include "IO/DMXConflictMonitor.h"
#include "DMXStats.h"


DECLARE_CYCLE_STAT(TEXT("DMX Trace"), STAT_DMXTrace, STATGROUP_DMX);


#if WITH_EDITOR
namespace UE::DMX
{
	namespace Private::Trace
	{
		FDMXScopedSendDMXTrace::FDMXScopedSendDMXTrace(const FName& InUser)
			: User(InUser)
		{
			SCOPE_CYCLE_COUNTER(STAT_DMXTrace);

			if (FDMXConflictMonitor* ConflictMonitor = FDMXConflictMonitor::Get())
			{
				ConflictMonitor->TraceUser(User);
			}
		}

		FDMXScopedSendDMXTrace::~FDMXScopedSendDMXTrace()
		{
			if (FDMXConflictMonitor* ConflictMonitor = FDMXConflictMonitor::Get())
			{
				ConflictMonitor->PopTrace(User);
			}
		}
	}
}
#endif // WITH_EDITOR
