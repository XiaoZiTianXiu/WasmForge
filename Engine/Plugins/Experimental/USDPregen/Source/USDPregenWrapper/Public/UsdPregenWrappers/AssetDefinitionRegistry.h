// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDPregenWrapper.h"

#define UE_API USDPREGENWRAPPER_API

#if USE_USD_SDK
namespace PREGEN_NS
{
	class AssetDefinitionRegistry;
}
#endif	  // #if USE_USD_SDK

namespace UE::UsdPregen
{
	class FExtAssetDefinition;

	class FAssetDefinitionRegistry
	{
	public:

#if USE_USD_SDK
		UE_API explicit FAssetDefinitionRegistry(PREGEN_NS::AssetDefinitionRegistry* InRegistry);

		UE_API operator PREGEN_NS::AssetDefinitionRegistry* ();
		UE_API operator const PREGEN_NS::AssetDefinitionRegistry* () const;
#endif	  // #if USE_USD_SDK

	public:
		UE_API static FAssetDefinitionRegistry GetInstance();

		UE_API FExtAssetDefinition GetDefinition(const FString& UniqueId) const;

#if USE_USD_SDK
	private:
		const PREGEN_NS::AssetDefinitionRegistry* PregenRegistry = nullptr;
#endif
	};
}	 // namespace UE::UsdPregen

#undef UE_API