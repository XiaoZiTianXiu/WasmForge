// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetUtils/Texture2DUtil.h"
#include "Engine/Texture2D.h"
#include "HAL/Thread.h"
#include "Image/ImageBuilder.h"
#include "Misc/AutomationTest.h"
#include "TextureResource.h"

// Tests for UE-402042: reading a texture off the game thread must fail cleanly instead of
// waiting on the texture compile, which is fatal off the game thread.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryScriptReadTextureOffGameThreadTest,
	"GeometryScript.Sampling.ReadTexture.OffGameThread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeometryScriptReadTextureOffGameThreadTest::RunTest(const FString& Parameters)
{
	using namespace UE::Geometry;

	UTexture2D* const Texture = UTexture2D::CreateTransient(4, 4, PF_B8G8R8A8);
	// The texture reader requires uncompressed RGBA8 without generated mips when
	// there is no Source data (transient textures have none)
	Texture->CompressionSettings = TextureCompressionSettings::TC_VectorDisplacementmap;
	Texture->SRGB = false;
#if WITH_EDITORONLY_DATA
	Texture->MipGenSettings = TextureMipGenSettings::TMGS_NoMipmaps;
#endif
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	FColor* const Pixels = static_cast<FColor*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 PixelIdx = 0; PixelIdx < 16; ++PixelIdx)
	{
		Pixels[PixelIdx] = FColor(static_cast<uint8>(PixelIdx * 16), 0, 0, 255);
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();

	// The texture is readable on the game thread
	TImageBuilder<FVector4f> GameThreadImage;
	UTEST_TRUE("Reading on the game thread succeeds", UE::AssetUtils::ReadTexture(Texture, GameThreadImage, false));

	// Off the game thread the read fails instead of waiting on the texture compile. Without
	// multithreading there is no other thread to read from.
	if (!FPlatformProcess::SupportsMultithreading())
	{
		AddInfo(TEXT("Skipping the off-game-thread read: multithreading is not supported"));
		return true;
	}
	bool bOffThreadReadSucceeded = true;
	FThread ReadThread(TEXT("ReadTextureOffGameThreadTest"), [Texture, &bOffThreadReadSucceeded]()
	{
		TImageBuilder<FVector4f> Image;
		bOffThreadReadSucceeded = UE::AssetUtils::ReadTexture(Texture, Image, false);
	});
	ReadThread.Join();
	UTEST_FALSE("Reading off the game thread fails cleanly", bOffThreadReadSucceeded);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
