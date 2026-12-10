// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Dependencies.

#include "CoreMinimal.h"
#include "RHI.h"
#include "NullRHI.h"

/** Implements the NullDrv module as a dynamic RHI providing module. */
class FNullDynamicRHIModule
	: public IDynamicRHIModule
{
public:

	// IDynamicRHIModule

	virtual bool SupportsDynamicReloading() override { return false; }
	virtual bool IsSupported() override;

	virtual FDynamicRHI* CreateRHI(ERHIFeatureLevel::Type RequestedFeatureLevel = ERHIFeatureLevel::Num) override
	{
		return new FNullDynamicRHI();
	}
};
