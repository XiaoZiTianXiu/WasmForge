// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::PSDImporterMaterialDesignerBridge
{
	constexpr const TCHAR* TextureEmissiveParameterName = TEXT("LayerEmissiveTexture");
	constexpr const TCHAR* TextureOpacityParameterName = TEXT("LayerOpacityTexture");
	constexpr const TCHAR* OpacityOffsetXParameterName = TEXT("LayerOpacityOffsetX");
	constexpr const TCHAR* OpacityOffsetYParameterName = TEXT("LayerOpacityOffsetX");
	constexpr const TCHAR* OpacityTilingXParameterName = TEXT("LayerOpacityTilingX");
	constexpr const TCHAR* OpacityTilingYParameterName = TEXT("LayerOpacityTilingX");
	constexpr const TCHAR* OpacityCropLeft = TEXT("CropLeft");
	constexpr const TCHAR* OpacityCropRight = TEXT("CropRight");
	constexpr const TCHAR* OpacityCropTop = TEXT("CropTop");
	constexpr const TCHAR* OpacityCropBottom = TEXT("CropBottom");
}
