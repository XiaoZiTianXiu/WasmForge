// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LayeringUncookedOnlyTypes.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodes/UAFMakeAndCacheAdditivePoseNode.h"

#define UE_API UAFLAYERINGUNCOOKEDONLY_API

class UScriptStruct;

namespace UE::UAF::LayeringEditor
{
	struct FUAFLayeringEditorUtils
	{
		static UE_API FText GetAdditiveCounterpartLabel(EUAFMakeDynamicAdditivePoseRole LayerRole);
		static UE_API FText GetAdditiveCounterpartToolTip(EUAFMakeDynamicAdditivePoseRole LayerRole);
		static UE_API bool IsProviderSupportedOnLayer(Layering::ESupportedLayers SupportedLayers, bool bIsBaseLayer);

		/**
		 * Whether a provider of InProviderType can sit on a layer.
		 * The base layer has no blend provider.
		 * Otherwise the provider's GetSupportedLayers decides.
		 */
		static UE_API bool IsProviderTypeSupportedOnLayer(TNonNullPtr<const UScriptStruct> InProviderType, bool bIsBaseLayer);

		/**
		 * Whether the layer stack's provider picker offers InProviderType for a layer.
		 * The picker offers concrete types derived from InProviderBaseType that are not Hidden and that the layer supports.
		 * Returns false for a null InProviderType.
		 */
		static UE_API bool IsProviderTypeOfferedOnLayer(const UScriptStruct* InProviderType, TNonNullPtr<const UScriptStruct> InProviderBaseType, bool bIsBaseLayer);
	};
}

#undef UE_API
