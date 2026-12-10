// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaFrameConverter.h"

#include "ColorManagement/TransferFunctions.h"
#include "ImageCore.h"
#include "ImageParallelFor.h"
#include "MediaShaders.h"
#include "SampleConverter/TmvMediaFrameMipImageBuffer.h"
#include "SampleConverter/TmvMediaFrameMipMemoryBuffer.h"
#include "TmvMediaLog.h"
#include "Transcoder/TmvMediaFrameConvert.h"
#include "Transcoder/TmvMediaFrameEncoder.h"
#include "Transcoder/TmvMediaFrameMips.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Utils/TmvMediaFrameUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaFrameConverter)

#define LOCTEXT_NAMESPACE "TmvMediaFrameConverter"

namespace UE::TmvMedia::FrameConverter
{
	/** Convert a row from float16 to float32 quadruplets. */
	void ConvertRow(const FFloat16Color* InSrc, const TArrayView<FLinearColor> InOutRow)
	{
		for (int32 Index = 0; Index < InOutRow.Num(); Index++)
		{
			InOutRow[Index] = InSrc[Index].GetFloats();
		}
	}

	/** Add a row of float16 quadruplets to the given float32 quadruplets row. */
	void AddRow(const FFloat16Color* InSrc, const TArrayView<FLinearColor> InOutRow)
	{
		for (int32 Index = 0; Index < InOutRow.Num(); Index++)
		{
			FLinearColor Source = InSrc[Index].GetFloats();
			VectorRegister4Float vResult = VectorAdd(VectorLoad(&InOutRow[Index].R), VectorLoad(&Source.R));
			VectorStore(vResult, &InOutRow[Index].R);
		}
	}

	/** Multiply the row by the given factor. */
	void MultiplyRow(const TArrayView<FLinearColor> InOutRow, float InFactor)
	{
		VectorRegister4Float vFactor = VectorSetFloat1(InFactor);

		for (int32 Index = 0; Index < InOutRow.Num(); Index++)
		{
			VectorRegister4Float vVec = VectorLoad(&InOutRow[Index].R);
			VectorStore(VectorMultiply(vFactor, vVec), &InOutRow[Index].R);
		}
	}

	/** Simple 2 to 1 downsample */
	void DownSampleRow(const TArrayView<FLinearColor> InRow, const TArrayView<FLinearColor> OutRow)
	{
		if (InRow.IsEmpty() || OutRow.IsEmpty())
		{
			return;
		}
		
		const int32 Ratio = InRow.Num() / OutRow.Num();
		const float NormFactor = static_cast<float>(OutRow.Num()) / static_cast<float>(InRow.Num());
		const VectorRegister4Float vNormFactor = VectorSetFloat1(NormFactor);

		for (int32 OutIndex = 0; OutIndex < OutRow.Num(); OutIndex++)
		{
			VectorRegister4Float vColorAccum = VectorLoad(&InRow[OutIndex * Ratio].R);
			for (int32 AccumIndex = 1; AccumIndex < Ratio; ++AccumIndex)
			{
				vColorAccum = VectorAdd(vColorAccum, VectorLoad(&InRow[OutIndex * Ratio + AccumIndex].R));
			}
			VectorStore(VectorMultiply(vColorAccum, vNormFactor), &OutRow[OutIndex].R);
		}
	}

	/** Implements linear transfer function */
	struct FLinearEncoder
	{
		static float Encode(float InValue)
		{
			return InValue;
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			return InVec;
		}
	};

	/** Implements gamma22 transfer function */
	struct FGamma22Encoder
	{
		static float Encode(float InValue)
		{
			return UE::Color::EncodeGamma22(InValue);
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			return VectorPow(InVec, VectorSetFloat1(1.0f/2.2f));
		}
	};

	/** Implements SRGB transfer function */
	struct FSRGBEncoder
	{
		static float Encode(float InValue)
		{
			return Color::EncodeSRGB(InValue);
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			VectorRegister4Float LinearResult = VectorMultiply(InVec, VectorSetFloat1(12.92f));
			VectorRegister4Float PowResult = VectorMultiplyAdd(VectorPow(InVec, VectorSetFloat1(1.0f/2.4f)), VectorSetFloat1(1.055f), VectorSetFloat1(-0.055f));
			return VectorSelect(VectorCompareLE(InVec, VectorSetFloat1(0.04045f / 12.92f)), LinearResult, PowResult);
		}
	};

	/** Spec-literal PQ: input is absolute nits, output is the non-linear PQ signal. */
	struct FSt2084Encoder
	{
		static float Encode(float InValue)
		{
			return Color::EncodeST2084(InValue);
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			const float Lp = 10000.0f;
			const float m1 = 2610 / 4096.0f * (1.0f / 4.0f);
			const float m2 = 2523 / 4096.0f * 128.0f;
			const float c1 = 3424 / 4096.0f;
			const float c2 = 2413 / 4096.0f * 32.f;
			const float c3 = 2392 / 4096.0f * 32.f;

			VectorRegister4Float V1 = VectorPow(VectorDivide(InVec, VectorSetFloat1(Lp)), VectorSetFloat1(m1));
			VectorRegister4Float Num = VectorMultiplyAdd(V1, VectorSetFloat1(c2), VectorSetFloat1(c1));
			VectorRegister4Float Den = VectorMultiplyAdd(V1, VectorSetFloat1(c3), VectorSetFloat1(1.0f));
			return VectorPow(VectorDivide(Num, Den), VectorSetFloat1(m2));
		}
	};

