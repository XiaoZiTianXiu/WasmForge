// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Device/Mem/Device_Mem.h"

#define UE_API TEXTUREGRAPHENGINE_API

class Device_MemCM : public Device_Mem
{
public:
									UE_API Device_MemCM();
	UE_API virtual							~Device_MemCM() override;

	virtual FString					Name() const override { return "Device_MemCM"; }
	UE_API virtual void					Update(float Delta) override;

	//////////////////////////////////////////////////////////////////////////
	/// Static functions
	//////////////////////////////////////////////////////////////////////////
	static UE_API Device_MemCM*			Get();
};

#undef UE_API
