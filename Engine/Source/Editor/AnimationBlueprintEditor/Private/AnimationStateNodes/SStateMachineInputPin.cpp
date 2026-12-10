// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SStateMachineInputPin.h"

#include "SGraphPanel.h"

void SStateMachineInputPin::Construct(const FArguments& InArgs, UEdGraphPin* InPin)
{
	this->SetCursor(EMouseCursor::Default);

	bShowLabel = false;

	GraphPinObj = InPin;
	check(GraphPinObj != nullptr);

	SetVisibility(EVisibility::HitTestInvisible);

	// Set up a brush-less border so this pin is effectively hidden
	SBorder::Construct( SBorder::FArguments()
		.BorderImage(nullptr)
	);
}

TSharedRef<SWidget>	SStateMachineInputPin::GetDefaultValueWidget()
{
	return SNullWidget::NullWidget;
}
