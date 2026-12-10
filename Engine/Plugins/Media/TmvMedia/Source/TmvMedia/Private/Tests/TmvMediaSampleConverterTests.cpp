// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"

// TmvMedia.uplugin doesn't build ApvMedia for Windows on Arm, and these tests need its encoder and decoder.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR && !(PLATFORM_WINDOWS && PLATFORM_CPU_ARM_FAMILY)

#include "CQTest.h"

#include "DynamicRHI.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaImageEncoderOptions.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapperModule.h"
#include "ITmvMediaModule.h"
#include "ImageCore.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "TmvMediaLog.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::TmvMedia::SampleConverter::Tests
{
	constexpr int32 NumFrames = 8;
	constexpr int32 FrameRate = 24;

	/** Smaller than the smallest APV tile (256x128), so every mip of the clip is a single tile. */
	const FIntPoint FrameSize(128, 128);

	const FColor BodyColor(40, 160, 90, 255);

	bool SavePng(const FImage& InImage, const FString& InPath)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TArray64<uint8> Png;
		return ImageWrapperModule.CompressImage(Png, EImageFormat::PNG, InImage, 0) && FFileHelper::SaveArrayToFile(Png, *InPath);
	}

	/** Frames with a white marker on the top-left quarter, so a blank or misplaced picture fails the check. */
	bool WriteFrames(const FString& InDir)
	{
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			FImage Image(FrameSize.X, FrameSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			TArrayView64<FColor> Pixels = Image.AsBGRA8();
			for (int32 Y = 0; Y < FrameSize.Y; ++Y)
			{
				for (int32 X = 0; X < FrameSize.X; ++X)
				{
					const bool bMarker = X < FrameSize.X / 2 && Y < FrameSize.Y / 2;
					Pixels[Y * FrameSize.X + X] = bMarker ? FColor::White : BodyColor;
				}
			}
			if (!SavePng(Image, FPaths::Combine(InDir, FString::Printf(TEXT("frame_%04d.png"), Frame))))
			{
				return false;
			}
		}
		return true;
	}

	bool LoadPng(const FString& InPath, FImage& OutImage)
	{
		TArray64<uint8> Bytes;
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (!FFileHelper::LoadFileToArray(Bytes, *InPath) || !ImageWrapperModule.DecompressImage(Bytes.GetData(), Bytes.Num(), OutImage))
		{
			return false;
		}
		OutImage.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		return true;
	}

	bool IsNearColor(const FColor& InA, const FColor& InB, int32 InTolerance)
	{
		return FMath::Abs(InA.R - InB.R) <= InTolerance && FMath::Abs(InA.G - InB.G) <= InTolerance && FMath::Abs(InA.B - InB.B) <= InTolerance;
	}

	FTmvMediaTranscodeListItem MakeItem(const FString& InInput, const FString& InOutputDir)
	{
		FTmvMediaTranscodeListItem Item;
		Item.Id = FGuid::NewGuid();
		Item.Name = TEXT("TmvMediaSampleConverterTest");
		Item.Settings.InputSource = ETmvMediaTranscodeInputSource::File;
		Item.Settings.InputPath.FilePath = InInput;
		Item.Settings.OutputPath.Path = InOutputDir;
		Item.Settings.OutputBaseName = TEXT("Out");
		return Item;
	}

	/** An APV TMV with mips, from the PNG frames in InFramesDir, as Out.tmv in InOutputDir. */
	FTmvMediaTranscodeListItem MakeEncodeItem(const ITmvMediaEncoderFactory& InApv, const FString& InFramesDir, const FString& InOutputDir)
	{
		FTmvMediaTranscodeListItem Item = MakeItem(FPaths::Combine(InFramesDir, TEXT("frame_%04d.png")), InOutputDir);
		Item.Settings.bUseMediaPlayer = false;
		Item.Settings.FrameRate = FFrameRate(FrameRate, 1);
		Item.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
		Item.Settings.Muxer.Name = TEXT("Tmv");
		Item.Settings.bEnableMipMapping = true;
		InApv.GetEncoderOptions(Item.EncoderOptions);
		return Item;
	}

	/** Reads InTmv back to PNG frames in InOutputDir through a media player, whose media texture runs the TMV sample converter. */
	FTmvMediaTranscodeListItem MakeReadBackItem(const FString& InTmv, const FString& InOutputDir)
	{
		FTmvMediaTranscodeListItem Item = MakeItem(InTmv, InOutputDir);
		Item.Settings.bUseMediaPlayer = true;
		Item.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
		Item.Settings.bEnableMipMapping = false;
		Item.EncoderOptions.InitializeAs<FTmvMediaImageEncoderOptions>();
		return Item;
	}

	/** Builds and enqueues the job; the returned flag turns true when it finishes, whatever the outcome. */
	TStrongObjectPtr<UTmvMediaTranscodeJob> Enqueue(const FTmvMediaTranscodeListItem& InItem, TSharedRef<bool> OutFinished)
	{
		UTmvMediaTranscodeJob* Job = FTmvMediaTranscodeJobBuilder(InItem).Build();
		if (!Job)
		{
			*OutFinished = true;
			return nullptr;
		}
		Job->GetOnTranscodeJobFinished().AddLambda([OutFinished](UTmvMediaTranscodeJob*) { *OutFinished = true; });
		ITmvMediaModule::GetOrLoad().GetTranscodeJobRunner()->EnqueueJob(Job);
		return TStrongObjectPtr<UTmvMediaTranscodeJob>(Job);
	}

	bool Succeeded(const TStrongObjectPtr<UTmvMediaTranscodeJob>& InJob)
	{
		return InJob && !InJob->bIsError && InJob->StopReason == ETmvMediaTranscodeJobStopReason::Completed;
	}

	/** The setting that gives decoded APV frames the tiled layout. */
	IConsoleVariable* GetTiledLayoutVariable()
	{
		return IConsoleManager::Get().FindConsoleVariable(TEXT("r.TmvMedia.UseTiledLayoutForApv"));
	}

	/**
	 * Sets the tiled layout setting at console priority, since a lower one is ignored once the setting was changed from
	 * the console, and puts back the earlier value and its priority. The setting is render-thread safe: the value the APV
	 * decoder reads changes on the render thread, so both wait for it before the next job reads it.
	 */
	struct FTiledLayoutOverride
	{
		int32 ValueBefore = 1;
		EConsoleVariableFlags SetByBefore = ECVF_SetByConstructor;

		void Save()
		{
			if (IConsoleVariable* TiledLayout = GetTiledLayoutVariable())
			{
				ValueBefore = TiledLayout->GetInt();
				SetByBefore = static_cast<EConsoleVariableFlags>(TiledLayout->GetFlags() & ECVF_SetByMask);
			}
		}

		/** Whether the setting now has InValue. */
		bool Set(int32 InValue)
		{
			IConsoleVariable* TiledLayout = GetTiledLayoutVariable();
			if (!TiledLayout)
			{
				return false;
			}
			TiledLayout->Set(InValue, ECVF_SetByConsole);
			FlushRenderingCommands();
			return TiledLayout->GetInt() == InValue;
		}

		void Restore()
		{
			if (IConsoleVariable* TiledLayout = GetTiledLayoutVariable())
			{
				// Removing the test's console-priority value puts back the earlier value and its priority.
				if (SetByBefore == ECVF_SetByConsole)
				{
					TiledLayout->Set(ValueBefore, ECVF_SetByConsole);
				}
				else
				{
					TiledLayout->Unset(ECVF_SetByConsole);
				}
				FlushRenderingCommands();
			}
		}
	};

	/** An APV encoding profile, named as in EApvMediaProfile. ApvMedia's options are set by reflection: TmvMedia doesn't link ApvMedia. */
	struct FProfileCase
	{
		const TCHAR* Profile;
		bool bMonochrome;
		bool bAlpha;
	};

	bool SetEncoderProfile(TInstancedStruct<FTmvMediaEncoderOptions>& InOutOptions, const TCHAR* InProfile)
	{
		const UScriptStruct* Struct = InOutOptions.GetScriptStruct();
		const FProperty* Property = Struct ? Struct->FindPropertyByName(TEXT("Profile")) : nullptr;
		uint8* Memory = InOutOptions.GetMutableMemory();
		return Property && Memory && Property->ImportText_Direct(InProfile, Property->ContainerPtrToValuePtr<void>(Memory), nullptr, PPF_None) != nullptr;
	}

	constexpr int32 ProfileNumFrames = 3;

	/** One frame smaller than a tile, and one of 3x2 tiles (256x256 by default) whose right and bottom tiles are partial. */
	const FIntPoint ProfileFrameSizes[] = { FIntPoint(128, 128), FIntPoint(600, 300) };

	/** Frames are a grid of flat blocks, each a different color, so a tile read from the wrong place shows the wrong color. */
	constexpr int32 BlocksX = 8;
	constexpr int32 BlocksY = 4;

	/** Alpha profiles alternate opaque and half-transparent blocks. */
	constexpr uint8 TranslucentAlpha = 128;

	FColor BlockColor(int32 InBlock, const FProfileCase& InCase)
	{
		const uint8 R = static_cast<uint8>(40 + (InBlock * 67) % 176);
		const uint8 G = static_cast<uint8>(40 + (InBlock * 131) % 176);
		const uint8 B = static_cast<uint8>(40 + (InBlock * 29) % 176);
		const uint8 A = (InCase.bAlpha && InBlock % 2 == 1) ? TranslucentAlpha : 255;
		return InCase.bMonochrome ? FColor(R, R, R, A) : FColor(R, G, B, A);
	}

	bool WriteBlockFrames(const FString& InDir, const FIntPoint& InSize, const FProfileCase& InCase)
	{
		FImage Image(InSize.X, InSize.Y, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArrayView64<FColor> Pixels = Image.AsBGRA8();
		for (int32 Y = 0; Y < InSize.Y; ++Y)
		{
			for (int32 X = 0; X < InSize.X; ++X)
			{
				Pixels[Y * InSize.X + X] = BlockColor((Y * BlocksY / InSize.Y) * BlocksX + X * BlocksX / InSize.X, InCase);
			}
		}
		for (int32 Frame = 0; Frame < ProfileNumFrames; ++Frame)
		{
			if (!SavePng(Image, FPaths::Combine(InDir, FString::Printf(TEXT("frame_%04d.png"), Frame))))
			{
				return false;
			}
		}
		return true;
	}

	/** Checks the center of every block against the color it was made with. OutError says what differs. */
	bool HasBlockColors(const FImage& InFrame, const FProfileCase& InCase, int32 InTolerance, FString& OutError)
	{
		const TConstArrayView64<FColor> Pixels = InFrame.AsBGRA8();
		for (int32 BlockY = 0; BlockY < BlocksY; ++BlockY)
		{
			for (int32 BlockX = 0; BlockX < BlocksX; ++BlockX)
			{
				const int32 Block = BlockY * BlocksX + BlockX;
				const FColor Expected = BlockColor(Block, InCase);
				const int32 X = (2 * BlockX + 1) * InFrame.SizeX / (2 * BlocksX);
				const int32 Y = (2 * BlockY + 1) * InFrame.SizeY / (2 * BlocksY);
				const FColor Actual = Pixels[static_cast<int64>(Y) * InFrame.SizeX + X];
				// The color of a translucent block depends on how alpha is applied on the way out; its alpha is checked instead.
				const bool bColorOk = Expected.A < 255 || IsNearColor(Actual, Expected, InTolerance);
				const bool bAlphaOk = FMath::Abs(Actual.A - Expected.A) <= InTolerance;
				if (!bColorOk || !bAlphaOk)
				{
					OutError = FString::Printf(TEXT("block %d at (%d, %d) is %s, made as %s"), Block, X, Y, *Actual.ToString(), *Expected.ToString());
					return false;
				}
			}
		}
		return true;
	}

	/** The largest per-channel difference between two frames of the same size, or -1 if their sizes differ. */
	int32 MaxDifference(const FImage& InA, const FImage& InB)
	{
		if (InA.SizeX != InB.SizeX || InA.SizeY != InB.SizeY)
		{
			return -1;
		}
		const TConstArrayView64<FColor> A = InA.AsBGRA8();
		const TConstArrayView64<FColor> B = InB.AsBGRA8();
		int32 Max = 0;
		for (int64 Index = 0; Index < A.Num(); ++Index)
		{
			Max = FMath::Max(Max, FMath::Max(FMath::Max(FMath::Abs(A[Index].R - B[Index].R), FMath::Abs(A[Index].G - B[Index].G)),
				FMath::Max(FMath::Abs(A[Index].B - B[Index].B), FMath::Abs(A[Index].A - B[Index].A))));
		}
		return Max;
	}
}

