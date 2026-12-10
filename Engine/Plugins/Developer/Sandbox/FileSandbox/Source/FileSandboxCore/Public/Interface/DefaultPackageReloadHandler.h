// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPackageReloadHandler.h"

#define UE_API FILESANDBOXCORE_API 

namespace UE::FileSandboxCore
{
/** Default implementation for reloading assets. */
class FDefaultPackageReloadHandler : public IPackageReloadHandler
{
public:
	
	//~ Begin IPackageReloadHandler Interface
	UE_API virtual void PurgePackages(const FPurgePackageArgs& InArgs) override;
	UE_API virtual void HotReloadPackages(const FHotReloadPackageArgs& InArgs) override;
	//~ End IPackageReloadHandler Interface
};
}

#undef UE_API
