// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if PLATFORM_WASM

namespace UE::WasmPage::SkyRecapture
{
	/** True from a map load until its sky lights were recaptured and the render states recreated (Wasm.SkyRecaptureAfterLoad) */
	bool IsPending();
}

#endif // PLATFORM_WASM
