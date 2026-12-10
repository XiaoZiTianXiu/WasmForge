// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"

#include "TextureType.generated.h"

class Tex;

UENUM()
enum class TextureType
{
	Diffuse,
	Specular,
	Albedo,			/// We always use the diffuse texture for albedo (see the duplicate enum below)
	Metalness,
	Normal,
	Displacement,
	Opacity,
	Roughness,
	AO,
	Curvature,
	Preview,		/// We use this for thumbnails as well

	/// Always has to be the last
	Count,

	Unknown = -1
};


UENUM()
enum class LayerBlendMode : uint8
{
	Normal,
	Add,
	Subtract,
	Multiply,
	Divide,
	Difference,
	Max,
	Min,
	Step,
	Overlay,
	Distort,
};