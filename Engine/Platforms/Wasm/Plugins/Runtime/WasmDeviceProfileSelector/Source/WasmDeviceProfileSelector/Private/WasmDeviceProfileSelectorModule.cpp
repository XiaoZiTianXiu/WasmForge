// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmDeviceProfileSelectorModule.h"
#include "Modules/ModuleManager.h"

#include <emscripten/emscripten.h>

IMPLEMENT_MODULE(FWasmDeviceProfileSelectorModule, WasmDeviceProfileSelector);

DEFINE_LOG_CATEGORY_STATIC(LogWasmDeviceProfileSelector, Log, All);

namespace UE::WasmDeviceProfileSelector::Private
{
	/** What the browser says the device is, as the index into the names below */
	enum class EWasmDevice : int32
	{
		Unknown = 0,
		IOS = 1,
		Android = 2,
		OtherMobile = 3,
		Windows = 4,
		Mac = 5,
		Linux = 6,
	};

	/**
	 * The device class from the page's navigator. It runs on the browser's main thread: the engine's thread is a Worker,
	 * whose navigator has no maxTouchPoints, and iPadOS asks for desktop pages as a Mac with touch (as wasm-loader.js
	 * reads it)
	 */
	EWasmDevice ClassifyDevice()
	{
		const int32 Device = MAIN_THREAD_EM_ASM_INT({
			try {
				const Ua = navigator.userAgent || "";
				const Touch = navigator.maxTouchPoints || 0;
				if (/iPhone|iPad|iPod/.test(Ua) || (/Macintosh/.test(Ua) && Touch > 1)) { return 1; }
				if (/Android/.test(Ua)) { return 2; }
				if (/Mobi|Tablet/.test(Ua)) { return 3; }
				if (/Windows/.test(Ua)) { return 4; }
				if (/Macintosh|Mac OS X/.test(Ua)) { return 5; }
				if (/Linux|CrOS|X11/.test(Ua)) { return 6; }
			} catch (Error) {
			}
			return 0;
		});
		return static_cast<EWasmDevice>(Device);
	}

	const TCHAR* ProfileFor(EWasmDevice Device)
	{
		switch (Device)
		{
		case EWasmDevice::IOS:			return TEXT("Wasm_IOS");
		case EWasmDevice::Android:		return TEXT("Wasm_Android");
		case EWasmDevice::OtherMobile:	return TEXT("Wasm_Mobile");
		case EWasmDevice::Windows:		return TEXT("Wasm_Windows");
		case EWasmDevice::Mac:			return TEXT("Wasm_Mac");
		case EWasmDevice::Linux:		return TEXT("Wasm_Linux");
		default:						return TEXT("Wasm_Desktop");
		}
	}
}

const FString FWasmDeviceProfileSelectorModule::GetRuntimeDeviceProfileName()
{
	using namespace UE::WasmDeviceProfileSelector::Private;
	const FString ProfileName = ProfileFor(ClassifyDevice());
	UE_LOG(LogWasmDeviceProfileSelector, Display, TEXT("Selected device profile: %s"), *ProfileName);
	return ProfileName;
}
