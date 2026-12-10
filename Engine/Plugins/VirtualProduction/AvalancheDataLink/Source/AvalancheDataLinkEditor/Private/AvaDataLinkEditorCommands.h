// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::AvaDataLink
{

class FEditorCommands : public TCommands<FEditorCommands>
{
public:
	FEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	/** Command used to spawn the Motion Design Data Link Actor */
	TSharedPtr<FUICommandInfo> DataLinkActorTool;
};

} // UE::AvaDataLink
