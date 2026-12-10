// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkExecutorArguments.h"
#include "DataLinkExecutor.h"

FDataLinkExecutorArguments::FDataLinkExecutorArguments(const FDataLinkInstance& InInstance)
	: Instance(InInstance)
{
}

FDataLinkExecutorArguments::FDataLinkExecutorArguments(FDataLinkInstance&& InInstance)
	: Instance(MoveTemp(InInstance))
{
}

#if WITH_DATALINK_CONTEXT
FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetContextName(const FString& InContextName)
{
	ContextName = InContextName;
	return MoveTemp(*this);
}

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetContextName(FString&& InContextName)
{
	ContextName = MoveTemp(InContextName);
	return MoveTemp(*this);
}
#endif

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetContextObject(UObject* InContextObject)
{
	ContextObject = InContextObject;
	return MoveTemp(*this);
}

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetSink(const TSharedPtr<FDataLinkSink>& InSink)
{
	Sink = InSink;
	return MoveTemp(*this);
}

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetOutputProcessors(TConstArrayView<UDataLinkProcessor*> InOutputProcessors)
{
	OutputProcessors = InOutputProcessors;
	return MoveTemp(*this);
}

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetOnOutputData(FOnDataLinkOutputData&& InDelegate)
{
	OnOutputData = MoveTemp(InDelegate);
	return MoveTemp(*this);
}

FDataLinkExecutorArguments&& FDataLinkExecutorArguments::SetOnFinished(FOnDataLinkExecutionFinished&& InDelegate)
{
	OnExecutionFinished = MoveTemp(InDelegate);
	return MoveTemp(*this);
}
