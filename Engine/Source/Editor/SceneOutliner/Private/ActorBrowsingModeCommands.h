// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "HAL/Platform.h"
#include "Internationalization/Internationalization.h"
#include "Styling/AppStyle.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealNames.h"

class FUICommandInfo;

class FActorBrowsingModeCommands
	: public TCommands<FActorBrowsingModeCommands>
{
public:
	/** Default constructor. */
	FActorBrowsingModeCommands()
		: TCommands<FActorBrowsingModeCommands>( TEXT("ActorBrowsingModeCommands"), NSLOCTEXT("ActorBrowsingModeCommands", "ActorBrowsingModeCommands", "Actor Browsing Mode Commands"), NAME_None, FAppStyle::GetAppStyleSetName() )
	{
	}

	virtual ~FActorBrowsingModeCommands() = default;

public:

	//~ TCommands interface

	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> Refresh;
};
