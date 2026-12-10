// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Queue.h"
#include "Containers/Set.h"

class FFabDownloadRequest;

class FFabDownloadQueue
{
private:
	static int32 DownloadQueueLimit;
	static TSet<FFabDownloadRequest*> DownloadQueue;
	static TQueue<FFabDownloadRequest*> WaitingQueue;

public:
	static void AddDownloadToQueue(FFabDownloadRequest* DownloadRequest);
};
