// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorCVars.h"

namespace UE::UAF::Editor::CVars
{

TAutoConsoleVariable<bool> GUseWorkspaceEditor(
	TEXT("a.AnimNext.UseWorkspaceEditor"),
	true,
	TEXT("Use the workspace editor to edit AnimNext assets rather than standalone editors"));

}