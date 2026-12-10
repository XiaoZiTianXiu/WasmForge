// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/AppStyle.h"
#include "Framework/Commands/Commands.h"

class FCachingEditorCommands : public TCommands<FCachingEditorCommands>
{
public:
	FCachingEditorCommands()
		: TCommands<FCachingEditorCommands>(
			TEXT("ChaosCacheEditor"), NSLOCTEXT("ChaosCacheEditorCommands", "ContextDesc", "Chaos Cache"), NAME_None, FAppStyle::GetAppStyleSetName())
	{
	}

	virtual ~FCachingEditorCommands() = default;

	CHAOSCACHINGEDITOR_API virtual void RegisterCommands();

	TSharedPtr<FUICommandInfo> CreateCacheManager;
};
