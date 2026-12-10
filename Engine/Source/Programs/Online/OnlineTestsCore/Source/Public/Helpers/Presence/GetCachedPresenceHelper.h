// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AsyncTestStep.h"
#include "Online/Presence.h"

using namespace UE::Online;
class FGetCachedPresenceHelper : public FAsyncTestStep
{
public:
	FGetCachedPresenceHelper(FAccountId InLocalAccountId, FAccountId InTargetAccountId, TSharedPtr<const FUserPresence>& InOutPresence)
		: LocalAccountId(InLocalAccountId)
		, TargetAccountId(InTargetAccountId)
		, OutPresence(InOutPresence)
	{

	}


	virtual void Run(FAsyncStepResult Promise, const IOnlineServicesPtr& Services) override
	{
		IPresencePtr Presence = Services->GetPresenceInterface();

		TOnlineResult<FGetCachedPresence> Result = Presence->GetCachedPresence({LocalAccountId, TargetAccountId});
		if (!Result.IsOk())
		{
			Promise->SetValue(false);
		}
		else 
		{
			OutPresence = Result.GetOkValue().Presence;
			Promise->SetValue(true);
		}
	}

protected:
	FAccountId LocalAccountId;
	FAccountId TargetAccountId;
	TSharedPtr<const FUserPresence>& OutPresence;
};