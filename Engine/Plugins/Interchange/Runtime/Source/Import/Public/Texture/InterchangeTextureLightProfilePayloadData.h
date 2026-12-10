// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Texture/InterchangeTexturePayloadData.h"

namespace UE::Interchange
{
	struct FImportLightProfile : public FImportImage
	{
		float Brightness = 0.0f;

		float TextureMultiplier = 0.0f;

		TArray64<uint8> SourceDataBuffer;
	};
}
