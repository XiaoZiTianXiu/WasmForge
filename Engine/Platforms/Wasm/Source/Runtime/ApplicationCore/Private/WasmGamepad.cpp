// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmGamepad.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "GenericPlatform/InputDeviceRegistry.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Misc/ConfigCacheIni.h"
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogWasmGamepad, Log, All);

namespace
{
	alignas(16) int32 GSnapshot[FWasmGamepad::SnapshotWords] = {};

	/** At most one poll request is queued on the main thread, so a busy main thread collects no backlog */
	std::atomic<bool> GPollQueued{false};

	/** With no poll for this long (the main thread is blocked, or the page is going away) every pad reads as released */
	constexpr double StalePollSeconds = 0.5;

	/** XInput's thresholds, as fractions: the stick direction keys and the trigger keys */
	constexpr float StickKeyThreshold = 7849.0f / 32767.0f;
	constexpr float TriggerKeyThreshold = 30.0f / 255.0f;

	const FName WasmGamepadDeviceName(TEXT("WasmGamepad"));
}

/** Main thread: starts polling the Gamepad API into the snapshot, every 8 ms and on each ueGamepadPoll() */
EM_JS(void, WasmGamepad_Start, (double Snapshot, int Pads, int Words, int Axes, int Buttons), {
	var I32 = new Int32Array(HEAPU8.buffer, Snapshot, 2 + Pads * Words);
	var F32 = new Float32Array(HEAPU8.buffer, Snapshot, 2 + Pads * Words);
	window.addEventListener("gamepadconnected", function(E) {
		console.log("Gamepad connected: " + E.gamepad.index + " '" + E.gamepad.id + "' mapping '" + E.gamepad.mapping + "'");
	});
	window.addEventListener("gamepaddisconnected", function(E) { console.log("Gamepad disconnected: " + E.gamepad.index); });
	// Per pad and button: down on the last poll, so each press counts once in the snapshot's press counters
	var WasDown = [];
	for (var P = 0; P < Pads; ++P) { WasDown.push(new Array(Buttons).fill(false)); }
	function Poll() {
		var List = [];
		try { List = navigator.getGamepads ? navigator.getGamepads() : []; } catch (Error) {}
		Atomics.add(I32, 0, 1);
		try {
			for (var Slot = 0; Slot < Pads; ++Slot) {
				var Pad = Slot < List.length ? List[Slot] : null, W = 2 + Slot * Words;
				if (!Pad || !Pad.connected) { I32[W] = 0; WasDown[Slot].fill(false); continue; }
				I32[W] = 1;
				I32[W + 1] = Pad.mapping === "standard" ? 1 : 0;
				for (var A = 0; A < Axes; ++A) { F32[W + 2 + A] = A < Pad.axes.length ? Pad.axes[A] : 0; }
				for (var B = 0; B < Buttons; ++B) {
					var Button = B < Pad.buttons.length ? Pad.buttons[B] : null;
					// The triggers (6, 7) are analog: GamepadButton.value. The others are digital: pressed. Either falls back on the
					// other field where a browser leaves one out
					var Value = !Button ? 0 : (typeof Button === "number" ? Button : (+Button.value || 0));
					var Pressed = !!(Button && Button.pressed);
					var Out = (B === 6 || B === 7) ? (Value || (Pressed ? 1 : 0)) : ((Pressed || Value > 0.5) ? 1 : 0);
					F32[W + 2 + Axes + B] = Out;
					// A press counter, so the game thread sees a press that began and ended between two of its reads
					var Down = (B === 6 || B === 7) ? Out > 30 / 255 : Out > 0.5;
					if (Down && !WasDown[Slot][B]) { I32[W + 2 + Axes + Buttons + B] += 1; }
					WasDown[Slot][B] = Down;
				}
			}
		} finally {
			Atomics.add(I32, 0, 1);
			Atomics.add(I32, 1, 1);
		}
	}
	Module["ueGamepadPoll"] = Poll;
	setInterval(Poll, 8);
});

