// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphPSDOutputNode.h"

#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "Graph/MovieGraphImageOperators.h"
#include "Graph/MovieGraphOCIOHelper.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/Nodes/MovieGraphBurnInNode.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "ImagePixelData.h"
#include "ImageWriteQueue.h"
#include "ImageWriteTask.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineTelemetry.h"
#include "MoviePipelineUtils.h"
#include "MovieRenderPipelineCoreModule.h"
#include "MovieRenderPipelineDataTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#if WITH_MOVIEGRAPH_PSD
THIRD_PARTY_INCLUDES_START
#include "Psd.h"
#include "PsdExport.h"
#include "PsdExportDocument.h"
#include "PsdMallocAllocator.h"
#include "PsdNativeFile.h"
THIRD_PARTY_INCLUDES_END
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphPSDOutputNode)

namespace UE::MovieGraph::Private
{
	// This writer targets PSD rather than PSB, so enforce the standard document bounds in one place.
	constexpr int32 MaxPSDDimension = 30000;
	constexpr uint64 MaxPSDFileSize = MAX_int32;
#if WITH_MOVIEGRAPH_PSD
	constexpr int32 MaxPSDLayerCount = static_cast<int32>(psd::ExportDocument::MAX_LAYER_COUNT);
#else
	// Unused at runtime; only present so Validate() compiles without the SDK.
	constexpr int32 MaxPSDLayerCount = 128;
#endif

	/** Owns a layer's pixels and the deferred transformations applied by the image write task. */
	struct FPSDLayer
	{
		FString Name;
		TUniquePtr<FImagePixelData> PixelData;
		TOptional<FIntRect> CropRectangle;
		TArray<FPixelPreProcessor> PixelPreprocessors;
		bool bApplyImplicitSRGB = true;
	};

	/** Applies an ownerless crop functor and transfers its output back to the PSD layer. */
	template<typename PixelType>
	static TUniquePtr<FImagePixelData> CropPixelData(FImagePixelData& InPixelData, const FIntRect& InCropRectangle)
	{
		TAsyncCropImage<PixelType> CropPreprocessor(InCropRectangle);
		CropPreprocessor(&InPixelData);
		return MoveTemp(CropPreprocessor.OutCroppedImage);
	}

	/** Applies a configured deferred crop, replacing the layer's owned pixel buffer. */
	static bool ApplyCrop(FPSDLayer& InOutLayer)
	{
		if (!InOutLayer.CropRectangle.IsSet())
		{
			return true;
		}
		if (!InOutLayer.PixelData)
		{
			return false;
		}

		TUniquePtr<FImagePixelData> CroppedPixelData;
		switch (InOutLayer.PixelData->GetType())
		{
		case EImagePixelType::Color:
			CroppedPixelData = CropPixelData<FColor>(*InOutLayer.PixelData, InOutLayer.CropRectangle.GetValue());
			break;
		case EImagePixelType::Float16:
			CroppedPixelData = CropPixelData<FFloat16Color>(*InOutLayer.PixelData, InOutLayer.CropRectangle.GetValue());
			break;
		case EImagePixelType::Float32:
			CroppedPixelData = CropPixelData<FLinearColor>(*InOutLayer.PixelData, InOutLayer.CropRectangle.GetValue());
			break;
		default:
			return false;
		}

		if (!CroppedPixelData || !CroppedPixelData->IsDataWellFormed())
		{
			return false;
		}
		InOutLayer.PixelData = MoveTemp(CroppedPixelData);
		return true;
	}

	/** Resolves the requested channel depth, preserving the highest source precision when Auto is selected. */
	static int32 ResolveBitDepth(const EMovieGraphPSDBitDepth InBitDepth, const TArray<FPSDLayer>& InLayers)
	{
		switch (InBitDepth)
		{
		case EMovieGraphPSDBitDepth::BitDepth8: return 8;
		case EMovieGraphPSDBitDepth::BitDepth16: return 16;
		case EMovieGraphPSDBitDepth::BitDepth32: return 32;
		default:
			int32 HighestSourceBitDepth = 8;
			for (const FPSDLayer& Layer : InLayers)
			{
				if (Layer.PixelData)
				{
					HighestSourceBitDepth = FMath::Max(HighestSourceBitDepth, static_cast<int32>(Layer.PixelData->GetBitDepth()));
				}
			}
			return HighestSourceBitDepth;
		}
	}

	/** Encodes a linear channel value with the standard sRGB transfer function for integer PSD output. */
	static float LinearToSRGB(const float InValue)
	{
		const float Value = FMath::Clamp(InValue, 0.f, 1.f);
		return Value <= 0.0031308f
			? Value * 12.92f
			: 1.055f * FMath::Pow(Value, 1.f / 2.4f) - 0.055f;
	}

	/** Reads any supported MRG pixel type into the common float representation used during PSD conversion. */
	static FLinearColor ReadPixel(const FPSDLayer& InLayer, const int32 InIndex)
	{
		const FImagePixelData* PixelData = InLayer.PixelData.Get();
		switch (PixelData->GetType())
		{
		case EImagePixelType::Color:
		{
			const FColor& Color = static_cast<const TImagePixelData<FColor>*>(PixelData)->Pixels[InIndex];
			if (InLayer.bApplyImplicitSRGB && PixelData->GetSRGB())
			{
				return FLinearColor::FromSRGBColor(Color);
			}
			constexpr float Inv255 = 1.f / 255.f;
			return FLinearColor(Color.R * Inv255, Color.G * Inv255, Color.B * Inv255, Color.A * Inv255);
		}
		case EImagePixelType::Float16:
		{
			const FFloat16Color& Color = static_cast<const TImagePixelData<FFloat16Color>*>(PixelData)->Pixels[InIndex];
			return FLinearColor(Color.R.GetFloat(), Color.G.GetFloat(), Color.B.GetFloat(), Color.A.GetFloat());
		}
		case EImagePixelType::Float32:
			return static_cast<const TImagePixelData<FLinearColor>*>(PixelData)->Pixels[InIndex];
		default:
			checkNoEntry();
			return FLinearColor::Black;
		}
	}

	/** Quantizes one channel for the document bit depth while preserving unclamped 32-bit float values. */
	template<typename ChannelType>
	static ChannelType QuantizeChannel(const float InValue, const bool bEncodeSRGB)
	{
		if constexpr (std::is_same_v<ChannelType, float>)
		{
			return InValue;
		}
		else
		{
			const float Value = bEncodeSRGB ? LinearToSRGB(InValue) : FMath::Clamp(InValue, 0.f, 1.f);
			if constexpr (std::is_same_v<ChannelType, uint8>)
			{
				return static_cast<uint8>(FMath::RoundToInt(Value * 255.f));
			}
			else
			{
				return static_cast<uint16>(FMath::RoundToInt(Value * 65535.f));
			}
		}
	}