	/** Spec-literal HLG: input is BT.2100 literal [0, 1], output is the HLG signal. */
	struct FHLGEncoder
	{
		static float Encode(float InValue)
		{
			// HLG signal is spec-bounded to [0, 1]; clamp to peak so per-channel saturation is
			// consistent regardless of which YUV plane the max magnitude lands on.
			return FMath::Min(Color::EncodeHLG(InValue), 1.0f);
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			// HLG OETF is piecewise (sqrt + log), no simple SIMD form -- fall back to scalar.
			alignas(16) float Values[4];
			VectorStoreAligned(InVec, Values);
			Values[0] = Encode(Values[0]);
			Values[1] = Encode(Values[1]);
			Values[2] = Encode(Values[2]);
			return VectorLoadAligned(Values);
		}
	};

	/** Implements slog3 transfer function */
	struct FSLog3Encoder
	{
		static float Encode(float InValue)
		{
			return Color::EncodeSLog3(InValue);
		}

		static VectorRegister4Float EncodeVector(VectorRegister4Float InVec)
		{
			VectorRegister4Float LinearResult = VectorMultiplyAdd(InVec, VectorSetFloat1(76.2102946929f / (0.01125f * 1023.0f)), VectorSetFloat1(95.0f/1023.0f));

			// Using log2 to evaluate: log10(x) = log2(x)/log2(10)
			const float LogFactor = 1.0f/3.32192809489f; //1/log2(10)

			VectorRegister4Float LogResultTmp = VectorMultiplyAdd(InVec, VectorSetFloat1(1.0f/0.19f), VectorSetFloat1(0.01f/0.19f));
			VectorRegister4Float LogResult = VectorMultiplyAdd(VectorLog2(LogResultTmp), VectorSetFloat1(LogFactor * 261.5f / 1023.0f), VectorSetFloat1(420.0f / 1023.0f));
			return VectorSelect(VectorCompareGE(InVec, VectorSetFloat1(0.01125000f)), LogResult, LinearResult); // Value >= 0.01125000f -> Select LogResult
		}
	};

	// For profiling and validation tests.
#define TMV_MEDIA_USE_VECTOR_PATH 1

	/** Converts one linear RGBA pixel to YUVA with the encoder's transfer function. Alpha is passed through. */
	template<typename EncoderType>
	FORCEINLINE FLinearColor ConvertPixelToYuv(FLinearColor RGBA, const FMatrix44f& RGB2YUVMatrix, bool bApplyPreScale, float LinearPreScale)
	{
		const float A = RGBA.A;

#if TMV_MEDIA_USE_VECTOR_PATH
		VectorRegister4Float vRGBA = VectorLoad(&RGBA.R);
		if (bApplyPreScale)
		{
			// Scale UE scene-linear input into the encoder's native linear space
			// (e.g. nits for PQ, BT.2100 scene-linear for HLG) before the transfer function.
			vRGBA = VectorMultiply(vRGBA, VectorSetFloat1(LinearPreScale));
		}
		VectorRegister4Float vRGBAEnc = VectorMax(EncoderType::EncodeVector(vRGBA), VectorZeroFloat());
		VectorRegister4Float vYUVA = VectorMax(VectorTransformVector(VectorSet_W1(vRGBAEnc), &RGB2YUVMatrix), VectorZeroFloat());
		vYUVA = VectorMergeVecXYZ_VecW(vYUVA, vRGBAEnc);	// Set encoded alpha back in W of the vector.

		FLinearColor YUVA;
		VectorStore(vYUVA, &YUVA.R);
#else
		if (bApplyPreScale)
		{
			RGBA.R *= LinearPreScale;
			RGBA.G *= LinearPreScale;
			RGBA.B *= LinearPreScale;
		}

		// Apply gamma prior to conversion (we need to know the encoder's transfer function curve here)
		RGBA.R = FMath::Max(EncoderType::Encode(RGBA.R), 0.0f);
		RGBA.G = FMath::Max(EncoderType::Encode(RGBA.G), 0.0f);
		RGBA.B = FMath::Max(EncoderType::Encode(RGBA.B), 0.0f);
		RGBA.A = 1.0f;

		FLinearColor YUVA = RGB2YUVMatrix.TransformFVector4(*((FVector4f*)&RGBA));
		YUVA.G = FMath::Max(YUVA.G, 0.0f);
		YUVA.B = FMath::Max(YUVA.B, 0.0f);
#endif

		YUVA.A = A;
		return YUVA;
	}

	template<typename EncoderType>
	void ConvertYUVInPlaceImpl(FImageView& InImage, const FMatrix44f& RGB2YUVMatrix, float LinearPreScale)
	{
		const bool bApplyPreScale = !FMath::IsNearlyEqual(LinearPreScale, 1.0f);
		for (int32 PixY = 0; PixY < InImage.SizeY; ++PixY)
		{
			FFloat16Color* Row = static_cast<FFloat16Color*>(InImage.GetPixelPointer(0, PixY));
			for (int32 PixX = 0; PixX < InImage.SizeX; ++PixX)
			{
				Row[PixX] = FFloat16Color(ConvertPixelToYuv<EncoderType>(Row[PixX].GetFloats(), RGB2YUVMatrix, bApplyPreScale, LinearPreScale));
			}
		}
	}

