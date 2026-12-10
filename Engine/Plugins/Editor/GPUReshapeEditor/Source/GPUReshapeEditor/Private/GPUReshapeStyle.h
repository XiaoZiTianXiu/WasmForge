// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Styling/ISlateStyle.h"

class FGPUReshapeStyle
{
public:
	/** Setup */
	static void Initialize();
	static void Shutdown();

	/** Get the shared style */
	static TSharedPtr<ISlateStyle> Get();
};

#endif // WITH_EDITOR
