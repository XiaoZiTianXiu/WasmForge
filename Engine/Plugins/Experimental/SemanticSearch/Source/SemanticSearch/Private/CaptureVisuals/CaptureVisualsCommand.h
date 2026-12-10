// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/ThreadSafeCounter.h"
#include "Templates/SharedPointer.h"

namespace UE::SemanticSearch { class IEmbeddingProvider; }

/**
 * Captures each asset in ObjectPaths (SM/SKM → Orbit, Anim → Animation) and saves
 * PNG frames to BaseDir/Asset_N_<name>/. No captioning, embedding, or JSON output.
 * Each asset's completion decrements OutPendingAssets.
 * All increments happen synchronously before this function returns.
 */
void RunCaptureOnly(
	const TArray<FString>&         ObjectPaths,
	const FString&                 BaseDir,
	TSharedRef<FThreadSafeCounter> OutPendingAssets,
	int32                          OrbitNumShots  = 2,
	bool                           bOnlyThumbnail = false);

/**
 * Dispatches the full pipeline (thumbnail + orbit capture, caption, embed, JSON)
 * for each object path in ObjectPaths. Each asset's completion decrements OutPendingAssets.
 * All increments happen synchronously before this function returns, so callers can safely
 * enter a pump loop immediately after: while (OutPendingAssets->GetValue() > 0) { pump... }
 * When bOnlyThumbnail is true, orbit/animation capture is skipped for all asset types and
 * AssetThumbnail is used instead.
 */
void RunCaptureWithCaptions(
	const TArray<FString>&                             ObjectPaths,
	const FString&                                     BaseDir,
	TSharedPtr<UE::SemanticSearch::IEmbeddingProvider> Provider,
	TSharedRef<FThreadSafeCounter>                     OutPendingAssets,
	int32                                              OrbitNumShots  = 2,
	bool                                               bOnlyThumbnail = false);