	/** Converts interleaved MRG pixels into the planar RGBA channel layout required by the PSD SDK. */
	template<typename ChannelType>
	static bool ConvertToPlanar(
		const FPSDLayer& InLayer,
		TArray<ChannelType>& OutR,
		TArray<ChannelType>& OutG,
		TArray<ChannelType>& OutB,
		TArray<ChannelType>& OutA)
	{
		if (!InLayer.PixelData || !InLayer.PixelData->IsDataWellFormed())
		{
			return false;
		}

		const FIntPoint Size = InLayer.PixelData->GetSize();
		const int64 PixelCount64 = static_cast<int64>(Size.X) * Size.Y;
		if (PixelCount64 <= 0 || PixelCount64 > MAX_int32)
		{
			return false;
		}

		const int32 PixelCount = static_cast<int32>(PixelCount64);
		OutR.SetNumUninitialized(PixelCount);
		OutG.SetNumUninitialized(PixelCount);
		OutB.SetNumUninitialized(PixelCount);
		OutA.SetNumUninitialized(PixelCount);

		constexpr bool bIntegerOutput = !std::is_same_v<ChannelType, float>;
		for (int32 PixelIndex = 0; PixelIndex < PixelCount; ++PixelIndex)
		{
			const FLinearColor Color = ReadPixel(InLayer, PixelIndex);
			const bool bEncodeRGB = bIntegerOutput && InLayer.bApplyImplicitSRGB;
			OutR[PixelIndex] = QuantizeChannel<ChannelType>(Color.R, bEncodeRGB);
			OutG[PixelIndex] = QuantizeChannel<ChannelType>(Color.G, bEncodeRGB);
			OutB[PixelIndex] = QuantizeChannel<ChannelType>(Color.B, bEncodeRGB);
			OutA[PixelIndex] = QuantizeChannel<ChannelType>(Color.A, false);
		}
		return true;
	}

	class FPSDImageWriteTask final : public IImageWriteTaskBase
	{
	public:
		FString Filename;
		bool bOverwriteFile = true;
		EMovieGraphPSDCompression Compression = EMovieGraphPSDCompression::ZIP;
		int32 BitDepth = 8;
		FIntPoint CanvasSize = FIntPoint::ZeroValue;
		TArray<FPSDLayer> Layers;
		int32 PreviewLayerIndex = 0;

		/** Writes the PSD on the image write queue thread. */
		virtual bool RunTask() override
		{
			return WriteToDisk();
		}

		/** No cleanup is needed because abandoned tasks have not entered RunTask or opened a file. */
		virtual void OnAbandoned() override
		{
		}

	private:
		/** Removes an incomplete output after its SDK file handle has been closed. */
		void DeletePartialOutput() const
		{
			if (IFileManager::Get().FileSize(*Filename) != -1
				&& !FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Filename))
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"Unable to remove incomplete PSD output '%ls'.", *Filename);
			}
		}

		/** Creates the destination directory and removes an existing file when overwriting is allowed. */
		bool EnsureWritableFile() const
		{
			const FString Directory = FPaths::GetPath(Filename);
			if (!IFileManager::Get().DirectoryExists(*Directory))
			{
				IFileManager::Get().MakeDirectory(*Directory, true);
			}
			if (IFileManager::Get().FileSize(*Filename) == -1)
			{
				return true;
			}
			if (bOverwriteFile && FPlatformFileManager::Get().GetPlatformFile().DeleteFile(*Filename))
			{
				return true;
			}
			UE_LOGF(LogMovieRenderPipelineIO, Error, "Unable to overwrite PSD output '%ls'.", *Filename);
			return false;
		}

		/** Applies deferred crop, color-management, and compositing operations before validation and serialization. */
		bool PreProcess()
		{
			for (FPSDLayer& Layer : Layers)
			{
				if (!Layer.PixelData)
				{
					UE_LOGF(LogMovieRenderPipelineIO, Error,
						"PSD layer '%ls' has no pixel data for output '%ls'.", *Layer.Name, *Filename);
					return false;
				}
				if (!ApplyCrop(Layer))
				{
					UE_LOGF(LogMovieRenderPipelineIO, Error,
						"Failed to crop PSD layer '%ls' for output '%ls'.", *Layer.Name, *Filename);
					return false;
				}
				for (const FPixelPreProcessor& PreProcessor : Layer.PixelPreprocessors)
				{
					PreProcessor(Layer.PixelData.Get());
				}
			}
			return true;
		}

		/** Rejects inputs that cannot be represented safely by a standard PSD document. */
		bool Validate() const
		{
			if (CanvasSize.X <= 0 || CanvasSize.Y <= 0
				|| CanvasSize.X > MaxPSDDimension || CanvasSize.Y > MaxPSDDimension)
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"PSD output '%ls' has unsupported dimensions %dx%d (maximum %d).",
					*Filename, CanvasSize.X, CanvasSize.Y, MaxPSDDimension);
				return false;
			}

			if (Layers.IsEmpty() || Layers.Num() > MaxPSDLayerCount || !Layers.IsValidIndex(PreviewLayerIndex))
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"PSD output '%ls' must contain 1-%d layers and a valid preview source.",
					*Filename, MaxPSDLayerCount);
				return false;
			}

			if (BitDepth != 8 && BitDepth != 16 && BitDepth != 32)
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"PSD output '%ls' has unsupported bit depth %d.", *Filename, BitDepth);
				return false;
			}

			// Use the uncompressed merged image and layer data as a conservative bound because compression ratios are unknown here.
			// The SDK's merged preview is RGB-only; each editable layer includes alpha and is counted as RGBA below.
			const uint64 BytesPerChannel = static_cast<uint64>(BitDepth / 8);
			uint64 EstimatedBytes = static_cast<uint64>(CanvasSize.X) * CanvasSize.Y * 3ull * BytesPerChannel;
			for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); ++LayerIndex)
			{
				const FPSDLayer& Layer = Layers[LayerIndex];
				const FIntPoint LayerSize = Layer.PixelData->GetSize();
				if (LayerSize.X <= 0 || LayerSize.Y <= 0
					|| LayerSize.X > CanvasSize.X || LayerSize.Y > CanvasSize.Y)
				{
					UE_LOGF(LogMovieRenderPipelineIO, Error,
						"PSD layer %d ('%ls') has invalid dimensions %dx%d for the %dx%d canvas in output '%ls'.",
						LayerIndex, *Layer.Name, LayerSize.X, LayerSize.Y,
						CanvasSize.X, CanvasSize.Y, *Filename);
					return false;
				}
				EstimatedBytes += static_cast<uint64>(LayerSize.X) * LayerSize.Y * 4ull * BytesPerChannel;
			}
			if (EstimatedBytes > MaxPSDFileSize)
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"PSD output '%ls' is too large for standard PSD. Reduce its layers or resolution.", *Filename);
				return false;
			}
			return true;
		}

		/** Runs preprocessing and dispatches serialization using the requested document channel type. */
		bool WriteToDisk();

#if WITH_MOVIEGRAPH_PSD
		/** Builds and serializes a PSD whose SDK channel type matches the resolved bit depth. */
		template<typename ChannelType>
		bool WriteTypedDocument();
#endif
	};

