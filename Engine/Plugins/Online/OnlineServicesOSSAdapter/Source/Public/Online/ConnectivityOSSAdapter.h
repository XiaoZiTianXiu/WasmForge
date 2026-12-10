// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/ConnectivityCommon.h"

namespace UE::Online {

class FConnectivityOSSAdapter : public FConnectivityCommon
{
public:
	using Super = FConnectivityCommon;

	using FConnectivityCommon::FConnectivityCommon;

	// IOnlineComponent
	virtual void PostInitialize() override;
	virtual void PreShutdown() override;

	// IConnectivity
	virtual TOnlineResult<FGetConnectionStatus> GetConnectionStatus(FGetConnectionStatus::Params&& Params) override;

protected:
	FDelegateHandle OnConnectionStatusChangedHandle;
	TMap<FString, EOnlineServicesConnectionStatus> CurrentStatus;
};

/* UE::Online */ }