TEST_CLASS_WITH_FLAGS(FTmvMediaSampleConverterTests, "System.Plugins.TmvMedia.SampleConverter", DefaultFlags | EAutomationTestFlags::NonNullRHI)
{
	FString Dir;
	TStrongObjectPtr<UTmvMediaTranscodeJob> Job;
	TSharedRef<bool> bFinished = MakeShared<bool>(false);
	UE::TmvMedia::SampleConverter::Tests::FTiledLayoutOverride TiledLayout;

	BEFORE_EACH()
	{
		TiledLayout.Save();
		// On Metal the APV decoder uses the scanline layout only: the RHI name says which layouts a run tested.
		UE_LOGF(LogTmvMedia, Display, "SampleConverter tests: RHI %ls", GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none"));
	}

	AFTER_EACH()
	{
		// A job still running after a wait timed out would hold the shared runner for the tests after this one.
		if (Job && !*bFinished)
		{
			ITmvMediaModule::GetOrLoad().GetTranscodeJobRunner()->CancelJob(Job->GetId());
		}
		TiledLayout.Restore();
	}

	/**
	 * An APV TMV whose frames fit in one tile plays through a media texture with the tiled layout: the media player
	 * reads it back to the frames it was made from. The converter used to draw such a clip without its tile mapping
	 * buffer, a fatal error where shader parameters are validated. On Metal the APV decoder always uses the scanline
	 * layout, so there this test covers the scanline path only.
	 */
	TEST_METHOD(SingleTileClipPlaysThroughAMediaTexture)
	{
		using namespace UE::TmvMedia::SampleConverter::Tests;
		ASSERT_THAT(IsTrue(TiledLayout.Set(1)));

		const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Apv = ITmvMediaModule::GetOrLoad().FindEncoderFactory(TEXT("OpenApv"));
		ASSERT_THAT(IsTrue(Apv.IsValid()));

		Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaSampleConverter")));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		const FString FramesDir = FPaths::Combine(Dir, TEXT("Frames"));
		IFileManager::Get().MakeDirectory(*FramesDir, true);
		ASSERT_THAT(IsTrue(WriteFrames(FramesDir)));

		*bFinished = false;
		Job = Enqueue(MakeEncodeItem(*Apv, FramesDir, FPaths::Combine(Dir, TEXT("Tmv"))), bFinished);

		const FString ReadBackDir = FPaths::Combine(Dir, TEXT("ReadBack"));
		TestCommandBuilder
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, ReadBackDir]()
			{
				using namespace UE::TmvMedia::SampleConverter::Tests;
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				*bFinished = false;
				Job = Enqueue(MakeReadBackItem(FPaths::Combine(Dir, TEXT("Tmv"), TEXT("Out.tmv")), ReadBackDir), bFinished);
			})
			.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
			.Then([this, ReadBackDir]()
			{
				using namespace UE::TmvMedia::SampleConverter::Tests;
				ASSERT_THAT(IsTrue(Succeeded(Job)));
				TArray<FString> Pngs;
				IFileManager::Get().FindFiles(Pngs, *ReadBackDir, TEXT("png"));
				ASSERT_THAT(AreEqual(NumFrames, Pngs.Num()));
				for (const FString& Png : Pngs)
				{
					FImage Frame;
					ASSERT_THAT(IsTrue(LoadPng(FPaths::Combine(ReadBackDir, Png), Frame), *Png));
					ASSERT_THAT(AreEqual(FrameSize.X, Frame.SizeX));
					ASSERT_THAT(AreEqual(FrameSize.Y, Frame.SizeY));
					const TArrayView64<FColor> Pixels = Frame.AsBGRA8();
					const FColor Marker = Pixels[(FrameSize.Y / 4) * FrameSize.X + FrameSize.X / 4];
					const FColor Body = Pixels[(FrameSize.Y * 3 / 4) * FrameSize.X + FrameSize.X * 3 / 4];
					ASSERT_THAT(IsTrue(IsNearColor(Marker, FColor::White, 8), *FString::Printf(TEXT("%s marker is %s"), *Png, *Marker.ToString())));
					ASSERT_THAT(IsTrue(IsNearColor(Body, BodyColor, 8), *FString::Printf(TEXT("%s body is %s"), *Png, *Body.ToString())));
				}
			});
	}

	/**
	 * Encodes the block frames with one APV profile at each test frame size, reads each clip back through a media
	 * texture with the tiled layout and, from a copy at another path so no decoded frame is shared, with the scanline
	 * layout. The tiled frames must show every block's color, and match the scanline frames. On Metal the APV decoder
	 * always uses the scanline layout, so there both read-backs test the scanline path.
	 */
	void TestProfile(const UE::TmvMedia::SampleConverter::Tests::FProfileCase& InCase)
	{
		using namespace UE::TmvMedia::SampleConverter::Tests;
		const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Apv = ITmvMediaModule::GetOrLoad().FindEncoderFactory(TEXT("OpenApv"));
		ASSERT_THAT(IsTrue(Apv.IsValid()));

		Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaSampleConverter"), InCase.Profile));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);

		for (const FIntPoint& Size : ProfileFrameSizes)
		{
			const FString SizeDir = FPaths::Combine(Dir, FString::Printf(TEXT("%dx%d"), Size.X, Size.Y));
			const FString TiledTmv = FPaths::Combine(SizeDir, TEXT("Tmv"), TEXT("Out.tmv"));
			const FString ScanlineTmv = FPaths::Combine(SizeDir, TEXT("ScanlineCopy"), TEXT("Out.tmv"));
			const FString TiledFrames = FPaths::Combine(SizeDir, TEXT("TiledFrames"));
			const FString ScanlineFrames = FPaths::Combine(SizeDir, TEXT("ScanlineFrames"));
			TestCommandBuilder
				.Do([this, Apv, InCase, Size, SizeDir]()
				{
					using namespace UE::TmvMedia::SampleConverter::Tests;
					const FString FramesDir = FPaths::Combine(SizeDir, TEXT("Frames"));
					IFileManager::Get().MakeDirectory(*FramesDir, true);
					ASSERT_THAT(IsTrue(WriteBlockFrames(FramesDir, Size, InCase)));
					FTmvMediaTranscodeListItem Item = MakeEncodeItem(*Apv, FramesDir, FPaths::Combine(SizeDir, TEXT("Tmv")));
					ASSERT_THAT(IsTrue(SetEncoderProfile(Item.EncoderOptions, InCase.Profile), InCase.Profile));
					*bFinished = false;
					Job = Enqueue(Item, bFinished);
				})
				.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
				.Then([this, TiledTmv, ScanlineTmv, TiledFrames]()
				{
					using namespace UE::TmvMedia::SampleConverter::Tests;
					ASSERT_THAT(IsTrue(Succeeded(Job)));
					ASSERT_THAT(IsTrue(IFileManager::Get().Copy(*ScanlineTmv, *TiledTmv) == COPY_OK));
					ASSERT_THAT(IsTrue(TiledLayout.Set(1)));
					*bFinished = false;
					Job = Enqueue(MakeReadBackItem(TiledTmv, TiledFrames), bFinished);
				})
				.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
				.Then([this, ScanlineTmv, ScanlineFrames]()
				{
					using namespace UE::TmvMedia::SampleConverter::Tests;
					ASSERT_THAT(IsTrue(Succeeded(Job)));
					ASSERT_THAT(IsTrue(TiledLayout.Set(0)));
					*bFinished = false;
					Job = Enqueue(MakeReadBackItem(ScanlineTmv, ScanlineFrames), bFinished);
				})
				.Until([this]() { return *bFinished; }, FTimespan::FromSeconds(120.0))
				.Then([this, InCase, Size, TiledFrames, ScanlineFrames]()
				{
					using namespace UE::TmvMedia::SampleConverter::Tests;
					ASSERT_THAT(IsTrue(Succeeded(Job)));
					TArray<FString> Pngs;
					TArray<FString> ScanlinePngs;
					IFileManager::Get().FindFiles(Pngs, *TiledFrames, TEXT("png"));
					IFileManager::Get().FindFiles(ScanlinePngs, *ScanlineFrames, TEXT("png"));
					ASSERT_THAT(AreEqual(ProfileNumFrames, Pngs.Num()));
					ASSERT_THAT(AreEqual(ProfileNumFrames, ScanlinePngs.Num()));
					for (const FString& Png : Pngs)
					{
						FImage Tiled;
						FImage Scanline;
						ASSERT_THAT(IsTrue(LoadPng(FPaths::Combine(TiledFrames, Png), Tiled), *Png));
						ASSERT_THAT(IsTrue(LoadPng(FPaths::Combine(ScanlineFrames, Png), Scanline), *Png));
						ASSERT_THAT(AreEqual(Size.X, Tiled.SizeX));
						ASSERT_THAT(AreEqual(Size.Y, Tiled.SizeY));
						FString Error;
						const bool bHasBlockColors = HasBlockColors(Tiled, InCase, 10, Error);
						ASSERT_THAT(IsTrue(bHasBlockColors, *FString::Printf(TEXT("%s %dx%d tiled %s: %s"), InCase.Profile, Size.X, Size.Y, *Png, *Error)));
						const int32 Difference = MaxDifference(Tiled, Scanline);
						ASSERT_THAT(IsTrue(Difference >= 0 && Difference <= 2,
							*FString::Printf(TEXT("%s %dx%d %s: tiled and scanline frames differ by up to %d levels"), InCase.Profile, Size.X, Size.Y, *Png, Difference)));
					}
				});
		}
	}

	TEST_METHOD(Apv422_10BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr422_10"), false, false }); }
	TEST_METHOD(Apv422_12BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr422_12"), false, false }); }
	TEST_METHOD(Apv444_10BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr444_10"), false, false }); }
	TEST_METHOD(Apv444_12BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr444_12"), false, false }); }
	TEST_METHOD(Apv4444_10BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr4444_10"), false, true }); }
	TEST_METHOD(Apv4444_12BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr4444_12"), false, true }); }
	TEST_METHOD(Apv400_10BitsPlaysThroughAMediaTexture) { TestProfile({ TEXT("YCbCr400_10"), true, false }); }
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR && !(PLATFORM_WINDOWS && PLATFORM_CPU_ARM_FAMILY)
