// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

namespace UE::CaptureManager
{

// Sends InFunction to be called on the GameThread and waits for the result
void CAPTUREUTILS_API CallOnGameThread(TFunction<void()> InFunction);

/**
 * Like CallOnGameThread, but gives up if InShouldGiveUp returns true before InFunction has started on the game thread;
 * by default, once engine exit is requested, as the game thread may then be waiting for the calling thread.
 * InShouldGiveUp is called by the waiting thread between waits and on the game thread just before starting, never at
 * the same time, and not once InFunction has started. Returns whether InFunction ran. A call that has started is always waited for, and one given up on never
 * runs, so InFunction may capture the caller's locals by reference. Called on the game thread, runs InFunction at once.
 */
bool CAPTUREUTILS_API TryCallOnGameThread(TFunction<void()> InFunction, TFunction<bool()> InShouldGiveUp = nullptr);

}