/** Main thread: one poll, once WasmGamepad_Start has run */
EM_JS(void, WasmGamepad_Poll, (), {
	if (Module["ueGamepadPoll"]) { Module["ueGamepadPoll"](); }
});

FWasmGamepad::FWasmGamepad(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler)
	: MessageHandler(InMessageHandler)
{
	GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("InitialButtonRepeatDelay"), InitialButtonRepeatDelay, GInputIni);
	GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("ButtonRepeatDelay"), ButtonRepeatDelay, GInputIni);
	emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void*)
	{
		WasmGamepad_Start(double(UPTRINT(GSnapshot)), MaxPads, PadWords, NumAxes, NumButtons);
	}, nullptr);
	UE_LOG(LogWasmGamepad, Display, TEXT("Wasm gamepads: reading the Gamepad API (%d pads)"), MaxPads);
}

bool FWasmGamepad::IsGamepadAttached() const
{
	for (const FPad& Pad : Pads)
	{
		if (Pad.DeviceId.IsValid())
		{
			return true;
		}
	}
	return false;
}

bool FWasmGamepad::ReadSnapshot()
{
	// The sequence word is odd while the main thread writes; a copy whose sequence changed is a mix of two polls
	for (int32 Try = 0; Try < 3; ++Try)
	{
		const int32 Before = __atomic_load_n(&GSnapshot[0], __ATOMIC_ACQUIRE);
		if (Before & 1)
		{
			continue;
		}
		FMemory::Memcpy(Copy, GSnapshot, sizeof(Copy));
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if (__atomic_load_n(&GSnapshot[0], __ATOMIC_ACQUIRE) == Before)
		{
			return true;
		}
	}
	return false;
}

