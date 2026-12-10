// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IRewindDebuggerExtension.h"
#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"

class IRewindDebugger;

namespace UE::FieldNotification
{

class FRewindDebuggerExtension : public IRewindDebuggerExtension
{
public:
	virtual void Update(float DeltaTime, IRewindDebugger* RewindDebugger) override;
};

//~ @todo this extension should be moved to a runtime module to support trace recording on non-editor targets
class FRewindDebuggerRuntimeExtension : public IRewindDebuggerRuntimeExtension
{
public:
	virtual void RecordingStarted() override;
	virtual void RecordingStopped() override;
};

} //namespace
