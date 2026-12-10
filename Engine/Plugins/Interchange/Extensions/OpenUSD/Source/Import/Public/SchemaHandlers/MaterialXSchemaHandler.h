// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if USE_USD_SDK

#include "SchemaHandlers/MaterialSchemaHandler.h"

#define UE_API INTERCHANGEOPENUSDIMPORT_API

namespace UE::Interchange::USD
{
	class FMaterialXSchemaHandler : public FMaterialSchemaHandler
	{
	public:
		UE_API virtual const FString& GetHandlerName() const override;

		UE_API virtual const TArray<FString>& GetDefaultRenderContexts() const override;

		UE_API virtual bool CanHandlePrim(const UE::FUsdPrim& Prim, const UInterchangeUsdContext& UsdContext) const override;

		UE_API virtual bool OnTranslate(
			const UE::FUsdPrim& Prim,
			FTraversalInfo& TraversalInfo,
			FHandlerAccumulatedInfo& AccumulatedInfo,
			UInterchangeUsdContext& UsdContext
		) override;

		UE_API virtual bool OnGetTexturePayloadData(
			const FString& PayloadKey,
			TOptional<FString>& AlternateTexturePath,
			UInterchangeUsdContext& UsdContext,
			TOptional<UE::Interchange::FImportImage>& InOutPayloadData
		) override;

		UE_API virtual bool OnGetBlockedTexturePayloadData(
			const FString& PayloadKey,
			TOptional<FString>& AlternateTexturePath,
			UInterchangeUsdContext& UsdContext,
			TOptional<UE::Interchange::FImportBlockedImage>& InOutPayloadData
		) override;

	private:
		// MaterialX material prim name (e.g. "M_Bishop_B") -> the UID we rebound that
		// material's translated shader graph node to on the first OnTranslate call that
		// consumed it. After the rebind the node's UID no longer matches the prim name,
		// so subsequent consumers of the same MaterialX material can't find it via
		// GetMaterialXMaterialUid; they look it up here instead and deep-clone off of it
		// for their own pregen target.
		TMap<FString, FString> MaterialPrimNameToRemappedUid;
	};
}

#undef UE_API

#endif	  // USE_USD_SDK