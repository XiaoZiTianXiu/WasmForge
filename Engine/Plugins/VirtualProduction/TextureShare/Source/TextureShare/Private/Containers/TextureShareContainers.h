// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "Containers/TextureShareEnums.h"
#include "Containers/TextureShareContainers_Views.h"
#include "Containers/TextureShareContainers_Color.h"

/**
 * Data from TextureShareObject sent to proxy
 */
struct FTextureShareData
{
public:
	const FTextureShareCoreResourceRequest* FindResourceRequest(const FTextureShareCoreResourceDesc& InResourceDesc) const
	{
		for (const FTextureShareCoreObjectData& ObjectDataIt : ReceivedObjectsData)
		{
			if (const FTextureShareCoreResourceRequest* ExistResourceRequest = ObjectDataIt.Data.ResourceRequests.FindByEqualsFunc(InResourceDesc))
			{
				return ExistResourceRequest;
			}
		}

		return nullptr;
	}

public:
	// Map from UE stereoscopic pass to FTextureShareViewportDesc
	FTextureShareViewsData Views;

	// Saved local data from game thread
	FTextureShareCoreData ObjectData;

	// Saved received data from game thread
	TArray<FTextureShareCoreObjectData> ReceivedObjectsData;
};
