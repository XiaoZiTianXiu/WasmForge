// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class SDMMaterialSlotEditor;
class SWidget;
class UToolMenu;

class FDMMaterialSlotMenus final
{
public:
	static TSharedRef<SWidget> MakeAddLayerButtonMenu(const TSharedPtr<SDMMaterialSlotEditor>& InSlotWidget);
};
