// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugger/SEvaluationServicesDebugPanel.h"

#include "Debugger/SDebugWidgetUtils.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "SEvaluationServicesDebugPanel"

namespace UE::Cameras
{

void SEvaluationServicesDebugPanel::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SDebugWidgetUtils::CreateConsoleVariableCheckBox(
						LOCTEXT("ShowLastTargetPreservation", "Show last target preservation"),
						TEXT("GameplayCameras.Debug.OrientationInitialization.ShowLastTargetPreservation"))
			]
	];
}

}  // namespace UE::Cameras

#undef LOCTEXT_NAMESPACE

