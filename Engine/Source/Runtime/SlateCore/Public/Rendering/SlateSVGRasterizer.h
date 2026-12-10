// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FSlateBrush;

class FSlateSVGRasterizer
{
public:
	static TArray<uint8> RasterizeSVGFromFile(const FString& Filename, FIntPoint PixelSize);
}; 