void FWasmGamepad::SendControllerEvents()
{
	// Ask for the next poll, then read the latest one
	if (!GPollQueued.exchange(true))
	{
		if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void*)
			{
				WasmGamepad_Poll();
				GPollQueued.store(false);
			}, nullptr))
		{
			GPollQueued.store(false);
		}
	}
	if (!ReadSnapshot())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (Copy[1] != LastPolls)
	{
		LastPolls = Copy[1];
		LastPollTime = Now;
	}
	const bool bStale = Now - LastPollTime > StalePollSeconds;

	static const FName* AxisKeys[6] = { &FGamepadKeyNames::LeftAnalogX, &FGamepadKeyNames::LeftAnalogY, &FGamepadKeyNames::RightAnalogX,
		&FGamepadKeyNames::RightAnalogY, &FGamepadKeyNames::LeftTriggerAnalog, &FGamepadKeyNames::RightTriggerAnalog };
	// The standard mapping's buttons 0-15, then the stick directions (XInput's order)
	static const FName* ButtonKeys[NumKeys] = {
		&FGamepadKeyNames::FaceButtonBottom, &FGamepadKeyNames::FaceButtonRight, &FGamepadKeyNames::FaceButtonLeft, &FGamepadKeyNames::FaceButtonTop,
		&FGamepadKeyNames::LeftShoulder, &FGamepadKeyNames::RightShoulder, &FGamepadKeyNames::LeftTriggerThreshold, &FGamepadKeyNames::RightTriggerThreshold,
		&FGamepadKeyNames::SpecialLeft, &FGamepadKeyNames::SpecialRight, &FGamepadKeyNames::LeftThumb, &FGamepadKeyNames::RightThumb,
		&FGamepadKeyNames::DPadUp, &FGamepadKeyNames::DPadDown, &FGamepadKeyNames::DPadLeft, &FGamepadKeyNames::DPadRight,
		&FGamepadKeyNames::LeftStickUp, &FGamepadKeyNames::LeftStickDown, &FGamepadKeyNames::LeftStickLeft, &FGamepadKeyNames::LeftStickRight,
		&FGamepadKeyNames::RightStickUp, &FGamepadKeyNames::RightStickDown, &FGamepadKeyNames::RightStickLeft, &FGamepadKeyNames::RightStickRight };

	IPlatformInputDeviceMapper& DeviceMapper = IPlatformInputDeviceMapper::Get();
	for (int32 Index = 0; Index < MaxPads; ++Index)
	{
		FPad& Pad = Pads[Index];
		const int32* Words = Copy + 2 + Index * PadWords;
		const float* Values = reinterpret_cast<const float*>(Words);
		const bool bConnected = Words[0] != 0;
		const bool bStandard = Words[1] != 0;
		if (bConnected && !bStandard && !Pad.bWarnedMapping)
		{
			Pad.bWarnedMapping = true;
			UE_LOG(LogWasmGamepad, Warning, TEXT("Wasm gamepads: pad %d has no standard mapping in this browser and is not read"), Index);
		}
		const bool bPresent = bConnected && bStandard;
		if (bPresent && !Pad.DeviceId.IsValid())
		{
			// One device id per pad slot for the whole run (as XInput keeps one per controller index), so a pad that reconnects
			// keeps its device and the platform user that device stays mapped to while it is disconnected
			if (!SlotDeviceIds[Index].IsValid())
			{
				SlotDeviceIds[Index] = DeviceMapper.AllocateNewInputDeviceId();
			}
			Pad.DeviceId = SlotDeviceIds[Index];
			// The descriptor first, so the mapper's connection broadcast finds the device's hardware info
			FInputDeviceDescriptor Descriptor;
			Descriptor.HardwareDeviceHandle = Pad.DeviceId;
			Descriptor.InputDeviceName = WasmGamepadDeviceName;
			Descriptor.HardwareDeviceIdentifier = WasmGamepadDeviceName;
			FInputDeviceRegistry::RegisterDevice(Descriptor);
			Pad.UserId = DeviceMapper.GetUserForInputDevice(Pad.DeviceId);
			if (!Pad.UserId.IsValid() || Pad.UserId == DeviceMapper.GetUserForUnpairedInputDevices())
			{
				Pad.UserId = DeviceMapper.GetPlatformUserForNewlyConnectedDevice();
			}
			DeviceMapper.Internal_MapInputDeviceToUser(Pad.DeviceId, Pad.UserId, EInputDeviceConnectionState::Connected);
			UE_LOG(LogWasmGamepad, Display, TEXT("Wasm gamepads: pad %d connected (device %d, user %d, after %d polls)"), Index, Pad.DeviceId.GetId(), Pad.UserId.GetInternalId(), Copy[1]);
		}
		if (!Pad.DeviceId.IsValid())
		{
			continue;
		}

		// A pad that is gone, or a page that stopped polling, sends one neutral frame, so nothing stays held
		float Axes[6] = {};
		float Buttons[NumButtons] = {};
		if (bPresent && !bStale)
		{
			// The browser's sticks are positive right and down; UE's Y is positive up
			Axes[0] = FMath::Clamp(Values[2], -1.0f, 1.0f);
			Axes[1] = -FMath::Clamp(Values[3], -1.0f, 1.0f);
			Axes[2] = FMath::Clamp(Values[4], -1.0f, 1.0f);
			Axes[3] = -FMath::Clamp(Values[5], -1.0f, 1.0f);
			for (int32 Button = 0; Button < NumButtons; ++Button)
			{
				const float Value = Values[2 + NumAxes + Button];
				Buttons[Button] = FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.0f, 1.0f) : 0.0f;
			}
			Axes[4] = Buttons[6];
			Axes[5] = Buttons[7];
		}
		for (float& Axis : Axes)
		{
			Axis = FMath::IsFinite(Axis) ? Axis : 0.0f;
		}

		// Analog values: sent when they change, and every frame while outside the key threshold (as XInput)
		for (int32 Axis = 0; Axis < 6; ++Axis)
		{
			const float Threshold = Axis < 4 ? StickKeyThreshold : TriggerKeyThreshold;
			if (Axes[Axis] != Pad.Axes[Axis] || FMath::Abs(Axes[Axis]) > Threshold)
			{
				MessageHandler->OnControllerAnalog(*AxisKeys[Axis], Pad.UserId, Pad.DeviceId, Axes[Axis]);
			}
			Pad.Axes[Axis] = Axes[Axis];
		}

		bool bDown[NumKeys] = {};
		for (int32 Button = 0; Button < 16; ++Button)
		{
			bDown[Button] = Button == 6 || Button == 7 ? Buttons[Button] > TriggerKeyThreshold : Buttons[Button] > 0.5f;
		}
		bDown[16] = Axes[1] > StickKeyThreshold;
		bDown[17] = Axes[1] < -StickKeyThreshold;
		bDown[18] = Axes[0] < -StickKeyThreshold;
		bDown[19] = Axes[0] > StickKeyThreshold;
		bDown[20] = Axes[3] > StickKeyThreshold;
		bDown[21] = Axes[3] < -StickKeyThreshold;
		bDown[22] = Axes[2] < -StickKeyThreshold;
		bDown[23] = Axes[2] > StickKeyThreshold;

		// Presses the page counted since the last read that this read's state does not show (a tap shorter than the time
		// between two reads) are sent as a press and a release
		const int32* PressCounts = Words + 2 + NumAxes + NumButtons;
		for (int32 Button = 0; Button < 16; ++Button)
		{
			const int32 Presses = Pad.bPressCountsKnown ? PressCounts[Button] - Pad.PressCount[Button] : 0;
			Pad.PressCount[Button] = PressCounts[Button];
			if (Presses <= 0 || !bPresent || bStale)
			{
				continue;
			}
			if (Pad.bDown[Button])
			{
				// Held at the last read, released and pressed again since
				MessageHandler->OnControllerButtonReleased(*ButtonKeys[Button], Pad.UserId, Pad.DeviceId, false);
				Pad.bDown[Button] = false;
			}
			// Each completed tap is sent (the press this read shows as held is sent below). The bound only guards a corrupt
			// counter: the page polls every 8 ms, so a frame sees a few taps at most
			const int32 Taps = FMath::Min(Presses - (bDown[Button] ? 1 : 0), 16);
			for (int32 Tap = 0; Tap < Taps; ++Tap)
			{
				UE_LOG(LogWasmGamepad, Verbose, TEXT("Wasm gamepads: pad %d %s pressed and released between reads"), Index, *ButtonKeys[Button]->ToString());
				MessageHandler->OnControllerButtonPressed(*ButtonKeys[Button], Pad.UserId, Pad.DeviceId, false);
				MessageHandler->OnControllerButtonReleased(*ButtonKeys[Button], Pad.UserId, Pad.DeviceId, false);
			}
		}
		Pad.bPressCountsKnown = bPresent;

		for (int32 Key = 0; Key < NumKeys; ++Key)
		{
			if (bDown[Key] != Pad.bDown[Key])
			{
				UE_LOG(LogWasmGamepad, Verbose, TEXT("Wasm gamepads: pad %d %s %s"), Index, *ButtonKeys[Key]->ToString(), bDown[Key] ? TEXT("pressed") : TEXT("released"));
			}
			if (bDown[Key] && !Pad.bDown[Key])
			{
				MessageHandler->OnControllerButtonPressed(*ButtonKeys[Key], Pad.UserId, Pad.DeviceId, false);
				Pad.NextRepeatTime[Key] = Now + InitialButtonRepeatDelay;
			}
			else if (!bDown[Key] && Pad.bDown[Key])
			{
				MessageHandler->OnControllerButtonReleased(*ButtonKeys[Key], Pad.UserId, Pad.DeviceId, false);
			}
			else if (bDown[Key] && Now >= Pad.NextRepeatTime[Key])
			{
				MessageHandler->OnControllerButtonPressed(*ButtonKeys[Key], Pad.UserId, Pad.DeviceId, true);
				Pad.NextRepeatTime[Key] = Now + ButtonRepeatDelay;
			}
			Pad.bDown[Key] = bDown[Key];
		}

		if (!bPresent)
		{
			UE_LOG(LogWasmGamepad, Display, TEXT("Wasm gamepads: pad %d disconnected (device %d)"), Index, Pad.DeviceId.GetId());
			DeviceMapper.Internal_SetInputDeviceConnectionState(Pad.DeviceId, EInputDeviceConnectionState::Disconnected);
			Pad = FPad();
		}
	}
}
