// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "ProfilingDebugging/TraceAuxiliary.h" // for FTraceAuxiliary::EConnectionType
#include "Trace/StoreClient.h"

class FAutomationTestBase;

namespace UE::Insights::Automation::TestNames
{

const FStringView FrontendTests = TEXTVIEW("UnrealInsights.Frontend.");
const FStringView FrontendUnitTests = TEXTVIEW("UnrealInsights.UnitTest.Frontend.");

inline FString GetFrontendTestBaseName()
{
	return FString(FrontendTests);
}

inline FString GetFrontendUnitTestBaseName()
{
	return FString(FrontendUnitTests);
}

} //namespace UE::Insights::Automation::TestNames

class FTestUtils
{
public:
	FTestUtils(FAutomationTestBase* Test);

	bool FileContainsString(const FString& PathToFile, const FString& ExpectedString, double Timeout) const;
	bool KillUTS(double Timeout = 30.0) const;
	FString GetUTSPath() const;
	bool SetupUTS(double Timeout = 30.0, bool bUseFork = false) const;
	bool IsUnrealTraceServerReady(const TCHAR* Host = TEXT("localhost"), int32 Port = 0U) const;
	void ResetSession() const;
	bool StartTracing(FTraceAuxiliary::EConnectionType ConnectionType, double Timeout = 10.0) const;
	bool IsTraceHasLiveStatus(const FString& TraceName, const TCHAR* Host = TEXT("localhost"), int32 Port = 0U) const;

private:
	FAutomationTestBase* Test;
	TSharedPtr<UE::Trace::FStoreClient> CreateStoreClient(const TCHAR* Host, int32 Port) const;
	uint32 GetValidSessionCount(TSharedPtr<UE::Trace::FStoreClient> StoreClient) const;
	const UE::Trace::FStoreClient::FTraceInfo* FindTraceInfoByName(TSharedPtr<UE::Trace::FStoreClient> StoreClient, const FString& TraceName) const;
};