#if WITH_MOVIEGRAPH_PSD
	/** Maps the MRG compression setting to the PSD SDK compression that matches the channel data the SDK writes. */
	static psd::compressionType::Enum GetSDKCompression(const EMovieGraphPSDCompression InCompression, const int32 InBitDepth)
	{
		switch (InCompression)
		{
		case EMovieGraphPSDCompression::Raw: return psd::compressionType::RAW;
		case EMovieGraphPSDCompression::RLE: return psd::compressionType::RLE;
		case EMovieGraphPSDCompression::ZIPPrediction: return psd::compressionType::ZIP_WITH_PREDICTION;
		default:
			// The SDK always prediction-encodes 32-bit float channels requested as ZIP, but writes the requested
			// compression into the channel header. Request prediction explicitly so readers decode the payload correctly.
			return InBitDepth == 32 ? psd::compressionType::ZIP_WITH_PREDICTION : psd::compressionType::ZIP;
		}
	}

	/** Loads and caches the Windows sRGB profile used to tag implicitly encoded integer documents. */
	static const TArray<uint8>& GetStandardSRGBICCProfile()
	{
		// PSD has no equivalent of PNG's lightweight sRGB marker. If sRGB-encoded integer data is
		// left untagged, applications may assign a linear high-bit-depth working space and display it
		// too bright. PSD output is Win64-only, so use the standard profile shipped with Windows.
		static const TArray<uint8> ProfileData = []
		{
			TArray<uint8> Result;
			FString WindowsDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot"));
			if (WindowsDirectory.IsEmpty())
			{
				WindowsDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR"));
			}

			const FString ProfilePath = FPaths::Combine(
				WindowsDirectory,
				TEXT("System32"),
				TEXT("spool"),
				TEXT("drivers"),
				TEXT("color"),
				TEXT("sRGB Color Space Profile.icm"));
			if (WindowsDirectory.IsEmpty() || !FFileHelper::LoadFileToArray(Result, *ProfilePath))
			{
				UE_LOGF(LogMovieRenderPipelineIO, Warning,
					"Could not load the standard sRGB ICC profile. PSD output will be untagged.");
			}
			return Result;
		}();
		return ProfileData;
	}

	template<typename ChannelType>
	bool FPSDImageWriteTask::WriteTypedDocument()
	{
		psd::MallocAllocator Allocator;
		psd::NativeFile File(&Allocator);
		if (!File.OpenWrite(*Filename))
		{
			UE_LOGF(LogMovieRenderPipelineIO, Error, "The PSD SDK could not open '%ls' for writing.", *Filename);
			DeletePartialOutput();
			return false;
		}

		psd::ExportDocument* Document = psd::CreateExportDocument(
			&Allocator,
			static_cast<uint32>(CanvasSize.X),
			static_cast<uint32>(CanvasSize.Y),
			static_cast<uint32>(BitDepth),
			psd::exportColorMode::RGB);
		if (!Document)
		{
			UE_LOGF(LogMovieRenderPipelineIO, Error,
				"The PSD SDK could not create a document for output '%ls'.", *Filename);
			if (!File.Close())
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error, "Failed to close PSD output '%ls'.", *Filename);
			}
			DeletePartialOutput();
			return false;
		}

		// An ICC profile describes the whole document, so only tag it when every layer follows the same implicit sRGB path.
		// Float documents remain scene-linear unless an explicit OCIO transform says otherwise.
		bool bAllLayersUseImplicitSRGB = BitDepth != 32;
		for (const FPSDLayer& Layer : Layers)
		{
			bAllLayersUseImplicitSRGB &= Layer.bApplyImplicitSRGB;
		}
		if (bAllLayersUseImplicitSRGB)
		{
			const TArray<uint8>& SRGBProfile = GetStandardSRGBICCProfile();
			if (!SRGBProfile.IsEmpty())
			{
				// The SDK copies the profile but takes a mutable pointer, so the cached bytes remain const-owned here.
				psd::SetICCProfile(
					Document,
					&Allocator,
					const_cast<uint8*>(SRGBProfile.GetData()),
					static_cast<uint32>(SRGBProfile.Num()));
			}
		}

		// PSD readers use the merged RGB image for previews and when layered data is unavailable. Use one representative
		// layer instead of flattening all render passes, because render passes are alternatives rather than a compositing stack.
		const int32 MergedPixelCount = CanvasSize.X * CanvasSize.Y;
		TArray<ChannelType> MergedR;
		TArray<ChannelType> MergedG;
		TArray<ChannelType> MergedB;
		MergedR.SetNumZeroed(MergedPixelCount);
		MergedG.SetNumZeroed(MergedPixelCount);
		MergedB.SetNumZeroed(MergedPixelCount);

		const psd::compressionType::Enum SDKCompression = GetSDKCompression(Compression, BitDepth);
		bool bConvertedAllLayers = true;
		for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); ++LayerIndex)
		{
			const FPSDLayer& Layer = Layers[LayerIndex];
			const FIntPoint LayerSize = Layer.PixelData->GetSize();
			const FString SafeLayerName = Layer.Name.IsEmpty()
				? FString::Printf(TEXT("Layer %d"), LayerIndex + 1)
				: Layer.Name;
			const FTCHARToUTF8 LayerNameUtf8(*SafeLayerName);
			const uint32 SDKLayerIndex = psd::AddLayer(Document, &Allocator, LayerNameUtf8.Get());

			TArray<ChannelType> R;
			TArray<ChannelType> G;
			TArray<ChannelType> B;
			TArray<ChannelType> A;
			if (!ConvertToPlanar(Layer, R, G, B, A))
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"Failed to convert PSD layer %d ('%ls') for output '%ls'.",
					LayerIndex, *SafeLayerName, *Filename);
				bConvertedAllLayers = false;
				break;
			}

			psd::UpdateLayer(Document, &Allocator, SDKLayerIndex, psd::exportChannel::RED,
				0, 0, LayerSize.X, LayerSize.Y, R.GetData(), SDKCompression);
			psd::UpdateLayer(Document, &Allocator, SDKLayerIndex, psd::exportChannel::GREEN,
				0, 0, LayerSize.X, LayerSize.Y, G.GetData(), SDKCompression);
			psd::UpdateLayer(Document, &Allocator, SDKLayerIndex, psd::exportChannel::BLUE,
				0, 0, LayerSize.X, LayerSize.Y, B.GetData(), SDKCompression);
			psd::UpdateLayer(Document, &Allocator, SDKLayerIndex, psd::exportChannel::ALPHA,
				0, 0, LayerSize.X, LayerSize.Y, A.GetData(), SDKCompression);

			if (LayerIndex == PreviewLayerIndex)
			{
				for (int32 Y = 0; Y < LayerSize.Y; ++Y)
				{
					const int32 SourceOffset = Y * LayerSize.X;
					const int32 DestinationOffset = Y * CanvasSize.X;
					FMemory::Memcpy(MergedR.GetData() + DestinationOffset, R.GetData() + SourceOffset, LayerSize.X * sizeof(ChannelType));
					FMemory::Memcpy(MergedG.GetData() + DestinationOffset, G.GetData() + SourceOffset, LayerSize.X * sizeof(ChannelType));
					FMemory::Memcpy(MergedB.GetData() + DestinationOffset, B.GetData() + SourceOffset, LayerSize.X * sizeof(ChannelType));
				}
			}
		}

		bool bSuccess = false;
		if (bConvertedAllLayers)
		{
			psd::UpdateMergedImage(Document, &Allocator, MergedR.GetData(), MergedG.GetData(), MergedB.GetData());
			psd::WriteDocument(Document, &Allocator, &File);
			const uint64 WrittenSize = File.GetSize();
			bSuccess = WrittenSize > 0 && WrittenSize <= MaxPSDFileSize;
			if (!bSuccess)
			{
				UE_LOGF(LogMovieRenderPipelineIO, Error,
					"PSD output '%ls' wrote an invalid size of %llu bytes.", *Filename, WrittenSize);
			}
		}

		psd::DestroyExportDocument(Document, &Allocator);
		const bool bClosedFile = File.Close();
		if (!bClosedFile)
		{
			UE_LOGF(LogMovieRenderPipelineIO, Error, "Failed to close PSD output '%ls'.", *Filename);
		}
		bSuccess = bClosedFile && bSuccess;
		if (!bSuccess)
		{
			DeletePartialOutput();
		}
		return bSuccess;
	}
