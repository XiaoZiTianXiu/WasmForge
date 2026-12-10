// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::AssetProvenance { struct FUnrealActionData; }

/** What every action builder does identically, whichever action it is building. */
namespace UE::AssetProvenance::UnrealActionDataUtils
{
/**
 * Records InData under InIdentifier, or under InData's own struct name where the caller named nothing.
 *
 * Shared because working out the identifier is the only part of a builder's setters with a decision in it, and two
 * builders making that decision differently would mean the same struct reaching a manifest under two names.
 *
 * @param InIdentifier May be empty. An empty struct records nothing and is reported rather than stored, since without an
 * identifier there would be no name to store it under either. An identifier differing from one already recorded only in
 * case names that same entry, which is reported and ensures rather than quietly replacing it.
 * @return The identifier the data was recorded under, or unset if nothing was recorded.
 */
ASSETPROVENANCE_API TOptional<FString> AddCustomData(FUnrealActionData& InOutActionData, FInstancedStruct InData, FString InIdentifier);
}
