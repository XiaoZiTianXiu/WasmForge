// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnalyticsEventAttribute.h"

class UGaussianSplat;
class UGaussianSplatImportOptions;

namespace GaussianSplatAnalytics
{
	enum class EImportOperation : uint8
	{
		Import,
		Reimport
	};

	struct FImportEvent
	{
		FImportEvent(EImportOperation InOperation, const FString& Extension, const UGaussianSplatImportOptions& Options);
		~FImportEvent();
		FImportEvent(const FImportEvent&) = delete;
		FImportEvent& operator=(const FImportEvent&) = delete;

		void SetSuccess(const UGaussianSplat& Asset);
		double ImportDurationMs = 0.0;

	private:
		bool bSucceeded = false;
		EImportOperation Operation;
		TArray<FAnalyticsEventAttribute> Attributes;
	};

	void RecordPlacement(const UGaussianSplat& Asset);

#if WITH_DEV_AUTOMATION_TESTS
	// TODO: After telemetry CL 60511940 is complete, isolate tests in one opt-in editor module
	// with grouped test files and a minimal capture interface. Keep this out of the telemetry CL.
	DECLARE_DELEGATE_TwoParams(FTestEventSink, const FString&, const TArray<FAnalyticsEventAttribute>&);
	FTestEventSink& GetTestEventSink();
#endif
}
