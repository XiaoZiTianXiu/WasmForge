// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DirectLinkEndpoint.h"
#include "DirectLink/DatasmithFacadeEndpointObserver.h"


class FDatasmithFacadeEndpointObserverImpl : public DirectLink::IEndpointObserver
{
public:
	virtual void OnStateChanged(const DirectLink::FRawInfo& RawInfo) override
	{
		if (OnStateChangedPtr)
		{
			// The new pointer will be owned by the C# wrapper.
			OnStateChangedPtr(new FDatasmithFacadeRawInfo(RawInfo));
		}
	}

	void RegisterOnStateChangedDelegate(FDatasmithFacadeEndpointObserver::OnStateChangedDelegate InOnStateChangedDelegate)
	{
		if (ensure(!OnStateChangedPtr))
		{
			OnStateChangedPtr = InOnStateChangedDelegate;
		}
	}

	void UnregisterOnStateChangedDelegate(FDatasmithFacadeEndpointObserver::OnStateChangedDelegate InOnStateChangedDelegate)
	{
		if (ensure(OnStateChangedPtr == InOnStateChangedDelegate))
		{
			OnStateChangedPtr = nullptr;
		}
	}

private:
	FDatasmithFacadeEndpointObserver::OnStateChangedDelegate OnStateChangedPtr;
};