	template<typename EncoderType>
	void ConvertYUVInPlaceParallelForImpl(FImageView& InImage, const FMatrix44f& InRGB2YUVMatrix, float InLinearPreScale)
	{
		FImageCore::ImageParallelFor(TEXT("TmvMediaFrameConverter::ConvertYUVInPlace"), InImage, [&InRGB2YUVMatrix, InLinearPreScale](FImageView& InImagePart, int64 InRowY)
		{
			ConvertYUVInPlaceImpl<EncoderType>(InImagePart, InRGB2YUVMatrix, InLinearPreScale);
		});
	}

	template<typename EncoderType>
	void ConvertYUVInPlace(FImageView& InImage, const FMatrix44f& InRGB2YUVMatrix, float InLinearPreScale = 1.0f)
	{
		ConvertYUVInPlaceParallelForImpl<EncoderType>(InImage, InRGB2YUVMatrix, InLinearPreScale);
	}

	/** Quantizes a normalized value to an integer component, rounding to nearest and clamping to [0, InBitScale]. */
	template<typename IntType>
	FORCEINLINE IntType QuantizeComponent(float InValue, float InBitScale)
	{
		// Clamped before rounding: a bright HDR value scaled to 16 bits doesn't fit an int32.
		return static_cast<IntType>(FMath::RoundToInt(FMath::Clamp(InValue * InBitScale, 0.0f, InBitScale)));
	}

	/**
	 * Calls InFunc(Encoder, Rgb2YuvMatrix, LinearPreScale) with an instance of the encoder type matching the mip's
	 * transfer function, and the yuv matrix (transposed, for VectorTransformVector) of the mip's color info.
	 */
	template<typename FuncType>
	void DispatchYuvConversion(const FTmvMediaFrameMipInfo& MipInfo, FuncType&& InFunc)
	{
		// Compute the yuv conversion matrix.
		FMatrix44f Rgb2YuvMatrix;
		{
			using namespace UE::TmvMedia::FrameUtils;
			const FMatrix YuvMatrix = GetRgbToYuvMatrix(MipInfo.ColorInfo.YuvMatrix, MipInfo.ColorInfo.YuvMatrixRange);
			const int BitDepth = MipInfo.Planes.IsValidIndex(0) ? MipInfo.Planes[0].BitDepth : 10;
			const ETmvMediaFrameComponentType ComponentType = MipInfo.Planes.IsValidIndex(0) ? MipInfo.Planes[0].Type : ETmvMediaFrameComponentType::Int;
			const FVector YuvOffset = GetYuvOffset(ComponentType, MipInfo.ColorInfo.YuvMatrixRange, BitDepth);

			Rgb2YuvMatrix = static_cast<FMatrix44f>(MediaShaders::CombineColorTransformAndOffset(YuvMatrix, YuvOffset));
		}

		// We have to transpose in order to use TransformVector.
		Rgb2YuvMatrix = Rgb2YuvMatrix.GetTransposed();

		// Reference white applied as a pre-scale on the encoder input
		const float LinearPreScale = Color::GetReferenceWhiteLinearScale(MipInfo.ColorInfo.Encoding, MipInfo.ColorInfo.ReferenceWhiteOverride, Color::EReferenceWhiteDirection::Encode);

		// We have implemented the same encodings as the media shader.
		switch (MipInfo.ColorInfo.Encoding)
		{
		case Color::EEncoding::sRGB:
			InFunc(FSRGBEncoder(), Rgb2YuvMatrix, 1.0f);
			break;

		case Color::EEncoding::Gamma22:
			InFunc(FGamma22Encoder(), Rgb2YuvMatrix, 1.0f);
			break;

		case Color::EEncoding::ST2084:
			InFunc(FSt2084Encoder(), Rgb2YuvMatrix, LinearPreScale);
			break;

		case Color::EEncoding::SLog3:
			InFunc(FSLog3Encoder(), Rgb2YuvMatrix, 1.0f);
			break;

		case Color::EEncoding::HLG:
			InFunc(FHLGEncoder(), Rgb2YuvMatrix, LinearPreScale);
			break;

		default:
			// remain linear.
			InFunc(FLinearEncoder(), Rgb2YuvMatrix, 1.0f);
			break;
		}
	}

	void ConvertYuvInPlace(FImageView& InImage, const FTmvMediaFrameMipInfo& MipInfo)
	{
		DispatchYuvConversion(MipInfo, [&InImage](auto InEncoder, const FMatrix44f& InRgb2YuvMatrix, float InLinearPreScale)
		{
			ConvertYUVInPlace<decltype(InEncoder)>(InImage, InRgb2YuvMatrix, InLinearPreScale);
		});
	}

	/** Where one component of the output frame is written. */
	struct FComponentDestination
	{
		uint8* PlaneBuffer = nullptr;
		SIZE_T Stride = 0;
		int32 ComponentIndex = 0;
		int32 ComponentIndexInPlane = 0;
		int32 NumComponentsInPlane = 0;
		int32 Width = 0;
		int32 Height = 0;
		int32 WidthRatio = 1;
		int32 HeightRatio = 1;
		float BitScale = 0.0f;
		bool bIs8Bit = false;
	};

