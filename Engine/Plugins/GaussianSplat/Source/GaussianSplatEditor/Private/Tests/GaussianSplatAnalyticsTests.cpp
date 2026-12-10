// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GaussianSplat.h"
#include "GaussianSplatActor.h"
#include "GaussianSplatActorFactory.h"
#include "GaussianSplatAnalytics.h"
#include "GaussianSplatFactory.h"
#include "GaussianSplatImportOptions.h"
#include "Editor.h"
#include "EditorFramework/AssetImportData.h"
#include "Elements/Framework/EngineElementsLibrary.h"
#include "Engine/World.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FeedbackContext.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/PlacementSubsystem.h"
#include "UObject/StrongObjectPtr.h"

THIRD_PARTY_INCLUDES_START
#include "zlib.h"
THIRD_PARTY_INCLUDES_END

namespace GaussianSplatAnalyticsTests
{
	struct FCapturedEvent
	{
		FString Name;
		TMap<FString, FString> Attributes;
	};

	struct FEventCapture
	{
		TArray<FCapturedEvent> Events;
		GaussianSplatAnalytics::FTestEventSink PreviousSink;

		FEventCapture()
			: PreviousSink(GaussianSplatAnalytics::GetTestEventSink())
		{
			check(GIsAutomationTesting);
			GaussianSplatAnalytics::GetTestEventSink().BindLambda(
				[this](const FString& Name, const TArray<FAnalyticsEventAttribute>& Attributes)
				{
					FCapturedEvent& Event = Events.AddDefaulted_GetRef();
					Event.Name = Name;
					for (const FAnalyticsEventAttribute& Attribute : Attributes)
					{
						Event.Attributes.Add(Attribute.GetName(), Attribute.GetValue());
					}
				}
			);
		}

		~FEventCapture()
		{
			GaussianSplatAnalytics::GetTestEventSink() = PreviousSink;
		}
	};

	struct FImportFeedback : FFeedbackContext
	{
		virtual void Serialize(const TCHAR*, ELogVerbosity::Type, const FName&) override {}
	};

	FString FixturePath(const TCHAR* Name)
	{
		return FPaths::Combine(IPluginManager::Get().FindPlugin(TEXT("GaussianSplat"))->GetBaseDir(),
			TEXT("Source/GaussianSplatTests/TestData/Ply"), Name);
	}

