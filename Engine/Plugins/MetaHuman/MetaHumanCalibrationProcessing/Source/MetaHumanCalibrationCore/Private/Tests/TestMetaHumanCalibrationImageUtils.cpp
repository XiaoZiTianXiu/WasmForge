// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Utils/MetaHumanCalibrationUtils.h"

#include "HAL/FileManager.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanCalibrationImageUtils_GrayscaleImageData,
	"MetaHuman.Calibration.ImageUtils.GrayscaleImageData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMetaHumanCalibrationImageUtils_GrayscaleImageData::RunTest(const FString& InParameters)
{
	const FString TestDir = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("MetaHumanCalibrationImageUtils"));
	IFileManager::Get().MakeDirectory(*TestDir, true);
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	};

	FImage Image;
	Image.Init(16, 8, ERawImageFormat::G8, EGammaSpace::sRGB);
	FMemory::Memset(Image.RawData.GetData(), 100, Image.RawData.Num());

	TArray64<uint8> CompressedPNG;
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const FString ValidPath = TestDir / TEXT("valid.png");
	if (!TestTrue(TEXT("Valid PNG written"), ImageWrapperModule.CompressImage(CompressedPNG, EImageFormat::PNG, Image)
		&& FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(CompressedPNG.GetData(), CompressedPNG.Num()), *ValidPath)))
	{
		return false;
	}

	const TArray64<uint8> Valid = UE::MetaHuman::Image::GetGrayscaleImageData(ValidPath);
	TestEqual(TEXT("A valid PNG gives one byte per pixel"), Valid.Num(), int64(16 * 8));

	const FString CorruptPath = TestDir / TEXT("corrupt.png");
	FFileHelper::SaveStringToFile(TEXT("not a png"), *CorruptPath);
	TestTrue(TEXT("A corrupt PNG gives no data instead of asserting"), UE::MetaHuman::Image::GetGrayscaleImageData(CorruptPath).IsEmpty());

	const FString TruncatedPath = TestDir / TEXT("truncated.png");
	FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(CompressedPNG.GetData(), CompressedPNG.Num() / 2), *TruncatedPath);
	AddExpectedError(TEXT("PNG"), EAutomationExpectedErrorFlags::Contains, 0);
	TestTrue(TEXT("A truncated PNG gives no data instead of asserting"), UE::MetaHuman::Image::GetGrayscaleImageData(TruncatedPath).IsEmpty());

	TestTrue(TEXT("A missing file gives no data"), UE::MetaHuman::Image::GetGrayscaleImageData(TestDir / TEXT("missing.png")).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