	/**
	 * Gets where each component of an integer output frame is written. Returns false if a component has no valid plane
	 * or a plane is not 8 to 16-bit integer.
	 */
	bool GetIntegerComponentDestinations(const FImageView& InImage, FTmvMediaFrameMipBuffer* InMipBuffer, TArray<FComponentDestination, TInlineAllocator<4>>& OutDestinations)
	{
		const FTmvMediaFrameMipInfo& MipInfo = InMipBuffer->GetMipInfoRef();
		for (int32 ComponentIndex = 0; ComponentIndex < MipInfo.NumComponents; ++ComponentIndex)
		{
			int32 ComponentIndexInPlane = 0;
			const int32 PlaneIndex = MipInfo.GetPlaneIndexForComponent(ComponentIndex, &ComponentIndexInPlane);
			if (!MipInfo.Planes.IsValidIndex(PlaneIndex))
			{
				return false;
			}

			const FTmvMediaFramePlaneInfo& PlaneInfo = MipInfo.Planes[PlaneIndex];
			if (PlaneInfo.Type != ETmvMediaFrameComponentType::Int || PlaneInfo.BitDepth < 8 || PlaneInfo.BitDepth > 16
				|| PlaneInfo.Width == 0 || PlaneInfo.Height == 0)
			{
				return false;
			}

			FComponentDestination& Destination = OutDestinations.AddDefaulted_GetRef();
			Destination.PlaneBuffer = static_cast<uint8*>(InMipBuffer->GetPlaneBufferForComponent(ComponentIndex));
			Destination.Stride = PlaneInfo.Stride;
			Destination.ComponentIndex = ComponentIndex;
			Destination.ComponentIndexInPlane = ComponentIndexInPlane;
			Destination.NumComponentsInPlane = PlaneInfo.NumComponents;
			Destination.Width = static_cast<int32>(PlaneInfo.Width);
			Destination.Height = static_cast<int32>(PlaneInfo.Height);
			Destination.WidthRatio = FMath::Max(InImage.SizeX / Destination.Width, 1);
			Destination.HeightRatio = FMath::Max(InImage.SizeY / Destination.Height, 1);
			Destination.BitScale = static_cast<float>((1 << PlaneInfo.BitDepth) - 1);
			Destination.bIs8Bit = PlaneInfo.BitDepth == 8;
		}
		return true;
	}

	/**
	 * Converts a RGBA16F image to YUVA and writes it straight to the integer output planes, keeping each pixel in float32
	 * until it is rounded to the plane's bit depth. Like FastSwizzle, subsampled planes skip pixels rather than average them.
	 */
	template<typename EncoderType>
	void ConvertYuvToPlanesImpl(const FImageView& InImage, TConstArrayView<FComponentDestination> InDestinations, const FMatrix44f& InRgb2YuvMatrix, float InLinearPreScale)
	{
		const bool bApplyPreScale = !FMath::IsNearlyEqual(InLinearPreScale, 1.0f);
		FImageCore::ImageParallelFor(TEXT("TmvMediaFrameConverter::ConvertYuvToPlanes"), InImage,
			[&InDestinations, &InRgb2YuvMatrix, bApplyPreScale, InLinearPreScale](FImageView& InImagePart, int64 InStartY)
		{
			// The row each destination writes this source row to, or null if it skips the row.
			TArray<uint8*, TInlineAllocator<4>> DstRows;
			DstRows.SetNumUninitialized(InDestinations.Num());
			for (int32 PartY = 0; PartY < InImagePart.SizeY; ++PartY)
			{
				const int64 SrcY = InStartY + PartY;
				for (int32 Index = 0; Index < InDestinations.Num(); ++Index)
				{
					const FComponentDestination& Destination = InDestinations[Index];
					const int64 DstY = SrcY / Destination.HeightRatio;
					DstRows[Index] = SrcY % Destination.HeightRatio == 0 && DstY < Destination.Height ? Destination.PlaneBuffer + DstY * Destination.Stride : nullptr;
				}

				const FFloat16Color* SrcRow = static_cast<const FFloat16Color*>(InImagePart.GetPixelPointer(0, PartY));
				for (int32 SrcX = 0; SrcX < InImagePart.SizeX; ++SrcX)
				{
					const FLinearColor YUVA = ConvertPixelToYuv<EncoderType>(SrcRow[SrcX].GetFloats(), InRgb2YuvMatrix, bApplyPreScale, InLinearPreScale);
					for (int32 Index = 0; Index < InDestinations.Num(); ++Index)
					{
						const FComponentDestination& Destination = InDestinations[Index];
						uint8* DstRow = DstRows[Index];
						if (!DstRow || (Destination.WidthRatio > 1 && SrcX % Destination.WidthRatio != 0))
						{
							continue;
						}
						const int32 DstX = Destination.WidthRatio > 1 ? SrcX / Destination.WidthRatio : SrcX;
						if (DstX >= Destination.Width)
						{
							continue;
						}

						const int64 DstIndex = static_cast<int64>(DstX) * Destination.NumComponentsInPlane + Destination.ComponentIndexInPlane;
						const float Value = YUVA.Component(Destination.ComponentIndex);
						if (Destination.bIs8Bit)
						{
							DstRow[DstIndex] = QuantizeComponent<uint8>(Value, Destination.BitScale);
						}
						else
						{
							reinterpret_cast<uint16*>(DstRow)[DstIndex] = QuantizeComponent<uint16>(Value, Destination.BitScale);
						}
					}
				}
			}
		});
	}

