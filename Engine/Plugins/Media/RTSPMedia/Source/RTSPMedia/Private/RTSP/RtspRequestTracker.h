// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "RtspMessage.h"

struct FRtspPendingRequest
{
	FRtspMessage Request;
	double SentTimestamp = 0.0;
};

class FRtspRequestTracker
{
public:
	void AddPendingRequest(int32 InCommandId, const FRtspPendingRequest& InRequest);
	bool HasPendingRequests() const;
	bool TakePendingRequest(const int32 CommandId, FRtspPendingRequest& OutRequest);
	TArray<FRtspPendingRequest> GetExpiredRequests(const double TimeoutSeconds);
	void Clear();
private:
	TMap<int32, FRtspPendingRequest> PendingRequests;
};
