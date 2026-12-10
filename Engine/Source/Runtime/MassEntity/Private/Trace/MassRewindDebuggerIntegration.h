// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"

/**
 * Runtime extension that enables/disables the Mass trace channel
 * when RewindDebugger recording starts/stops.
 */
class FMassRewindDebuggerRuntimeExtension final : public IRewindDebuggerRuntimeExtension
{
protected:
	virtual void RecordingStarted() override;
	virtual void RecordingStopped() override;
};
