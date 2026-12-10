// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDShadeMaterialTranslator.h"

#if USE_USD_SDK

#include "USDIncludesStart.h"
#include "pxr/pxr.h"
#include "USDIncludesEnd.h"

class FMaterialXUsdShadeMaterialTranslator : public FUsdShadeMaterialTranslator
{
	using Super = FUsdShadeMaterialTranslator;

public:
	using FUsdShadeMaterialTranslator::FUsdShadeMaterialTranslator;

	USDSCHEMAS_API virtual void CreateAssets() override;
};

#endif	  // #if USE_USD_SDK
