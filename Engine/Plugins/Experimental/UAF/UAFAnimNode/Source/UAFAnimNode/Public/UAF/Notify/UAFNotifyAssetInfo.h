// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AnimMetaData.h"

#include "UAFNotifyAssetInfo.generated.h"

class UAnimationAsset;
class UAnimSequenceBase;

#define UE_API UAFANIMNODE_API

/** Marks an animation asset whose players need an implicit notify injection site. Added and removed by UUAFSpawnModifierNotifyState. */
UCLASS(MinimalAPI, NotEditInlineNew, HideDropdown, CollapseCategories)
class UUAFNotifyAssetInfo : public UAnimMetaData
{
	GENERATED_BODY()

public:
	// Set when a spawn modifier notify state on the asset names no SiteTag.
	UPROPERTY(VisibleAnywhere, Category = "Notify")
	bool bNeedsImplicitInjectionSite = false;
};

namespace UE::UAF::Notify
{
	/** Whether a player of Asset needs an implicit injection site. Reads the UUAFNotifyAssetInfo flag, never the notifies. */
	[[nodiscard]] UE_API bool NeedsImplicitInjectionSite(const UAnimationAsset& Asset);

	/** Scans the notifies of Asset, adds or removes its UUAFNotifyAssetInfo to match, and returns whether it needs a site. */
	UE_API bool UpdateNotifyAssetInfo(UAnimSequenceBase& Asset);
}

#undef UE_API
