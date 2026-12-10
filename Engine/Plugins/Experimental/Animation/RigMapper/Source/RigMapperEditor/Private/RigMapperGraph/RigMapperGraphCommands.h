// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FRigMapperGraphCommands : public TCommands<FRigMapperGraphCommands>
{
public:
	FRigMapperGraphCommands()
		: TCommands<FRigMapperGraphCommands>(
			TEXT("RigMapperGraph"),
			NSLOCTEXT("RigMapperDefinitionGraphCommands", "RigMapperDefinitionGraphCommands", "Rig Mapper Graph commands"),
			NAME_None,
			FAppStyle::GetAppStyleSetName()) {
	}

	TSharedPtr<FUICommandInfo> FocusConnectedNodes;
	TSharedPtr<FUICommandInfo> CreateComment;

	virtual void RegisterCommands() override;
};