	UObject* ImportBytes(UGaussianSplatFactory& Factory, const TArray<uint8>& Bytes, const TCHAR* Extension)
	{
		FImportFeedback Feedback;
		const uint8* Buffer = Bytes.GetData();
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UGaussianSplat::StaticClass(), TEXT("PrivateTelemetryFixture"));
		return Factory.FactoryCreateBinary(UGaussianSplat::StaticClass(), GetTransientPackage(), Name, RF_Transient,
			nullptr, Extension, Buffer, Buffer + Bytes.Num(), &Feedback);
	}

	// One point with all degree-3 coefficients, allowing option limits to change the output degree.
	TArray<uint8> MakePly()
	{
		FString Header = TEXT("ply\nformat binary_little_endian 1.0\nelement vertex 1\n");
		const TCHAR* Properties[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("opacity"),
			TEXT("scale_0"), TEXT("scale_1"), TEXT("scale_2"), TEXT("rot_0"), TEXT("rot_1"), TEXT("rot_2"), TEXT("rot_3"),
			TEXT("f_dc_0"), TEXT("f_dc_1"), TEXT("f_dc_2") };
		for (const TCHAR* Property : Properties)
		{
			Header += FString::Printf(TEXT("property float %s\n"), Property);
		}

		for (int32 Index = 0; Index < 45; ++Index)
		{
			Header += FString::Printf(TEXT("property float f_rest_%d\n"), Index);
		}

		Header += TEXT("end_header\n");
		FTCHARToUTF8 Utf8(*Header);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		float Values[59] = {};
		Values[0] = 1.0f;
		Values[1] = 2.0f;
		Values[2] = 3.0f;
		Values[7] = 1.0f;
		Bytes.Append(reinterpret_cast<const uint8*>(Values), sizeof(Values));
		return Bytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsOptionsTest, "GaussianSplat.Editor.Analytics.ImportOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsOptionsTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> Factory(NewObject<UGaussianSplatFactory>());
	Factory->ImportOptions = NewObject<UGaussianSplatImportOptions>(Factory.Get());
	const EGaussianSplatImportCoordinateSpace Spaces[] = { EGaussianSplatImportCoordinateSpace::Automatic,
		EGaussianSplatImportCoordinateSpace::None, EGaussianSplatImportCoordinateSpace::RH_RUB, EGaussianSplatImportCoordinateSpace::RH_RDF };
	const TCHAR* SpaceNames[] = { TEXT("Automatic"), TEXT("None"), TEXT("RH_RUB"), TEXT("RH_RDF") };
	const TArray<uint8> Bytes = MakePly();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Factory->ImportOptions->CoordinateSpace = Spaces[Index];
		Factory->ImportOptions->ImportScale = 2.5f;
		Factory->ImportOptions->SHMaxDegree = Index;
		TStrongObjectPtr<UGaussianSplat> Asset(Cast<UGaussianSplat>(ImportBytes(*Factory, Bytes, TEXT("PLY"))));
		if (!TestNotNull(TEXT("Import succeeded"), Asset.Get()) || !TestEqual(TEXT("Exactly one event per attempt"), Capture.Events.Num(), Index + 1))
		{
			return false;
		}

		const FCapturedEvent& Event = Capture.Events.Last();
		TestEqual(TEXT("Import event"), Event.Name, TEXT("Editor.Usage.GaussianSplat.Import"));
		TestEqual(TEXT("Success schema has eight attributes"), Event.Attributes.Num(), 8);
		TestEqual(TEXT("Outcome"), Event.Attributes.FindRef(TEXT("Outcome")), TEXT("Success"));
		TestEqual(TEXT("Normalized format"), Event.Attributes.FindRef(TEXT("Format")), TEXT("PLY"));
		TestEqual(TEXT("Selected coordinate space"), Event.Attributes.FindRef(TEXT("CoordinateSpace")), SpaceNames[Index]);
		TestEqual(TEXT("Import scale"), FCString::Atof(*Event.Attributes.FindRef(TEXT("ImportScale"))), 2.5f);
		TestEqual(TEXT("SH limit"), Event.Attributes.FindRef(TEXT("SHDegreeLimit")), LexToString(Index));
		TestEqual(TEXT("Output SH degree"), Event.Attributes.FindRef(TEXT("SHDegree")), LexToString(Index));
		TestEqual(TEXT("Output count"), Event.Attributes.FindRef(TEXT("NumSplats")), TEXT("1"));
		TestTrue(TEXT("Positive duration"), FCString::Atod(*Event.Attributes.FindRef(TEXT("ImportDurationMs"))) > 0.0);
		TestFalse(TEXT("No failure on success"), Event.Attributes.Contains(TEXT("FailureReason")));
		TestEqual(TEXT("Actual output degree"), Asset->GetSHDegree(), Index);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsFailuresTest, "GaussianSplat.Editor.Analytics.ImportFailures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsFailuresTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> Factory(NewObject<UGaussianSplatFactory>());
	const TCHAR* Fixtures[] = { TEXT("Corrupt.ply"), TEXT("Truncated.ply"), TEXT("ZeroVertex.ply") };
	FImportFeedback Feedback;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		bool bCanceled = false;
		UObject* Result = Factory->FactoryCreateFile(UGaussianSplat::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UGaussianSplat::StaticClass()), RF_Transient,
			FixturePath(Fixtures[Index]), TEXT(""), &Feedback, bCanceled);
		TestNull(TEXT("Malformed fixture fails"), Result);
		if (!TestEqual(TEXT("One failure event"), Capture.Events.Num(), Index + 1))
		{
			return false;
		}

		const FCapturedEvent& Event = Capture.Events.Last();
		TestEqual(TEXT("Failure schema has six attributes"), Event.Attributes.Num(), 6);
		TestEqual(TEXT("Failure outcome"), Event.Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));
		TestFalse(TEXT("No detailed failure reason"), Event.Attributes.Contains(TEXT("FailureReason")));
		TestFalse(TEXT("No output statistics on failure"), Event.Attributes.Contains(TEXT("NumSplats")) || Event.Attributes.Contains(TEXT("SHDegree")));
	}

	TestNull(TEXT("Unknown extension fails"), ImportBytes(*Factory, MakePly(), TEXT("PrivateFileName.secret")));
	TestEqual(TEXT("Unknown format is sanitized"), Capture.Events.Last().Attributes.FindRef(TEXT("Format")), TEXT("Unknown"));
	TestEqual(TEXT("Unsupported extension outcome"), Capture.Events.Last().Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));
	for (const FCapturedEvent& Event : Capture.Events)
	{
		const TSet<FString> Allowed = { TEXT("Outcome"), TEXT("Format"), TEXT("ImportDurationMs"),
			TEXT("CoordinateSpace"), TEXT("ImportScale"), TEXT("SHDegreeLimit") };
		for (const TPair<FString, FString>& Attribute : Event.Attributes)
		{
			TestTrue(TEXT("Only agreed attributes"), Allowed.Contains(Attribute.Key));
			TestFalse(TEXT("No private name or path"), Attribute.Value.Contains(TEXT("Private")) || Attribute.Value.Contains(TEXT("/")) || Attribute.Value.Contains(TEXT("\\")));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsReimportTest, "GaussianSplat.Editor.Analytics.Reimport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsReimportTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> Factory(NewObject<UGaussianSplatFactory>());
	bool bCanceled = false;
	// Reimport reconstructs the UObject in place, which requires no TStrongObjectPtr references.
	// This synchronous test does not yield to garbage collection.
	UGaussianSplat* Asset = Cast<UGaussianSplat>(Factory->ImportObject(UGaussianSplat::StaticClass(),
		GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UGaussianSplat::StaticClass()), RF_Transient,
		FixturePath(TEXT("Minimal.ply")), TEXT(""), bCanceled));
	if (!TestNotNull(TEXT("Import through public entry point"), Asset) || !TestEqual(TEXT("Single import event"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Default coordinate option"), Capture.Events[0].Attributes.FindRef(TEXT("CoordinateSpace")), TEXT("Automatic"));
	TestEqual(TEXT("Default scale"), FCString::Atof(*Capture.Events[0].Attributes.FindRef(TEXT("ImportScale"))), 100.0f);
	TestEqual(TEXT("Default SH limit"), Capture.Events[0].Attributes.FindRef(TEXT("SHDegreeLimit")), TEXT("Unlimited"));
	Capture.Events.Reset();
	TestEqual(TEXT("Reimport succeeds"), Factory->Reimport(Asset), EReimportResult::Succeeded);
	if (!TestEqual(TEXT("Reimport emits exactly once"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Reimport event"), Capture.Events[0].Name, TEXT("Editor.Usage.GaussianSplat.Reimport"));
	TestEqual(TEXT("Reimport outcome"), Capture.Events[0].Attributes.FindRef(TEXT("Outcome")), TEXT("Success"));
	TestEqual(TEXT("Reimport count"), Capture.Events[0].Attributes.FindRef(TEXT("NumSplats")), TEXT("4"));
	TestTrue(TEXT("Source path retained"), FPaths::IsSamePath(Asset->GetAssetImportData()->GetFirstFilename(),
		FPaths::ConvertRelativePathToFull(FixturePath(TEXT("Minimal.ply")))));

	Capture.Events.Reset();
	Factory->SetReimportPaths(Asset, { FixturePath(TEXT("Corrupt.ply")) });
	AddExpectedError(TEXT("Not a valid PLY file"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Corrupt reimport fails"), Factory->Reimport(Asset), EReimportResult::Failed);
	if (!TestEqual(TEXT("Single corrupt reimport event"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Failed reimport event name"), Capture.Events[0].Name, TEXT("Editor.Usage.GaussianSplat.Reimport"));
	TestEqual(TEXT("Corrupt reimport outcome"), Capture.Events[0].Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));

	Capture.Events.Reset();
	Factory->SetReimportPaths(Asset, { FixturePath(TEXT("DoesNotExist.ply")) });
	TestEqual(TEXT("Missing-source reimport fails"), Factory->Reimport(Asset), EReimportResult::Failed);
	if (!TestEqual(TEXT("Single missing-source event"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Missing source outcome"), Capture.Events[0].Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));
	TestEqual(TEXT("No processing before failure"), FCString::Atod(*Capture.Events[0].Attributes.FindRef(TEXT("ImportDurationMs"))), 0.0);
	TestFalse(TEXT("No stale statistics"), Capture.Events[0].Attributes.Contains(TEXT("NumSplats")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsSpzTest, "GaussianSplat.Editor.Analytics.SPZ",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsSpzTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> Factory(NewObject<UGaussianSplatFactory>());
	// SPZ v3 header and one degree-zero point: position, alpha, color, scale, packed rotation.
	const uint8 Raw[] = { 0x4e, 0x47, 0x53, 0x50, 3, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 128, 128, 128, 128, 160, 160, 160, 0, 0, 0, 0xc0 };
	z_stream Stream = {};
	if (!TestEqual(TEXT("Initialize compression"), deflateInit2(&Stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY), Z_OK))
	{
		return false;
	}

	ON_SCOPE_EXIT { deflateEnd(&Stream); };
	TArray<uint8> Compressed;
	Compressed.SetNumUninitialized(256);
	Stream.next_in = const_cast<Bytef*>(Raw);
	Stream.avail_in = sizeof(Raw);
	Stream.next_out = Compressed.GetData();
	Stream.avail_out = Compressed.Num();
	if (!TestEqual(TEXT("Compress fixture"), deflate(&Stream, Z_FINISH), Z_STREAM_END))
	{
		return false;
	}

	Compressed.SetNum(Stream.total_out);
	TStrongObjectPtr<UObject> Asset(ImportBytes(*Factory, Compressed, TEXT("spz")));
	if (!TestNotNull(TEXT("SPZ import succeeds"), Asset.Get()) || !TestEqual(TEXT("One SPZ event"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("SPZ format"), Capture.Events[0].Attributes.FindRef(TEXT("Format")), TEXT("SPZ"));
	TestEqual(TEXT("SPZ count"), Capture.Events[0].Attributes.FindRef(TEXT("NumSplats")), TEXT("1"));
	TestEqual(TEXT("SPZ degree"), Capture.Events[0].Attributes.FindRef(TEXT("SHDegree")), TEXT("0"));
	Capture.Events.Reset();
	const TArray<uint8> Corrupt = { 1, 2, 3, 4 };
	TestNull(TEXT("Corrupt SPZ fails"), ImportBytes(*Factory, Corrupt, TEXT("spz")));
	if (!TestEqual(TEXT("One corrupt SPZ event"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("SPZ failure outcome"), Capture.Events[0].Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));
	TArray<uint8> UnsupportedVersion;
	UnsupportedVersion.SetNumZeroed(32);
	UnsupportedVersion[0] = 0x4e;
	UnsupportedVersion[1] = 0x47;
	UnsupportedVersion[2] = 0x53;
	UnsupportedVersion[3] = 0x50;
	UnsupportedVersion[4] = 5;
	TestNull(TEXT("Unsupported SPZ version fails"), ImportBytes(*Factory, UnsupportedVersion, TEXT("spz")));
	TestEqual(TEXT("SPZ unsupported version outcome"), Capture.Events.Last().Attributes.FindRef(TEXT("Outcome")), TEXT("Failed"));
	return true;
}

#if PLATFORM_WINDOWS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsFileLoadBoundaryTest, "GaussianSplat.Editor.Analytics.FileLoadBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsFileLoadBoundaryTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> Factory(NewObject<UGaussianSplatFactory>());
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	const FString Filename = FPaths::Combine(FPaths::ProjectSavedDir(), FGuid::NewGuid().ToString() + TEXT(".ply"));
	ON_SCOPE_EXIT { PlatformFile.DeleteFile(*Filename); };
	TUniquePtr<IFileHandle> LockedFile(PlatformFile.OpenWrite(*Filename, false, false));
	if (!TestNotNull(TEXT("Exclusive fixture handle"), LockedFile.Get()))
	{
		return false;
	}

	FImportFeedback Feedback;
	bool bCanceled = false;
	AddExpectedError(TEXT("Failed to load file"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Failed to read file"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("Unreadable source fails"), Factory->FactoryCreateFile(UGaussianSplat::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UGaussianSplat::StaticClass()), RF_Transient, Filename, TEXT(""), &Feedback, bCanceled));
	TestEqual(TEXT("Inherited file-load failure produces no Gaussian event"), Capture.Events.Num(), 0);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAnalyticsPlacementTest, "GaussianSplat.Editor.Analytics.Placement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAnalyticsPlacementTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplatAnalyticsTests;
	FEventCapture Capture;
	TStrongObjectPtr<UGaussianSplatFactory> ImportFactory(NewObject<UGaussianSplatFactory>());
	TStrongObjectPtr<UGaussianSplat> Asset(Cast<UGaussianSplat>(ImportBytes(*ImportFactory, MakePly(), TEXT("ply"))));
	if (!TestNotNull(TEXT("Placement asset"), Asset.Get()))
	{
		return false;
	}

	Capture.Events.Reset();
	TStrongObjectPtr<UGaussianSplatActorFactory> Factory(NewObject<UGaussianSplatActorFactory>());
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;
	AGaussianSplatActor* Actor = World->SpawnActor<AGaussianSplatActor>(SpawnParameters);
	if (!TestNotNull(TEXT("Test actor"), Actor))
	{
		return false;
	}

	ON_SCOPE_EXIT { World->DestroyActor(Actor); };
	AGaussianSplatActor* SecondActor = World->SpawnActor<AGaussianSplatActor>(SpawnParameters);
	if (!TestNotNull(TEXT("Second test actor"), SecondActor))
	{
		return false;
	}

	ON_SCOPE_EXIT { World->DestroyActor(SecondActor); };
	TArray<FTypedElementHandle> Handles = { UEngineElementsLibrary::AcquireEditorActorElementHandle(Actor),
		UEngineElementsLibrary::AcquireEditorActorElementHandle(SecondActor) };
	TestTrue(TEXT("Valid placement handle"), Handles[0].IsSet());
	TestTrue(TEXT("Valid second placement handle"), Handles[1].IsSet());
	FAssetPlacementInfo Info;
	Info.AssetToPlace = FAssetData(Asset.Get());
	FPlacementOptions Options;
	Options.bIsCreatingPreviewElements = true;
	Factory->PostPlaceAsset(Handles, Info, Options);
	TestEqual(TEXT("Preview produces no telemetry"), Capture.Events.Num(), 0);
	Options.bIsCreatingPreviewElements = false;
	Factory->PostPlaceAsset(Handles, Info, Options);
	if (!TestEqual(TEXT("One event per callback even with multiple actors"), Capture.Events.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Placement event"), Capture.Events[0].Name, TEXT("Editor.Usage.GaussianSplat.PlaceActor"));
	TestEqual(TEXT("Only two attributes"), Capture.Events[0].Attributes.Num(), 2);
	TestEqual(TEXT("Placement count"), Capture.Events[0].Attributes.FindRef(TEXT("NumSplats")), TEXT("1"));
	TestEqual(TEXT("Placement degree"), Capture.Events[0].Attributes.FindRef(TEXT("SHDegree")), TEXT("3"));
	return true;
}

#endif
