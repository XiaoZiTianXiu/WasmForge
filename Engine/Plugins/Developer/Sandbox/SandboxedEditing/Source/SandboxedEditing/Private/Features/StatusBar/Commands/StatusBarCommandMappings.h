// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

class FUICommandList;

namespace UE::SandboxedEditing
{
class FSandboxSystemModel;
	
/** Handles all commands for our app. Has the FUICommandList and binds all commands. */
class FStatusBarCommandMappings : public FNoncopyable
{
public:
	
	explicit FStatusBarCommandMappings(const TSharedRef<FSandboxSystemModel>& InSandboxViewModel);
	~FStatusBarCommandMappings();

	const TSharedRef<FUICommandList>& GetCommandList() const { return CommandList; }

private: 

	/** Required to handle the commands. */
	const TSharedRef<FSandboxSystemModel> SandboxViewModel;
	
	/** Holds our command bindings */
	const TSharedRef<FUICommandList> CommandList;
	
	void HandleLeaveSandbox();
	void HandlePersistAll();
	void HandleDiscardAll();
};
}

