// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasImageDecode.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * Turning a result file into pixels.
 *
 * The failure this pins down is the one that looks fine in a screenshot: channels in the wrong
 * order. A thumbnail of a photograph with red and blue swapped is a plausible picture, and nobody
 * reviewing a canvas of AI-generated images has a reference to compare it against -- so the only
 * place it can be caught is here, against colours a test chose. The rest of the file covers the
 * quieter half: that a downscale preserves aspect, and that a format this engine cannot read fails
 * by saying so rather than by drawing nothing.
 */
namespace UnrealCanvasImageDecodeTest
{
	FString ScratchDir()
	{
		return FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasImageDecode"));
	}

	/** An image of exactly the colours given, row-major, in BGRA order. */
	FImage MakeImage(int32 SizeX, int32 SizeY, TFunctionRef<FColor(int32 X, int32 Y)> Pixel)
	{
		FImage Image;
		Image.Init(SizeX, SizeY, ERawImageFormat::BGRA8, EGammaSpace::sRGB);

		FColor* Colors = reinterpret_cast<FColor*>(Image.RawData.GetData());
		for (int32 Y = 0; Y < SizeY; ++Y)
		{
			for (int32 X = 0; X < SizeX; ++X)
			{
				Colors[Y * SizeX + X] = Pixel(X, Y);
			}
		}

		return Image;
	}

	/** Writes an image to disk in the format the extension names. Returns the path, or empty. */
	FString WriteImage(FAutomationTestBase& Test, const FImage& Image, const TCHAR* FileName, EImageFormat Format)
	{
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

		TArray64<uint8> Compressed;
		if (!Module.CompressImage(Compressed, Format, Image, /*Quality*/ 100))
		{
			Test.AddError(FString::Printf(TEXT("could not encode the test fixture '%s'"), FileName));
			return FString();
		}

		const FString Path = FPaths::Combine(ScratchDir(), FileName);
		if (!FFileHelper::SaveArrayToFile(Compressed, *Path))
		{
			Test.AddError(FString::Printf(TEXT("could not write the test fixture to '%s'"), *Path));
			return FString();
		}

		return Path;
	}

