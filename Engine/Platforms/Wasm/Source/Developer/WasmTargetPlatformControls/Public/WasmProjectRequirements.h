// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// What a project needs to be built for the web, shared by the Wasm target platform (CheckRequirements) and its editor module
// (the Platforms menu greys out Wasm with this reason). UAT stops a content-only BuildCookRun with the same text
// (WasmPlatform.Automation.cs ContentOnlyProjectMessage).

#pragma once

#include "CoreMinimal.h"

namespace UE::Wasm
{
	/** Why a content-only (Blueprint-only) project cannot be built for the web: UE 5.9 Preview 1 builds web games from C++
	 *  projects only */
	inline FText ContentOnlyProjectMessage()
	{
		return NSLOCTEXT("WasmTargetPlatform", "ContentOnlyProject", "Web (Wasm) in UE 5.9 Preview 1 needs a C++ project and an engine built with the web libraries. Add a C++ class to the project (Tools > New C++ Class) to use it.");
	}
}
