// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFEditorSearchScope.h"

#include "Styling/AppStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFEditorSearchScope)

namespace UE::UAF::Editor
{

FSlateIcon GetIconFromSearchScope(ESearchScope InSearchScope)
{
	switch (InSearchScope)
	{
	case ESearchScope::Global:
		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "EditorViewport.RelativeCoordinateSystem_World");
	case ESearchScope::Workspace:
		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Outliner");
	case ESearchScope::Asset:
		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.Default");
	default:
		return FSlateIcon();
	}
}

} // namespace UE::UAF::Editor
