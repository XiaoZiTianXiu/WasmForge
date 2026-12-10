// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compute/ComputeChannel.h"
#include <string.h>
#include <stdio.h>
#include "Compute/ComputeSocket.h"

FComputeChannel::FComputeChannel()
{
}

FComputeChannel::FComputeChannel(FComputeBufferReader InReader, FComputeBufferWriter InWriter)
	: Reader(MoveTemp(InReader))
	, Writer(MoveTemp(InWriter))
{
}

FComputeChannel::~FComputeChannel()
{
}

bool FComputeChannel::IsValid() const
{
	return Reader.IsValid();
}

size_t FComputeChannel::Send(const void* Data, size_t Size, int TimeoutMs)
{
	return Writer.Write(Data, Size, TimeoutMs);
}

size_t FComputeChannel::Recv(void* Data, size_t Size, int TimeoutMs)
{
	return Reader.Read(Data, Size, TimeoutMs);
}

void FComputeChannel::MarkComplete()
{
	Writer.MarkComplete();
}
