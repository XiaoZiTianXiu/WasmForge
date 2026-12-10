// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

// TraceInsights
#include "Insights/IUnrealInsightsModule.h"

namespace UE::Insights
{

class FTableImporter;

////////////////////////////////////////////////////////////////////////////////////////////////////

class FTableImportTool : public TSharedFromThis<FTableImportTool>, public IInsightsComponent
{
public:
	FTableImportTool();
	virtual ~FTableImportTool();

	static TSharedPtr<FTableImportTool> CreateInstance();
	static TSharedPtr<FTableImportTool> Get();

	// IInsightsComponent
	virtual void Initialize(IUnrealInsightsModule& InsightsModule) override {}
	virtual void Shutdown() override {}
	virtual void RegisterMajorTabs(IUnrealInsightsModule& InsightsModule) override {}
	virtual void UnregisterMajorTabs() override {}
	virtual void OnWindowClosedEvent() override;

	void StartImportProcess();
	void ImportFile(const FString& Filename);

	void StartDiffProcess();
	void DiffFiles(const FString& FilenameA, const FString& FilenameB);

private:
	static TSharedPtr<FTableImportTool> Instance;

	TSharedRef<FTableImporter> TableImporter;
};

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace UE::Insights
