// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDeviceProfileSelectorModule.h"

/**
 * Picks the web build's device profile from the browser the page runs in. The profiles form one tree, each a child of
 * the one above it (BaseWasmDeviceProfiles.ini), so a game sets mobile or desktop settings once and per operating system
 * only where it needs to:
 *   Wasm
 *     Wasm_Desktop: Wasm_Windows, Wasm_Mac, Wasm_Linux
 *     Wasm_Mobile: Wasm_Android, Wasm_IOS
 * -dp=<name> (or -DeviceProfile=<name>) on the command line still picks a profile by name.
 */
class FWasmDeviceProfileSelectorModule : public IDeviceProfileSelectorModule
{
public:
	//~ Begin IDeviceProfileSelectorModule Interface
	virtual const FString GetRuntimeDeviceProfileName() override;
	//~ End IDeviceProfileSelectorModule Interface

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override {}
	virtual void ShutdownModule() override {}
	//~ End IModuleInterface Interface
};
