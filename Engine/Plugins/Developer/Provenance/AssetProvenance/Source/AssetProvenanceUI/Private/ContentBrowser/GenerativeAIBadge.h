// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"

namespace UE::AssetProvenanceUI
{
/**
 * Marks assets in the content browser whose provenance records a generative AI model doing some of the work, while
 * AssetProvenance.ShowGenerativeAIBadge is on. @see AssetProvenance::GenerativeAIAssetUtils::RecordsGenerativeAI
 *
 * Registered for as long as this exists, whatever the variable says, so that turning it on shows the badge on tiles
 * already on screen rather than only on ones built afterwards.
 */
class FGenerativeAIBadge
{
public:

	FGenerativeAIBadge();
	~FGenerativeAIBadge();

	FGenerativeAIBadge(const FGenerativeAIBadge&) = delete;
	FGenerativeAIBadge& operator=(const FGenerativeAIBadge&) = delete;

private:

	FDelegateHandle ExtraStateGeneratorHandle;
};
}
