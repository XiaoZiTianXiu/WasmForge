// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IInputDevice.h"

class FGenericApplicationMessageHandler;

/**
 * Gamepads on Wasm, from the browser's Gamepad API. The API exists only on the page's main thread while the game runs on
 * a worker thread, so the main thread copies navigator.getGamepads() into a snapshot in wasm memory, on a short timer and
 * whenever SendControllerEvents asks for a poll (once per frame, without waiting), and the game thread reads the latest
 * copy. Pads with the W3C standard mapping are sent as the same gamepad keys, thresholds and button repeats as XInput.
 */
class FWasmGamepad : public IInputDevice
{
public:
	explicit FWasmGamepad(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler);

	virtual void Tick(float DeltaTime) override {}
	virtual void SendControllerEvents() override;
	virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override { MessageHandler = InMessageHandler; }
	virtual bool Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override { return false; }
	virtual void SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value) override {}
	virtual void SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values) override {}
	virtual bool IsGamepadAttached() const override;

	static constexpr int32 MaxPads = 4;
	/** The standard mapping: 4 axes and 17 buttons (16 is the home button, not read) */
	static constexpr int32 NumAxes = 4;
	static constexpr int32 NumButtons = 17;
	/** Per pad in the snapshot: connected, standard mapping, the axes, the button values, then a press counter per button */
	static constexpr int32 PadWords = 2 + NumAxes + 2 * NumButtons;
	/** The snapshot: [0] sequence (odd while the main thread writes), [1] polls done, then the pads */
	static constexpr int32 SnapshotWords = 2 + MaxPads * PadWords;

private:
	/** The keys a pad sends as buttons: the 16 standard buttons, then the 8 stick directions */
	static constexpr int32 NumKeys = 24;

	struct FPad
	{
		FInputDeviceId DeviceId = INPUTDEVICEID_NONE;
		FPlatformUserId UserId = PLATFORMUSERID_NONE;
		float Axes[6] = {};
		bool bDown[NumKeys] = {};
		double NextRepeatTime[NumKeys] = {};
		/** The page's press counters as last read; known once the pad has been read while connected */
		int32 PressCount[16] = {};
		bool bPressCountsKnown = false;
		bool bWarnedMapping = false;
	};

	bool ReadSnapshot();

	TSharedRef<FGenericApplicationMessageHandler> MessageHandler;
	FPad Pads[MaxPads];
	/** Each slot's device id, kept across disconnects */
	FInputDeviceId SlotDeviceIds[MaxPads];
	int32 Copy[SnapshotWords] = {};
	int32 LastPolls = -1;
	double LastPollTime = 0.0;
	float InitialButtonRepeatDelay = 0.2f;
	float ButtonRepeatDelay = 0.1f;
};
