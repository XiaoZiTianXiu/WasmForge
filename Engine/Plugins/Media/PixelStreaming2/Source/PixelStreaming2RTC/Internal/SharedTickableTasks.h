// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EpicRtcConferenceUtils.h"
#include "TickableTask.h"

namespace UE::PixelStreaming2
{
	class FSharedTickableTasks
	{
	public:
		FSharedTickableTasks(TSharedPtr<FEpicRtcTickConferenceTask> InTickConferenceTask)
			: TickConferenceTask(InTickConferenceTask)
		{
		}

	private:
		
		TSharedPtr<FEpicRtcTickConferenceTask> TickConferenceTask;
	};
} // namespace UE::PixelStreaming2
