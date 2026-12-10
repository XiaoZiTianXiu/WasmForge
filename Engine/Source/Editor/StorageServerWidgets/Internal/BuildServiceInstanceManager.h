// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

#define UE_API STORAGESERVERWIDGETS_API

namespace UE::Zen::Build { class FBuildServiceInstance; }

namespace UE::Zen::Build
{

class FServiceInstanceManager
{
public:
	UE_API TSharedPtr<FBuildServiceInstance> GetBuildServiceInstance() const;
private:
	mutable TSharedPtr<FBuildServiceInstance> CurrentInstance;
};

} // namespace UE::StorageService::Build

#undef UE_API
