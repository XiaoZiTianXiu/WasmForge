// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "Containers/AdderRef.h"

#include "CustomizableObjectUserDataAssetCollector.generated.h"

struct FSoftObjectPath;

UINTERFACE(MinimalAPI)
class UCustomizableObjectUserDataAssetCollector : public UInterface
{
	GENERATED_BODY()
};

/** 
 * Allows UserData to declare extra assets that need to be loaded. 
 *
 * Currenly only UserData provided with the MutableAssetUserData extension type will collect assets.
 * 
 * Note, the assets collected will not be available until the end of the update.
 */
class ICustomizableObjectUserDataAssetCollector
{
	GENERATED_BODY()

public:
	virtual void CollectAssets(TAdderReserverRef<FSoftObjectPath> Adder) const = 0;
};
