// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class SWidget;
class UToolMenu;
struct EVisibility;
struct FEaseCurvePreset;
struct FFrameRate;

namespace UE::EaseCurveTool
{

class FEaseCurveTool;

class FCurveEditorToolBarMenu : public TSharedFromThis<FCurveEditorToolBarMenu>
{
public:
	static const FName MenuName;

	FCurveEditorToolBarMenu(const TWeakPtr<FEaseCurveTool>& InWeakTool);

	TSharedRef<SWidget> GenerateWidget();

protected:
	void PopulateMenu(UToolMenu* const InMenu);

	FFrameRate GetDisplayRate() const;
	void HandlePresetChanged(const TSharedPtr<FEaseCurvePreset>& InPreset);

	EVisibility GetVisibilityForLibrary() const;

	TWeakPtr<FEaseCurveTool> WeakTool;
};

} // namespace UE::EaseCurveTool
