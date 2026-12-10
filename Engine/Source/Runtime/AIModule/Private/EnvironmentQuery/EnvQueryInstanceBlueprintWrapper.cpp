// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnvironmentQuery/EnvQueryInstanceBlueprintWrapper.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_ActorBase.h"
#include "EnvironmentQuery/EnvQueryManager.h"
#include "Kismet/KismetSystemLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnvQueryInstanceBlueprintWrapper)

UEnvQueryInstanceBlueprintWrapper::UEnvQueryInstanceBlueprintWrapper(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, QueryID(INDEX_NONE)
{

}

void UEnvQueryInstanceBlueprintWrapper::OnQueryFinished(TSharedPtr<FEnvQueryResult> Result)
{
	check(Result.IsValid());
	QueryResult = Result;
	ItemType = Result->ItemType;
	OptionIndex = Result->OptionIndex;

	OnQueryFinishedEvent.Broadcast(this, Result->GetRawStatus());

	// remove our reference to the query instance
	QueryInstance = nullptr;

	// unregister self, no longer shielded from GC
	UEnvQueryManager* EnvQueryManager = Cast<UEnvQueryManager>(GetOuter());
	if (ensure(EnvQueryManager))
	{
		EnvQueryManager->UnregisterActiveWrapper(*this);
	}
}

float UEnvQueryInstanceBlueprintWrapper::GetItemScore(int32 ItemIndex) const
{
	return QueryResult.IsValid() ? QueryResult->GetItemScore(ItemIndex) : -1.f;
}

bool UEnvQueryInstanceBlueprintWrapper::GetQueryResultsAsActors(TArray<AActor*>& ResultActors) const
{
	ResultActors.Empty();

	if (QueryResult.IsValid() && 
		(QueryResult->GetRawStatus() == EEnvQueryStatus::Success) &&
		(ItemType.Get() != nullptr) &&
		ItemType->IsChildOf(UEnvQueryItemType_ActorBase::StaticClass()))
	{
		if (RunMode != EEnvQueryRunMode::AllMatching)
		{
			ResultActors.Add(QueryResult->GetItemAsActor(0));
		}
		else
		{
			QueryResult->GetAllAsActors(ResultActors);
		}

		return (ResultActors.Num() > 0);
	}

	return false;
}

TArray<AActor*> UEnvQueryInstanceBlueprintWrapper::GetResultsAsActors() const
{
	TArray<AActor*> Results;

	if (QueryResult.IsValid() && 
		(ItemType.Get() != nullptr) &&
		ItemType->IsChildOf(UEnvQueryItemType_ActorBase::StaticClass()))
	{
		if (RunMode != EEnvQueryRunMode::AllMatching)
		{
			Results.Add(QueryResult->GetItemAsActor(0));
		}
		else
		{
			QueryResult->GetAllAsActors(Results);
		}
	}

	return Results;
}

bool UEnvQueryInstanceBlueprintWrapper::GetQueryResultsAsLocations(TArray<FVector>& ResultLocations) const
{
	ResultLocations.Empty();

	if (QueryResult.IsValid() &&
		(QueryResult->GetRawStatus() == EEnvQueryStatus::Success))
	{
		if (RunMode != EEnvQueryRunMode::AllMatching)
		{
			ResultLocations.Add(QueryResult->GetItemAsLocation(0));
		}
		else
		{
			QueryResult->GetAllAsLocations(ResultLocations);
		}

		return (ResultLocations.Num() > 0);
	}

	return false;
}

bool UEnvQueryInstanceBlueprintWrapper::GetQueryResultsAsTransforms(TArray<FTransform>& ResultTransforms) const
{
	ResultTransforms.Empty();

	if (QueryResult.IsValid() &&
		(QueryResult->GetRawStatus() == EEnvQueryStatus::Success))
	{
		if (RunMode != EEnvQueryRunMode::AllMatching)
		{
			ResultTransforms.Add(QueryResult->GetItemAsTransform(0));
		}
		else
		{
			QueryResult->GetAllAsTransforms(ResultTransforms);
		}

		return (ResultTransforms.Num() > 0);
	}

	return false;
}

TArray<FVector> UEnvQueryInstanceBlueprintWrapper::GetResultsAsLocations() const
{
	TArray<FVector> Results;

	if (QueryResult.IsValid())
	{
		if (RunMode != EEnvQueryRunMode::AllMatching)
		{
			Results.Add(QueryResult->GetItemAsLocation(0));
		}
		else
		{
			QueryResult->GetAllAsLocations(Results);
		}
	}

	return Results;
}

void UEnvQueryInstanceBlueprintWrapper::RunQuery(const EEnvQueryRunMode::Type InRunMode, FEnvQueryRequest& QueryRequest)
{
	RunMode = InRunMode;
	QueryResult = nullptr;
	QueryInstance = nullptr;
	QueryID = QueryRequest.Execute(RunMode, this, &UEnvQueryInstanceBlueprintWrapper::OnQueryFinished);
	if (QueryID != INDEX_NONE)
	{
		// register self as a wrapper needing shielding from GC
		UEnvQueryManager* EnvQueryManager = Cast<UEnvQueryManager>(GetOuter());
		if (ensure(EnvQueryManager))
		{
			EnvQueryManager->RegisterActiveWrapper(*this);
			// Execute ran the query in the manager of the querier's world, which can differ from the world context's; query IDs are per manager.
			if (UEnvQueryManager* RunningManager = UEnvQueryManager::GetCurrent(QueryRequest.World))
			{
				QueryInstance = RunningManager->FindQueryInstance(QueryID);
			}
		}
	}
}

void UEnvQueryInstanceBlueprintWrapper::SetNamedParam(FName ParamName, float Value)
{
	FEnvQueryInstance* InstancePtr = QueryInstance.Get();
	if (InstancePtr != nullptr)
	{
		InstancePtr->NamedParams.Add(ParamName, Value);
	}
}

namespace UE::AI::EQS::Private
{
	void RaiseWrapperScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}
}

