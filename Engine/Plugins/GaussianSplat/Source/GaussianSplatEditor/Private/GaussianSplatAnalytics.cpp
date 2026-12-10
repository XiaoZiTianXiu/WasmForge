// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatAnalytics.h"

#include "GaussianSplat.h"
#include "GaussianSplatImportOptions.h"
#include "EngineAnalytics.h"

namespace GaussianSplatAnalytics
{
#if WITH_DEV_AUTOMATION_TESTS
	FTestEventSink& GetTestEventSink()
	{
		static FTestEventSink Sink;
		return Sink;
	}
#endif

	static void RecordEvent(const TCHAR* EventName, const TArray<FAnalyticsEventAttribute>& Attributes)
	{
		if (GIsAutomationTesting)
		{
#if WITH_DEV_AUTOMATION_TESTS
			GetTestEventSink().ExecuteIfBound(EventName, Attributes);
#endif
			return;
		}

		if (FEngineAnalytics::IsAvailable())
		{
			FEngineAnalytics::GetProvider().RecordEvent(EventName, Attributes);
		}
	}

	static const TCHAR* GetCoordinateSpaceName(EGaussianSplatImportCoordinateSpace CoordinateSpace)
	{
		switch (CoordinateSpace)
		{
			case EGaussianSplatImportCoordinateSpace::Automatic: return TEXT("Automatic");
			case EGaussianSplatImportCoordinateSpace::None: return TEXT("None");
			case EGaussianSplatImportCoordinateSpace::RH_RUB: return TEXT("RH_RUB");
			case EGaussianSplatImportCoordinateSpace::RH_RDF: return TEXT("RH_RDF");
			default: return TEXT("Unknown");
		}
	}

	FImportEvent::FImportEvent(EImportOperation InOperation, const FString& Extension, const UGaussianSplatImportOptions& Options)
		: Operation(InOperation)
	{
		const TCHAR* Format = TEXT("Unknown");
		if (Extension.Equals(TEXT("ply"), ESearchCase::IgnoreCase))
		{
			Format = TEXT("PLY");
		}
		else if (Extension.Equals(TEXT("spz"), ESearchCase::IgnoreCase))
		{
			Format = TEXT("SPZ");
		}

		Attributes.Reserve(8);
		Attributes.Emplace(TEXT("Format"), Format);
		Attributes.Emplace(TEXT("CoordinateSpace"), GetCoordinateSpaceName(Options.CoordinateSpace));
		Attributes.Emplace(TEXT("ImportScale"), Options.ImportScale);
		Attributes.Emplace(TEXT("SHDegreeLimit"), Options.SHMaxDegree.IsSet()
			? LexToString(Options.SHMaxDegree.GetValue()) : FString(TEXT("Unlimited")));
	}

	FImportEvent::~FImportEvent()
	{
		Attributes.Emplace(TEXT("Outcome"), bSucceeded ? TEXT("Success") : TEXT("Failed"));
		Attributes.Emplace(TEXT("ImportDurationMs"), ImportDurationMs);
		RecordEvent(Operation == EImportOperation::Import
			? TEXT("Editor.Usage.GaussianSplat.Import") : TEXT("Editor.Usage.GaussianSplat.Reimport"), Attributes);
	}

	void FImportEvent::SetSuccess(const UGaussianSplat& Asset)
	{
		bSucceeded = true;
		Attributes.Emplace(TEXT("NumSplats"), Asset.GetNumSplats());
		Attributes.Emplace(TEXT("SHDegree"), Asset.GetSHDegree());
	}

	void RecordPlacement(const UGaussianSplat& Asset)
	{
		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Reserve(2);
		Attributes.Emplace(TEXT("NumSplats"), Asset.GetNumSplats());
		Attributes.Emplace(TEXT("SHDegree"), Asset.GetSHDegree());
		RecordEvent(TEXT("Editor.Usage.GaussianSplat.PlaceActor"), Attributes);
	}
}
