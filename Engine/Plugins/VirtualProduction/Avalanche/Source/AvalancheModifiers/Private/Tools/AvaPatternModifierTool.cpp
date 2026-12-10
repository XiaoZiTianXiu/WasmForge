// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/AvaPatternModifierTool.h"

#include "Modifiers/AvaPatternModifier.h"

void UAvaPatternModifierTool::OnToolPropertiesChanged() const
{
	if (UAvaPatternModifier* PatternModifier = GetTypedOuter<UAvaPatternModifier>())
	{
		if (PatternModifier->GetActiveToolClass() == GetClass())
		{
			PatternModifier->MarkModifierDirty();
		}
	}
}
