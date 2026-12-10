// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGGenSourceBase.h"

#include "PCGGenSourceWPStreamingSource.generated.h"

struct FWorldPartitionStreamingSource;

UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UE_DEPRECATED(5.7, "No longer supported.") UPCGGenSourceWPStreamingSource : public UObject, public IPCGGenSourceBase
{
	GENERATED_BODY()

public:
	//~ Begin IPCGGenSourceInterface
	PCG_API virtual TOptional<FVector> GetPosition() const override;
	PCG_API virtual TOptional<FVector> GetDirection() const override;
	virtual FString GetDebugName() const override { return GetName(); }
	//~ End IPCGGenSourceInterface

public:
	const FWorldPartitionStreamingSource* StreamingSource;
};
