// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Input/SComboBox.h"

#include "HAL/IConsoleManager.h"

namespace SlateComboRow
{
	bool bMouseButtonHandlingV2 = true;
}

FAutoConsoleVariableRef CVarComboRowMouseButtonDownHandlingV2(
	TEXT("Slate.ComboRowMouseButtonHandlingV2"),
	SlateComboRow::bMouseButtonHandlingV2,
	TEXT("Whether to enable new mouse button event handling on SComboRow")
);
