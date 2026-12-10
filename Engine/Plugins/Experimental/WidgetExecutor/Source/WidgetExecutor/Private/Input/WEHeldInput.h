// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "CoreTypes.h"
#include "GenericPlatform/GenericApplication.h"
#include "Input/WEInputCapture.h"
#include "Input/WEKeyboard.h"
#include "InputCoreTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::WidgetExecutor::Private
{
	/** A finger TouchStart put down and nothing has lifted yet. */
	struct FHeldTouch
	{
		FInputDeviceId DeviceId;
		int32 SlateUserIndex = INDEX_NONE;
		FVector2D Position = FVector2D::ZeroVector;
	};

	/** An axis AnalogInput left at a value until something returns it to 0. */
	struct FHeldAxis
	{
		FResolvedKey Axis;
		float Value = 0.0f;
	};

	/** Routes one analog axis value to the key's Slate user. Returns whether a widget handled it. */
	bool SendAnalog(const FResolvedKey& Axis, float Value);

	/** An axis AnalogInput holds at a value for a duration, resent every frame until it ends or is released. */
	struct FTimedAxisHold;

	/**
	 * Input the split tools (MouseDown, TouchStart, KeyDown, a held AnalogInput) left held between tool calls. Tracked
	 * apart from Slate's own pressed state, so releasing never lifts a button the user is physically holding.
	 *
	 * A watchdog releases everything once WidgetExecutor.HeldInputTimeoutSeconds pass without a held-input tool call,
	 * so an agent that loses track of a hold cannot leave capture stuck on a widget. Destroying the tracker, when the
	 * subsystem is torn down, releases everything too.
	 */
	class FHeldInput
	{
	public:
		~FHeldInput();

		/** Restarts the watchdog's inactivity clock, starting the watchdog when anything is held. */
		void NoteActivity();

		/** Releases every button, finger, key and axis still held. Returns how many. */
		int32 ReleaseAll();

		/** Mouse buttons MouseDown pressed and nothing released yet. */
		TSet<FKey> MouseButtons;

		/** Fingers by touch index. */
		TMap<int32, FHeldTouch> Touches;

		/**
		 * Keys KeyDown pressed, each with the user it went to, in press order. The modifier keys among them are down
		 * for every later key event of that user, as a keyboard reports them.
		 */
		TArray<FResolvedKey> Keys;

		/** Axes AnalogInput left at a non-zero value. */
		TArray<FHeldAxis> Axes;

		/** Timed AnalogInput holds still running. Each ends by itself, so the watchdog does not count them. */
		TArray<TWeakPtr<FTimedAxisHold>> TimedAxes;

		/** Index of the entry in Items for the same key and Slate user as Key, or INDEX_NONE. */
		static int32 FindKey(const TArray<FResolvedKey>& Items, const FResolvedKey& Key);

		/** Key with the modifier keys KeyDown holds for its user added to its own, as its events should carry them. */
		FResolvedKey WithHeldModifiers(const FResolvedKey& Key) const;

		/** Ends the hold KeyDown has on Key for its user, as releasing a held key on a keyboard does. True when there was one. */
		bool ForgetKey(const FResolvedKey& Key);

		/** True when a button, finger, key or axis is held, timed axis holds aside. */
		bool IsHoldingAnything() const;

		/** Seconds before the watchdog releases everything, or 0 when nothing is held or the watchdog is off. */
		double GetSecondsUntilAutoRelease() const;

	private:

		bool TickWatchdog(float DeltaTime);

		double LastActivityTime = 0.0;

		/** Alive while a button or finger is held, so the pressed widget stays hovered between tool calls with the application in the background. */
		TUniquePtr<FScopedInactiveAppInput> InactiveAppInput;

		FTSTicker::FDelegateHandle WatchdogHandle;
	};
}
