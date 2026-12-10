// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmPlatformApplicationMisc.h"
#include "Null/NullApplication.h"
#include "WasmApplication.h"
#include "HAL/PlatformMisc.h"
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

static FWasmApplication* GWasmApplication = nullptr;

GenericApplication* FWasmPlatformApplicationMisc::CreateApplication()
{
	GWasmApplication = new FWasmApplication();
	return GWasmApplication;
}

void FWasmPlatformApplicationMisc::PumpMessages(bool bFromMainLoop)
{
	if (bFromMainLoop && GWasmApplication)
	{
		GWasmApplication->PumpMessages(0.0f);
	}
}

bool FWasmPlatformApplicationMisc::RequiresVirtualKeyboard()
{
	return FPlatformMisc::HasTouchPrimaryPointer() || FGenericPlatformApplicationMisc::RequiresVirtualKeyboard();
}

void FWasmPlatformApplicationMisc::SetPageTextField(EWasmPageTextField Field)
{
	if (GWasmApplication)
	{
		GWasmApplication->PageTextField = Field;
	}
}

float FWasmPlatformApplicationMisc::GetDPIScaleFactorAtPoint(float X, float Y)
{
	return 1.0f;
}

/** The canvas size in device pixels (index.html sizes it from its CSS size), packed as width | height << 16; 0 without a canvas */
EM_JS(int, WasmPlatformApplicationMisc_CanvasSize, (), {
	var Canvas = (typeof Module !== "undefined" && Module["canvas"]) ? Module["canvas"] : null;
	return Canvas ? ((Canvas.width & 0xFFFF) | ((Canvas.height & 0xFFFF) << 16)) : 0;
});

// The display is the canvas.
// Report the canvas instead of the null application's work area (r.SetRes, 1280x720 at start-up): with the
// null metrics UGameEngine::DetermineGameWindowResolution found the page's -resx=1920 -resy=1080 larger than the
// "desktop" and picked a convenient windowed size, so the game rendered and presented 888x500 on a 1920x1080 canvas.
void FDisplayMetrics::RebuildDisplayMetrics(FDisplayMetrics& OutDisplayMetrics)
{
	FNullPlatformDisplayMetrics::RebuildDisplayMetrics(OutDisplayMetrics);
	int Packed = 0;
	if (emscripten_is_main_runtime_thread())
	{
		Packed = WasmPlatformApplicationMisc_CanvasSize();
	}
	else
	{
		emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
			[](void* Out) { *static_cast<int*>(Out) = WasmPlatformApplicationMisc_CanvasSize(); }, &Packed);
	}
	const int32 Width = Packed & 0xFFFF;
	const int32 Height = (Packed >> 16) & 0xFFFF;
	if (Width > 0 && Height > 0)
	{
		OutDisplayMetrics.PrimaryDisplayWidth = Width;
		OutDisplayMetrics.PrimaryDisplayHeight = Height;
		OutDisplayMetrics.PrimaryDisplayWorkAreaRect = FPlatformRect(0, 0, Width, Height);
		OutDisplayMetrics.VirtualDisplayRect = FPlatformRect(0, 0, Width, Height);
	}
}