	/**
	 * Converts a RGBA16F image to YUVA in integer output planes without an intermediate frame. Returns false, writing
	 * nothing, if the output has a plane that is not 8 to 16-bit integer.
	 */
	bool ConvertYuvToPlanes(const FImageView& InImage, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		TArray<FComponentDestination, TInlineAllocator<4>> Destinations;
		if (!GetIntegerComponentDestinations(InImage, OutMipBuffer, Destinations))
		{
			return false;
		}

		DispatchYuvConversion(OutMipBuffer->GetMipInfoRef(), [&InImage, &Destinations](auto InEncoder, const FMatrix44f& InRgb2YuvMatrix, float InLinearPreScale)
		{
			ConvertYuvToPlanesImpl<decltype(InEncoder)>(InImage, Destinations, InRgb2YuvMatrix, InLinearPreScale);
		});
		return true;
	}

	// This version is using average subsampling, i.e. it will downsample using mean filtering.
	// This is about 3x slower than "fast swizzle".
	void SubSampleAndSwizzle(FImageView& InImage, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		const FTmvMediaFrameMipInfo& MipInfo = OutMipBuffer->GetMipInfoRef();

		// Faster would probably be to swizzle, then downsample.
		for (int32 ComponentIndex = 0; ComponentIndex < MipInfo.NumComponents; ++ComponentIndex)
		{
			int32 ComponentIndexInPlane = 0;
			const int32 PlaneIndex = MipInfo.GetPlaneIndexForComponent(ComponentIndex, &ComponentIndexInPlane);
			if (!MipInfo.Planes.IsValidIndex(PlaneIndex))
			{
				continue;
			}

			uint8* PlaneBuffer = static_cast<uint8*>(OutMipBuffer->GetPlaneBufferForComponent(ComponentIndex));
			const uint32 PlaneStride = MipInfo.Planes[PlaneIndex].Stride;
			const uint32 PlaneNumComponents = MipInfo.Planes[PlaneIndex].NumComponents;
			const int32 PlaneHeight = MipInfo.Planes[PlaneIndex].Height;
			const int32 PlaneWidth = MipInfo.Planes[PlaneIndex].Width;
			const uint32 BitDepth = MipInfo.Planes[PlaneIndex].BitDepth;
			const float BitScale = static_cast<float>(((int32)1 << BitDepth) - 1);

			if (PlaneWidth <= 0 || PlaneHeight <= 0)
			{
				continue;
			}

			const int32 HeightRatio = InImage.SizeY / PlaneHeight;
			const int32 WidthRatio = InImage.SizeX / PlaneWidth;

			TArray<FLinearColor> SrcRowBuffer;
			SrcRowBuffer.SetNum(InImage.SizeX);
			TArray<FLinearColor> PlaneRowBuffer;
			PlaneRowBuffer.SetNum(PlaneWidth);

			for (int32 DstY = 0; DstY < PlaneHeight; ++DstY)
			{
				// In case height ratio > 1, we would need to down filter the source rows.
				ConvertRow(static_cast<FFloat16Color*>(InImage.GetPixelPointer(0, DstY * HeightRatio)), SrcRowBuffer);

				for (int32 RowIndex = 1; RowIndex < HeightRatio; ++RowIndex)
				{
					AddRow(static_cast<FFloat16Color*>(InImage.GetPixelPointer(0, DstY * HeightRatio + RowIndex)), SrcRowBuffer);
				}
				if (HeightRatio > 1)
				{
					MultiplyRow(SrcRowBuffer, 1.0f/static_cast<float>(HeightRatio));
				}

				if (WidthRatio > 1)
				{
					DownSampleRow(SrcRowBuffer, PlaneRowBuffer);
				}

				const FLinearColor* SrcRow = WidthRatio > 1 ? PlaneRowBuffer.GetData() : SrcRowBuffer.GetData();

				uint16* DstRow = reinterpret_cast<uint16*>(PlaneBuffer + static_cast<size_t>(DstY) * PlaneStride); 
				for (int32 DstX = 0; DstX < PlaneWidth; ++DstX)
				{
					float SrcValue = SrcRow[DstX].Component(ComponentIndex);
					DstRow[DstX * PlaneNumComponents + ComponentIndexInPlane] = QuantizeComponent<uint16>(SrcValue, BitScale);
				}
			}
		}
	}
	
	uint8 GetComponent(const FColor& InColor, int32 InComponentIndex)
	{
#if PLATFORM_LITTLE_ENDIAN
		return ((uint8*)&InColor)[InComponentIndex];
#else // PLATFORM_LITTLE_ENDIAN
		return ((uint8*)&InColor)[3 - InComponentIndex];
#endif
	}

	// Int8 -> Int8
	void SwizzleComponent(const FColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint8& OutValue)
	{
		OutValue = GetComponent(InColor, InComponentIndex);
	}

	// Int8 -> Int16
	void SwizzleComponent(const FColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint16& OutValue)
	{
		OutValue = static_cast<uint16>(GetComponent(InColor, InComponentIndex)) << InBitShift;
	}
	
	// Int8 -> float16
	void SwizzleComponent(const FColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, FFloat16& OutValue)
	{
		OutValue = static_cast<float>(GetComponent(InColor, InComponentIndex)) / InBitScale;
	}

	struct FInt16Color
	{
		uint16 RGBA[4];
	};

	// Int16 -> Int8
	void SwizzleComponent(const FInt16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint8& OutValue)
	{
		OutValue = InColor.RGBA[InComponentIndex] >> InBitShift;
	}
	
	// Int16 -> Int16
	void SwizzleComponent(const FInt16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint16& OutValue)
	{
		OutValue = InColor.RGBA[InComponentIndex];
	}
	
