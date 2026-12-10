// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_OCIO

#include "ColorManagement/ColorSpace.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "OpenColorIOWrapper.h"
#include "ColorManagement/TransferFunctions.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealOpenColorIOTest, Log, All);

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenColorIOTransferFunctionsTest, "System.OpenColorIO.DecodeToWorkingColorSpace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenColorIOTransferFunctionsTest::RunTest(const FString& Parameters)
{
	using namespace UE::Color;

	bool bSuccess = true;
	const FLinearColor TestColor = FLinearColor(0.9f, 0.5f, 0.2f, 1.0f);

	for (uint8 TestEncoding = static_cast<uint8>(EEncoding::None); TestEncoding < static_cast<uint8>(EEncoding::Max); ++TestEncoding)
	{
		FLinearColor Expected = UE::Color::Decode(static_cast<EEncoding>(TestEncoding), TestColor);

		FOpenColorIOWrapperSourceColorSettings TestSettings;
		TestSettings.EncodingOverride = static_cast<EEncoding>(TestEncoding);

		FOpenColorIOWrapperProcessor Processor = FOpenColorIOWrapperProcessor::CreateTransformToWorkingColorSpace(TestSettings);

		FLinearColor Actual = TestColor;
		Processor.TransformColor(Actual);

		// Note: We make the tolerance relative to the values themselves to account for larger values in PQ.
		const float Tolerance = UE_KINDA_SMALL_NUMBER * 0.5f * (Actual.R + Expected.R);

		if (!Actual.Equals(Expected, Tolerance))
		{
			const FString TestNameToPrint = FString::Printf(TEXT("OpenColorIO: %u:%u"), (uint32)TestSettings.EncodingOverride, (uint32)TestSettings.ColorSpace);
			AddError(FString::Printf(TEXT("Expected '%s' to be %s, but it was %s."), *TestNameToPrint, *Expected.ToString(), *Actual.ToString()), 1);
			bSuccess = false;
		}
	}


	// Name collision test
	int32 Count = 0;
	TSet<FString> Keys;
	FRandomStream RandomStream;
	RandomStream.Initialize(42);
	for (uint8 TestEncoding = static_cast<uint8>(EEncoding::None); TestEncoding < static_cast<uint8>(EEncoding::Max); ++TestEncoding)
	{
		for (uint8 TestColorSpace = static_cast<uint8>(EColorSpace::None); TestColorSpace <= static_cast<uint8>(EColorSpace::Max); ++TestColorSpace)
		{
			for (uint8 TestChromatic = 0; TestChromatic < 2; ++TestChromatic)
			{
				FOpenColorIOWrapperSourceColorSettings TestSettings;
				TestSettings.EncodingOverride = static_cast<EEncoding>(TestEncoding);

				if (TestColorSpace < static_cast<uint8>(EColorSpace::Max))
				{
					TestSettings.ColorSpace = static_cast<EColorSpace>(TestColorSpace);
				}
				else
				{
					// We locally use EColorSpace::Max as a test custom color space.
					TStaticArray<FVector2d, 4> RandomChromaticities;
					RandomChromaticities[0] = FVector2d(RandomStream.GetUnitVector());
					RandomChromaticities[1] = FVector2d(RandomStream.GetUnitVector());
					RandomChromaticities[2] = FVector2d(RandomStream.GetUnitVector());
					RandomChromaticities[3] = FVector2d(RandomStream.GetUnitVector());

					TestSettings.ColorSpaceOverride = MoveTemp(RandomChromaticities);
				}
				
				TestSettings.ChromaticAdaptationMethod = static_cast<EChromaticAdaptationMethod>(TestChromatic);

				Keys.Add(FOpenColorIOWrapperProcessor::GetTransformToWorkingColorSpaceName(TestSettings));
				Count++;
			}
		}
	}

	bSuccess &= TestEqual(TEXT("OpenColorIO: Name hash collision test"), Keys.Num(), Count);

	return bSuccess;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenColorIOHLGTest, "System.OpenColorIO.HLGDecodeMatchesEngine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenColorIOHLGTest::RunTest(const FString& Parameters)
{
	using namespace UE::Color;

	// Test multiple values across the HLG range, including the piecewise boundary at 0.5
	// and values in both the quadratic (<=0.5) and exponential (>0.5) regions.
	const float TestValues[] = { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f };

	FOpenColorIOWrapperSourceColorSettings HLGSettings;
	HLGSettings.EncodingOverride = EEncoding::HLG;

	FOpenColorIOWrapperProcessor Processor = FOpenColorIOWrapperProcessor::CreateTransformToWorkingColorSpace(HLGSettings);

	bool bSuccess = true;

	for (float V : TestValues)
	{
		FLinearColor TestColor(V, V, V, 1.0f);
		FLinearColor Expected = UE::Color::Decode(EEncoding::HLG, TestColor);

		FLinearColor Actual = TestColor;
		Processor.TransformColor(Actual);

		const float Tolerance = FMath::Max(UE_KINDA_SMALL_NUMBER, UE_KINDA_SMALL_NUMBER * 0.5f * (Actual.R + Expected.R));

		if (!Actual.Equals(Expected, Tolerance))
		{
			AddError(FString::Printf(TEXT("HLG decode mismatch at value %.4f: expected %s, got %s."), V, *Expected.ToString(), *Actual.ToString()), 1);
			bSuccess = false;
		}
	}

	return bSuccess;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenColorIOST2084Test, "System.OpenColorIO.ST2084DecodeMatchesEngine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenColorIOST2084Test::RunTest(const FString& Parameters)
{
	using namespace UE::Color;

	// ST2084 samples should match Decode(EEncoding::ST2084, ...) which returns absolute nits.
	// Test values cover the non-linear PQ range including black, mid-tones, and peak.
	const float TestValues[] = { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f };

	FOpenColorIOWrapperSourceColorSettings ST2084Settings;
	ST2084Settings.EncodingOverride = EEncoding::ST2084;

	FOpenColorIOWrapperProcessor Processor = FOpenColorIOWrapperProcessor::CreateTransformToWorkingColorSpace(ST2084Settings);

	bool bSuccess = true;

	for (float V : TestValues)
	{
		FLinearColor TestColor(V, V, V, 1.0f);
		FLinearColor Expected = UE::Color::Decode(EEncoding::ST2084, TestColor);

		FLinearColor Actual = TestColor;
		Processor.TransformColor(Actual);

		const float Tolerance = FMath::Max(UE_KINDA_SMALL_NUMBER, UE_KINDA_SMALL_NUMBER * 0.5f * (Actual.R + Expected.R));

		if (!Actual.Equals(Expected, Tolerance))
		{
			AddError(FString::Printf(TEXT("ST2084 decode mismatch at value %.4f: expected %s, got %s."), V, *Expected.ToString(), *Actual.ToString()), 1);
			bSuccess = false;
		}
	}

	return bSuccess;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenColorIOUtf8NamesTest, "System.OpenColorIO.Utf8NamesRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenColorIOUtf8NamesTest::RunTest(const FString& Parameters)
{
	const FString ConfigPath = FPaths::CreateTempFilename(*FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()), TEXT("OpenColorIOUtf8"), TEXT(".ocio"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*ConfigPath);
	};

	const TCHAR* ConfigText = TEXT(
		"ocio_profile_version: 2\n"
		"roles:\n"
		"  default: Raw\n"
		"file_rules:\n"
		"  - !<Rule> {name: Default, colorspace: default}\n"
		"displays:\n"
		"  ASCII Monitor:\n"
		"    - !<View> {name: Control, colorspace: Raw}\n"
		"  \u00c9cran:\n"
		"    - !<View> {name: Vue \u00e9talon, colorspace: Lin\u00e9aire, description: Vue calibr\u00e9e}\n"
		"colorspaces:\n"
		"  - !<ColorSpace> {name: Raw, family: Utility, bitdepth: 32f, isdata: true}\n"
		"  - !<ColorSpace> {name: Lin\u00e9aire, family: R\u00e9f\u00e9rence, description: Espace lin\u00e9aire, bitdepth: 32f, isdata: false}\n");
	if (!TestTrue(TEXT("Write UTF-8 config"), FFileHelper::SaveStringToFile(ConfigText, *ConfigPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
	{
		return false;
	}

	FOpenColorIOWrapperConfig Config(ConfigPath);
	if (!TestTrue(TEXT("Load UTF-8 config"), Config.IsValid()))
	{
		return false;
	}

	const auto TestExactString = [this](const TCHAR* What, const FString& Actual, const FString& Expected)
	{
		if (!Actual.Equals(Expected, ESearchCase::CaseSensitive))
		{
			AddError(FString::Printf(TEXT("%s: expected '%s', got '%s'."), What, *Expected, *Actual));
		}
	};

	TestExactString(TEXT("ASCII control view"), Config.GetViewNameAll(TEXT("ASCII Monitor"), 0), TEXT("Control"));

	const FString Display = Config.GetDisplayNameAll(1);
	TestExactString(TEXT("All displays"), Display, TEXT("\u00c9cran"));
	TestEqual(TEXT("All view count for enumerated display"), Config.GetNumViewsAll(*Display), 1);
	const FString View = Config.GetViewNameAll(*Display, 0);
	TestExactString(TEXT("All views"), View, TEXT("Vue \u00e9talon"));
	TestExactString(TEXT("Description for enumerated display and view"), Config.GetDisplayViewDescription(*Display, *View), TEXT("Vue calibr\u00e9e"));

	const FString ColorSpace = Config.GetColorSpaceNameAll(1);
	TestExactString(TEXT("All color spaces"), ColorSpace, TEXT("Lin\u00e9aire"));
	TestTrue(TEXT("Find enumerated color space"), Config.HasColorSpace(*ColorSpace));
	TestExactString(TEXT("Family of enumerated color space"), Config.GetColorSpaceFamilyName(*ColorSpace), TEXT("R\u00e9f\u00e9rence"));
	TestExactString(TEXT("Description of enumerated color space"), Config.GetColorSpaceDescription(*ColorSpace), TEXT("Espace lin\u00e9aire"));

	// Process-level OCIO overrides can filter or reorder the active lists.
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("OCIO_ACTIVE_DISPLAYS")).IsEmpty())
	{
		TestExactString(TEXT("Active displays"), Config.GetDisplayName(1), Display);
	}
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("OCIO_ACTIVE_VIEWS")).IsEmpty())
	{
		TestEqual(TEXT("Active view count for enumerated display"), Config.GetNumViews(*Display), 1);
		TestExactString(TEXT("Active views"), Config.GetViewName(*Display, 0), View);
	}
	if (FPlatformMisc::GetEnvironmentVariable(TEXT("OCIO_INACTIVE_COLORSPACES")).IsEmpty())
	{
		TestExactString(TEXT("Active color spaces"), Config.GetColorSpaceName(1), ColorSpace);
		TestEqual(TEXT("Index of enumerated color space"), Config.GetColorSpaceIndex(*ColorSpace), 1);
	}

	// A string view may end before the underlying string's null terminator.
	const FString ColorSpaceWithSuffix = ColorSpace + TEXT(" suffix");
	const FStringView Source(*ColorSpaceWithSuffix, ColorSpace.Len());
	const FStringView Raw(TEXT("Raw"));
	TestTrue(TEXT("Processor from enumerated color space"), FOpenColorIOWrapperProcessor(&Config, Source, Raw).IsValid());
	TestTrue(TEXT("Processor to enumerated color space"), FOpenColorIOWrapperProcessor(&Config, Raw, Source).IsValid());
	TestTrue(TEXT("Processor for enumerated display and view"), FOpenColorIOWrapperProcessor(&Config, Source, Display, View).IsValid());

	return true;
}

#endif