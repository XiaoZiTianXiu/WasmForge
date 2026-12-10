// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PSDFileData.h"

struct FPSDLayerRecord;

namespace UE::PSDImporter::File
{
	struct FPSDDocument
	{
		FPSDHeader Header;

		// Sections:
		// 1. ColorModeData (unsupported)
		// 2. ImageResources (unsupported)

		// 3. LayerAndMaskInformation
		FPSDLayerAndMaskInformation LayerAndMaskInformation;

		// 4. ImageData (unsupported)
	};
}
