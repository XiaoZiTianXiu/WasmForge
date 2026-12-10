// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequenceRecorderActorGroup.h"
#include "SequenceRecorder.h"
#include "ActorRecording.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequenceRecorderActorGroup)

void USequenceRecorderActorGroup::PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.Property)
	{
		if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(USequenceRecorderActorGroup, SequenceName))
		{
			GroupName = *SequenceName;
			TargetLevelSequence = nullptr;

			for (UActorRecording* ActorRecording : RecordedActors)
			{
				if (ActorRecording != nullptr)
				{
					ActorRecording->TakeNumber = 1;
				}
			}
		}

		if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(USequenceRecorderActorGroup, SequenceName) ||
			PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(USequenceRecorderActorGroup, SequenceRecordingBasePath))
		{
			FSequenceRecorder::Get().ForceRefreshNextSequence();
		}
	}
}
