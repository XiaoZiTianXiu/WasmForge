// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEventSchemaCollection.h"
#include "SceneStateEventSchema.h"

USceneStateEventSchemaObject* USceneStateEventSchemaCollection::GetEventSchema(const FGuid& InEventSchemaId) const
{
	if (!InEventSchemaId.IsValid())
	{
		return nullptr;
	}

	for (USceneStateEventSchemaObject* EventSchema : EventSchemas)
	{
		if (EventSchema && EventSchema->Id == InEventSchemaId)
		{
			return EventSchema;
		}
	}

	return nullptr;
}
