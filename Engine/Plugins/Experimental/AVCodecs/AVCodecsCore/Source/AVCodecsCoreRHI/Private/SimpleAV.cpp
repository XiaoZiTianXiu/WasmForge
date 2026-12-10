// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleAV.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SimpleAV)

EAVPreset USimpleAVHelper::ConvertPreset(ESimpleAVPreset From)
{
	switch (From)
	{
	case ESimpleAVPreset::UltraLowQuality:
		return EAVPreset::UltraLowQuality;
	case ESimpleAVPreset::LowQuality:
		return EAVPreset::LowQuality;
	case ESimpleAVPreset::HighQuality:
		return EAVPreset::HighQuality;
	case ESimpleAVPreset::Lossless:
		return EAVPreset::Lossless;
	default:
		return EAVPreset::Default;
	}
}
