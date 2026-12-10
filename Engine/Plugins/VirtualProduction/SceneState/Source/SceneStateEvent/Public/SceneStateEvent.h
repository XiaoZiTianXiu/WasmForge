// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "SceneStateEvent.generated.h"

/** Holds the name and payload data of an Event handled by Scene State */
USTRUCT()
struct FSceneStateEvent
{
    friend class USceneStateEventSchemaObject;

    GENERATED_BODY()

    FSceneStateEvent() = default;

    const FGuid& GetId() const
    {
        return Id;
    }

    FConstStructView GetDataView() const
    {
        return Data;
    }

    FStructView GetDataViewMutable()
    {
        return Data;
    }

private:
    /** Id of the Schema that was used to create this Event */
    UPROPERTY(meta=(IgnoreForMemberInitializationTest))
    FGuid Id;

    /** Payload Data of the Event */
    UPROPERTY()
    FInstancedStruct Data;
};
