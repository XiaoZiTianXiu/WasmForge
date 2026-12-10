// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/WorldSubsystem.h"

#include "MeshPartitionEditorWorldSubsystem.generated.h"

namespace UE::MeshPartition
{
UCLASS(MinimalAPI, Transient)
class UMeshPartitionEditorWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool IsTickable() const override { return true; }
	virtual bool IsTickableInEditor() const override { return true; }
	virtual bool DoesSupportWorldType(EWorldType::Type InWorldType) const override { return InWorldType == EWorldType::Editor; }
	virtual TStatId GetStatId() const override;

	virtual void Tick(float InDeltaTime) override;

	static void ReportSectionStatus();
};
} // namespace UE::MeshPartition
