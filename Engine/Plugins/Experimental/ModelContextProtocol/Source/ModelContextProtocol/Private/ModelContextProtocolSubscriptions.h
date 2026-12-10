// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"
#include "HttpResultCallback.h"

class FJsonObject;
class FJsonValue;
class FSharedBuffer;
struct FHttpServerRequest;

namespace UE::ModelContextProtocol { class FServerAccessor; }

namespace UE::ModelContextProtocol::Private
{
	class FModelContextProtocolTasks;
	class FModelContextProtocolSubscriptions
	{
	public:
		~FModelContextProtocolSubscriptions();
		void Listen(const FHttpServerRequest& Request, const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonObject>& Params, const FHttpResultCallback& OnComplete);
		void ScheduleToolsListChanged();
		void ScheduleResourceChanged(const FString& Uri);
		void ScheduleTaskChanged(const FString& TaskId);
		void SetTasks(const TSharedRef<FModelContextProtocolTasks>& InTasks);
		void Tick(bool bCanPublish);
		void Stop();
		void DumpState() const;

	private:
		friend class UE::ModelContextProtocol::FServerAccessor;
		void GetCounts(int32& ActiveStreams, int32& PendingIdentifiers, int32& QueuedChunks) const;
#if WITH_TESTS
		void MakeHeartbeatsDue();
		int32 CountPayloadReferences(const FSharedBuffer& Payload) const;
#endif
		struct FSubscription;
		TMap<FGuid, TSharedRef<FSubscription>> Subscriptions;
		TWeakPtr<FModelContextProtocolTasks> Tasks;
		bool bStopped = false;
		bool bTicking = false;
	};
}
