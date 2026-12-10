// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "HAL/Platform.h"
#include "Internationalization/Internationalization.h"
#include "Styling/AppStyle.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FUICommandInfo;

/** User Asset Tag Commands */
class FUserAssetTagCommands : public TCommands<FUserAssetTagCommands>
{

public:
	FUserAssetTagCommands()
		: TCommands<FUserAssetTagCommands>( TEXT("UserAssetTags"), NSLOCTEXT("Contexts", "UserAssetTags", "User Asset Tags"), NAME_None, FAppStyle::GetAppStyleSetName())
	{
	}	

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> ManageTags;
};

