// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Injection/InjectionEvents.h"

#include "TraitCore/TraitEventList.h"

namespace UE::UAF
{
	void FInjection_InjectEvent::OnExpired(FTraitEventList& OutputEventList)
	{
		auto ActionEvent = MakeTraitEvent<FAnimNextModule_ActionEvent>();
		ActionEvent->ActionFunction = [Request = Request]()
			{
				Request->OnStatusUpdate(EInjectionStatus::Expired);
			};

		OutputEventList.Push(MoveTemp(ActionEvent));
	}

	void FInjection_StatusUpdateEvent::Execute() const
	{
		Request->OnStatusUpdate(Status);
	}

	void FInjection_TimelineUpdateEvent::Execute() const
	{
		Request->OnTimelineUpdate(TimelineState);
	}
}
