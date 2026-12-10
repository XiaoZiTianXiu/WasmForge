// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9 compat: the EditorViewport shim module has no code of its own (see EditorViewport.Build.cs).

#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, EditorViewport);
