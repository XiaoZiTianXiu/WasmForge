// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::SceneState::Editor
{

class FStateMachineEditorStyle : public FSlateStyleSet
{
public:
	static FStateMachineEditorStyle& Get()
	{
		static FStateMachineEditorStyle Instance;
		return Instance;
	}

	const FNumberFormattingOptions& GetDefaultNumberFormat() const
	{
		return DefaultNumberFormat;
	}

private:
	FStateMachineEditorStyle();

	virtual ~FStateMachineEditorStyle() override;

	void RegisterGraphStyles();

	const FNumberFormattingOptions DefaultNumberFormat;
};

} // UE::SceneState::Editor