	// Int16 -> float16
	void SwizzleComponent(const FInt16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, FFloat16& OutValue)
	{
		OutValue = static_cast<float>(InColor.RGBA[InComponentIndex]) / InBitScale;
	}

	// Float16 -> int8
	void SwizzleComponent(const FFloat16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint8& OutValue)
	{
		const float FloatValue = InColor.GetFloats().Component(InComponentIndex);
		OutValue = QuantizeComponent<uint8>(FloatValue, InBitScale);
	}

	// Float16 -> int16
	void SwizzleComponent(const FFloat16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint16& OutValue)
	{
		const float FloatValue = InColor.GetFloats().Component(InComponentIndex);
		OutValue = QuantizeComponent<uint16>(FloatValue, InBitScale);
	}

	// Float16 -> Float16
	void SwizzleComponent(const FFloat16Color& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, FFloat16& OutValue)
	{
		//const float FloatValue = InColor.GetFloats().Component(InComponentIndex);
		//OutValue = FloatValue;
		OutValue.Encoded = InColor.GetFourHalves()[InComponentIndex];
	}

	// Float32 -> int8
	void SwizzleComponent(const FLinearColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint8& OutValue)
	{
		const float FloatValue = InColor.Component(InComponentIndex);
		OutValue = QuantizeComponent<uint8>(FloatValue, InBitScale);
	}
	
	// Float32 -> int16
	void SwizzleComponent(const FLinearColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, uint16& OutValue)
	{
		const float FloatValue = InColor.Component(InComponentIndex);
		OutValue = QuantizeComponent<uint16>(FloatValue, InBitScale);
	}
	
	// Float32 -> Float16
	void SwizzleComponent(const FLinearColor& InColor, int32 InComponentIndex, float InBitScale, uint32 InBitShift, FFloat16& OutValue)
	{
		const float FloatValue = InColor.Component(InComponentIndex);
		OutValue = FloatValue;
	}

	template <typename SrcColorType, typename DstComponentType>
	void FastSwizzleComponentImpl(int32 InComponentIndex, int32 InComponentIndexInPlane, const FTmvMediaFramePlaneInfo& InDstPlaneInfo, const FImageView& InImage, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		uint8* PlaneBuffer = static_cast<uint8*>(OutMipBuffer->GetPlaneBufferForComponent(InComponentIndex));
		const uint32 PlaneStride = InDstPlaneInfo.Stride;
		const uint32 PlaneNumComponents = InDstPlaneInfo.NumComponents;
		const int32 PlaneHeight = InDstPlaneInfo.Height;
		const int32 PlaneWidth = InDstPlaneInfo.Width;
		const uint32 BitDepth = InDstPlaneInfo.BitDepth;
		
		// Compute the bit scale for int<->float conversions.
		const float BitScale = static_cast<float>(((int32)1 << BitDepth) - 1);

		// Compute the bit shift for int to int conversions.
		const uint32 CompBitDepth = sizeof(DstComponentType) * 8; 
		const uint32 BitShift = CompBitDepth > BitDepth ? CompBitDepth - BitDepth : BitDepth - CompBitDepth;

		const int32 HeightRatio = InImage.SizeY / PlaneHeight;
		const int32 WidthRatio = InImage.SizeX / PlaneWidth;

		for (int32 DstY = 0; DstY < PlaneHeight; ++DstY)
		{
			const SrcColorType* SrcRow = static_cast<SrcColorType*>(InImage.GetPixelPointer(0, DstY * HeightRatio));
			DstComponentType* DstCompRow = reinterpret_cast<DstComponentType*>(PlaneBuffer + static_cast<size_t>(DstY) * PlaneStride) + InComponentIndexInPlane;

			for (int32 DstX = 0; DstX < PlaneWidth; ++DstX)
			{
				SwizzleComponent(SrcRow[DstX*WidthRatio], InComponentIndex, BitScale, BitShift, *DstCompRow);
				DstCompRow += PlaneNumComponents;
			}
		}
	}
	
	template <typename SrcColorType>
	void FastSwizzleComponent(int32 InComponentIndex, int32 InComponentIndexInPlane, const FTmvMediaFramePlaneInfo& InPlaneInfo, const FImageView& InImage, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		const uint32 DstBitDepth = InPlaneInfo.BitDepth;
		
		switch (InPlaneInfo.Type)
		{
		case ETmvMediaFrameComponentType::Float:
			if (DstBitDepth == 16)
			{
				FastSwizzleComponentImpl<SrcColorType, FFloat16>(InComponentIndex, InComponentIndexInPlane, InPlaneInfo, InImage, OutMipBuffer);
			}
			else
			{
				UE_LOGF(LogTmvMedia, Error, "FastSwizzle: Plane bit depth %d floating point is not supported.", DstBitDepth);
			}
			break;
		case ETmvMediaFrameComponentType::Int:
			if (DstBitDepth == 8)
			{
				FastSwizzleComponentImpl<SrcColorType, uint8>(InComponentIndex, InComponentIndexInPlane, InPlaneInfo, InImage, OutMipBuffer);
			}
			else if (DstBitDepth > 8 &&  DstBitDepth <= 16)
			{
				FastSwizzleComponentImpl<SrcColorType, uint16>(InComponentIndex, InComponentIndexInPlane, InPlaneInfo, InImage, OutMipBuffer);
			}
			else
			{
				UE_LOGF(LogTmvMedia, Error, "FastSwizzle: Plane bit depth %d integer is not supported.", DstBitDepth);
			}
			break;
		}
	}

