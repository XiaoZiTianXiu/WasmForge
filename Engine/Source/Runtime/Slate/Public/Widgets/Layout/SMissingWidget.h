// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Like a null widget, but visualizes itself as being explicitly missing.
 */
class SMissingWidget
{
public:

	/**
	 * Creates a new instance.
	 *
	 * @return The widget.
	 */
	static SLATE_API TSharedRef<class SWidget> MakeMissingWidget( );
};
