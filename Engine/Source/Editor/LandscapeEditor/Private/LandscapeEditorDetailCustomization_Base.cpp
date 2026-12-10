// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeEditorDetailCustomization_Base.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "LandscapeEdMode.h"

namespace LandscapeCustomization
{
	FEdModeLandscape* GetEditorMode()
	{
		return (FEdModeLandscape*)GLevelEditorModeTools().GetActiveMode(FBuiltinEditorModes::EM_Landscape);
	}

	bool IsToolActive(FName ToolName)
	{
		if (FEdModeLandscape* LandscapeEdMode = GetEditorMode())
		{
			return LandscapeEdMode->IsToolActive(ToolName);
		}

		return false;
	}

	bool IsBrushSetActive(FName BrushSetName)
	{
		FEdModeLandscape* LandscapeEdMode = GetEditorMode();
		if (LandscapeEdMode && LandscapeEdMode->LandscapeBrushSets.IsValidIndex(LandscapeEdMode->CurrentBrushSetIndex))
		{
			const FName CurrentBrushSetName = LandscapeEdMode->LandscapeBrushSets[LandscapeEdMode->CurrentBrushSetIndex].BrushSetName;
			return CurrentBrushSetName == BrushSetName;
		}

		return false;
	}
}

FEdModeLandscape* FLandscapeEditorDetailCustomization_Base::GetEditorMode()
{
	return LandscapeCustomization::GetEditorMode();
}

bool FLandscapeEditorDetailCustomization_Base::IsToolActive(FName ToolName)
{
	return LandscapeCustomization::IsToolActive(ToolName);
}

bool FLandscapeEditorDetailCustomization_Base::IsBrushSetActive(FName BrushSetName)
{
	return LandscapeCustomization::IsBrushSetActive(BrushSetName);
}

//////////////////////////////////////////////////////////////////////////

FEdModeLandscape* FLandscapeEditorStructCustomization_Base::GetEditorMode()
{
	return LandscapeCustomization::GetEditorMode();
}

bool FLandscapeEditorStructCustomization_Base::IsToolActive(FName ToolName)
{
	return LandscapeCustomization::IsToolActive(ToolName);
}


