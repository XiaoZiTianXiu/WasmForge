// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/AdderRef.h"
#include "UObject/StrongObjectPtrTemplates.h"

#include "CustomizableObjectExternalAssetCollector.generated.h"

struct FSoftObjectPath;

/** 
 * Allow a CustomizableObject extension type to declare extra assets that need to be loaded. 
 *
 * Note, the assets collected will not be available until the end of the update.
 */
USTRUCT()
struct FCustomizableObjectExternalAssetCollector
{
	GENERATED_BODY()

	virtual ~FCustomizableObjectExternalAssetCollector() = default;

	/** Collects the assets that must be loaded for the update. */
	virtual void CollectAssets(TAdderReserverRef<FSoftObjectPath> Adder) const 
	{
	}
	
	void CollectObjects() const
	{
		FCustomizableObjectExternalAssetCollector* This = const_cast<FCustomizableObjectExternalAssetCollector*>(this);
		CollectObjects(This->StrongObjects);
	}
	
	virtual void CollectObjects(TArray<TStrongObjectPtr<UObject>>& Objects) const
	{
	}
	
	TArray<TStrongObjectPtr<UObject>> StrongObjects;
};
