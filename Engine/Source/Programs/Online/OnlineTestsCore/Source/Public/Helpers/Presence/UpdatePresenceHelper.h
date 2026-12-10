// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AsyncTestStep.h"
#include "Online/Presence.h"
#include "OnlineCatchHelper.h"

using namespace UE::Online;
class FUpdatePresenceHelper : public FAsyncTestStep
{
public:
	FUpdatePresenceHelper(FAccountId InLocalAccountId, TSharedRef<FUserPresence> InPresence)
		: LocalAccountId(InLocalAccountId)
		, Presence(InPresence)
	{

	}

	virtual void Run(FAsyncStepResult Promise, const IOnlineServicesPtr& Services) override
	{
		IPresencePtr PresencePtr = Services->GetPresenceInterface();
		PresencePtr->UpdatePresence({ LocalAccountId, Presence })
		.OnComplete([this, Promise](const TOnlineResult<FUpdatePresence> Result) mutable
		{
			CHECK_OP(Result);
			Promise->SetValue(true);
		});
	}

protected:
	FAccountId LocalAccountId;
	TSharedRef<FUserPresence> Presence;
};