	FColor PixelAt(const FUnrealCanvasDecodedImage& Image, int32 X, int32 Y)
	{
		const int32 Index = (Y * Image.Width + X) * 4;
		if (!Image.Pixels.IsValidIndex(Index + 3))
		{
			return FColor::Transparent;
		}

		// The decoded buffer is BGRA, which is FColor's own byte order.
		return FColor(Image.Pixels[Index + 2], Image.Pixels[Index + 1], Image.Pixels[Index], Image.Pixels[Index + 3]);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasImageDecodeChannelsTest, "UnrealCanvas.ImageDecode.Channels", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageDecodeChannelsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageDecodeTest;

	UnrealCanvasImageDecode::PrepareForThreadedUse();

	// Four colours no two of which survive a channel swap looking the same.
	const TArray<FColor> Expected = {
		FColor(255, 0, 0, 255),      // red
		FColor(0, 255, 0, 255),      // green
		FColor(0, 0, 255, 255),      // blue
		FColor(10, 20, 30, 128),     // an asymmetric colour with partial alpha
	};

	const FImage Source = MakeImage(4, 1, [&Expected](int32 X, int32) { return Expected[X]; });
	const FString Path = WriteImage(*this, Source, TEXT("channels.png"), EImageFormat::PNG);
	if (Path.IsEmpty())
	{
		return false;
	}

	FUnrealCanvasDecodedImage Decoded;
	FString Error;
	if (!TestTrue(TEXT("a png decodes"), UnrealCanvasImageDecode::DecodeFile(Path, /*MaxDim*/ 0, Decoded, Error)))
	{
		AddError(Error);
		return false;
	}

	TestEqual(TEXT("width survives"), Decoded.Width, 4);
	TestEqual(TEXT("height survives"), Decoded.Height, 1);
	TestTrue(TEXT("the buffer is exactly width * height * 4"), Decoded.IsValid());

	for (int32 X = 0; X < Expected.Num(); ++X)
	{
		// PNG is lossless and both sides are 8-bit sRGB, so this is an equality, not a tolerance --
		// which is what makes it able to fail on a one-channel rotation.
		TestEqual(FString::Printf(TEXT("pixel %d survives byte for byte"), X), PixelAt(Decoded, X, 0), Expected[X]);
	}

	// A format with no alpha channel, to catch the other half of the same bug: an opaque JPEG that
	// decodes with alpha zero is invisible rather than wrong-coloured.
	const FImage Opaque = MakeImage(8, 8, [](int32, int32) { return FColor(200, 100, 50, 255); });
	const FString JpegPath = WriteImage(*this, Opaque, TEXT("opaque.jpg"), EImageFormat::JPEG);
	if (!JpegPath.IsEmpty())
	{
		FUnrealCanvasDecodedImage DecodedJpeg;
		if (TestTrue(TEXT("a jpeg decodes"), UnrealCanvasImageDecode::DecodeFile(JpegPath, 0, DecodedJpeg, Error)))
		{
			TestEqual(TEXT("an opaque jpeg decodes opaque"), PixelAt(DecodedJpeg, 4, 4).A, uint8(255));
		}
		else
		{
			AddError(Error);
		}
	}

	IFileManager::Get().DeleteDirectory(*ScratchDir(), /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasImageDecodeDownscaleTest, "UnrealCanvas.ImageDecode.Downscale", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageDecodeDownscaleTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageDecodeTest;

	UnrealCanvasImageDecode::PrepareForThreadedUse();

	const FImage Source = MakeImage(1024, 256, [](int32 X, int32) { return X < 512 ? FColor::Red : FColor::Blue; });
	const FString Path = WriteImage(*this, Source, TEXT("wide.png"), EImageFormat::PNG);
	if (Path.IsEmpty())
	{
		return false;
	}

	FString Error;

	{
		FUnrealCanvasDecodedImage Decoded;
		if (!TestTrue(TEXT("a wide image decodes at a budget"), UnrealCanvasImageDecode::DecodeFile(Path, 512, Decoded, Error)))
		{
			AddError(Error);
			return false;
		}

		TestEqual(TEXT("the long edge lands on the budget"), Decoded.Width, 512);
		TestEqual(TEXT("aspect is preserved"), Decoded.Height, 128);
		TestTrue(TEXT("the buffer matches the reported size"), Decoded.IsValid());

		// The source resolution is what a viewer reports to the user, so losing it to the downscale
		// would make every image in the editor claim to be thumbnail-sized.
		TestEqual(TEXT("the source width is still reported"), Decoded.SourceWidth, 1024);
		TestEqual(TEXT("the source height is still reported"), Decoded.SourceHeight, 256);

		// Content, not just dimensions: a resize that dropped a row or sampled the wrong half would
		// still produce a 512x128 buffer.
		TestEqual(TEXT("the left half is still red"), PixelAt(Decoded, 100, 64).R, uint8(255));
		TestEqual(TEXT("the right half is still blue"), PixelAt(Decoded, 400, 64).B, uint8(255));
	}

	{
		// A budget bigger than the image must not upscale: uploading a 4x blow-up of a 256px result
		// costs sixteen times the memory to show the same picture.
		FUnrealCanvasDecodedImage Decoded;
		if (TestTrue(TEXT("a generous budget decodes"), UnrealCanvasImageDecode::DecodeFile(Path, 4096, Decoded, Error)))
		{
			TestEqual(TEXT("a small image is not upscaled to the budget"), Decoded.Width, 1024);
		}
		else
		{
			AddError(Error);
		}
	}

	{
		// The degenerate case: an aspect ratio extreme enough that the short edge rounds to zero.
		const FImage Strip = MakeImage(1024, 2, [](int32, int32) { return FColor::Green; });
		const FString StripPath = WriteImage(*this, Strip, TEXT("strip.png"), EImageFormat::PNG);
		FUnrealCanvasDecodedImage Decoded;
		if (!StripPath.IsEmpty()
			&& TestTrue(TEXT("an extreme strip decodes"), UnrealCanvasImageDecode::DecodeFile(StripPath, 64, Decoded, Error)))
		{
			TestEqual(TEXT("the short edge never rounds to zero"), Decoded.Height, 1);
			TestTrue(TEXT("the strip is still a valid buffer"), Decoded.IsValid());
		}
	}

	IFileManager::Get().DeleteDirectory(*ScratchDir(), /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasImageDecodeRefusesTest, "UnrealCanvas.ImageDecode.Refuses", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageDecodeRefusesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageDecodeTest;

	UnrealCanvasImageDecode::PrepareForThreadedUse();

	FUnrealCanvasDecodedImage Decoded;
	FString Error;

	{
		TestFalse(TEXT("an empty path fails"), UnrealCanvasImageDecode::DecodeFile(FString(), 0, Decoded, Error));
		TestFalse(TEXT("and says why"), Error.IsEmpty());
	}

	{
		const FString Missing = FPaths::Combine(ScratchDir(), TEXT("nothing-here.png"));
		TestFalse(TEXT("a missing file fails"), UnrealCanvasImageDecode::DecodeFile(Missing, 0, Decoded, Error));
		TestTrue(TEXT("and blames the read, not the format"), Error.Contains(TEXT("read")));
	}

	{
		// The regression that decides how much of the corpus paints. The web UI stores its instant
		// node preview as a `data:image/webp` URL, and this engine has no webp decoder -- so the
		// failure has to name the format, because "the thumbnail is blank" is not a finding anyone can
		// act on and "there is no webp decoder" is.
		const FString WebpPath = FPaths::Combine(ScratchDir(), TEXT("preview.webp"));
		FFileHelper::SaveStringToFile(TEXT("not really a webp"), *WebpPath);

		TestFalse(TEXT("a webp is refused"), UnrealCanvasImageDecode::DecodeFile(WebpPath, 0, Decoded, Error));
		TestTrue(TEXT("and the message names the format"), Error.Contains(TEXT("webp")));

		// Refused before the file is read at all, which is what makes it cheap enough to ask per node.
		TestFalse(TEXT("CanDecodePath agrees"), UnrealCanvasImageDecode::CanDecodePath(WebpPath));
	}

	{
		// An extension that promises something the bytes do not deliver: a truncated download, or a
		// file renamed rather than converted. This has to fail at the decoder rather than assert.
		const FString FakePath = FPaths::Combine(ScratchDir(), TEXT("truncated.png"));
		FFileHelper::SaveStringToFile(TEXT("PNG-ish, but not"), *FakePath);

		TestTrue(TEXT("the extension passes the cheap check"), UnrealCanvasImageDecode::CanDecodePath(FakePath));
		TestFalse(TEXT("but the bytes do not decode"), UnrealCanvasImageDecode::DecodeFile(FakePath, 0, Decoded, Error));
		TestTrue(TEXT("and the message blames the content"), Error.Contains(TEXT("image")));
	}

	IFileManager::Get().DeleteDirectory(*ScratchDir(), /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasImageDecodeSizeTest, "UnrealCanvas.ImageDecode.Size", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageDecodeSizeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasImageDecodeTest;

	UnrealCanvasImageDecode::PrepareForThreadedUse();

	const FImage Tall = MakeImage(30, 64, [](int32, int32) { return FColor::Green; });
	const FString PngPath = WriteImage(*this, Tall, TEXT("tall.png"), EImageFormat::PNG);
	const FString JpegPath = WriteImage(*this, Tall, TEXT("tall.jpg"), EImageFormat::JPEG);
	if (PngPath.IsEmpty() || JpegPath.IsEmpty())
	{
		return false;
	}

	FIntPoint Size;
	TestTrue(TEXT("a png's size reads"), UnrealCanvasImageDecode::ReadImageSize(PngPath, Size));
	TestEqual(TEXT("...as width by height, not swapped"), Size, FIntPoint(30, 64));
	TestTrue(TEXT("a jpeg's size reads"), UnrealCanvasImageDecode::ReadImageSize(JpegPath, Size));
	TestEqual(TEXT("...the same"), Size, FIntPoint(30, 64));

	// The size is remembered per path, so a file rewritten in place -- a re-run that writes the same
	// name -- must be read again rather than answered from memory.
	const FImage Wide = MakeImage(80, 20, [](int32, int32) { return FColor::Blue; });
	WriteImage(*this, Wide, TEXT("tall.png"), EImageFormat::PNG);
	IFileManager::Get().SetTimeStamp(*PngPath, FDateTime::UtcNow() + FTimespan::FromMinutes(1.0));
	TestTrue(TEXT("a rewritten file reads"), UnrealCanvasImageDecode::ReadImageSize(PngPath, Size));
	TestEqual(TEXT("...at its new size"), Size, FIntPoint(80, 20));

	TestFalse(TEXT("a missing file has no size"),
		UnrealCanvasImageDecode::ReadImageSize(FPaths::Combine(ScratchDir(), TEXT("nothing-here.png")), Size));
	TestEqual(TEXT("...and reports zero"), Size, FIntPoint::ZeroValue);

	const FString FakePath = FPaths::Combine(ScratchDir(), TEXT("not-an-image.png"));
	FFileHelper::SaveStringToFile(TEXT("PNG-ish, but not"), *FakePath);
	TestFalse(TEXT("bytes that are not an image have no size"), UnrealCanvasImageDecode::ReadImageSize(FakePath, Size));

	IFileManager::Get().DeleteDirectory(*ScratchDir(), /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasImageDecodeRealCorpusTest, "UnrealCanvas.ImageDecode.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasImageDecodeRealCorpusTest::RunTest(const FString& Parameters)
{
	// The resolver test above answers "how many nodes name a file". This one answers the question
	// after it: how many of those files actually become pixels, how long that takes, and how often
	// the server's generated mips spare us decoding a 4K source into a node tile. Those three numbers
	// are what a claim about native-canvas open time has to rest on.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to decode the real corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> CanvasFiles;
	IFileManager::Get().FindFiles(CanvasFiles, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (CanvasFiles.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%s'."), *CanvasDir));
		return true;
	}

	UnrealCanvasImageDecode::PrepareForThreadedUse();

	FUnrealCanvasResultCache Cache;
	Cache.SetRoots({StorageRoot});

	// The size a node body asks for. Everything measured here is measured at the size the editor will
	// actually pay for, not at full resolution.
	constexpr int32 TileMaxDim = 256;

	int32 ImageResults = 0;
	int32 Decoded = 0;
	int32 Failed = 0;
	int32 ServedByMip = 0;
	int64 SourcePixels = 0;
	int64 DecodedPixels = 0;
	TSet<FString> DistinctFiles;
	TMap<FString, int32> FailureReasons;

	const double StartTime = FPlatformTime::Seconds();

	for (const FString& File : CanvasFiles)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}

		TSharedPtr<FJsonObject> Canvas;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Canvas) || !Canvas.IsValid())
		{
			continue;
		}

		const FString CanvasId = Canvas->GetStringField(TEXT("id"));
		const TArray<TSharedPtr<FJsonValue>>* NodeValues = nullptr;
		if (!Canvas->TryGetArrayField(TEXT("nodes"), NodeValues) || !NodeValues)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& NodeValue : *NodeValues)
		{
			const TSharedPtr<FJsonObject>* NodeObject = nullptr;
			if (!NodeValue.IsValid() || !NodeValue->TryGetObject(NodeObject) || !NodeObject)
			{
				continue;
			}

			const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(*NodeObject, CanvasId, Cache);
			if (Result.Kind != EUnrealCanvasMediaKind::Image || !FPaths::FileExists(Result.PrimaryFile))
			{
				continue;
			}

			++ImageResults;

			// The same result file is shown by several nodes across a project's canvases; decoding it
			// once is what the brush cache does at runtime, so counting it once is the honest measure
			// of the work an open actually costs.
			if (DistinctFiles.Contains(Result.PrimaryFile))
			{
				continue;
			}
			DistinctFiles.Add(Result.PrimaryFile);

			const FString DisplayPath = FUnrealCanvasResultCache::FindDisplayFile(Result.PrimaryFile, TileMaxDim);
			if (DisplayPath != Result.PrimaryFile)
			{
				++ServedByMip;
			}

			FUnrealCanvasDecodedImage Image;
			FString Error;
			if (UnrealCanvasImageDecode::DecodeFile(DisplayPath, TileMaxDim, Image, Error))
			{
				++Decoded;
				SourcePixels += int64(Image.SourceWidth) * Image.SourceHeight;
				DecodedPixels += int64(Image.Width) * Image.Height;
			}
			else
			{
				++Failed;
				FailureReasons.FindOrAdd(Error)++;
			}
		}
	}

	const double Elapsed = FPlatformTime::Seconds() - StartTime;

	AddInfo(FString::Printf(
		TEXT("corpus: %d image results across %d canvases -- %d distinct files, %d decoded, %d failed"),
		ImageResults, CanvasFiles.Num(), DistinctFiles.Num(), Decoded, Failed));

	if (Decoded > 0)
	{
		AddInfo(FString::Printf(
			TEXT("cost: %.2fs for %d decodes (%.1f ms each) -- %d served by a server-generated mip (%.0f%%)"),
			Elapsed, Decoded, (Elapsed * 1000.0) / Decoded, ServedByMip,
			100.0 * ServedByMip / FMath::Max(1, Decoded)));

		AddInfo(FString::Printf(
			TEXT("size: %.1f MP of source reduced to %.1f MP uploaded at a %d px tile (%.0fx less)"),
			SourcePixels / 1'000'000.0, DecodedPixels / 1'000'000.0, TileMaxDim,
			double(SourcePixels) / FMath::Max<int64>(1, DecodedPixels)));
	}

	for (const TPair<FString, int32>& Reason : FailureReasons)
	{
		// Named rather than asserted: a corpus shared between workstations contains files that were
		// never going to open here, and the useful output is which reasons and how many of each.
		AddInfo(FString::Printf(TEXT("failed %d x: %s"), Reason.Value, *Reason.Key));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
