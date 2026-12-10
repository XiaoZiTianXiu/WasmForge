// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphPin.h"

namespace UE::SceneState::Editor
{

class SStateMachineEntryPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SStateMachineEntryPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin);

private:
	const FSlateBrush* GetEntryPinBorder() const;
};

} // UE::SceneState::Editor
