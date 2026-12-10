// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogLine.h"
#include "NavLogTypes.h"

namespace NavLogLine
{
	FString FormatLogLine(const FNavLogRecord& R)
	{
		switch (R.EventType)
		{
		case ENavLogEventType::AttemptNavigation:
			return FString::Printf(
				TEXT("[SlateNav] AttemptNavigation user=%d dir=%s genesis=%s method=%s frame=%lld from='%s' to='%s'"),
				R.UserIndex, *R.NavDirection, *R.NavGenesis, *R.NavMethod, R.FrameCounter,
				*R.SourceWidget.DebugName, *R.DestinationWidget.DebugName);

		case ENavLogEventType::Input:
			return FString::Printf(
				TEXT("[SlateNav] Input user=%d event=%s key=%s frame=%lld handler='%s'"),
				R.UserIndex, *R.InputEventName, *R.KeyName.ToString(), R.FrameCounter,
				*R.HandlerWidget.DebugName);

		default: // FocusReceived / FocusLost / FocusChanging / ExecuteNavigation
			return FString::Printf(
				TEXT("[SlateNav] %s user=%d cause=%s key=%s frame=%lld from='%s' to='%s'"),
				NavLogTypes::EventTypeName(R.EventType), R.UserIndex, *R.FocusCause, *R.KeyName.ToString(),
				R.FrameCounter, *R.OldWidget.DebugName, *R.NewWidget.DebugName);
		}
	}
}
