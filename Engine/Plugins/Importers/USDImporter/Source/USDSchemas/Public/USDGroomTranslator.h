// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if USE_USD_SDK && WITH_EDITOR

#include "USDGeometryCacheTranslator.h"

class FUsdGroomTranslator : public FUsdGeometryCacheTranslator
{
public:
	using Super = FUsdGeometryCacheTranslator;
	using FUsdGeometryCacheTranslator::FUsdGeometryCacheTranslator;

	USDSCHEMAS_API virtual void CreateAssets() override;

	USDSCHEMAS_API virtual USceneComponent* CreateComponents() override;
	USDSCHEMAS_API virtual void UpdateComponents(USceneComponent* SceneComponent) override;

	USDSCHEMAS_API virtual bool CollapsesChildren(ECollapsingType CollapsingType) const override;
	USDSCHEMAS_API virtual bool CanBeCollapsed(ECollapsingType CollapsingType) const override;

	USDSCHEMAS_API virtual TSet<UE::FSdfPath> CollectAuxiliaryPrims() const override;

private:
	USDSCHEMAS_API bool IsGroomPrim() const;
};

#endif	  // #if USE_USD_SDK
