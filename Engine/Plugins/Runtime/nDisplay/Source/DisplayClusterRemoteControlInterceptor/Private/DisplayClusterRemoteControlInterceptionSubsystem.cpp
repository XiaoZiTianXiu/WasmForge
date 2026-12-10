// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterRemoteControlInterceptionSubsystem.h"

#include "DisplayClusterRemoteControlInterceptor.h"
#include "DisplayClusterRemoteControlInterceptorModule.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DisplayClusterRemoteControlInterceptionSubsystem)

namespace UE::DisplayClusterRemoteControlInterceptor::Private
{
	static const FDisplayClusterRemoteControlInterceptor* GetActiveInterceptor()
	{
		const FDisplayClusterRemoteControlInterceptorModule* Module = FDisplayClusterRemoteControlInterceptorModule::GetPtr();
		return Module ? Module->GetActiveInterceptor() : nullptr;
	}
}

bool UDisplayClusterRemoteControlInterceptionSubsystem::IsRemoteControlInterceptionActive()
{
	return UE::DisplayClusterRemoteControlInterceptor::Private::GetActiveInterceptor() != nullptr;
}

int32 UDisplayClusterRemoteControlInterceptionSubsystem::GetQueuedRemoteControlCommandCount()
{
	const FDisplayClusterRemoteControlInterceptor* Interceptor = UE::DisplayClusterRemoteControlInterceptor::Private::GetActiveInterceptor();
	return Interceptor ? Interceptor->GetNumQueuedCommands() : 0;
}

FDisplayClusterRemoteControlInterceptionCounts UDisplayClusterRemoteControlInterceptionSubsystem::GetRemoteControlInterceptionCounts()
{
	FDisplayClusterRemoteControlInterceptionCounts Counts;
	if (const FDisplayClusterRemoteControlInterceptor* Interceptor = UE::DisplayClusterRemoteControlInterceptor::Private::GetActiveInterceptor())
	{
		Counts.Intercepted = Interceptor->GetNumInterceptedCommands();
		Counts.Sent = Interceptor->GetNumSentCommands();
		Counts.Dropped = Interceptor->GetNumDroppedCommands();
		Counts.Applied = Interceptor->GetNumAppliedCommands();
	}

	return Counts;
}
