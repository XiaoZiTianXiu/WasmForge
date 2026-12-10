// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"

class FSharedBuffer;
struct FRehydrationInfo;

namespace UE::Virtualization
{

enum class ERehydrationOptions : uint32;
struct FRehydrationResult;

/** This version will rehydrate a package and replace it on disk */
void RehydratePackages(TConstArrayView<FString> PackagePaths, ERehydrationOptions Options, FRehydrationResult& OutResult);

/** This version will rehydrate a package but to a memory buffer, the original package on disk will remain untouched */
void RehydratePackages(TConstArrayView<FString> PackagePaths, uint64 PaddingAlignment, TArray<FText>& OutErrors, TArray<FSharedBuffer>& OutPackages, TArray<FRehydrationInfo>* OutInfo);

} // namespace UE::Virtualization
