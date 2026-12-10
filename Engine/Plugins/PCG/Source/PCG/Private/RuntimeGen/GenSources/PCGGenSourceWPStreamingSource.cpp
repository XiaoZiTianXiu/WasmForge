// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RuntimeGen/GenSources/PCGGenSourceWPStreamingSource.h"

#include "WorldPartition/WorldPartitionStreamingSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGGenSourceWPStreamingSource)

TOptional<FVector> UPCGGenSourceWPStreamingSource::GetPosition() const
{
	return StreamingSource ? StreamingSource->Location : TOptional<FVector>();
}

TOptional<FVector> UPCGGenSourceWPStreamingSource::GetDirection() const
{
	return StreamingSource ? StreamingSource->Rotation.Vector() : TOptional<FVector>();
}
