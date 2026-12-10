// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FStaticMeshEditorModelingCommands : public TCommands<FStaticMeshEditorModelingCommands>
{
public:
	FStaticMeshEditorModelingCommands();
	void RegisterCommands() override;
	static const FStaticMeshEditorModelingCommands& Get();

	TSharedPtr<FUICommandInfo> ToggleStaticMeshEditorModelingMode;
};

