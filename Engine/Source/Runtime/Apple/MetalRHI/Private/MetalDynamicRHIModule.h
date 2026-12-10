// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*==============================================================================
	MetalDynamicRHIModule.h: Metal Dynamic RHI Module Class.
==============================================================================*/

#pragma once

#include "DynamicRHI.h"

//------------------------------------------------------------------------------

#pragma mark - Metal Dynamic RHI Module Class


class FMetalDynamicRHIModule : public IDynamicRHIModule
{
public:
	virtual bool IsSupported() override final;

	virtual FDynamicRHI* CreateRHI(ERHIFeatureLevel::Type RequestedFeatureLevel = ERHIFeatureLevel::Num) override final;
};
