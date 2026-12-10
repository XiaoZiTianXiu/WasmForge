// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Factories/TextureRenderTargetFactoryNew.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "IImageWrapper.h"
#include "ImageCore.h"
#include "IImageWrapperModule.h"
#include "ImportTestHelpers.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "TextureToolset.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace TextureToolsetTest
{
	class FTextureAssetSandbox : public FTestAssetSandbox
	{
	public:
		FTextureAssetSandbox() : FTestAssetSandbox(TEXT("TextureToolsetSpecTemp")) {}

		/** Starts importing a file from disk under a name unique to this sandbox. */
		UAsyncImportResult* ImportTexture(const FString& SourceFile)
		{
			return UTextureToolset::ImportFile(Folder(), UniqueName(TEXT("TextureToolsetSpecFixture")), SourceFile);
		}

		/** Resolves a completed import's first produced object as a Texture2D. */
		UTexture2D* Resolve(const TArray<TObjectPtr<UObject>>& Imported)
		{
			if (Imported.IsEmpty())
			{
				return nullptr;
			}
			return Cast<UTexture2D>(Imported[0]);
		}
	};
}

BEGIN_DEFINE_SPEC(FTextureToolsetSpec, "AIAssistant.Toolsets.EditorToolset.TextureToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	// Imports SourceFile via Sandbox, waits for the import to complete (ImportFile is async), then
	// runs Body with the resulting Texture2D (null on failure) and the completed result.
	void ImportTextureThen(
		const FString& SourceFile, TFunction<void(UTexture2D* Texture, UAsyncImportResult* Result)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Sandbox->ImportTexture(SourceFile));
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				UTexture2D* Texture = Sandbox->Resolve(StrongResult->Value);
				Body(Texture, StrongResult.Get());
				return true;
			}));
	}

	// Waits for an import from any ImportFile call to complete, then runs Body with the completed
	// result. Body may start and wait on further imports.
	void WaitForImportThen(UAsyncImportResult* Result, TFunction<void(UAsyncImportResult* Result)> Body)
	{
		TStrongObjectPtr<UAsyncImportResult> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[StrongResult, Body]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false;
				}
				Body(StrongResult.Get());
				return true;
			}));
	}

	// Writes a minimal uncompressed TGA to a temp file and returns its path. Unreal can import
	// this format without any external dependencies. When bAlpha is true a 32-bit BGRA image is
	// written with a non-opaque alpha; otherwise a 24-bit BGR image is written.
	FString WriteTgaFile(int32 Width, int32 Height, bool bAlpha, FColor Color = FColor(255, 0, 255))
	{
		const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpec-"), TEXT(".tga"));
		TArray<uint8> Bytes;
		const uint8 BitsPerPixel = bAlpha ? 32 : 24;
		// image_desc low 4 bits hold the alpha channel depth (8 for BGRA, 0 for BGR).
		const uint8 ImageDesc = bAlpha ? 8 : 0;
		// 18-byte TGA header: id_len, colormap_type, image_type, colormap_first(H),
		// colormap_len(H), colormap_entry_size, x_origin(H), y_origin(H), width(H), height(H),
		// bpp, image_desc.
		Bytes.Append({0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0});
		Bytes.Add(static_cast<uint8>(Width & 0xFF));
		Bytes.Add(static_cast<uint8>((Width >> 8) & 0xFF));
		Bytes.Add(static_cast<uint8>(Height & 0xFF));
		Bytes.Add(static_cast<uint8>((Height >> 8) & 0xFF));
		Bytes.Add(BitsPerPixel);
		Bytes.Add(ImageDesc);
		for (int32 Index = 0; Index < Width * Height; ++Index)
		{
			Bytes.Add(Color.B);
			Bytes.Add(Color.G);
			Bytes.Add(Color.R);
			if (bAlpha)
			{
				// Half-transparent so the channel is meaningful.
				Bytes.Add(0x80);
			}
		}
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	}

	// Writes a single-pixel black/white checkerboard TGA to a temp file and returns its path.
	// Downsampling to a lower mip averages this toward flat gray, unlike a solid color, which
	// looks identical at any mip level - useful for detecting a wrong-mip readback.
	FString WriteCheckerboardTgaFile(int32 Width, int32 Height)
	{
		const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpecChecker-"), TEXT(".tga"));
		TArray<uint8> Bytes;
		Bytes.Append({0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0});
		Bytes.Add(static_cast<uint8>(Width & 0xFF));
		Bytes.Add(static_cast<uint8>((Width >> 8) & 0xFF));
		Bytes.Add(static_cast<uint8>(Height & 0xFF));
		Bytes.Add(static_cast<uint8>((Height >> 8) & 0xFF));
		Bytes.Add(24);
		Bytes.Add(0);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const uint8 Value = ((X + Y) % 2 == 0) ? 255 : 0;
				Bytes.Append({Value, Value, Value});
			}
		}
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	}

	// One sandbox for the whole run, so texture deletion batches at AfterAll instead of costing a
	// UTransBuffer::Reset per test. The mount must outlive every individual import call: later
	// lookups (e.g. HasValidSource's asset-registry query, run from a separate It()) resolve this
	// path again well after the import that created the asset has already returned.
	TUniquePtr<TextureToolsetTest::FTextureAssetSandbox> Sandbox;

	// Decodes a PNG byte buffer into (width, height, raw 8-bit RGBA bytes).
	bool DecodePng(const TArray<uint8>& Data, int32& OutWidth, int32& OutHeight, TArray64<uint8>& OutRgba)
	{
		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
		if (!ImageWrapper.IsValid() || !ImageWrapper->SetCompressed(Data.GetData(), Data.Num()))
		{
			return false;
		}
		OutWidth = static_cast<int32>(ImageWrapper->GetWidth());
		OutHeight = static_cast<int32>(ImageWrapper->GetHeight());
		return ImageWrapper->GetRaw(ERGBFormat::RGBA, 8, OutRgba);
	}