#endif

	bool FPSDImageWriteTask::WriteToDisk()
	{
#if !WITH_MOVIEGRAPH_PSD
		UE_LOGF(LogMovieRenderPipelineIO, Error, "PSD output is only supported on Win64.");
		return false;
#else
		if (!PreProcess() || !Validate() || !EnsureWritableFile())
		{
			return false;
		}

		switch (BitDepth)
		{
		case 8: return WriteTypedDocument<uint8>();
		case 16: return WriteTypedDocument<uint16>();
		case 32: return WriteTypedDocument<float>();
		default:
			UE_LOGF(LogMovieRenderPipelineIO, Error,
				"PSD output '%ls' has unsupported bit depth %d.", *Filename, BitDepth);
			return false;
		}
#endif
	}

	/** Returns whether the payload describes a crop that can be applied to this full overscanned buffer. */
	static bool ShouldCropLayer(
		const FImagePixelData& InPixelData,
		const FMovieGraphSampleState& InPayload,
		const bool bShouldCropOverscan)
	{
		return bShouldCropOverscan
			&& !InPayload.CropRectangle.IsEmpty()
			&& InPixelData.GetSize() == InPayload.OverscannedResolution;
	}

	/** Returns the post-crop layer size when the payload describes matching overscanned pixels. */
	static FIntPoint GetLayerOutputSize(
		const FImagePixelData& InPixelData,
		const FMovieGraphSampleState& InPayload,
		const bool bShouldCropOverscan)
	{
		return ShouldCropLayer(InPixelData, InPayload, bShouldCropOverscan)
			? InPayload.CropRectangle.Size()
			: InPixelData.GetSize();
	}

	/** Configures a deferred crop only when the pixel buffer still contains the full overscanned image. */
	static bool ConfigureDeferredCrop(
		FPSDLayer& InOutLayer,
		const FMovieGraphSampleState& InPayload,
		const bool bShouldCropOverscan)
	{
		if (!InOutLayer.PixelData || !ShouldCropLayer(*InOutLayer.PixelData, InPayload, bShouldCropOverscan))
		{
			return false;
		}

		InOutLayer.CropRectangle = InPayload.CropRectangle;
		return true;
	}

	/** Returns the destination-space offset for an overlay after accounting for a deferred crop. */
	static FIntPoint GetCompositeOffset(const FIntRect& InCropRectangle, const bool bWillCrop)
	{
		return bWillCrop ? FIntPoint::ZeroValue : InCropRectangle.Min;
	}

	/** Generates a stable, non-empty PSD layer name that disambiguates active branches, passes, and cameras. */
	static FString GenerateLayerName(
		const FMovieGraphRenderDataIdentifier& InRenderID,
		const FMovieGraphSampleState& InPayload,
		const FMovieGraphOutputMergerFrame& InRawFrameData,
		const UMovieGraphPipeline& InPipeline)
	{
		static const FString AutoLayerName(TEXT("@autolayer"));
		if (!InPayload.LayerNameOverride.IsEmpty() && InPayload.LayerNameOverride != AutoLayerName)
		{
			return InPayload.LayerNameOverride;
		}

		constexpr bool bDiscardCompositedRenders = false;
		const FMovieGraphRenderDataValidationInfo ValidationInfo = InRawFrameData.GetValidationInfo(InRenderID, bDiscardCompositedRenders);
		TArray<FString> Tokens;
		if (ValidationInfo.BranchCount > 1)
		{
			Tokens.Add(ValidationInfo.LayerCount < ValidationInfo.BranchCount
				? InRenderID.RootBranchName.ToString()
				: InRenderID.LayerName);
		}
		if (ValidationInfo.ActiveBranchRendererCount > 1)
		{
			Tokens.Add(InRenderID.RendererName);
		}
		if (ValidationInfo.ActiveRendererSubresourceCount > 1)
		{
			Tokens.Add(InRenderID.SubResourceName);
		}

		const UMoviePipelineExecutorShot* Shot = InPipeline.GetActiveShotList().IsValidIndex(InPayload.TraversalContext.ShotIndex)
			? InPipeline.GetActiveShotList()[InPayload.TraversalContext.ShotIndex].Get()
			: nullptr;
		if ((Shot && Shot->SidecarCameras.Num() > 1) || !InPayload.CameraNameTokenOverrides.IsEmpty())
		{
			Tokens.Add(InRenderID.CameraName);
		}

		Tokens.RemoveAll([](const FString& Token) { return Token.IsEmpty(); });
		FString LayerName = FString::Join(Tokens, TEXT("_"));
		if (LayerName.IsEmpty())
		{
			LayerName = !InRenderID.LayerName.IsEmpty() ? InRenderID.LayerName : InRenderID.RendererName;
		}
		return LayerName.IsEmpty() ? TEXT("Beauty") : LayerName;
	}

	/** Injects the output-specific burn-in pass, using a standalone named layer for multilayer PSD output. */
	static void InjectBurnInNode(
		const UMovieGraphImageSequenceOutputNode_PSD& InNode,
		UMovieGraphEvaluatedConfig* InEvaluatedConfig,
		TArray<UMovieGraphSettingNode*>& OutInjectedNodes,
		const bool bMultilayer,
		const FString& InLayerName)
	{
		if (!InNode.bEnableBurnIn)
		{
			return;
		}

		UMovieGraphOutputBurnInNode* BurnInNode = NewObject<UMovieGraphOutputBurnInNode>(InEvaluatedConfig);
		BurnInNode->bOverride_OutputName = true;
		BurnInNode->bOverride_FileNameFormat = true;
		BurnInNode->bOverride_OutputRestriction = true;
		BurnInNode->bOverride_bCompositeOntoFinalImage = true;
		BurnInNode->bOverride_BurnInClass = true;
		BurnInNode->OutputName = bMultilayer ? TEXT("MULTI_PSD") : TEXT("PSD");
		BurnInNode->bRenderOnlyOnce = bMultilayer;
		BurnInNode->FileNameFormat = InNode.BurnInFileNameFormat;
		BurnInNode->OutputRestriction = FSoftClassPath(InNode.GetClass());
		BurnInNode->bCompositeOntoFinalImage = bMultilayer ? false : InNode.bCompositeOntoFinalImage;
		BurnInNode->BurnInClass = InNode.BurnInClass;
		if (bMultilayer)
		{
			BurnInNode->bOverride_LayerNameFormat = true;
			BurnInNode->LayerNameFormat = InLayerName;
		}
		OutInjectedNodes.Add(BurnInNode);
	}
}

