// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//
// GDK based implementation of the net driver
//

#pragma once
#include "IpNetDriver.h"
#include "GDKNetDriver.generated.h"


UCLASS( transient, config=Engine )
class UGDKNetDriver : public UIpNetDriver
{
	GENERATED_UCLASS_BODY()

	virtual int GetClientPort() override;
};
