// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GaussianSplatCommon.h"

namespace GaussianSplat
{
	// Selects which baked inverse-tone-curve LUT to sample; cast from bInvertExpandGamut for now.
	enum class EInverseToneCurveLUTVariant : uint8
	{
		/** Inverse filmic tone curve only (asset UE_InverseFilmicTC). */
		Filmic = 0,
		/** Inverse filmic tone curve plus gamut expansion (asset UE_InverseFilmicTC_Full). */
		FilmicExpandGamut = 1,
	};
}
