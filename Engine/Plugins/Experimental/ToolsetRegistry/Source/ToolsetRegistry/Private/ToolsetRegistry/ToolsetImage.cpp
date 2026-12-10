// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetImage.h"

#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ToolsetImage)

void EncodeImage(const TSharedPtr<IImageWrapper>& ImageWrapper, FString& OutData)
{
	const TArray64<uint8>& CompressedData = ImageWrapper->GetCompressed();
	OutData = FBase64::Encode(CompressedData.GetData(), CompressedData.Num());
}

bool FToolsetImage::SetFromBitmap(const TArray<FColor>& Bitmap, FIntPoint Dimensions, ERGBFormat Format)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);

	if (ImageWrapper.IsValid() &&
		ImageWrapper->SetRaw(Bitmap.GetData(), Bitmap.Num() * sizeof(FColor), Dimensions.X, Dimensions.Y, Format, 8))
	{
		EncodeImage(ImageWrapper, Data);
		MimeType = TEXT("image/png");
		return true;
	}

	return false;
}

bool FToolsetImage::SetFromFile(const FString& Path)
{
	TArray<uint8> ImageData;
	if (!FFileHelper::LoadFileToArray(ImageData, *Path))
	{
		return false;
	}

	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");

	EImageFormat ImageFormat = ImageWrapperModule.DetectImageFormat(ImageData.GetData(), ImageData.Num());
	if (ImageFormat != EImageFormat::PNG)
	{
		return false;
	}

	TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(ImageFormat);
	if (!ImageWrapper.IsValid() || !ImageWrapper->SetCompressed(ImageData.GetData(), ImageData.Num()))
	{
		return false;
	}

	EncodeImage(ImageWrapper, Data);
	MimeType = TEXT("image/png");
	return true;
}

bool FToolsetImage::SetFromImageView(const FImageView& Image, bool bForceOpaque)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	if(TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG))
	{
		FImage ConvertedImage;
		FImageView SettableImage = Image;
		const ERawImageFormat::Type SupportedRawFormat = ImageWrapper->GetSupportedRawFormat(Image.Format);
		if(bForceOpaque)
		{
			Image.CopyTo(ConvertedImage, ERawImageFormat::BGRA8, Image.GetGammaSpace());
			TArrayView<FColor> Colors = ConvertedImage.AsBGRA8();
			for (FColor& Color : Colors)
			{
				Color.A = 255;
			}
			SettableImage = ConvertedImage;
		}
		else if(SupportedRawFormat != Image.Format)
		{
			Image.CopyTo(ConvertedImage, SupportedRawFormat, Image.GetGammaSpace());
			SettableImage = ConvertedImage;
		}

		ERGBFormat RGBFormat;
		int BitDepth;
		ImageWrapper->ConvertRawImageFormat(SettableImage.Format, RGBFormat, BitDepth);
		if(ImageWrapper->SetRaw(SettableImage.RawData, SettableImage.GetImageSizeBytes(), SettableImage.SizeX, SettableImage.SizeY, RGBFormat, BitDepth))
		{
			EncodeImage(ImageWrapper, Data);
			MimeType = TEXT("image/png");
			return true;
		}
	}
	return false;
}
