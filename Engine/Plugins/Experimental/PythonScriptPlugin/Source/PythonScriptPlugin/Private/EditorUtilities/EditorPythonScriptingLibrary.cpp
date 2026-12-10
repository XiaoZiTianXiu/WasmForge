// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorPythonScriptingLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorPythonScriptingLibrary)

#define LOCTEXT_NAMESPACE "EditorPythonScriptingLibrary"

bool UEditorPythonScriptingLibrary::bKeepPythonScriptAlive = false;


void UEditorPythonScriptingLibrary::SetKeepPythonScriptAlive(const bool bNewKeepAlive)
{
	bKeepPythonScriptAlive = bNewKeepAlive;
}

bool UEditorPythonScriptingLibrary::GetKeepPythonScriptAlive()
{
	return bKeepPythonScriptAlive;
}


#undef LOCTEXT_NAMESPACE // "EditorPythonScriptingLibrary"
