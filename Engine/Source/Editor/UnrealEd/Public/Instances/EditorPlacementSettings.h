// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Instances/InstancedPlacementClientInfo.h"

#include "EditorPlacementSettings.generated.h"

class AInstancedPlacementPartitionActor;
struct FISMComponentDescriptor;
class FArchive;
struct FPropertyChangedEvent;

UCLASS()
class UEditorInstancedPlacementSettings : public UInstancedPlacemenClientSettings
{
	GENERATED_BODY()

public:
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostLoad() override;
	virtual void Serialize(FArchive& Ar) override;

	virtual void RegisterISMDescriptors(AInstancedPlacementPartitionActor* ParentPartitionActor, TSortedMap<int32, TArray<FTransform>>& ISMDefinition) const override;
};