	// This version is only swizzling and will skip chroma samples instead of down sampling.
	void FastSwizzle(const FImageView& InImage, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		const FTmvMediaFrameMipInfo& DstMipInfo = OutMipBuffer->GetMipInfoRef();

		for (int32 ComponentIndex = 0; ComponentIndex < DstMipInfo.NumComponents; ++ComponentIndex)
		{
			int32 ComponentIndexInPlane = 0;
			const int32 PlaneIndex = DstMipInfo.GetPlaneIndexForComponent(ComponentIndex, &ComponentIndexInPlane);
			if (!DstMipInfo.Planes.IsValidIndex(PlaneIndex))
			{
				UE_LOGF(LogTmvMedia, Error, "FastSwizzle: Invalid plane index %d for component %d.", PlaneIndex, ComponentIndex);
				continue;
			}

			switch (InImage.Format)
			{
			case ERawImageFormat::RGBA16F:
				FastSwizzleComponent<FFloat16Color>(ComponentIndex, ComponentIndexInPlane, DstMipInfo.Planes[PlaneIndex], InImage, OutMipBuffer);
				break;

				case ERawImageFormat::RGBA32F:
				FastSwizzleComponent<FLinearColor>(ComponentIndex, ComponentIndexInPlane, DstMipInfo.Planes[PlaneIndex], InImage, OutMipBuffer);
				break;

			case ERawImageFormat::BGRA8:
				FastSwizzleComponent<FColor>(ComponentIndex, ComponentIndexInPlane, DstMipInfo.Planes[PlaneIndex], InImage, OutMipBuffer);
				break;

			case ERawImageFormat::RGBA16:
				FastSwizzleComponent<FInt16Color>(ComponentIndex, ComponentIndexInPlane, DstMipInfo.Planes[PlaneIndex], InImage, OutMipBuffer);
				break;

			default:
				break;
			}
		}
	}

	/** Convert a packed (in single plane) format. */
	bool ConvertPacked(FImageView* InSourceImage, const FTmvMediaFrameMipInfo& SourceMipInfo, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UTmvMediaFrameConverter::ConvertMip);
		if (!InSourceImage || !OutMipBuffer)
		{
			return false;
		}

		const FTmvMediaFrameMipInfo& MipInfo = OutMipBuffer->GetMipInfoRef();

		if (InSourceImage->SizeX != MipInfo.Width || InSourceImage->SizeY != MipInfo.Height)
		{
			return false;
		}

		// First pass, do the yuv color conversion in place (RGBA -> YUVA) if needed.
		if (SourceMipInfo.ColorModel == ETmvMediaFrameColorModel::RGB && MipInfo.ColorModel == ETmvMediaFrameColorModel::YUV)
		{
			// For now expect a float 16 input image.
			if (InSourceImage->Format != ERawImageFormat::RGBA16F)
			{
				UE_LOGF(LogTmvMedia, Error, "RGB->YUV transform is only supported for rgba 16f for now.");
				return false;
			}

			// Integer planes are written straight from float32: a half-float intermediate holds only 11 significant
			// bits, which loses the lowest bit of 12-bit codes above mid-scale.
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::ConvertMip::YUVToPlanes);
				if (ConvertYuvToPlanes(*InSourceImage, OutMipBuffer))
				{
					return true;
				}
			}

			TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::ConvertMip::YUV);
			ConvertYuvInPlace(*InSourceImage, MipInfo);
		}

		// Second pass, swizzle and subsample each component
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::ConvertMip::Swizzle);
			//SubSampleAndSwizzle(*InSourceImage, OutMipBuffer);	// too slow, should implement a gpu version of this instead.
			FastSwizzle(*InSourceImage, OutMipBuffer);
		}

		return true;
	}

	bool Convert(FTmvMediaFrameMipBuffer* InMipBuffer, FTmvMediaFrameMipBuffer* OutMipBuffer)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::ConvertMip);
		if (!InMipBuffer || !OutMipBuffer)
		{
			return false;
		}

		FString ErrorMsg;
		FImageInfo ImageInfo;
		if (FrameUtils::PopulateImageInfo(InMipBuffer->GetMipInfoRef(), ImageInfo, &ErrorMsg))
		{
			FImageView ImageView(ImageInfo, InMipBuffer->GetPlaneBufferForComponent(0));
			return ConvertPacked(&ImageView, InMipBuffer->GetMipInfoRef(), OutMipBuffer);
		}

		// planar conversions are not supported yet.
		UE_LOGF(LogTmvMedia, Error, "Convert Not Supported: %ls", *ErrorMsg);
		return false;
	}

	bool NeedsConvert(const FTmvMediaFrameMipInfo& InMipInfoSrc, const FTmvMediaFrameMipInfo& InMipInfoDst)
	{
		if (InMipInfoSrc.Width != InMipInfoDst.Width
			|| InMipInfoSrc.Height != InMipInfoDst.Height
			|| InMipInfoSrc.NumComponents != InMipInfoDst.NumComponents
			|| InMipInfoSrc.ColorModel != InMipInfoDst.ColorModel
			|| InMipInfoSrc.Layout != InMipInfoDst.Layout	// todo: double check this.
			|| InMipInfoSrc.Planes.Num() != InMipInfoDst.Planes.Num())
		{
			return true;
		}

		// todo: check ColorInfo, when/if color space conversion is supported (and needed). Currently converted by GPU in prior stage.

		// The converter doesn't currently support tiling layouts.
		// We push the tiling down to the encoder itself because it is typically already implemented.
		if (InMipInfoSrc.Layout == ETmvMediaFrameBufferLayout::Tiled)
		{
			UE_LOGF(LogTmvMedia, Warning, "Frame Converter doesn't support input buffer being tiled.");
		}

		for (int32 PlaneIndex = 0; PlaneIndex < InMipInfoSrc.Planes.Num(); ++PlaneIndex)
		{
			const FTmvMediaFramePlaneInfo& SrcPlane = InMipInfoSrc.Planes[PlaneIndex];
			const FTmvMediaFramePlaneInfo& DstPlane = InMipInfoDst.Planes[PlaneIndex];
			if (SrcPlane.NumComponents != DstPlane.NumComponents
				|| SrcPlane.BitDepth != DstPlane.BitDepth
				|| SrcPlane.Type != DstPlane.Type
				|| SrcPlane.Stride != DstPlane.Stride
				|| SrcPlane.Width != DstPlane.Width
				|| SrcPlane.Height != DstPlane.Height
				|| SrcPlane.NumLines != DstPlane.NumLines
				|| SrcPlane.ComponentLayout != DstPlane.ComponentLayout)
			{
				return true;
			}
		}
		return false;
	}
}

