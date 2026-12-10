// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "VPRolesSettings.generated.h"

UCLASS(config=UserVPRoles)
class VPROLES_API UVPRolesUserSettings : public UObject
{
public:
	GENERATED_BODY()

private:
	/**
	 * The machine role(s) in a virtual production context.
	 * @note The role may be override via the command line, "-VPRole=[Role.SubRole1|Role.SubRole2]"
	 */
	UPROPERTY(config)
	FGameplayTagContainer Roles;
	
	/** The files that contain the available VP Roles. */
	UPROPERTY(config)
	TSet<FName> RoleSources;
	
	/** Cached available roles since the list isn't available outside of editor. */
	UPROPERTY(config)
	TArray<FString> CachedRoles;
	
	friend class UVirtualProductionRolesSubsystem;
};
