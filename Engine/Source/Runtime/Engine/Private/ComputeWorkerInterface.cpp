// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeWorkerInterface.h"
#include "UObject/NameTypes.h"

void IComputeTaskWorker::SubmitWork(FRDGBuilder& GraphBuilder, FName InExecutionGroupName, ERHIFeatureLevel::Type InFeatureLevel)
{
	FComputeContext Context = FComputeContext
	{
		.GraphBuilder = GraphBuilder,
		.ExecutionGroupName = InExecutionGroupName,
		.FeatureLevel = InFeatureLevel,
		.Scene = nullptr,
		.View = nullptr,
	};

	SubmitWork(Context);
}

FName ComputeTaskExecutionGroup::Immediate("Immediate");
FName ComputeTaskExecutionGroup::EndOfFrameUpdate("EndOfFrameUpdate");
FName ComputeTaskExecutionGroup::BeginInitViews("BeginInitViews");
FName ComputeTaskExecutionGroup::PostTLASBuild("PostTLASBuild");