void UTmvMediaFrameConverter::ReceiveMips(UTmvMediaTranscodeJob* InParentJob, TUniquePtr<FTmvMediaFrameMips>&& InMips)
{
	if (!InParentJob)
	{
		UE_LOGF(LogTmvMedia, Error, "Invalid Transcoding Job.");
		return;
	}

	if (!InMips || InMips->MipBuffers.IsEmpty())
	{
		UE_LOGF(LogTmvMedia, Error, "Transcoding Job: No mips to convert.");
		return;
	}

	UTmvMediaFrameEncoder* FrameEncoder = InParentJob ? InParentJob->GetStage<UTmvMediaFrameEncoder>() : nullptr;
	if (!FrameEncoder)
	{
		UE_LOGF(LogTmvMedia, Error, "Transcoding Job: Encoding stage not found.");
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::ReceiveMips);

	// Query encoder to get the desired format (FTmvMediaFrameMipInfo) and convert in that format.
	TArray<FTmvMediaFrameMipInfo> EncoderFrameMipInfo;

	{
		FTmvMediaFrameMipInfo MipInfo;
		if (InMips->MipBuffers.IsValidIndex(0) && InMips->MipBuffers[0])
		{
			MipInfo = InMips->MipBuffers[0]->GetMipInfoRef();
		}
		else
		{
			const FText Message = LOCTEXT("InvalidMipsParam", "Invalid Source Mips Parameter: No images or buffers to get info from");			
			UE_LOGF(LogTmvMedia, Error, "FrameConverter: %ls.", *Message.ToString());
			UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::RequestMipInfos);
		if (!FrameEncoder->RequestMipInfos(InParentJob, InMips->TimeInfo, InMips->SourceInfo, MipInfo, EncoderFrameMipInfo))
		{
			return;
		}
	}

	TArray<FTmvMediaFrameMipBufferHandle> NewMipBuffers;

	for (int32 MipIndex = 0; MipIndex < EncoderFrameMipInfo.Num(); MipIndex++)
	{
		if (InMips->MipBuffers.IsValidIndex(MipIndex) && InMips->MipBuffers[MipIndex].IsValid())
		{
			if (UE::TmvMedia::FrameConverter::NeedsConvert(InMips->MipBuffers[MipIndex]->GetMipInfoRef(), EncoderFrameMipInfo[MipIndex]))
			{
				TSharedPtr<FTmvMediaFrameMipBuffer> NewMip = MakeShared<FTmvMediaFrameMipMemoryBuffer>();
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(FrameConverter::RequestAllocation);	// (takes 15 ms, todo: pool this)
					if (!NewMip->RequestAllocation(EncoderFrameMipInfo[MipIndex]))
					{
						const FText Message = FText::Format(LOCTEXT("FailedAllocateMip", "Failed to allocate mip {0}"), FText::AsNumber(MipIndex));			
						UE_LOGF(LogTmvMedia, Error, "FrameConverter: %ls.", *Message.ToString());
						UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
						return;
					}
				}

				if (!UE::TmvMedia::FrameConverter::Convert(InMips->MipBuffers[MipIndex].Get(), NewMip.Get()))
				{
					const FText Message = FText::Format(LOCTEXT("FailedConvertMip", "Failed to convert mip {0}"), FText::AsNumber(MipIndex));			
					UE_LOGF(LogTmvMedia, Error, "FrameConverter: %ls.", *Message.ToString());
					UTmvMediaTranscodeJob::SafeReportError(InParentJob, Message);
					return;
				}
				
				NewMipBuffers.Add(NewMip);
			}
			else
			{
				NewMipBuffers.Add(InMips->MipBuffers[MipIndex]); // Nothing to do.
			}
		}
	}
	
	InMips->MipBuffers = MoveTemp(NewMipBuffers);

	if (InMips->MipBuffers.Num() > 0 || EncoderFrameMipInfo.Num() == 0)
	{
		FrameEncoder->ReceiveMips(InParentJob, MoveTemp(InMips));
	}
	else
	{
		UE_LOGF(LogTmvMedia, Warning, "Transcoding Job: No mips where converted.");
	}
}

#undef LOCTEXT_NAMESPACE
