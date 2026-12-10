// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RHIResources.h"

class  FXRRenderBridge : public FRHICustomPresent
{
public:

	FXRRenderBridge() {}

	// virtual methods from FRHICustomPresent

	virtual void OnBackBufferResize() override {}

	virtual bool NeedsNativePresent() override
	{
		return true;
	}
};
