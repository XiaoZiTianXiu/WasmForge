// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Pipeline/Node.h"
#include "CameraCalibration.h"
#include "UObject/ObjectPtr.h"

#define UE_API METAHUMANPIPELINE_API


namespace UE
{
	namespace Wrappers
	{
		class FMetaHumanDepthMapDiagnostics;
	}
}

class IDepthMapDiagnosticsInterface;

namespace UE::MetaHuman::Pipeline
{

	class FUEImageDataType;

	class FDepthMapDiagnosticsNode : public FNode
	{
	public:

		TArray<FCameraCalibration> Calibrations;
		FString Camera;

		enum ErrorCode
		{
			FailedToInitialize = 0,
			FailedToFindCalibration
		};

		UE_API FDepthMapDiagnosticsNode(const FString& InName);

		UE_API virtual bool Start(const TSharedPtr<FPipelineData>& InPipelineData) override;
		UE_API virtual bool Process(const TSharedPtr<FPipelineData>& InPipelineData) override;
		UE_API virtual bool End(const TSharedPtr<FPipelineData>& InPipelineData) override;

	private:

		TSharedPtr<IDepthMapDiagnosticsInterface> Diagnostics = nullptr;
	};


}

#undef UE_API
