// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkProcessor.h"
#include "DataLinkExecutor.h"

void UDataLinkProcessor::Initialize(const FDataLinkExecutor& InExecutor)
{
	OnInitialize(InExecutor);
}

void UDataLinkProcessor::ProcessOutput(const FDataLinkExecutor& InExecutor, FConstStructView InOutputDataView)
{
	OnProcessOutput(InExecutor, InOutputDataView);
}

void UDataLinkProcessor::Finalize(const FDataLinkExecutor& InExecutor, EDataLinkExecutionResult InExecutionResult)
{
	OnFinalize(InExecutor, InExecutionResult);
}