using namespace UE::MovieGraph;
using namespace UE::MovieGraph::Private;

UMovieGraphImageSequenceOutputNode_PSD::UMovieGraphImageSequenceOutputNode_PSD()
{
	// PSD uses its own filename and writer path rather than an ImageWrapper format.
	OutputFormat = EImageFormat::Invalid;
	bQuantizeTo8Bit = false;
}

bool UMovieGraphImageSequenceOutputNode_PSD::CanBeAddedByUser() const
{
#if WITH_MOVIEGRAPH_PSD
	return true;
#else
	return false;
#endif
}

#if WITH_EDITOR
FText UMovieGraphImageSequenceOutputNode_PSD::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText PSDSequenceNodeName = NSLOCTEXT("MovieGraph", "NodeName_PSDSequence", ".psd Sequence (Single-Layer)");
	return PSDSequenceNodeName;
}

FText UMovieGraphImageSequenceOutputNode_PSD::GetKeywords() const
{
	static const FText Keywords = NSLOCTEXT("MovieGraph", "ImageSequenceOutputNode_PSD_Keywords", "psd photoshop image single layer");
	return Keywords;
}

FLinearColor UMovieGraphImageSequenceOutputNode_PSD::GetNodeTitleColor() const
{
	return FLinearColor(0.047f, 0.654f, 0.537f);
}

FSlateIcon UMovieGraphImageSequenceOutputNode_PSD::GetIconAndTint(FLinearColor& OutColor) const
{
	static const FSlateIcon ImageSequenceIcon(FName("MovieRenderPipelineStyle"), "MovieRenderPipeline.Graph.Icon.RenderSequenceOutput");

	OutColor = FLinearColor::White;
	return ImageSequenceIcon;
}
#endif // WITH_EDITOR

bool UMovieGraphImageSequenceOutputNode_PSD::GetNodeValidationErrors(
	const FName& InBranchName,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	TArray<FText>& OutValidationErrors) const
{
	const bool bSuperHasErrors = Super::GetNodeValidationErrors(InBranchName, InEvaluatedConfig, OutValidationErrors);
#if WITH_MOVIEGRAPH_PSD
	return bSuperHasErrors;
#else
	OutValidationErrors.Add(NSLOCTEXT("MovieGraph", "PSDUnsupportedPlatform", "PSD output is only supported on Win64."));
	return true;
#endif
}

void UMovieGraphImageSequenceOutputNode_PSD::OnReceiveImageDataImpl(
	UMovieGraphPipeline* InPipeline,
	FMovieGraphOutputMergerFrame* InRawFrameData,
	const TSet<FMovieGraphRenderDataIdentifier>& InMask)
{
#if !WITH_MOVIEGRAPH_PSD
	UE_LOGF(LogMovieRenderPipelineIO, Error, "PSD output is only supported on Win64.");
	return;
#else
	check(InPipeline);
	check(InRawFrameData);

	TArray<FMovieGraphPassData> CompositedPasses = GetCompositedPasses(InRawFrameData);
	TMap<const UMovieGraphFileOutputNode*, TArray<FMovieGraphSampleState*>> PayloadsToWrite;
	const FSoftClassPath SelfClassPath(GetClass());

	// Filename collision handling needs the complete payload set for each exact output-node instance before any pixel data is moved.
	for (FMovieGraphPassData& RenderData : InRawFrameData->ImageOutputData)
	{
		FMovieGraphSampleState* Payload = RenderData.Value->GetPayload<FMovieGraphSampleState>();
		if (!Payload
			|| (!Payload->OutputTypeRestrictions.IsEmpty() && !Payload->OutputTypeRestrictions.Contains(SelfClassPath))
			|| !InMask.Contains(RenderData.Key)
			|| Payload->bCompositeOnOtherRenders)
		{
			continue;
		}

		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const UMovieGraphImageSequenceOutputNode_PSD* ParentNode =
			InRawFrameData->EvaluatedConfig->GetSettingForBranch<UMovieGraphImageSequenceOutputNode_PSD>(
				RenderData.Key.RootBranchName, bIncludeCDOs, bExactMatch);
		if (ParentNode)
		{
			PayloadsToWrite.FindOrAdd(ParentNode).Add(Payload);
		}
	}
	InRawFrameData->NodeInstanceToPayloads.Append(PayloadsToWrite);

	// With disambiguation context established, each eligible payload can resolve its final path and transfer its pixels.
	for (FMovieGraphPassData& RenderData : InRawFrameData->ImageOutputData)
	{
		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const UMovieGraphImageSequenceOutputNode_PSD* ParentNode =
			InRawFrameData->EvaluatedConfig->GetSettingForBranch<UMovieGraphImageSequenceOutputNode_PSD>(
				RenderData.Key.RootBranchName, bIncludeCDOs, bExactMatch);
		if (!ParentNode)
		{
			continue;
		}

		FMovieGraphSampleState* Payload = RenderData.Value->GetPayload<FMovieGraphSampleState>();
		const TArray<FMovieGraphSampleState*>* EligiblePayloads = PayloadsToWrite.Find(ParentNode);
		if (!Payload || !EligiblePayloads || !EligiblePayloads->Contains(Payload))
		{
			continue;
		}

		FMovieGraphResolveArgs ResolveArgs;
		FString FrameTemplatedFilename;
		const FString Filename = CreateFileName(
			InRawFrameData, ParentNode, InPipeline, RenderData, TEXT("psd"), ResolveArgs, FrameTemplatedFilename);
		if (Filename.IsEmpty())
		{
			continue;
		}

		TUniquePtr<FPSDImageWriteTask> ImageTask = MakeUnique<FPSDImageWriteTask>();
		ImageTask->Filename = Filename;
		ImageTask->Compression = ParentNode->Compression;
		const bool bShouldCropOverscan = ParentNode->ShouldCropOverscanImpl();
		ImageTask->CanvasSize = GetLayerOutputSize(*RenderData.Value, *Payload, bShouldCropOverscan);

		FPSDLayer& Layer = ImageTask->Layers.AddDefaulted_GetRef();
		Layer.Name = GenerateLayerName(RenderData.Key, *Payload, *InRawFrameData, *InPipeline);
		// Preserve the merger-owned image when another file output still needs it; otherwise avoid an expensive full-frame copy.
		Layer.PixelData = GetNumFileOutputNodes(*InRawFrameData->EvaluatedConfig, RenderData.Key.RootBranchName) > 1
			? RenderData.Value->CopyImageData()
			: RenderData.Value->MoveImageDataToNew();
		const bool bWillCrop = ConfigureDeferredCrop(Layer, *Payload, bShouldCropOverscan);
		ImageTask->BitDepth = ResolveBitDepth(ParentNode->BitDepth, ImageTask->Layers);

		bool bAppliedOCIO = false;
#if WITH_OCIO
		const TMap<FString, FString> ResolvedOCIOContext = FMovieGraphOCIOHelper::ResolveOpenColorIOContext(
			ParentNode->OCIOContext,
			RenderData.Key,
			InPipeline,
			InRawFrameData->EvaluatedConfig.Get(),
			Payload->TraversalContext);
		bAppliedOCIO = FMovieGraphOCIOHelper::GenerateOcioPixelPreProcessorWithContext(
			Payload, ParentNode->OCIOConfiguration, ResolvedOCIOContext, Layer.PixelPreprocessors);
#endif
		// OCIO owns the color transform when present; applying the implicit sRGB path as well would transform the pixels twice.
		Layer.bApplyImplicitSRGB = !bAppliedOCIO;

		UE::MovieGraph::AddImageOperations(*Payload, ImageTask->BitDepth == 32, Layer.PixelPreprocessors);

		// Compositing is deferred to the write task, so overlays must be copied and restricted to the same branch and camera.
		for (FMovieGraphPassData& CompositedPass : CompositedPasses)
		{
			const FMovieGraphSampleState* CompositePayload = CompositedPass.Value->GetPayload<FMovieGraphSampleState>();
			if (!Payload->bAllowsCompositing
				|| !CompositePayload
				|| !CompositedPass.Key.IsBranchAndCameraEqual(RenderData.Key)
				|| (!CompositePayload->OutputTypeRestrictions.IsEmpty()
					&& !CompositePayload->OutputTypeRestrictions.Contains(SelfClassPath)))
			{
				continue;
			}

			const FIntPoint CompositeOffset = GetCompositeOffset(Payload->CropRectangle, bWillCrop);
			switch (Layer.PixelData->GetType())
			{
			case EImagePixelType::Color:
				Layer.PixelPreprocessors.Add(TAsyncCompositeImage<FColor>(
					CompositedPass.Value->CopyImageData(), CompositeOffset));
				break;
			case EImagePixelType::Float16:
				Layer.PixelPreprocessors.Add(TAsyncCompositeImage<FFloat16Color>(
					CompositedPass.Value->CopyImageData(), CompositeOffset));
				break;
			case EImagePixelType::Float32:
				Layer.PixelPreprocessors.Add(TAsyncCompositeImage<FLinearColor>(
					CompositedPass.Value->CopyImageData(), CompositeOffset));
				break;
			}
		}

		FMovieGraphOutputFutureData OutputFutureData;
		OutputFutureData.Shot = InPipeline->GetActiveShotList()[Payload->TraversalContext.ShotIndex];
		OutputFutureData.FilePath = Filename;
		OutputFutureData.FrameTemplatedFilePath = FrameTemplatedFilename;
		OutputFutureData.DataIdentifier = RenderData.Key;
		OutputFutureData.OriginNodeClass = GetClass();
		OutputFutureData.RenderLayerIndex = Payload->RenderLayerIndex;
		InPipeline->AddOutputFuture(ImageWriteQueue->Enqueue(MoveTemp(ImageTask)), OutputFutureData);
	}
#endif
}

