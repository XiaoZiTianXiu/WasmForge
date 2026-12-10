// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Interface/DefaultPackageReloadHandler.h"

#include "Types/Package/HotReloadPackageArgs.h"
#include "Types/Package/PurgePackageArgs.h"
#include "Utils/PackageSandboxUtils.h"

namespace UE::FileSandboxCore
{
void FDefaultPackageReloadHandler::PurgePackages(const FPurgePackageArgs& InArgs)
{
	FileSandboxCore::PurgePackages(InArgs.PackageNames);
}

void FDefaultPackageReloadHandler::HotReloadPackages(const FHotReloadPackageArgs& InArgs)
{
	FileSandboxCore::HotReloadPackages(InArgs.PackageNames);
}
}
