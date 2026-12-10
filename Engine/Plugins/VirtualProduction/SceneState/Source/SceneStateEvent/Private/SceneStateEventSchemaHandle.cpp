// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEventSchemaHandle.h"
#include "SceneStateEventSchema.h"
#include "SceneStateEventSchemaCollection.h"
#include "StructUtils/StructView.h"
#include "StructUtils/UserDefinedStruct.h"

UUserDefinedStruct* FSceneStateEventSchemaHandle::GetEventStruct() const
{
	return EventStruct.LoadSynchronous();
}

USceneStateEventSchemaObject* FSceneStateEventSchemaHandle::GetEventSchema() const
{
	return EventSchema.LoadSynchronous();
}

FStructView FSceneStateEventSchemaHandle::GetDefaultDataView() const
{
	if (UUserDefinedStruct* Struct = GetEventStruct())
	{
		return FStructView(Struct, const_cast<uint8*>(Struct->GetDefaultInstance()));
	}
	return FStructView();
}
