// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ActorActionUtility.h"
#include "ControlRigAssetReference.h"
#include "ControlRigActionUtility.generated.h"

struct FAssetData;

/**
 * An actor action utility for Control Rigs that can target individual rig assets. A class in SupportedClasses matches
 * every rig of that class, which cannot single out a Blueprint Independent rig: its instances are all UControlRig or
 * UModularRig. SupportedRigs names the assets instead.
 *
 * SupportedClasses defaults to UControlRig, so the action passes the data validation that requires it to be
 * set, and is offered for every rig until SupportedRigs narrows it down.
 */
UCLASS(Abstract, Blueprintable)
class UControlRigActionUtility : public UActorActionUtility
{
	GENERATED_BODY()

public:

	UControlRigActionUtility();

	/**
	 * Control Rig Blueprints or Blueprint Independent Control Rigs this action is offered for. When set, the action is
	 * offered only for these rigs and SupportedClasses is not used to match.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Assets")
	TArray<FControlRigAssetSoftReference> SupportedRigs;

	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	/** Reads SupportedRigs from the asset registry tags of a utility Blueprint, which does not need to be loaded. */
	static TArray<FSoftObjectPath> GetSupportedRigPaths(const FAssetData& InUtilityAsset);

private:

	static const FName SupportedRigsTagName;
};
