// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetPredictionTestChannel.h"
#include "UObject/CoreNet.h"

namespace UE::Net::Private
{

void FNetPredictionTestChannel::Send(const FNetBitWriter& Writer)
{
	DataBuffer.Enqueue(Writer);
}

bool FNetPredictionTestChannel::HasPendingData()
{
	return !DataBuffer.IsEmpty();
}

FNetBitReader FNetPredictionTestChannel::Receive()
{
	const FNetBitWriter& Writer = DataBuffer.Peek();
	FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());

	DataBuffer.Pop();

	return MoveTemp(Reader);
}

}