void UMovieGraphImageSequenceOutputNode_PSD::InjectNodesPostEvaluation(
	const FName& InBranchName,
	UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	TArray<UMovieGraphSettingNode*>& OutInjectedNodes)
{
	InjectBurnInNode(*this, InEvaluatedConfig, OutInjectedNodes, false, FString());
}

void UMovieGraphImageSequenceOutputNode_PSD::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	InTelemetry->bUsesPSD = true;
}

UMovieGraphImageSequenceOutputNode_MultiLayerPSD::UMovieGraphImageSequenceOutputNode_MultiLayerPSD()
{
	FileNameFormat = TEXT("{sequence_name}.{frame_number}");
}

EMovieGraphBranchRestriction UMovieGraphImageSequenceOutputNode_MultiLayerPSD::GetBranchRestriction() const
{
	return EMovieGraphBranchRestriction::Globals;
}

#if WITH_EDITOR
FText UMovieGraphImageSequenceOutputNode_MultiLayerPSD::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText PSDSequenceNodeName = NSLOCTEXT("MovieGraph", "NodeName_PSDSequenceMultilayer", ".psd Sequence (Multilayer)");
	return PSDSequenceNodeName;
}

FText UMovieGraphImageSequenceOutputNode_MultiLayerPSD::GetBasicConfigShortDisplayName() const
{
	return NSLOCTEXT("MovieGraph", "BasicConfigShortName_PSD", "PSD");
}

FText UMovieGraphImageSequenceOutputNode_MultiLayerPSD::GetKeywords() const
{
	static const FText Keywords = NSLOCTEXT("MovieGraph", "ImageSequenceOutputNode_PSDMultilayer_Keywords", "psd photoshop image multi layer multilayer");
	return Keywords;
}

FText UMovieGraphImageSequenceOutputNode_MultiLayerPSD::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphNodes", "FileOutputGraphNode_Category", "Output Type");
}
#endif // WITH_EDITOR

