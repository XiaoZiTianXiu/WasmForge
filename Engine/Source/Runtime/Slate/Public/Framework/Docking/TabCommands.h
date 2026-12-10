// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/CoreStyle.h"
#include "Framework/Commands/Commands.h"

class FTabCommands : public TCommands < FTabCommands >
{
public:

	FTabCommands()
		: TCommands<FTabCommands>(TEXT("TabCommands"), NSLOCTEXT("TabCommands", "DockingTabCommands", "Docking Tab Commands"), NAME_None, FCoreStyle::Get().GetStyleSetName())
	{
	}

	virtual ~FTabCommands() = default;

	SLATE_API virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> CloseMajorTab;
	TSharedPtr<FUICommandInfo> CloseMinorTab;
	TSharedPtr<FUICommandInfo> CloseFocusedTab;
};
