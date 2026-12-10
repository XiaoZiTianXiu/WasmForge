// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"
#include "SandboxPackageReloadPhase.h"

class FName;

namespace UE::FileSandboxCore
{
/** 
 * Arguments for hot reloading packages.
 * @see IPackageReloadHandler
 */
struct FHotReloadPackageArgs
{
	/** Provides context for why the packages are being reloaded. */
	ESandboxPackageReloadPhase Phase;
	
	/** The package names being reloaded. */
	TConstArrayView<FName> PackageNames;

	explicit FHotReloadPackageArgs(ESandboxPackageReloadPhase Phase, const TConstArrayView<FName>& PackageNames)
		: Phase(Phase)
		, PackageNames(PackageNames)
	{}
};
}
