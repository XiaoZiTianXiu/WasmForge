// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commands/StatusBarCommandMappings.h"
#include "Templates/UnrealTemplate.h"

namespace UE::SandboxedEditing
{
/** Manages extending the status bar for Sandboxed Editing. */
class FStatusBarFeature : public FNoncopyable
{
public:

	explicit FStatusBarFeature(const TSharedRef<FSandboxSystemModel>& InSandboxModel);
	
private:
	
	/** The shared sandbox model. */
	const TSharedRef<FSandboxSystemModel> SandboxModel;

	/** Handles all the input commands to this app. */
	const FStatusBarCommandMappings CommandMappings;
};
}
