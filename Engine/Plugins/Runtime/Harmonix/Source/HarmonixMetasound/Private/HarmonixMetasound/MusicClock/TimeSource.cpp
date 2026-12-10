// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMetasound/MusicClock/TimeSource.h"

Harmonix::ESourceEvent Harmonix::ITimeSource::SourceEventFromStateTransition(ESourceState PrevState, ESourceState NewState)
{
	switch (PrevState)
	{
	case ESourceState::Stopped:
		switch (NewState)
		{
		case ESourceState::Running:
			return ESourceEvent::Start;
		default:
			return ESourceEvent::None;
		}
	case ESourceState::Running:
		switch (NewState)
		{
		case ESourceState::Running:
			return ESourceEvent::Advance;
		case ESourceState::Stopped:
			return ESourceEvent::Stop;
		case ESourceState::Paused:
			return ESourceEvent::Pause;
		default:
			return ESourceEvent::None;
		}
	case ESourceState::Paused:
		switch (NewState)
		{
		case ESourceState::Running:
			return ESourceEvent::Continue;
		case ESourceState::Stopped:
			return ESourceEvent::Stop;
		case ESourceState::Paused:
		default:
			return ESourceEvent::None;
		}
	default:
		return ESourceEvent::None;
	}
}