// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/LayeringEditorUtils.h"

#include "Layers/UAFLayerBlendProviderBase.h"
#include "Layers/UAFLayerContentProviderBase.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Class.h"

#define LOCTEXT_NAMESPACE "LayeringEditorUtils"

namespace UE::UAF::LayeringEditor
{
	bool FUAFLayeringEditorUtils::IsProviderSupportedOnLayer(const Layering::ESupportedLayers SupportedLayers, const bool bIsBaseLayer)
	{
		switch (SupportedLayers)
		{
		case Layering::ESupportedLayers::BaseLayerOnly:
			return bIsBaseLayer;

		case Layering::ESupportedLayers::AllLayersExceptBase:
			return !bIsBaseLayer;

		case Layering::ESupportedLayers::AllLayers:
		default:
			return true;
		}
	}

	bool FUAFLayeringEditorUtils::IsProviderTypeSupportedOnLayer(const TNonNullPtr<const UScriptStruct> InProviderType, const bool bIsBaseLayer)
	{
		if (InProviderType->IsChildOf(FUAFLayerBlendProviderBase::StaticStruct()))
		{
			if (bIsBaseLayer)
			{
				return false;
			}

			TInstancedStruct<FUAFLayerBlendProviderBase> BlendProvider;
			BlendProvider.InitializeAsScriptStruct(InProviderType);
			return IsProviderSupportedOnLayer(BlendProvider.Get().GetSupportedLayers(), bIsBaseLayer);
		}

		if (InProviderType->IsChildOf(FUAFLayerContentProviderBase::StaticStruct()))
		{
			TInstancedStruct<FUAFLayerContentProviderBase> ContentProvider;
			ContentProvider.InitializeAsScriptStruct(InProviderType);
			return IsProviderSupportedOnLayer(ContentProvider.Get().GetSupportedLayers(), bIsBaseLayer);
		}

		return true;
	}

	bool FUAFLayeringEditorUtils::IsProviderTypeOfferedOnLayer(const UScriptStruct* InProviderType, const TNonNullPtr<const UScriptStruct> InProviderBaseType, const bool bIsBaseLayer)
	{
		// A reload can leave the old version of a provider type behind.
		if (InProviderType == nullptr || InProviderType == InProviderBaseType || !InProviderType->IsChildOf(InProviderBaseType)
			|| InProviderType->HasMetaData(TEXT("Hidden")) || (InProviderType->StructFlags & STRUCT_NewerVersionExists) != 0)
		{
			return false;
		}

		return IsProviderTypeSupportedOnLayer(InProviderType, bIsBaseLayer);
	}

	FText FUAFLayeringEditorUtils::GetAdditiveCounterpartLabel(const EUAFMakeDynamicAdditivePoseRole LayerRole)
	{
		return LayerRole == EUAFMakeDynamicAdditivePoseRole::Source
			? LOCTEXT("AdditiveCounterpartBaseLabel", "Base Input Pose")
			: LOCTEXT("AdditiveCounterpartSourceLabel", "Source Input Pose");
	}

	FText FUAFLayeringEditorUtils::GetAdditiveCounterpartToolTip(const EUAFMakeDynamicAdditivePoseRole LayerRole)
	{
		return LayerRole == EUAFMakeDynamicAdditivePoseRole::Source
			? LOCTEXT("AdditiveCounterpartBaseToolTip", "The cached pose supplies the Base. This layer is the Source. Additive = This Layer − Base.")
			: LOCTEXT("AdditiveCounterpartSourceToolTip", "The cached pose supplies the Source. This layer is the Base. Additive = Source − This Layer.");
	}
}

#undef LOCTEXT_NAMESPACE
