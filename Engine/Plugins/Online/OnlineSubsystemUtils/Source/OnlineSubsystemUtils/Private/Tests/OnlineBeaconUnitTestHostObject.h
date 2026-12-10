// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineBeaconHostObject.h"

#include "OnlineBeaconUnitTestHostObject.generated.h"

UCLASS(transient, notplaceable)
class AOnlineBeaconUnitTestHostObject : public AOnlineBeaconHostObject
{
	GENERATED_UCLASS_BODY()

	virtual bool IsEditorOnly() const override
	{
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

public:
	//~ Begin AOnlineBeaconHostObject Interface
	virtual void OnClientConnected(AOnlineBeaconClient* NewClientActor, UNetConnection* ClientConnection) override;
	virtual void NotifyClientDisconnected(AOnlineBeaconClient* LeavingClientActor) override;
	//~ End AOnlineBeaconHostObject Interface

#endif /* WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR */
};
