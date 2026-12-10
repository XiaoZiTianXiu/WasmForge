// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"

namespace UE::AssetProvenance::UAssetProvenanceDetail
{
/** Queued asset-path updates waiting for the open edit to reconcile them into its tracked manifest. @see FUnrealAssetProvenance::TryBeginEdit. */
struct FActiveEditScopeData
{
	TArray<FUnrealAssetInfo> PendingMoves;
};
}
