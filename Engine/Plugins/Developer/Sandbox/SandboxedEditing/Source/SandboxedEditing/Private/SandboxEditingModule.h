// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISandboxEditingModule.h"
#include "Framework/SandboxedEditingApp.h"

namespace UE::SandboxedEditing
{
class FSandboxEditingModule : public ISandboxedEditingModule
{
public:

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface

private:

	/** Manages all the business logic and creates the editor workflows. */
	TUniquePtr<FSandboxedEditingApp> EditingApp;
};
}

