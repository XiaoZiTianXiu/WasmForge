// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FHittestGrid;
class FOutputDevice;
class SWidget;
class SWindow;

/**
 * Displays and manually redraws initialization content in a PIE preview window while normal
 * Slate ticking is blocked by render startup.
 */
class FMoviePipelinePIEInitializationScreen
{
public:
	FMoviePipelinePIEInitializationScreen() = default;
	~FMoviePipelinePIEInitializationScreen();

	/** Starts displaying initialization content in the supplied preview window. */
	void Start(const TSharedRef<SWindow>& InWindow, bool bInRenderingOffscreen);

	/** Removes initialization content and unregisters its log heartbeat. */
	void Stop();

	/** Whether initialization content is currently active and being pumped. */
	bool IsActive() const { return bIsActive; }

private:
	/** Ticks and repaints initialization content while startup blocks the normal frame loop. */
	void Pump();

	/** Manually paints the initialization overlay into the preview window draw buffer. */
	bool Redraw();

private:
	TWeakPtr<SWindow> WeakWindow;
	TSharedPtr<SWidget> ContentWidget;
	TSharedPtr<FHittestGrid> HittestGrid;
	TUniquePtr<FOutputDevice> LogHeartbeat;
	double LastPumpTime = 0.0;
	bool bIsActive = false;
};
