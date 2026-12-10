// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEventTemplate.h"
#include "StructUtils/UserDefinedStruct.h"

#if WITH_EDITOR
void FSceneStateEventTemplate::SyncEventData()
{
	const UUserDefinedStruct* EventStruct = EventSchemaHandle.GetEventStruct();
	if (EventData.GetScriptStruct() != EventStruct)
	{
		EventData.InitializeAs(EventStruct);
	}
}
#endif
