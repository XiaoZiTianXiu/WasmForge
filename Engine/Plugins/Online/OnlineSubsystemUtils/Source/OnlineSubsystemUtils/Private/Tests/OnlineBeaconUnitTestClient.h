// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineBeaconClient.h"

#include "OnlineBeaconUnitTestClient.generated.h"

UCLASS(transient, notplaceable)
class AOnlineBeaconUnitTestClient : public AOnlineBeaconClient
{
	GENERATED_UCLASS_BODY()

	virtual bool IsEditorOnly() const override
	{
		return true;
	}

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

	//~ Begin AOnlineBeaconClient Interface
	virtual void OnConnected() override;
	//~ End AOnlineBeaconClient Interface

	//~ Begin OnlineBeacon Interface
	UE_DEPRECATED_OVERRIDE(5.7, "Deprecated - Move to OnFailure(FBeaconFailureContext).")
	virtual void OnFailure() override;
	//~ End OnlineBeacon Interface

#endif /* WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR */
};
