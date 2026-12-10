// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::ToolsetRegistry
{
	// Editor targets use UKismetSystemLibrary, Program targets broadcast a script exception, and other runtime targets log the error.
	TOOLSETREGISTRY_API void RaiseScriptError(const FString& ErrorMessage = FString(TEXT("An error occurred")));
}
