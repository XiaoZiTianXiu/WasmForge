// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextureToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "BlueprintMaterialTextureNodesBPLibrary.h"
#include "Editor.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "Factories/TextureFactory.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "InterchangeGenericTexturePipeline.h"
#include "InterchangeManager.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolsetImage.h"

UAsyncImportResult* UTextureToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	bool bReplaceExisting, bool bSave)
{
	using namespace UE::AsyncFunctionResult;

	// Validate via TextureFactory without pinning the import task's factory; pinning bypasses
	// the Interchange path, which the legacy UTextureFactory mishandles.
	UTextureFactory* ValidationFactory = NewObject<UTextureFactory>();
	UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
	bool bSupported = false;
	ExceptionHandler.CaptureErrorsIn([&]()
	{
		bSupported = UE::ToolsetRegistry::RequireFactorySupports(SourceFile, ValidationFactory);
	});
	if (!bSupported)
	{
		return MakeErrorResult<UAsyncImportResult>(ExceptionHandler.GetException());
	}

	// Interchange's normal-map heuristic false-positives on ordinary saturated colors; disable
	// it so import settings reflect file content, not a guess.
	UInterchangeGenericTexturePipeline* TexturePipeline = NewObject<UInterchangeGenericTexturePipeline>();
	TexturePipeline->bDetectNormalMapTexture = false;
	// A fresh pipeline defaults to rejecting non-power-of-two images, which the editor's own import
	// accepts; match the editor so any image a user can import, the tool can too.
	TexturePipeline->bAllowNonPowerOfTwo = true;
	UInterchangePipelineStackOverride* PipelineOverride = NewObject<UInterchangePipelineStackOverride>();
	PipelineOverride->AddPipeline(TexturePipeline);

	return UE::ToolsetRegistry::ImportAsset(FolderPath, AssetName, SourceFile, /*Factory=*/nullptr, PipelineOverride,
		bReplaceExisting, bSave, UTexture::StaticClass());
}

FIntPoint UTextureToolset::GetSize(UTexture2D* Texture)
{
	if (!Texture)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Texture must not be null."));
		return FIntPoint();
	}
	if (!RequireCanRender())
	{
		return FIntPoint();
	}
	return FIntPoint(Texture->GetSizeX(), Texture->GetSizeY());
}

FToolsetImage UTextureToolset::ReadTexture(UTexture2D* Texture)
{
	if (!Texture)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Texture must not be null."));
		return FToolsetImage();
	}

	FImage Image;
	if (!GetImage(Texture, Image))
	{
		return FToolsetImage();
	}
	FToolsetImage Result;
	if (!Result.SetFromImageView(Image))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to encode the texture's image data."));
		return FToolsetImage();
	}
	return Result;
}

void UTextureToolset::ExportPng(UTexture2D* Texture, const FString& FilePath)
{
	if (!Texture)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Texture must not be null."));
		return;
	}
	if (!FPaths::GetExtension(FilePath).Equals(TEXT("png"), ESearchCase::IgnoreCase))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("export_png requires a \".png\" output path, got \"%s\"."), *FilePath));
		return;
	}

	FImage Image;
	if (!GetImage(Texture, Image))
	{
		return;
	}
	TArray64<uint8> Compressed;
	if (!FImageUtils::CompressImage(Compressed, TEXT("PNG"), Image))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to compress the texture's image data to PNG."));
		return;
	}
	if (!FFileHelper::SaveArrayToFile(Compressed, *FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Failed to write PNG to \"%s\"."), *FilePath));
		return;
	}
}

bool UTextureToolset::GetImage(UTexture2D* Texture, FImage& OutImage)
{
	if (HasValidSource(Texture) && FImageUtils::GetTexture2DSourceImage(Texture, OutImage))
	{
		return true;
	}
	return GetImageFromGpu(Texture, OutImage);
}

bool UTextureToolset::HasValidSource(const UTexture2D* Texture)
{
	UEditorAssetSubsystem* EditorAssetSubsystem = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
	if (!EditorAssetSubsystem || !Texture)
	{
		return false;
	}

	const FString PackagePath = Texture->GetOutermost()->GetName();
	const TMap<FName, FString> Tags = EditorAssetSubsystem->GetTagValues(PackagePath);
	const FString* Value = Tags.Find(FName(TEXT("IsSourceValid")));
	return Value != nullptr && *Value == TEXT("True");
}

bool UTextureToolset::RequireCanRender()
{
	if (!FApp::CanEverRender())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT(
			"This operation requires rendering, but this process has rendering disabled "
			"(e.g. started with -nullrhi, or running as a dedicated server)."));
		return false;
	}
	return true;
}

bool UTextureToolset::GetImageFromGpu(UTexture2D* Texture, FImage& OutImage)
{
	if (!RequireCanRender())
	{
		return false;
	}

	UUnrealEditorSubsystem* EditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>() : nullptr;
	UWorld* World = EditorSubsystem ? EditorSubsystem->GetEditorWorld() : nullptr;
	if (!World)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("No editor world is available to read %s."), *Texture->GetPathName()));
		return false;
	}

	// Cooked/streamable textures only inline their smallest few mips; the rest stream in over
	// later ticks. Without this, a texture larger than that inline threshold can read back as a
	// small mip stretched to full size instead of raising or erroring.
	UBlueprintMaterialTextureNodesBPLibrary::WaitForTextureStreaming_EditorOnly(Texture, 30.0f);

	const int32 Width = Texture->GetSizeX();
	const int32 Height = Texture->GetSizeY();
	const ETextureRenderTargetFormat Format =
		Texture->SRGB ? ETextureRenderTargetFormat::RTF_RGBA8_SRGB : ETextureRenderTargetFormat::RTF_RGBA8;

	UTextureRenderTarget2D* RenderTarget = UKismetRenderingLibrary::CreateRenderTarget2D(World, Width, Height, Format);
	if (!RenderTarget)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Could not create a render target to read %s."), *Texture->GetPathName()));
		return false;
	}

	bool bDrewSuccessfully = false;
	UKismetRenderingLibrary::ClearRenderTarget2D(World, RenderTarget, FLinearColor(0.f, 0.f, 0.f, 0.f));
	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize;
	FDrawToRenderTargetContext DrawContext;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World, RenderTarget, Canvas, CanvasSize, DrawContext);
	if (!Canvas)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Could not draw %s to a render target for reading."), *Texture->GetPathName()));
	}
	else
	{
		// Translucent (not opaque) blend preserves source alpha, at the cost of imprecise RGB on
		// partially-transparent edges (non-premultiplied compositing).
		Canvas->K2_DrawTexture(
			Texture, FVector2D(0.f, 0.f), FVector2D(Width, Height), FVector2D(0.f, 0.f), FVector2D(1.f, 1.f),
			FLinearColor(1.f, 1.f, 1.f, 1.f), EBlendMode::BLEND_Translucent);
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World, DrawContext);
		bDrewSuccessfully = true;
	}

	const bool bGotImage = bDrewSuccessfully && FImageUtils::GetRenderTargetImage(RenderTarget, OutImage);
	UKismetRenderingLibrary::ReleaseRenderTarget2D(RenderTarget);

	if (!bGotImage)
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to read pixels from %s."), *Texture->GetPathName()));
		return false;
	}
	return true;
}
