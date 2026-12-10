// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ITextureShareContext.h"

/**
 * TextureShare context for implementing nDisplay integration
 */
class ITextureShareDisplayClusterContext
	: public ITextureShareContext
{
public:
	virtual ~ITextureShareDisplayClusterContext() = default;

	/** A quick and dirty way to determine which TS data (sub)class this is. */
	virtual FName GetRTTI() const { return TEXT("TextureShareDisplayCluster"); }
};
