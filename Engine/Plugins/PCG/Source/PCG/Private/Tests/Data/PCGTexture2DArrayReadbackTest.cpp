// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "Tests/PCGTestsCommon.h"

#include "Data/PCGTexture2DArrayData.h"

#include "Engine/Texture2DArray.h"
#include "TextureResource.h"
#include "RenderingThread.h"
#include "HAL/PlatformProcess.h"

namespace PCGTexture2DArrayReadbackTest
{
	// Drive the async GPU readback to completion on the game thread, pumping the render thread between attempts. Returns false if it never completed.
	bool PumpReadbackToCompletion(UPCGTexture2DArrayData* ArrayData)
	{
		constexpr int32 MaxIter = 10000;
		for (int32 Iter = 0; Iter < MaxIter; ++Iter)
		{
			if (ArrayData->RequestCPUReadback())
			{
				return true;
			}

			FPlatformProcess::SleepNoStats(0.001f);
			FlushRenderingCommands();
		}

		return false;
	}
}

/**
 * GPU test: read back an 8-bit (PF_B8G8R8A8) UTexture2DArray to the CPU and verify per-slice pixels across several slice counts.
 *
 * Each slice gets a distinct solid color, so a grid-cell or slice-offset bug in the atlased readback shows up as a slice reading the wrong color.
 * Covers a square slice count (2x2), a non-square count with a partial last row (3x2), and a single-slice array (1x1).
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FPCGTexture2DArrayReadbackTest,
	FPCGTestBaseClass,
	"Plugins.PCG.Texture.Array.Readback",
	PCGTestsCommon::TestFlags | EAutomationTestFlags::NonNullRHI)

bool FPCGTexture2DArrayReadbackTest::RunTest(const FString& Parameters)
{
	// Distinct solid color per slice so a grid-cell or slice-offset bug in readback is visible.
	auto SliceColor = [](int32 Slice) -> FColor
	{
		return FColor((uint8)(Slice * 53 + 17), (uint8)(Slice * 97 + 31), (uint8)(Slice * 193 + 71), 255);
	};

	// Read back a Size x Size x NumSlices array and verify each slice's pixels survive the grid-atlas round-trip (slice-major ColorData).
	auto RunCase = [this, &SliceColor](int32 Size, int32 NumSlices) -> bool
	{
		const FString CaseName = FString::Printf(TEXT("[Size=%d NumSlices=%d]"), Size, NumSlices);

		UTexture2DArray* TextureArray = UTexture2DArray::CreateTransient(Size, Size, NumSlices, EPixelFormat::PF_B8G8R8A8);
		if (!TestNotNull(*FString::Printf(TEXT("%ls transient texture array created"), *CaseName), TextureArray))
		{
			return false;
		}

		TextureArray->SRGB = 0;
		TextureArray->MipGenSettings = TMGS_NoMipmaps;

		{
			// Mip 0 BulkData stores all slices contiguously (slice-major).
			FColor* MipData = reinterpret_cast<FColor*>(TextureArray->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
			for (int32 Slice = 0; Slice < NumSlices; ++Slice)
			{
				for (int32 Texel = 0; Texel < Size * Size; ++Texel)
				{
					*MipData++ = SliceColor(Slice);
				}
			}
			TextureArray->GetPlatformData()->Mips[0].BulkData.Unlock();
		}

		TextureArray->UpdateResource();

		// Make sure the GPU resource is ready before initializing the PCG data (which queries the RHI for dimensions).
		FlushRenderingCommands();

		UPCGTexture2DArrayData* ArrayData = NewObject<UPCGTexture2DArrayData>();
		FPCGTexture2DArrayDataInitParams InitParams;
		InitParams.Filter = EPCGTextureFilter::Point;
		if (!TestTrue(*FString::Printf(TEXT("%ls array data initialized"), *CaseName), ArrayData->Initialize(TextureArray, InitParams)))
		{
			return false;
		}

		TestEqual(*FString::Printf(TEXT("%ls resolution matches source"), *CaseName), ArrayData->GetResolution(), FIntPoint(Size, Size));
		TestEqual(*FString::Printf(TEXT("%ls array size matches source"), *CaseName), static_cast<int32>(ArrayData->GetArraySize()), NumSlices);

		if (!TestTrue(*FString::Printf(TEXT("%ls CPU readback completed"), *CaseName), PCGTexture2DArrayReadbackTest::PumpReadbackToCompletion(ArrayData)))
		{
			return false;
		}

		const TArray<FLinearColor>& ColorData = ArrayData->GetColorData();
		if (!TestEqual(*FString::Printf(TEXT("%ls ColorData size = Width * Height * Slices"), *CaseName), ColorData.Num(), Size * Size * NumSlices))
		{
			return false;
		}

		bool bPassed = true;
		for (int32 Slice = 0; Slice < NumSlices; ++Slice)
		{
			const FLinearColor Expected = SliceColor(Slice).ReinterpretAsLinear();
			const int32 SliceOffset = Slice * Size * Size;

			for (int32 Texel = 0; Texel < Size * Size; ++Texel)
			{
				const FLinearColor Actual = ColorData[SliceOffset + Texel];
				bPassed &= TestTrue(*FString::Printf(TEXT("%ls slice %d texel %d matches expected color"), *CaseName, Slice, Texel), Actual.Equals(Expected, 0.02f));
			}
		}

		return bPassed;
	};

	bool bAllPassed = true;
	bAllPassed &= RunCase(8, 4); // 2x2 grid (square slice count)
	bAllPassed &= RunCase(8, 5); // 3x2 grid with a partial last row
	bAllPassed &= RunCase(4, 1); // 1x1 grid (single-slice array)
	return bAllPassed;
}

/**
 * GPU test: read back a float (PF_A32B32G32R32F) UTexture2DArray to the CPU and verify the values survive unclamped.
 *
 * Each slice's color is deliberately outside [0,1] (negative and >1 components). The old readback path used a PF_B8G8R8A8 staging
 * texture which would clamp these to [0,1] and lose the real range; this exercises the float staging path that preserves them.
 * Same atlas-grid cases as the 8-bit test (2x2, 3x2 partial row, 1x1) so a slice-offset bug is still caught on the float path.
 */
IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(
	FPCGTexture2DArrayReadbackFloatTest,
	FPCGTestBaseClass,
	"Plugins.PCG.Texture.Array.ReadbackFloat",
	PCGTestsCommon::TestFlags | EAutomationTestFlags::NonNullRHI)

bool FPCGTexture2DArrayReadbackFloatTest::RunTest(const FString& Parameters)
{
	// Distinct per-slice color with components outside [0,1] - these only round-trip intact if readback avoids the 8-bit clamp.
	auto SliceColor = [](int32 Slice) -> FLinearColor
	{
		return FLinearColor(-2.0f - Slice, 1.5f + Slice * 0.25f, 100.0f * (Slice + 1), -0.5f - Slice);
	};

	// Read back a Size x Size x NumSlices float array and verify each slice's unclamped values survive the grid-atlas round-trip.
	auto RunCase = [this, &SliceColor](int32 Size, int32 NumSlices) -> bool
	{
		const FString CaseName = FString::Printf(TEXT("[Size=%d NumSlices=%d]"), Size, NumSlices);

		UTexture2DArray* TextureArray = UTexture2DArray::CreateTransient(Size, Size, NumSlices, EPixelFormat::PF_A32B32G32R32F);
		if (!TestNotNull(*FString::Printf(TEXT("%ls transient float texture array created"), *CaseName), TextureArray))
		{
			return false;
		}

		TextureArray->SRGB = 0;
		TextureArray->MipGenSettings = TMGS_NoMipmaps;

		{
			// PF_A32B32G32R32F mip 0 BulkData is one FLinearColor per texel, all slices contiguous (slice-major).
			FLinearColor* MipData = reinterpret_cast<FLinearColor*>(TextureArray->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
			for (int32 Slice = 0; Slice < NumSlices; ++Slice)
			{
				for (int32 Texel = 0; Texel < Size * Size; ++Texel)
				{
					*MipData++ = SliceColor(Slice);
				}
			}
			TextureArray->GetPlatformData()->Mips[0].BulkData.Unlock();
		}

		TextureArray->UpdateResource();

		// Make sure the GPU resource is ready before initializing the PCG data (which queries the RHI for dimensions).
		FlushRenderingCommands();

		UPCGTexture2DArrayData* ArrayData = NewObject<UPCGTexture2DArrayData>();
		FPCGTexture2DArrayDataInitParams InitParams;
		InitParams.Filter = EPCGTextureFilter::Point;
		if (!TestTrue(*FString::Printf(TEXT("%ls array data initialized"), *CaseName), ArrayData->Initialize(TextureArray, InitParams)))
		{
			return false;
		}

		TestEqual(*FString::Printf(TEXT("%ls resolution matches source"), *CaseName), ArrayData->GetResolution(), FIntPoint(Size, Size));
		TestEqual(*FString::Printf(TEXT("%ls array size matches source"), *CaseName), static_cast<int32>(ArrayData->GetArraySize()), NumSlices);

		if (!TestTrue(*FString::Printf(TEXT("%ls CPU readback completed"), *CaseName), PCGTexture2DArrayReadbackTest::PumpReadbackToCompletion(ArrayData)))
		{
			return false;
		}

		const TArray<FLinearColor>& ColorData = ArrayData->GetColorData();
		if (!TestEqual(*FString::Printf(TEXT("%ls ColorData size = Width * Height * Slices"), *CaseName), ColorData.Num(), Size * Size * NumSlices))
		{
			return false;
		}

		bool bPassed = true;
		for (int32 Slice = 0; Slice < NumSlices; ++Slice)
		{
			const FLinearColor Expected = SliceColor(Slice);
			const int32 SliceOffset = Slice * Size * Size;

			for (int32 Texel = 0; Texel < Size * Size; ++Texel)
			{
				const FLinearColor Actual = ColorData[SliceOffset + Texel];
				bPassed &= TestTrue(*FString::Printf(TEXT("%ls slice %d texel %d preserves unclamped float color"), *CaseName, Slice, Texel), Actual.Equals(Expected, 0.01f));
			}
		}

		return bPassed;
	};

	bool bAllPassed = true;
	bAllPassed &= RunCase(8, 4); // 2x2 grid (square slice count)
	bAllPassed &= RunCase(8, 5); // 3x2 grid with a partial last row
	bAllPassed &= RunCase(4, 1); // 1x1 grid (single-slice array)
	return bAllPassed;
}

#endif // WITH_EDITOR
