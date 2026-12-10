// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Containers/Utf8String.h"
#include "HAL/Platform.h"
#include "Templates/Atomic.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "HttpResultCallback.h"
#include "Memory/SharedBuffer.h"
#include "Memory/CompositeBuffer.h"

class FJsonObject;
class FJsonValue;
struct IModelContextProtocolTool;
struct FModelContextProtocolToolRequestId;

namespace UE::ModelContextProtocol
{
	class FServerAccessor;
	namespace Private
	{
		class FToolInvocation;

		class FModelContextProtocolTasks : public TSharedFromThis<FModelContextProtocolTasks>
		{
		public:
			FModelContextProtocolTasks(TWeakPtr<bool> InServerLifetimeToken, TFunction<bool()> InCanExecute);
			~FModelContextProtocolTasks();
			bool TryCreate(const TSharedPtr<IModelContextProtocolTool>& Tool, const FString& ToolName, const TSharedPtr<FJsonObject>& Arguments, const TSharedPtr<FJsonValue>& RequestId, int32 RequestBytes, const FHttpResultCallback& OnComplete);
			void ProcessRequest(const FString& Method, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonValue>& RequestId, const FHttpResultCallback& OnComplete);
			void Tick();
			void Stop();
			void DumpState() const;
			bool Contains(const FString& TaskId) const;
			bool IsTerminal(const FString& TaskId) const;
			TOptional<FCompositeBuffer> CreateNotification(const FString& TaskId, const TSharedPtr<FJsonValue>& SubscriptionId) const;
			TFunction<void(const FString&)> OnTaskChanged;

		private:
			friend class UE::ModelContextProtocol::FServerAccessor;
			enum class ETaskStatus : uint8 { Working, Completed, Failed, Cancelled };
			static const TCHAR* LexToString(ETaskStatus Status);
			struct FTask;
			struct FCompletion;
			TMap<FString, TSharedRef<FTask>> Tasks;
			TArray<TPair<FString, FGuid>> PendingStarts;
			TArray<FString> PendingCancellations;
			TWeakPtr<bool> ServerLifetimeToken;
			TFunction<bool()> CanExecute;
			TFunction<FDateTime()> Clock;
			FDateTime NextExpiry = FDateTime::MaxValue();
			uint64 ReservedResultBytes = 0;
			TSharedRef<TAtomic<uint64>> ResultBudget;
			int32 UnfinishedTasks = 0;
			bool bStopped = false;
			bool bTicking = false;
			uint64 ExecutionFallbacks = 0;
			uint64 RecordFallbacks = 0;
			uint64 PayloadFallbacks = 0;
			uint64 RequestFallbacks = 0;

			uint64 GetStoredResultBytes() const;
#if WITH_TESTS
			FSharedBuffer GetPayload(const FString& TaskId) const;
#endif
			void RemoveExpired();
			const TSharedRef<FTask>* FindExactTask(const FString& TaskId) const;
			void Complete(const FString& TaskId, const FGuid& InvocationId, FCompletion Completion);
			void Finish(const TSharedRef<FTask>& Task, ETaskStatus Status, const FSharedBuffer& Result = {}, int32 ErrorCode = 0, const FString& ErrorMessage = FString());
			void DrainCancellations();
			FCompositeBuffer SerializeTask(const FTask& Task, const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonValue>& SubscriptionId) const;
		};
	}
}
