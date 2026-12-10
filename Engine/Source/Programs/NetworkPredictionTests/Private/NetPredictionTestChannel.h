// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Net/Core/Misc/ResizableCircularQueue.h"
#include "UObject/CoreNet.h"

namespace UE::Net::Private
{

struct FNetPredictionTestChannel
{
	void Send(const FNetBitWriter& Writer);
	bool HasPendingData();
	FNetBitReader Receive();

private:
	TResizableCircularQueue<FNetBitWriter> DataBuffer;
};

}