// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CEFCapturedFrame.generated.h"

struct FSlateTextureData;

USTRUCT()
struct FCEFCapturedFrame
{
	GENERATED_BODY()

#if WITH_CEF3
public:

	bool SetBufferAsB8G8R8A8(const void* InBufferB8G8R8A8, const int32 InBufferWidth, const int32 InBufferHeight, const bool bSkipTransparencyTest);
	bool ClearBuffer();
	
	bool IsEmpty() const;

	FSlateTextureData* CreateSlateTextureData(const FIntPoint& TextureSize) const;

private:

	TArray<uint8> BufferData;
	FUintPoint BufferDimensions = FUintPoint::ZeroValue;
#endif // WITH_CEF3
};
