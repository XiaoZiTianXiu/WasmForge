// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Nodes/HyprsenseNodeBase.h"

#define UE_API METAHUMANPIPELINE_API

namespace UE::MetaHuman::Pipeline
{
	class FHyprsenseSparseNode : public FHyprsenseNodeBase
	{
	public:
		UE_API FHyprsenseSparseNode(const FString& InName);

		UE_API virtual bool Start(const TSharedPtr<FPipelineData>& InPipelineData) override;
		UE_API virtual bool Process(const TSharedPtr<FPipelineData>& InPipelineData) override;
		
		UE_DEPRECATED(5.8, "SetTrackers with GPU interface is deprecated. Use SetTrackers with RunSync interface instead.")
		UE_API bool SetTrackers(const TSharedPtr<UE::NNE::IModelInstanceGPU>& InFaceTracker, const TSharedPtr<UE::NNE::IModelInstanceGPU>& InFaceDetector);

		UE_API bool SetTrackers(const TSharedPtr<UE::NNE::IModelInstanceRunSync>& InFaceTracker, const TSharedPtr<UE::NNE::IModelInstanceRunSync>& InFaceDetector);
	};


	// The managed node is a version of the above that take care of loading the correct NNE models
	// rather than these being specified by an externally.

	class FHyprsenseSparseManagedNode : public FHyprsenseSparseNode
	{
	public:
		UE_API FHyprsenseSparseManagedNode(const FString& InName, const FString& InNNEBackend = "");

	};
}

#undef UE_API
