// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/Resource/TextureShareResourceSyncStep.h"

/**
 * Resource descriptor constructor
 */
struct FTextureShareResourceDesc
	: public FTextureShareCoreResourceDesc
{
public:
	FTextureShareResourceDesc(const wchar_t* InResourceName, const ETextureShareTextureOp InOperationType = ETextureShareTextureOp::Read, const ETextureShareEyeType InEyeType = ETextureShareEyeType::Default)
		: FTextureShareCoreResourceDesc(
			InResourceName,
			InEyeType,
			InOperationType,
			TextureShareResourceSyncStepHelper::GeSyncStep(InResourceName, InOperationType))
	{ }
};
