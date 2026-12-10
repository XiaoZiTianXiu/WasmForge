// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::Doodle
{

class FSequencerCommands : public TCommands<FSequencerCommands>
{
public:
	FSequencerCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	/** Adds the doodle drawing to the opened level sequence */
	TSharedPtr<FUICommandInfo> AddToLevelSequence;
};

} // UE::Doodle