END_DEFINE_SPEC(FTextureToolsetSpec)

void FTextureToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<TextureToolsetTest::FTextureAssetSandbox>();
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("ImportFile"), [this]()
	{
		It(TEXT("produces a Texture2D with the source image's dimensions"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("Is a Texture2D"), Texture))
				{
					return;
				}
				if (!FApp::CanEverRender())
				{
					// GetSize needs platform data, which never builds without rendering - see
					// GetSize's own test below for the full explanation.
					const FString Error = CaptureError([&]() { UTextureToolset::GetSize(Texture); });
					TestTrue(TEXT("Raises without rendering"), Error.Contains(TEXT("rendering")));
					return;
				}
				const FIntPoint Size = UTextureToolset::GetSize(Texture);
				TestEqual(TEXT("Width"), Size.X, 4);
				TestEqual(TEXT("Height"), Size.Y, 8);
			});
		});

		It(TEXT("imports an image with non-power-of-two dimensions"), [this]()
		{
			const FString TgaPath = WriteTgaFile(6, 10, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult* Result)
			{
				if (!TestNotNull(TEXT("Is a Texture2D"), Texture))
				{
					AddInfo(FString::Printf(TEXT("Import error: %s"), *Result->Error));
					return;
				}
				// Source dimensions are available without rendering, unlike GetSize.
				TestEqual(TEXT("Source width"), Texture->Source.GetSizeX(), int64(6));
				TestEqual(TEXT("Source height"), Texture->Source.GetSizeY(), int64(10));
			});
		});

		It(TEXT("rejects file extensions TextureFactory does not declare"), [this]()
		{
			const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpecBad-"), TEXT(".txt"));
			FFileHelper::SaveStringToFile(TEXT("hello"), *Path);
			const FString AssetName = FString::Printf(TEXT("TextureToolsetSpecBad_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			// The unsupported-extension check runs before anything async starts, so the result is
			// already complete when ImportFile returns.
			UAsyncImportResult* Result = UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, Path);
			if (TestTrue(TEXT("Complete synchronously"), Result->bIsComplete))
			{
				TestTrue(TEXT("Unsupported extension raises"), Result->Error.Contains(TEXT("does not support")));
			}
		});

		It(TEXT("disables Interchange's normal-map auto-detection"), [this]()
		{
			// (100, 149, 237) triggers that heuristic despite being an ordinary color.
			const FString TgaPath = WriteTgaFile(4, 8, false, FColor(100, 149, 237));
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (TestNotNull(TEXT("Is a Texture2D"), Texture))
				{
					TestTrue(TEXT("Compression settings"), Texture->CompressionSettings == TC_Default);
					TestTrue(TEXT("LOD group"), Texture->LODGroup == TEXTUREGROUP_World);
					TestTrue(TEXT("sRGB"), Texture->SRGB);
				}
			});
		});

		It(TEXT("raises for a source file that does not exist"), [this]()
		{
			const FString MissingPath = FPaths::ProjectIntermediateDir() / TEXT("TextureToolsetSpecDoesNotExist.tga");
			ImportTextureThen(MissingPath, [this](UTexture2D* Texture, UAsyncImportResult* Result)
			{
				TestNull(TEXT("No texture produced"), Texture);
				TestTrue(TEXT("Missing source raises"), Result->Error.Contains(TEXT("not found")));
			});
		});

		It(TEXT("reports Interchange's reasons for an image it cannot read"), [this]()
		{
			// Whether Interchange logs its results depends on context (it skips them under
			// automation), so tolerate them without requiring them; the returned error is what
			// the test checks.
			AddExpectedErrorPlain(TEXT("Texture has zero width or height"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("Unable to retrieve the payload"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedErrorPlain(TEXT("There was nothing to import"), EAutomationExpectedErrorFlags::Contains, -1);

			const FString CorruptPath = UE::EditorToolset::Testing::WriteTempFile(
				TEXT("TextureToolsetSpecCorrupt-"), TEXT(".png"), TEXT("not a png at all"));
			ImportTextureThen(CorruptPath, [this](UTexture2D* Texture, UAsyncImportResult* Result)
			{
				TestNull(TEXT("No texture produced"), Texture);
				TestTrue(TEXT("Says nothing was imported"), Result->Error.Contains(TEXT("produced no assets")));
				TestTrue(TEXT("Includes Interchange's reason"), Result->Error.Contains(TEXT("zero width or height")));
				TestFalse(TEXT("Does not suggest replacing, since no asset exists there"), Result->Error.Contains(TEXT("bReplaceExisting")));
			});
		});

		It(TEXT("fails on an existing name unless bReplaceExisting is set, and replaces in place"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Replace"));
			WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, WriteTgaFile(4, 8, false)),
				[this, AssetName](UAsyncImportResult* First)
				{
					UTexture2D* Original = Sandbox->Resolve(First->Value);
					if (!TestNotNull(TEXT("First import succeeds"), Original))
					{
						return;
					}

					const FString NewTga = WriteTgaFile(8, 8, false);
					UAsyncImportResult* Blocked = UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, NewTga);
					TestTrue(TEXT("Second import without the flag fails"), Blocked->Error.Contains(TEXT("already exists")));
					TestTrue(TEXT("Error names the flag"), Blocked->Error.Contains(TEXT("bReplaceExisting")));

					WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, NewTga, /*bReplaceExisting=*/true),
						[this, Original](UAsyncImportResult* Replaced)
						{
							TestTrue(TEXT("Import with the flag succeeds"), Replaced->Error.IsEmpty());
							TestTrue(TEXT("Same object, so references stay valid"), Sandbox->Resolve(Replaced->Value) == Original);
							TestEqual(TEXT("Source comes from the new file"), Original->Source.GetSizeX(), int64(8));
						});
				});
		});

		It(TEXT("refuses to replace an existing asset of another class"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Clash"));
			UObject* Blocker = UE::EditorToolset::Testing::CreateBlockingBlueprint(Sandbox->Folder(), AssetName);
			if (!TestNotNull(TEXT("Blocking Blueprint created"), Blocker))
			{
				return;
			}

			UAsyncImportResult* Result = UTextureToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteTgaFile(4, 8, false), /*bReplaceExisting=*/true);
			TestTrue(TEXT("Class clash raises"), Result->Error.Contains(TEXT("cannot replace")));
			TestTrue(TEXT("Blueprint is untouched"), IsValid(Blocker));
		});

		It(TEXT("leaves a render target in place instead of replacing it with an imported texture"), [this]()
		{
			// A render target is a UTexture, so the class check lets this through and Interchange
			// itself declines to replace it. Interchange may or may not log that refusal.
			AddExpectedErrorPlain(TEXT("There was nothing to import"), EAutomationExpectedErrorFlags::Contains, -1);
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("RenderTarget"));
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
			UObject* RenderTarget = AssetTools.CreateAsset(AssetName, Sandbox->Folder(),
				UTextureRenderTarget2D::StaticClass(), NewObject<UTextureRenderTargetFactoryNew>());
			if (!TestNotNull(TEXT("Render target created"), RenderTarget))
			{
				return;
			}

			WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, WriteTgaFile(4, 8, false), /*bReplaceExisting=*/true),
				[this, RenderTarget](UAsyncImportResult* Result)
				{
					TestFalse(TEXT("Import reports an error"), Result->Error.IsEmpty());
					TestTrue(TEXT("Render target is untouched"), IsValid(RenderTarget) && RenderTarget->IsA<UTextureRenderTarget2D>());
				});
		});

		It(TEXT("refuses to import over a folder of the same name"), [this]()
		{
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("Folder"));
			if (!TestTrue(TEXT("Blocking folder created"), UE::EditorToolset::Testing::CreateBlockingFolder(Sandbox->Folder(), AssetName)))
			{
				return;
			}

			UAsyncImportResult* Result = UTextureToolset::ImportFile(
				Sandbox->Folder(), AssetName, WriteTgaFile(4, 8, false), /*bReplaceExisting=*/true);
			TestTrue(TEXT("Folder clash raises"), Result->Error.Contains(TEXT("already exists as a folder")));
		});

		It(TEXT("leaves the asset unsaved by default and saves it when bSave is set"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Unsaved")), TgaPath),
				[this](UAsyncImportResult* Unsaved)
				{
					if (TestEqual(TEXT("Unsaved import succeeds"), Unsaved->Value.Num(), 1))
					{
						TestTrue(TEXT("Left dirty"), Unsaved->Value[0]->GetPackage()->IsDirty());
					}
				});
			WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), FTestAssetSandbox::UniqueName(TEXT("Saved")), TgaPath,
				/*bReplaceExisting=*/false, /*bSave=*/true),
				[this](UAsyncImportResult* Saved)
				{
					if (TestEqual(TEXT("Saved import succeeds"), Saved->Value.Num(), 1))
					{
						UPackage* Package = Saved->Value[0]->GetPackage();
						TestFalse(TEXT("Not dirty"), Package->IsDirty());
						TestTrue(TEXT("On disk"), FPackageName::DoesPackageExist(Package->GetName()));
					}
				});
		});

		It(TEXT("reports a failed save and leaves the import in memory"), [this]()
		{
			UE::EditorToolset::Testing::AddExpectedSaveFailureErrors(*this);
			const FString AssetName = FTestAssetSandbox::UniqueName(TEXT("SaveFails"));
			const FString TgaPath = WriteTgaFile(4, 8, false);
			WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, TgaPath, /*bReplaceExisting=*/false, /*bSave=*/true),
				[this, AssetName, TgaPath](UAsyncImportResult* First)
				{
					UTexture2D* Texture = Sandbox->Resolve(First->Value);
					if (!TestNotNull(TEXT("First import succeeds"), Texture) || !TestTrue(TEXT("Package file made read-only"), UE::EditorToolset::Testing::SetPackageFileReadOnly(Texture, true)))
					{
						return;
					}

					WaitForImportThen(UTextureToolset::ImportFile(Sandbox->Folder(), AssetName, TgaPath, /*bReplaceExisting=*/true, /*bSave=*/true),
						[this, Texture](UAsyncImportResult* Second)
						{
							UE::EditorToolset::Testing::SetPackageFileReadOnly(Texture, false);
							TestTrue(TEXT("Save failure raises"), Second->Error.Contains(TEXT("failed to save")));
							TestTrue(TEXT("Import is left unsaved in memory"), Texture->GetPackage()->IsDirty());
						});
				});
		});
	});

	Describe(TEXT("GetSize"), [this]()
	{
		It(TEXT("returns the dimensions of an imported texture"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("Texture imported"), Texture))
				{
					return;
				}
				if (!FApp::CanEverRender())
				{
					// GetSizeX/Y read compiled platform data, which UTexture::CachePlatformData
					// never builds when rendering is unavailable (e.g. -nullrhi) - there is no
					// "still compiling" state to wait out, it simply never starts. GetSize raises
					// instead of silently returning a wrong (zeroed) size.
					const FString Error = CaptureError([&]() { UTextureToolset::GetSize(Texture); });
					TestTrue(TEXT("Raises without rendering"), Error.Contains(TEXT("rendering")));
					return;
				}
				const FIntPoint Size = UTextureToolset::GetSize(Texture);
				TestEqual(TEXT("Width"), Size.X, 4);
				TestEqual(TEXT("Height"), Size.Y, 8);
			});
		});

		It(TEXT("raises when Texture is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UTextureToolset::GetSize(nullptr);
			});
			TestTrue(TEXT("Null raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("ReadTexture"), [this]()
	{
		It(TEXT("returns a PNG with the texture's source dimensions"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (TestNotNull(TEXT("Texture imported"), Texture))
				{
					const FToolsetImage Image = UTextureToolset::ReadTexture(Texture);
					TestEqual(TEXT("Mime type"), Image.MimeType, FString(TEXT("image/png")));

					TArray<uint8> Decoded;
					FBase64::Decode(Image.Data, Decoded);
					int32 Width = 0, Height = 0;
					TArray64<uint8> Rgba;
					if (TestTrue(TEXT("Decodes as PNG"), DecodePng(Decoded, Width, Height, Rgba)))
					{
						TestEqual(TEXT("Width"), Width, 4);
						TestEqual(TEXT("Height"), Height, 8);
					}
				}
			});
		});

		It(TEXT("preserves alpha for a texture with an alpha channel"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, true);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (TestNotNull(TEXT("Texture imported"), Texture))
				{
					const FToolsetImage Image = UTextureToolset::ReadTexture(Texture);
					TArray<uint8> Decoded;
					FBase64::Decode(Image.Data, Decoded);
					// IHDR colour type is byte 25; 6 is truecolour-with-alpha (RGBA).
					if (TestTrue(TEXT("Long enough for IHDR"), Decoded.Num() > 25))
					{
						TestEqual(TEXT("Colour type is RGBA"), Decoded[25], static_cast<uint8>(6));
					}
				}
			});
		});

		It(TEXT("raises when Texture is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UTextureToolset::ReadTexture(nullptr);
			});
			TestTrue(TEXT("Null raises"), Error.Contains(TEXT("must not be null")));
		});
	});

	Describe(TEXT("ExportPng"), [this]()
	{
		It(TEXT("writes a PNG file to disk"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (TestNotNull(TEXT("Texture imported"), Texture))
				{
					const FString OutPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpecOut-"), TEXT(".png"));
					UTextureToolset::ExportPng(Texture, OutPath);
					TestTrue(TEXT("File exists"), IFileManager::Get().FileExists(*OutPath));

					TArray<uint8> Written;
					if (TestTrue(TEXT("Reads back"), FFileHelper::LoadFileToArray(Written, *OutPath)) && TestTrue(TEXT("Long enough"), Written.Num() >= 8))
					{
						const uint8 PngSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
						TestTrue(TEXT("Valid PNG signature"), FMemory::Memcmp(Written.GetData(), PngSignature, 8) == 0);
					}
					IFileManager::Get().Delete(*OutPath);
				}
			});
		});

		It(TEXT("raises for an unsupported extension"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("Texture imported"), Texture))
				{
					return;
				}
				const FString OutPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpecOut-"), TEXT(".xyz"));
				const FString Error = CaptureError([&]()
				{
					UTextureToolset::ExportPng(Texture, OutPath);
				});
				TestTrue(TEXT("Extension raises"), Error.Contains(TEXT("\".png\"")));
			});
		});

		It(TEXT("raises when Texture is null"), [this]()
		{
			const FString Error = CaptureError([&]()
			{
				UTextureToolset::ExportPng(nullptr, TEXT("Unused.png"));
			});
			TestTrue(TEXT("Null raises"), Error.Contains(TEXT("must not be null")));
		});

		It(TEXT("raises when the file cannot be written"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("Texture imported"), Texture))
				{
					return;
				}
				// CreateFileWriter auto-creates a missing parent directory on the first failed
				// OpenWrite, so a merely-nonexistent directory doesn't reproduce a write failure.
				// A plain file occupying the spot a directory is needed does: both the write and
				// the directory-creation retry fail, since a file can't become a directory.
				const FString BlockingFile = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("TextureToolsetSpecBlock-"));
				FFileHelper::SaveStringToFile(TEXT("block"), *BlockingFile);
				const FString OutPath = BlockingFile / TEXT("Out.png");
				const FString Error = CaptureError([&]()
				{
					UTextureToolset::ExportPng(Texture, OutPath);
				});
				TestTrue(TEXT("Write-failure raises"), Error.Contains(TEXT("Failed to write")));
				TestFalse(TEXT("File was not created"), IFileManager::Get().FileExists(*OutPath));
				IFileManager::Get().Delete(*BlockingFile);
			});
		});
	});

	Describe(TEXT("HasValidSource"), [this]()
	{
		It(TEXT("is true for a freshly imported texture"), [this]()
		{
			const FString TgaPath = WriteTgaFile(4, 8, false);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (TestNotNull(TEXT("Texture imported"), Texture))
				{
					TestTrue(TEXT("Has valid source"), UTextureToolset::HasValidSource(Texture));
				}
			});
		});

		It(TEXT("is false for content with no editor source data"), [this]()
		{
			// Searches for any such asset already in the project rather than hardcoding one,
			// since which assets lack source data (e.g. cooked-only content) varies by project.
			// A texture with no registered asset at all (e.g. a bare NewObject<UTexture2D>()) is
			// deliberately not used here instead: UEditorAssetSubsystem::GetTagValues logs an
			// Error when the asset can't be found in the registry, which the automation
			// framework treats as a test failure even though HasValidSource itself handles that
			// case correctly by defaulting to false.
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			TMultiMap<FName, FString> Tags;
			Tags.Add(FName(TEXT("IsSourceValid")), TEXT("False"));
			TArray<FAssetData> Found;
			AssetRegistry.GetAssetsByTagValues(Tags, Found);
			const FAssetData* TextureAsset = Found.FindByPredicate([](const FAssetData& Candidate)
			{
				const UClass* Class = Candidate.GetClass();
				return Class && Class->IsChildOf(UTexture2D::StaticClass());
			});
			if (!TextureAsset)
			{
				AddInfo(TEXT("No Texture2D with IsSourceValid=False found in this project; skipping."));
				return;
			}
			TStrongObjectPtr<UTexture2D> Asset(Cast<UTexture2D>(TextureAsset->GetAsset()));
			if (TestNotNull(TEXT("Asset loaded"), Asset.Get()))
			{
				TestFalse(TEXT("No valid source"), UTextureToolset::HasValidSource(Asset.Get()));
			}
		});
	});

	Describe(TEXT("GetImageFromGpu"), [this]()
	{
		It(TEXT("reads full-resolution pixels, not a smaller mip stretched to size"), [this]()
		{
			// 128x128 exceeds the 64x64 threshold up to which cooked/streamable textures always
			// keep their smallest mips resident (NUM_INLINE_DERIVED_MIPS = 7); a checkerboard at
			// that size reads back as flat gray if a lower mip is substituted, since downsampling
			// averages it away - unlike a solid color, which looks identical at any mip level.
			// This is called directly (bypassing the Source-based path GetImage prefers) to
			// exercise the GPU-readback fallback even though this texture does have a valid
			// Source; it caught a real bug during development (texture read back flat gray
			// without a streaming wait before the draw).
			const FString TgaPath = WriteCheckerboardTgaFile(128, 128);
			ImportTextureThen(TgaPath, [this](UTexture2D* Texture, UAsyncImportResult*)
			{
				if (!TestNotNull(TEXT("Texture imported"), Texture))
				{
					return;
				}
				if (!FApp::CanEverRender())
				{
					// The whole point of this test is exercising the GPU-readback path, which by
					// definition needs rendering - raise, don't silently skip the assertions below.
					const FString Error = CaptureError([&]()
					{
						FImage Unused;
						UTextureToolset::GetImageFromGpu(Texture, Unused);
					});
					TestTrue(TEXT("Raises without rendering"), Error.Contains(TEXT("rendering")));
					return;
				}
				FImage Image;
				if (TestTrue(TEXT("Read successfully"), UTextureToolset::GetImageFromGpu(Texture, Image)))
				{
					TestEqual(TEXT("Width"), Image.SizeX, 128);
					TestEqual(TEXT("Height"), Image.SizeY, 128);

					FImage Normalized;
					Image.CopyTo(Normalized, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
					const TArrayView64<const FColor> Pixels = Normalized.AsBGRA8();

					// A flat-gray (mip-substituted) result would repeat one value; the real
					// checkerboard strictly alternates between black and white along the top row.
					bool bAlternates = true;
					TSet<uint8> Values;
					for (int32 X = 0; X < 8; ++X)
					{
						const uint8 Value = Pixels[X].R;
						Values.Add(Value);
						if (X > 0 && Pixels[X - 1].R == Value)
						{
							bAlternates = false;
						}
					}
					TestTrue(TEXT("Only black and white"), Values.Num() == 2 && Values.Contains(0) && Values.Contains(255));
					TestTrue(TEXT("Strictly alternates"), bAlternates);
				}
			});
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
