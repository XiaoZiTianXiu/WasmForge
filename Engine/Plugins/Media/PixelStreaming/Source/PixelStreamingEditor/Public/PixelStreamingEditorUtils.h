// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "GenericPlatform/GenericWindowDefinition.h"
#include "RHIResources.h"

class SWindow;

namespace UE::EditorPixelStreaming
{
	enum class EStreamTypes : uint8
	{
		LevelEditorViewport = 0,
		Editor = 1
	};

	FString ToString(EStreamTypes StreamType);
	const TCHAR* ToString(EWindowType Type);
	const FString HashWindow(SWindow& SlateWindow, const FTextureRHIRef& FrameBuffer);
}