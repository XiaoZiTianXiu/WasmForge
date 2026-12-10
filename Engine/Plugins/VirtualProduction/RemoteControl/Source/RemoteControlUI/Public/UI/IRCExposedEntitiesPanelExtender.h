// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWidget;
class URemoteControlPreset;

/** An externder for the exposed entities panel. Draws a widget above the exposed entities list. */
class IRCExposedEntitiesPanelExtender
{
public:
	struct FArgs
	{
		TAttribute<FName> ActiveProtocolAttribute;
	};

	/** Creates a widget above the exposed entities list. */
	virtual TSharedRef<SWidget> MakeWidget(URemoteControlPreset* Preset, const FArgs& Args) = 0;
};
