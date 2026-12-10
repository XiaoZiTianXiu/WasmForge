// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDShadeMaterialTranslator.h"

#include "Custom/MaterialXUSDShadeMaterialTranslator.h"

#if USE_USD_SDK && WITH_EDITOR

#include "USDIncludesStart.h"
#include "pxr/pxr.h"
#include "USDIncludesEnd.h"

class FMdlUsdShadeMaterialTranslator : public FMaterialXUsdShadeMaterialTranslator
{
	using Super = FMaterialXUsdShadeMaterialTranslator;

public:
	using FMaterialXUsdShadeMaterialTranslator::FMaterialXUsdShadeMaterialTranslator;

	virtual void CreateAssets() override;
};

#endif	  // #if USE_USD_SDK && WITH_EDITOR
