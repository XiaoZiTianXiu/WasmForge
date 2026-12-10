// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorColor.h"

namespace UE::Doodle
{

FDoodleEditorColor FDoodleEditorColor::CreateColor(FLinearColor InColor)
{
	FDoodleEditorColor Color;
	Color.Id = FGuid::NewGuid();
	Color.Color = InColor;
	return Color;
}

FDoodleEditorColor::FDoodleEditorColor()
	: Id(FGuid::NewGuid())
{
}

} // UE::Doodle
