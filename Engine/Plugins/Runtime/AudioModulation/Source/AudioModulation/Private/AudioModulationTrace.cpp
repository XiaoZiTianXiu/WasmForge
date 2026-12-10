// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationTrace.h"

#include "Internationalization/Internationalization.h"

#define LOCTEXT_NAMESPACE "AudioInsightsEventLog"

namespace Audio::Modulation::Trace::EventLog::ID
{
	const FString ModulatorActivated   = LOCTEXT("EventLogTraceMessage_ModulatorActivated",   "Modulator Activated").ToString();
	const FString ModulatorDeactivated = LOCTEXT("EventLogTraceMessage_ModulatorDeactivated", "Modulator Deactivated").ToString();
} // namespace Audio::Modulation::Trace::EventLog::ID

#undef LOCTEXT_NAMESPACE
