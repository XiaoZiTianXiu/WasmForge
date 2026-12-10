// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

#define UE_API STORAGESERVERWIDGETS_API

namespace UE::Zen { class FZenServiceInstance; }

namespace UE::Zen
{

class FServiceInstanceManager
{
public:
	UE_API TSharedPtr<FZenServiceInstance> GetZenServiceInstance() const;
private:
	mutable uint16 CurrentPort = 0;
	mutable TSharedPtr<FZenServiceInstance> CurrentInstance;
};

} // namespace UE::Zen

#undef UE_API
