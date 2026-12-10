// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

namespace UE::UnrealEd
{
namespace PackageTools_Private
{
DECLARE_MULTICAST_DELEGATE_OneParam(FOnUnloadPackagesDelegate, const TSet<UPackage*> /*PackagesToUnload*/);

/// Broadcast before a given set of packages are unloaded.
UNREALED_API extern FOnUnloadPackagesDelegate OnUnloadPackagesDelegate;

}	 // namespace PackageTools
}	 // namespace UE::UnrealEd