void UMovieGraphImageSequenceOutputNode_MultiLayerPSD::OnReceiveImageDataImpl(
	UMovieGraphPipeline* InPipeline,
	FMovieGraphOutputMergerFrame* InRawFrameData,
	const TSet<FMovieGraphRenderDataIdentifier>& InMask)
{
#if !WITH_MOVIEGRAPH_PSD
	UE_LOGF(LogMovieRenderPipelineIO, Error, "PSD output is only supported on Win64.");
	return;
#else
	check(InPipeline);
	check(InRawFrameData);

	constexpr bool bIncludeCDOs = false;
	constexpr bool bExactMatch = true;
	const UMovieGraphImageSequenceOutputNode_MultiLayerPSD* ParentNode =
		InRawFrameData->EvaluatedConfig->GetSettingForBranch<UMovieGraphImageSequenceOutputNode_MultiLayerPSD>(
			UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch);
	checkf(ParentNode, TEXT("Multi-Layer PSD should not exist without a parent node in the graph."));

	struct FOutputConfig
	{
		TArray<FMovieGraphRenderDataIdentifier> RenderIDs;
		FString FrameTemplatedFilename;
		FIntPoint MaximumResolution = FIntPoint::ZeroValue;
	};

	// Resolve each pass independently: filename tokens may intentionally split one multilayer node across multiple PSD files.
	auto ResolveFilename = [this, ParentNode, InPipeline, InRawFrameData](
		const FMovieGraphRenderDataIdentifier& InRenderID,
		const FMovieGraphSampleState* InPayload,
		FMovieGraphResolveArgs& OutResolveArgs,
		FString& OutFrameTemplatedFilename)
	{
		constexpr bool bIncludeOutputCDOs = true;
		const UMovieGraphGlobalOutputSettingNode* OutputSettings =
			InRawFrameData->EvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(
				InRenderID.RootBranchName, bIncludeOutputCDOs);
		if (!OutputSettings)
		{
			return FString();
		}

		FString FilenameFormat = ParentNode->FileNameFormat;
		UE::MoviePipeline::ValidateOutputFormatString(FilenameFormat, false, true, false);

		TMap<FString, FString> FormatOverrides;
		// Render passes become internal layers, so allowing this token to vary would split them into separate files by default.
		FormatOverrides.Add(TEXT("render_pass"), TEXT(""));
		FormatOverrides.Add(TEXT("ext"), TEXT("psd"));
		const FMovieGraphFilenameResolveParams Params = FMovieGraphFilenameResolveParams::MakeResolveParams(
			InRenderID,
			InPipeline,
			InRawFrameData->EvaluatedConfig.Get(),
			InRawFrameData->TraversalContext,
			FormatOverrides,
			InPayload);

		const FString FilePathFormat = OutputSettings->OutputDirectory.Path / FilenameFormat;
		FString ResolvedFilename = UMovieGraphBlueprintLibrary::ResolveFilenameFormatArguments(
			FilePathFormat, Params, OutResolveArgs);
		OutFrameTemplatedFilename = GetFrameTemplatedFileName(Params, FilePathFormat, OutResolveArgs);
		if (FPaths::IsRelative(ResolvedFilename))
		{
			ResolvedFilename = FPaths::ConvertRelativePathToFull(ResolvedFilename);
		}
		return ResolvedFilename;
	};

	const FSoftClassPath SelfClassPath(GetClass());
	const bool bShouldCropOverscan = ParentNode->ShouldCropOverscanImpl();
	TMap<FString, FOutputConfig> OutputConfigs;
	// Passes with the same final path share one document; the largest pass determines that document's canvas.
	for (const FMovieGraphPassData& RenderData : InRawFrameData->ImageOutputData)
	{
		const FMovieGraphSampleState* Payload = RenderData.Value->GetPayload<FMovieGraphSampleState>();
		if (!Payload
			|| !InMask.Contains(RenderData.Key)
			|| (!Payload->OutputTypeRestrictions.IsEmpty() && !Payload->OutputTypeRestrictions.Contains(SelfClassPath))
			|| Payload->bCompositeOnOtherRenders)
		{
			continue;
		}

		FMovieGraphResolveArgs ResolveArgs;
		FString FrameTemplatedFilename;
		const FString Filename = ResolveFilename(RenderData.Key, Payload, ResolveArgs, FrameTemplatedFilename);
		if (Filename.IsEmpty())
		{
			continue;
		}

		FOutputConfig& Config = OutputConfigs.FindOrAdd(Filename);
		Config.RenderIDs.Add(RenderData.Key);
		Config.FrameTemplatedFilename = FrameTemplatedFilename;
		const FIntPoint LayerSize = GetLayerOutputSize(*RenderData.Value, *Payload, bShouldCropOverscan);
		Config.MaximumResolution.X = FMath::Max(Config.MaximumResolution.X, LayerSize.X);
		Config.MaximumResolution.Y = FMath::Max(Config.MaximumResolution.Y, LayerSize.Y);
	}

	// Each resolved path is an independent document and therefore an independent asynchronous write task.
	for (TPair<FString, FOutputConfig>& OutputConfigPair : OutputConfigs)
	{
		const FString& Filename = OutputConfigPair.Key;
		FOutputConfig& Config = OutputConfigPair.Value;
		TUniquePtr<FPSDImageWriteTask> ImageTask = MakeUnique<FPSDImageWriteTask>();
		ImageTask->Filename = Filename;
		ImageTask->Compression = ParentNode->Compression;
		ImageTask->CanvasSize = Config.MaximumResolution;

		int32 ShotIndex = 0;
		int32 LowestRenderLayerIndex = MAX_int32;
		int32 FirstBeautyLayer = INDEX_NONE;
		for (const FMovieGraphRenderDataIdentifier& RenderID : Config.RenderIDs)
		{
			TUniquePtr<FImagePixelData>* ImageData = InRawFrameData->ImageOutputData.Find(RenderID);
			const FMovieGraphSampleState* Payload = ImageData && *ImageData
				? (*ImageData)->GetPayload<FMovieGraphSampleState>()
				: nullptr;
			if (!Payload)
			{
				continue;
			}

			ShotIndex = Payload->TraversalContext.ShotIndex;
			LowestRenderLayerIndex = FMath::Min(LowestRenderLayerIndex, Payload->RenderLayerIndex);

			FPSDLayer& Layer = ImageTask->Layers.AddDefaulted_GetRef();
			Layer.Name = GenerateLayerName(RenderID, *Payload, *InRawFrameData, *InPipeline);
			// Preserve the merger-owned image when another file output still needs it; otherwise transfer ownership to the PSD task.
			Layer.PixelData = GetNumFileOutputNodes(*InRawFrameData->EvaluatedConfig, RenderID.RootBranchName) > 1
				? (*ImageData)->CopyImageData()
				: (*ImageData)->MoveImageDataToNew();
			ConfigureDeferredCrop(Layer, *Payload, bShouldCropOverscan);

			bool bAppliedOCIO = false;
#if WITH_OCIO
			const TMap<FString, FString> ResolvedOCIOContext = FMovieGraphOCIOHelper::ResolveOpenColorIOContext(
				ParentNode->OCIOContext,
				RenderID,
				InPipeline,
				InRawFrameData->EvaluatedConfig.Get(),
				Payload->TraversalContext);
			bAppliedOCIO = FMovieGraphOCIOHelper::GenerateOcioPixelPreProcessorWithContext(
				Payload, ParentNode->OCIOConfiguration, ResolvedOCIOContext, Layer.PixelPreprocessors);
#endif
			// OCIO and implicit sRGB are mutually exclusive output transforms.
			Layer.bApplyImplicitSRGB = !bAppliedOCIO;

			// Prefer a beauty pass for the merged preview image; render passes are not meaningful as a flattened compositing stack.
			if (FirstBeautyLayer == INDEX_NONE && Payload->bIsBeautyPass && !Payload->bCompositeOnOtherRenders)
			{
				FirstBeautyLayer = ImageTask->Layers.Num() - 1;
			}
		}

		if (ImageTask->Layers.IsEmpty())
		{
			continue;
		}

		ImageTask->PreviewLayerIndex = FirstBeautyLayer != INDEX_NONE ? FirstBeautyLayer : 0;
		ImageTask->BitDepth = ResolveBitDepth(ParentNode->BitDepth, ImageTask->Layers);

		// Whether image operations apply depends on the document's bit depth, which is known once every layer is in.
		for (FPSDLayer& Layer : ImageTask->Layers)
		{
			if (const FMovieGraphSampleState* LayerPayload = Layer.PixelData->GetPayload<FMovieGraphSampleState>())
			{
				UE::MovieGraph::AddImageOperations(*LayerPayload, ImageTask->BitDepth == 32, Layer.PixelPreprocessors);
			}
		}

		FMovieGraphOutputFutureData OutputFutureData;
		OutputFutureData.Shot = InPipeline->GetActiveShotList()[ShotIndex];
		OutputFutureData.FilePath = Filename;
		OutputFutureData.FrameTemplatedFilePath = Config.FrameTemplatedFilename;
		OutputFutureData.DataIdentifier = FMovieGraphRenderDataIdentifier();
		OutputFutureData.OriginNodeClass = GetClass();
		// Media post-processing uses this to identify the earliest render layer represented by the combined file.
		OutputFutureData.RenderLayerIndex = LowestRenderLayerIndex;
		InPipeline->AddOutputFuture(ImageWriteQueue->Enqueue(MoveTemp(ImageTask)), OutputFutureData);
	}
#endif
}

