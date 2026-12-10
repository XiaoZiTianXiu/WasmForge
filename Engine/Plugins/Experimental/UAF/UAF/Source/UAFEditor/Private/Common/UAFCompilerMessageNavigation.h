// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IMessageToken;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

// Navigates the workspace editor to the source that the compiler message token points at.
// @return false if the token carries no target that can be navigated to
bool NavigateToMessageToken(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, const TSharedRef<IMessageToken>& InToken);

}
