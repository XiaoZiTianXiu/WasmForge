// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "UObject/PackageTrailer.h"

class FPackagePath;

namespace UE::Virtualization
{

TArray<TPair<FString, UE::FPackageTrailer>> LoadPackageTrailerFromArgs(const TArray<FString>& Args);

void LogPackageTrailerLoadingError(const FPackagePath& Path);
void LogPackageTrailerLoadingError(const FString& Path);

} //namespace UE::Virtualization