void UMovieGraphImageSequenceOutputNode_MultiLayerPSD::InjectNodesPostEvaluation(
	const FName& InBranchName,
	UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	TArray<UMovieGraphSettingNode*>& OutInjectedNodes)
{
	InjectBurnInNode(*this, InEvaluatedConfig, OutInjectedNodes, true, BurnInLayerNameFormat);
}

void UMovieGraphImageSequenceOutputNode_MultiLayerPSD::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	InTelemetry->bUsesMultiPSD = true;
}

#if WITH_DEV_AUTOMATION_TESTS
namespace UE::MovieGraph::Private
{
	template<typename PixelType>
	static PixelType MakeCropTestPixel(const int32 InValue);

	template<>
	FColor MakeCropTestPixel<FColor>(const int32 InValue)
	{
		return FColor(InValue, 0, 0, 255);
	}

	template<>
	FFloat16Color MakeCropTestPixel<FFloat16Color>(const int32 InValue)
	{
		return FFloat16Color(FLinearColor(InValue, 0.f, 0.f, 1.f));
	}

	template<>
	FLinearColor MakeCropTestPixel<FLinearColor>(const int32 InValue)
	{
		return FLinearColor(InValue, 0.f, 0.f, 1.f);
	}

	template<typename PixelType>
	static float GetCropTestPixelValue(const PixelType& InPixel);

	template<>
	float GetCropTestPixelValue<FColor>(const FColor& InPixel)
	{
		return InPixel.R;
	}

	template<>
	float GetCropTestPixelValue<FFloat16Color>(const FFloat16Color& InPixel)
	{
		return InPixel.R.GetFloat();
	}

	template<>
	float GetCropTestPixelValue<FLinearColor>(const FLinearColor& InPixel)
	{
		return InPixel.R;
	}

	template<typename PixelType>
	static void TestCropPixelType(FAutomationTestBase& InTest, const TCHAR* InTypeName)
	{
		TArray64<PixelType> SourcePixels;
		SourcePixels.Reserve(16);
		for (int32 PixelIndex = 0; PixelIndex < 16; ++PixelIndex)
		{
			SourcePixels.Add(MakeCropTestPixel<PixelType>(PixelIndex));
		}

		const FImagePixelPayloadPtr Payload = MakeShared<FImagePixelDataPayload, ESPMode::ThreadSafe>();
		FPSDLayer Layer;
		Layer.PixelData = MakeUnique<TImagePixelData<PixelType>>(FIntPoint(4, 4), MoveTemp(SourcePixels), Payload);
		FMovieGraphSampleState SampleState;
		SampleState.OverscannedResolution = FIntPoint(4, 4);
		SampleState.CropRectangle = FIntRect(1, 1, 3, 3);

		InTest.TestFalse(*FString::Printf(TEXT("%ls crop can be disabled"), InTypeName),
			ShouldCropLayer(*Layer.PixelData, SampleState, false));
		InTest.TestTrue(*FString::Printf(TEXT("%ls deferred crop is configured"), InTypeName),
			ConfigureDeferredCrop(Layer, SampleState, true));
		InTest.TestTrue(*FString::Printf(TEXT("%ls crop succeeds"), InTypeName), ApplyCrop(Layer));
		InTest.TestTrue(*FString::Printf(TEXT("%ls crop returns pixels"), InTypeName), Layer.PixelData.IsValid());
		if (!Layer.PixelData)
		{
			return;
		}

		InTest.TestEqual(*FString::Printf(TEXT("%ls crop size"), InTypeName), Layer.PixelData->GetSize(), FIntPoint(2, 2));
		const TImagePixelData<PixelType>* CroppedPixels = static_cast<const TImagePixelData<PixelType>*>(Layer.PixelData.Get());
		const int32 ExpectedSourceIndices[] = { 5, 6, 9, 10 };
		for (int32 PixelIndex = 0; PixelIndex < UE_ARRAY_COUNT(ExpectedSourceIndices); ++PixelIndex)
		{
			InTest.TestEqual(
				*FString::Printf(TEXT("%ls cropped pixel %d"), InTypeName, PixelIndex),
				GetCropTestPixelValue(CroppedPixels->Pixels[PixelIndex]),
				static_cast<float>(ExpectedSourceIndices[PixelIndex]));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphPSDCropTest, "VirtualProduction.MovieGraph.PSD.Crop",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMovieGraphPSDCropTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::Private;

	TestCropPixelType<FColor>(*this, TEXT("FColor"));
	TestCropPixelType<FFloat16Color>(*this, TEXT("FFloat16Color"));
	TestCropPixelType<FLinearColor>(*this, TEXT("FLinearColor"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphPSDCompositeOffsetTest, "VirtualProduction.MovieGraph.PSD.CompositeOffset",
	(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

bool FMovieGraphPSDCompositeOffsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieGraph::Private;

	const FIntRect CropRectangle(1, 1, 3, 3);
	TestEqual(TEXT("A cropped destination uses its new origin"), GetCompositeOffset(CropRectangle, true), FIntPoint::ZeroValue);
	TestEqual(TEXT("An uncropped destination retains its overscan offset"), GetCompositeOffset(CropRectangle, false), CropRectangle.Min);

	TArray64<FColor> DestinationPixels;
	DestinationPixels.AddZeroed(16);
	const FImagePixelPayloadPtr Payload = MakeShared<FImagePixelDataPayload, ESPMode::ThreadSafe>();
	FPSDLayer Layer;
	Layer.PixelData = MakeUnique<TImagePixelData<FColor>>(FIntPoint(4, 4), MoveTemp(DestinationPixels), Payload);
	Layer.CropRectangle = CropRectangle;
	if (!TestTrue(TEXT("Destination crop succeeds"), ApplyCrop(Layer)) || !Layer.PixelData)
	{
		return false;
	}

	TArray64<FColor> OverlayPixels;
	OverlayPixels.Init(FColor::Red, 4);
	TUniquePtr<FImagePixelData> Overlay =
		MakeUnique<TImagePixelData<FColor>>(FIntPoint(2, 2), MoveTemp(OverlayPixels), Payload);
	TAsyncCompositeImage<FColor> Composite(MoveTemp(Overlay), GetCompositeOffset(CropRectangle, true));
	Composite(Layer.PixelData.Get());

	const TImagePixelData<FColor>* CompositedPixels = static_cast<const TImagePixelData<FColor>*>(Layer.PixelData.Get());
	for (int32 PixelIndex = 0; PixelIndex < CompositedPixels->Pixels.Num(); ++PixelIndex)
	{
		TestEqual(*FString::Printf(TEXT("Overlay pixel %d begins at the cropped origin"), PixelIndex),
			CompositedPixels->Pixels[PixelIndex], FColor::Red);
	}
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