TEnumAsByte<EEnvQueryStatus::Type> UEnvQueryInstanceBlueprintWrapper::GetQueryStatus() const
{
	if (QueryResult.IsValid())
	{
		return QueryResult->GetRawStatus();
	}
	if (QueryInstance.IsValid())
	{
		// A query removed without notification (e.g. SilentlyRemoveAllQueriesByQuerier) never reaches OnQueryFinished.
		return QueryInstance->GetRawStatus();
	}
	UE::AI::EQS::Private::RaiseWrapperScriptError(FString::Printf(TEXT("%s has no query: it was never run, or RunEQSQuery could not start it (see LogEQS)"), *GetName()));
	return EEnvQueryStatus::Failed;
}

bool UEnvQueryInstanceBlueprintWrapper::IsQueryFinished() const
{
	return GetQueryStatus() != EEnvQueryStatus::Processing;
}

bool UEnvQueryInstanceBlueprintWrapper::AbortQuery()
{
	if (QueryResult.IsValid() || (QueryInstance.IsValid() && QueryInstance->IsFinished()))
	{
		return false;
	}
	// The query runs in its querier's world, which can differ from the wrapper's (the world context's); query IDs are per manager.
	UEnvQueryManager* RunningManager = QueryInstance.IsValid() ? UEnvQueryManager::GetCurrent(QueryInstance->World) : nullptr;
	if (RunningManager == nullptr || RunningManager->FindQueryInstance(QueryID) != QueryInstance)
	{
		UE::AI::EQS::Private::RaiseWrapperScriptError(FString::Printf(TEXT("%s has no running query: it was never run, or RunEQSQuery could not start it (see LogEQS)"), *GetName()));
		return false;
	}
	return RunningManager->AbortQuery(QueryID);
}

void UEnvQueryInstanceBlueprintWrapper::SetInstigator(const UObject* Object)
{
#if !UE_BUILD_SHIPPING
	Instigator = Object;
#endif // !UE_BUILD_SHIPPING
}

bool UEnvQueryInstanceBlueprintWrapper::IsSupportedForNetworking() const
{
	// this object can't be replicated, but there are dragons in the land of blueprint...
	FEnvQueryInstance* InstancePtr = QueryInstance.Get();
	FString InstigatorName = "not available in shipping";
#if !UE_BUILD_SHIPPING
	InstigatorName = *GetNameSafe(Instigator.Get());
#endif // !UE_BUILD_SHIPPING

	UE_LOGF(LogEQS, Warning, "%ls can't be replicated over network!\n- Query: %ls\n- Querier:%ls\n- Instigator:%ls",
		*GetName(),
		InstancePtr ? *InstancePtr->QueryName : TEXT("instance not found"),
		InstancePtr ? *GetNameSafe(InstancePtr->Owner.Get()) : TEXT("instance not found"),
		*InstigatorName);

	return false;
}

