// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::UnrealCanvasBridge::BackgroundThrottle
{
	/**
	 * Keeps the editor at full rate for the next Seconds even while another app is in front, whatever
	 * UnrealCanvas.ThrottleInBackground says: for work the user just started from this editor that another program now
	 * asks it for, such as Unreal Canvas App exporting the assets dropped on it. A later call that ends sooner does not
	 * shorten an earlier one.
	 */
	void KeepFullRateFor(double Seconds);
}
