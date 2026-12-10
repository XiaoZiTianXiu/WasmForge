// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ElectraMediaVPxDecoder.h"
#include "VPxDecoderElectraModule.h"
#include "IElectraCodecRegistry.h"
#include "IElectraCodecFactory.h"
#include "Misc/ScopeLock.h"
#include "Templates/SharedPointer.h"
#include "Features/IModularFeatures.h"
#include "Features/IModularFeature.h"
#include "IElectraCodecFactoryModule.h"
#include "IElectraDecoderFeaturesAndOptions.h"
#include "IElectraDecoder.h"
#include "IElectraDecoderOutputVideo.h"
#include "ElectraDecodersUtils.h"
#include "Utils/Google/ElectraUtilsVPxVideo.h"
#include "Utils/Google/ElectraBitstreamProcessorVPx.h"
#include "Containers/Queue.h"
#include <Stats/Stats.h>

#include <vpx_decoder.h>
#include <vp8dx.h>

/*********************************************************************************************************************/


/*********************************************************************************************************************/

DECLARE_CYCLE_STAT(TEXT("ElectraDecoder ConvertOutput"), STAT_ElectraDecoder_ConvertOutputVpx, STATGROUP_Media);

/*********************************************************************************************************************/

#define ERRCODE_INTERNAL_NO_ERROR							0
#define ERRCODE_INTERNAL_ALREADY_CLOSED						1
#define ERRCODE_INTERNAL_COULD_NOT_CREATE_DECODER			2
#define ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT				3
#define ERRCODE_INTERNAL_FAILED_TO_FLUSH_DECODER			4
#define ERRCODE_INTERNAL_FAILED_TO_CONVERT_OUTPUT_SAMPLE	5

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

namespace DynamicSidebandData
{
	const FName VPxAlpha(TEXT("vpx-alpha"));
}



class FVideoDecoderOutputVPxElectra : public IElectraDecoderVideoOutput, public IElectraDecoderVideoOutputYUVAPlanes
{
public:
	virtual ~FVideoDecoderOutputVPxElectra()
	{ }

	FTimespan GetPTS() const override
	{ return PTS; }
	uint64 GetUserValue() const override
	{ return UserValue; }

	EOutputType GetOutputType() const
	{ return EOutputType::Output; }
	int32 GetWidth() const override
	{ return Width - Crop.Left - Crop.Right; }
	int32 GetHeight() const override
	{ return Height - Crop.Top - Crop.Bottom; }
	int32 GetDecodedWidth() const override
	{ return DecodedWidth; }
	int32 GetDecodedHeight() const override
	{ return DecodedHeight; }
	FElectraVideoDecoderOutputCropValues GetCropValues() const override
	{ return Crop; }
	int32 GetAspectRatioW() const override
	{ return AspectW; }
	int32 GetAspectRatioH() const override
	{ return AspectH; }
	int32 GetFrameRateNumerator() const override
	{ return FrameRateN; }
	int32 GetFrameRateDenominator() const override
	{ return FrameRateD; }
	int32 GetNumberOfBits() const override
	{ return NumBits; }
	void GetExtraValues(TMap<FString, FVariant>& OutExtraValues) const override
	{ OutExtraValues = ExtraValues; }
	void* GetPlatformOutputHandle(EElectraDecoderPlatformOutputHandleType InTypeOfHandle) const override
	{
		if (InTypeOfHandle == EElectraDecoderPlatformOutputHandleType::YUVAPlanes)
		{
			return static_cast<IElectraDecoderVideoOutputYUVAPlanes*>(const_cast<FVideoDecoderOutputVPxElectra*>(this));
		}
		return nullptr;
	}
	IElectraDecoderVideoOutput::EImageCopyResult CopyPlatformImage(IElectraDecoderVideoOutputCopyResources* InCopyResources) const override
	{ return IElectraDecoderVideoOutput::EImageCopyResult::NotSupported; }

	// IElectraDecoderVideoOutputYUVAPlanes
	TOptional<FElectraTextureSampleYUVAPlaneDesc> GetYUVAPlaneDesc() override
	{
		return TOptional<FElectraTextureSampleYUVAPlaneDesc>(MoveTemp(Bufs));
	}

public:
	FTimespan PTS;
	uint64 UserValue = 0;

	FElectraVideoDecoderOutputCropValues Crop;
	int32 Width = 0;
	int32 Height = 0;
	int32 DecodedWidth = 0;
	int32 DecodedHeight = 0;
	int32 NumBits = 0;
	int32 AspectW = 1;
	int32 AspectH = 1;
	int32 FrameRateN = 0;
	int32 FrameRateD = 0;
	TMap<FString, FVariant> ExtraValues;

	mutable FElectraTextureSampleYUVAPlaneDesc Bufs;
};


class FVideoDecoderVPxElectra : public IElectraDecoder
{
public:
	static void GetConfigurationOptions(TMap<FString, FVariant>& OutOptions)
	{
		OutOptions.Emplace(IElectraDecoderFeature::MinimumNumberOfOutputFrames, FVariant((int32)5));
		OutOptions.Emplace(IElectraDecoderFeature::IsAdaptive, FVariant(false));
	}

	FVideoDecoderVPxElectra(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions);
	virtual ~FVideoDecoderVPxElectra();

	IElectraDecoder::EType GetType() const override
	{ return IElectraDecoder::EType::Video; }

	void GetFeatures(TMap<FString, FVariant>& OutFeatures) const override;

	FError GetError() const override;

	void Close() override;
	IElectraDecoder::ECSDCompatibility IsCompatibleWith(const TMap<FString, FVariant>& CSDAndAdditionalOptions) override;
	bool ResetToCleanStart() override;

	EDecoderError DecodeAccessUnit(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions) override;
	EDecoderError SendEndOfData() override;
	EDecoderError Flush() override;
	EOutputStatus HaveOutput() override;
	TSharedPtr<IElectraDecoderOutput, ESPMode::ThreadSafe> GetOutput() override;

	TSharedPtr<IElectraDecoderBitstreamProcessor, ESPMode::ThreadSafe> CreateBitstreamProcessor() override
	{
		TMap<FString, FVariant> DecoderFeatures;
		GetFeatures(DecoderFeatures);
		return FElectraDecoderBitstreamProcessorVPx::Create(DecoderFeatures, InitialCodecFormat, InitialCreationOptions);
	}

	void Suspend() override
	{ }
	void Resume() override
	{ }

private:
	struct FDecoderInput
	{
		~FDecoderInput()
		{
			if (InputDataCopy)
			{
				FMemory::Free(InputDataCopy);
			}
			if (InputAlphaDataCopy)
			{
				FMemory::Free(InputAlphaDataCopy);
			}
		}
		FInputAccessUnit AccessUnit;
		TMap<FString, FVariant> AdditionalOptions;
		void* InputDataCopy = nullptr;
		int32 InputDataSize = 0;
		void* InputAlphaDataCopy = nullptr;
		int32 InputAlphaDataSize = 0;
		int32 SuperFrameIndexPlusOne = 0;
	};

	enum class EDecodeState
	{
		Decoding,
		Draining
	};

	static constexpr uint32 Make4CC(const uint8 A, const uint8 B, const uint8 C, const uint8 D)
	{
		return (static_cast<uint32>(A) << 24) | (static_cast<uint32>(B) << 16) | (static_cast<uint32>(C) << 8) | static_cast<uint32>(D);
	}

	bool PostError(int32 ApiReturnValue, FString Message, int32 Code);

	bool InternalDecoderCreate(const TMap<FString, FVariant>& InAdditionalOptions);
	void InternalDecoderDestroy();

	bool DecomposeSuperFrame(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions);
	bool PrepareSingleFrame(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions);
	IElectraDecoder::EDecoderError DecodeNextPending();

	enum class EConvertResult
	{
		Success,
		Failure,
		GotEOS
	};
	EConvertResult ConvertDecoderOutput(vpx_image_t* InDecodedImage, vpx_image_t* InDecodedAlphaImage);

	Electra::FCodecTypeFormat InitialCodecFormat;
	TMap<FString, FVariant> InitialCreationOptions;

	TQueue<TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe>, EQueueMode::Spsc> PendingDecoderInput;
	TArray<TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe>> InDecoderInput;
	TSharedPtr<FVideoDecoderOutputVPxElectra, ESPMode::ThreadSafe> CurrentOutput;
	IElectraDecoder::FError LastError;
	EDecodeState DecodeState = EDecodeState::Decoding;

	enum EDecoderType
	{
		Color = 0,
		Alpha = 1
	};

	struct FDecoderStructs
	{
		vpx_codec_ctx_t Context;
		vpx_codec_ctx_t* Handle = nullptr;
		vpx_codec_iter_t OutputIterator = nullptr;
	};
	FDecoderStructs Decoders[2];

	uint32 MaxWidth;
	uint32 MaxHeight;
	uint32 MaxOutputBuffers;
};

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

class FVPxVideoDecoderElectraFactory : public IElectraCodecFactory, public IElectraCodecFactory::IProviderInformation, public IElectraCodecModularFeature, public TSharedFromThis<FVPxVideoDecoderElectraFactory, ESPMode::ThreadSafe>
{
public:
	virtual ~FVPxVideoDecoderElectraFactory()
	{ }

	FVPxVideoDecoderElectraFactory()
	{
		LibVersion = ANSI_TO_TCHAR(vpx_codec_version_str());
	}

	void GetListOfFactories(TArray<TWeakPtr<IElectraCodecFactory, ESPMode::ThreadSafe>>& OutCodecFactories) override
	{
		OutCodecFactories.Add(AsShared());
	}

	void GetConfigurationOptions(TMap<FString, FVariant>& OutOptions) const override
	{
		FVideoDecoderVPxElectra::GetConfigurationOptions(OutOptions);
	}

	int32 SupportsDecoding(TMap<FString, FVariant>& OutFormatInfo, const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) const override
	{
		if (InCodecFormat.Type != Electra::FCodecTypeFormat::EType::Video || !InCodecFormat.Properties.IsType<Electra::FCodecTypeFormat::FVideo>())
		{
			return 0;
		}
		const Electra::FCodecTypeFormat::FVideo& vi = InCodecFormat.Properties.Get<Electra::FCodecTypeFormat::FVideo>();
		if (InCodecFormat.RFC6381.StartsWith(TEXT("vp08"), ESearchCase::IgnoreCase))
		{
			return 1;
		}
		else if (InCodecFormat.RFC6381.StartsWith(TEXT("vp09"), ESearchCase::IgnoreCase))
		{
			auto AlphaKey = InAdditionalOptions.FindRef(TEXT("with_alpha"));
			const int32 AlphaRequired = !AlphaKey.IsEmpty() ? AlphaKey.GetValue<int32>() : 0;
			int32 Sup = 1;
			if (vi.BitDepth > 8)
			{
			#if defined(VPX_CODEC_CAP_HIGHBITDEPTH)
				Sup = !!(vpx_codec_get_caps(vpx_codec_vp9_dx()) & VPX_CODEC_CAP_HIGHBITDEPTH) ? 1 : 0;
			#else
				Sup = 0;
			#endif
			}
			if (Sup && AlphaRequired)
			{
				// If alpha is required (optional or mandatory) we return a larger support value
				Sup = 50;
			}
			return Sup;
		}
		return 0;
	}

	TSharedPtr<IElectraDecoder, ESPMode::ThreadSafe> CreateDecoder(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) override
	{
		return InCodecFormat.Properties.IsType<Electra::FCodecTypeFormat::FVideo>() ? MakeShared<FVideoDecoderVPxElectra, ESPMode::ThreadSafe>(InCodecFormat, InAdditionalOptions) : TSharedPtr<IElectraDecoder, ESPMode::ThreadSafe>();
	}


	const IProviderInformation& GetProviderInformation() const override
	{ return *this; }
	FString GetName() const override
	{ return FString(TEXT("libvpx")); }
	FString GetVersion() const override
	{ return LibVersion; }
	FString GetImplementation() const override
	{ return(FString()); }
	FString GetVendor() const override
	{ return(FString()); }

	FString LibVersion;
	static TSharedPtr<FVPxVideoDecoderElectraFactory, ESPMode::ThreadSafe> Self;
};
TSharedPtr<FVPxVideoDecoderElectraFactory, ESPMode::ThreadSafe> FVPxVideoDecoderElectraFactory::Self;

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

void FElectraMediaVPxDecoder::Startup()
{
	// Make sure the codec factory module has been loaded.
	FModuleManager::Get().LoadModule(TEXT("ElectraCodecFactory"));

	// Create an instance of the factory, which is also the modular feature.
	check(!FVPxVideoDecoderElectraFactory::Self.IsValid());
	FVPxVideoDecoderElectraFactory::Self = MakeShared<FVPxVideoDecoderElectraFactory, ESPMode::ThreadSafe>();
	// Register as modular feature.
	IModularFeatures::Get().RegisterModularFeature(IElectraCodecFactoryModule::GetModularFeatureName(), FVPxVideoDecoderElectraFactory::Self.Get());
}

void FElectraMediaVPxDecoder::Shutdown()
{
	IModularFeatures::Get().UnregisterModularFeature(IElectraCodecFactoryModule::GetModularFeatureName(), FVPxVideoDecoderElectraFactory::Self.Get());
	FVPxVideoDecoderElectraFactory::Self.Reset();
}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

FVideoDecoderVPxElectra::FVideoDecoderVPxElectra(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions)
	: InitialCodecFormat(InCodecFormat)
	, InitialCreationOptions(InAdditionalOptions)
{
	const Electra::FCodecTypeFormat::FVideo& vid(InitialCodecFormat.Properties.Get<Electra::FCodecTypeFormat::FVideo>());
	MaxWidth = (uint32)Align(ElectraDecodersUtil::GetVariantValueSafeU64(InitialCreationOptions, TEXT("max_width"), 1920), 2);
	MaxHeight = (uint32)Align(ElectraDecodersUtil::GetVariantValueSafeU64(InitialCreationOptions, TEXT("max_height"), 1080), 2);
	MaxOutputBuffers = (uint32)ElectraDecodersUtil::GetVariantValueSafeU64(InitialCreationOptions, TEXT("max_output_buffers"), 5);
}

FVideoDecoderVPxElectra::~FVideoDecoderVPxElectra()
{
	// Close() must have been called already!
	check(LastError.Code == ERRCODE_INTERNAL_ALREADY_CLOSED);
	// We do it nonetheless...
	Close();
}

void FVideoDecoderVPxElectra::GetFeatures(TMap<FString, FVariant>& OutFeatures) const
{
	GetConfigurationOptions(OutFeatures);
}

IElectraDecoder::FError FVideoDecoderVPxElectra::GetError() const
{
	return LastError;
}

bool FVideoDecoderVPxElectra::PostError(int32 ApiReturnValue, FString Message, int32 Code)
{
	LastError.Code = Code;
	LastError.SdkCode = ApiReturnValue;
	LastError.Message = MoveTemp(Message);
	return false;
}

void FVideoDecoderVPxElectra::Close()
{
	ResetToCleanStart();
	// Set the error state that all subsequent calls will fail.
	PostError(0, TEXT("Already closed"), ERRCODE_INTERNAL_ALREADY_CLOSED);
}

IElectraDecoder::ECSDCompatibility FVideoDecoderVPxElectra::IsCompatibleWith(const TMap<FString, FVariant>& CSDAndAdditionalOptions)
{
	if (!Decoders[EDecoderType::Color].Handle)
	{
		return IElectraDecoder::ECSDCompatibility::Compatible;
	}
	return IElectraDecoder::ECSDCompatibility::Drain;
}

bool FVideoDecoderVPxElectra::ResetToCleanStart()
{
	InternalDecoderDestroy();

	PendingDecoderInput.Empty();
	InDecoderInput.Empty();
	CurrentOutput.Reset();
	DecodeState = EDecodeState::Decoding;

	return !LastError.IsSet();
}

IElectraDecoder::EDecoderError FVideoDecoderVPxElectra::DecodeAccessUnit(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions)
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}

	// Can not feed new input until draining has finished.
	if (DecodeState == EDecodeState::Draining)
	{
		return IElectraDecoder::EDecoderError::EndOfData;
	}

	// If we still have pending input we do not want anything new right now.
	if (!PendingDecoderInput.IsEmpty())
	{
		return IElectraDecoder::EDecoderError::NoBuffer;
	}

	// If there is pending output it is very likely that decoding this access unit would also generate output.
	// Since that would result in loss of the pending output we return now.
	if (CurrentOutput.IsValid())
	{
		return IElectraDecoder::EDecoderError::NoBuffer;
	}

	// CSD only buffer is not handled at the moment.
	check((InInputAccessUnit.Flags & EElectraDecoderFlags::InitCSDOnly) == EElectraDecoderFlags::None);

	// Create decoder transform if necessary.
	if (!Decoders[EDecoderType::Color].Handle && !InternalDecoderCreate(InAdditionalOptions))
	{
		return IElectraDecoder::EDecoderError::Error;
	}

	// Decode data. This immediately produces a new output frame.
	if (InInputAccessUnit.Data && InInputAccessUnit.DataSize)
	{
		switch(InitialCodecFormat.FourCC)
		{
			case Make4CC('v','p','0','8'):
			{
		        if (!PrepareSingleFrame(InInputAccessUnit, InAdditionalOptions))
		        {
			        return IElectraDecoder::EDecoderError::Error;
		        }
		        return DecodeNextPending();
			}
			case Make4CC('v','p','0','9'):
			{
		        // Decompose superframe into separate frames.
		        if (!DecomposeSuperFrame(InInputAccessUnit, InAdditionalOptions))
		        {
			        return IElectraDecoder::EDecoderError::Error;
		        }
		        return DecodeNextPending();
			}
			default:
			{
				PostError(0, TEXT("Unsupported format"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
		}
	}
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EDecoderError FVideoDecoderVPxElectra::DecodeNextPending()
{
	TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe> In;
	if (!PendingDecoderInput.Dequeue(In))
	{
		return IElectraDecoder::EDecoderError::None;
	}
	switch(InitialCodecFormat.FourCC)
	{
		case Make4CC('v','p','0','8'):
		{
			ElectraDecodersUtil::VPxVideo::FVP8UncompressedHeader Header;
			if (!ElectraDecodersUtil::VPxVideo::ParseVP8UncompressedHeader(Header, In->InputDataCopy, In->InputDataSize))
			{
				PostError(0, TEXT("Failed to validate VP8 bitstream header"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
			break;
		}
		case Make4CC('v','p','0','9'):
		{
			ElectraDecodersUtil::VPxVideo::FVP9UncompressedHeader Header;
			if (!ElectraDecodersUtil::VPxVideo::ParseVP9UncompressedHeader(Header, In->InputDataCopy, In->InputDataSize))
			{
				PostError(0, TEXT("Failed to validate VP9 bitstream header"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
			if (In->InputAlphaDataCopy && !ElectraDecodersUtil::VPxVideo::ParseVP9UncompressedHeader(Header, In->InputAlphaDataCopy, In->InputAlphaDataSize))
			{
				PostError(0, TEXT("Failed to validate VP9 alpha channel bitstream header"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
			break;
		}
		default:
		{
			return IElectraDecoder::EDecoderError::Error;
		}
	}

	// Invoke decoder for the color channel
	vpx_codec_err_t Result = vpx_codec_decode(Decoders[EDecoderType::Color].Handle, reinterpret_cast<const uint8*>(In->InputDataCopy), (unsigned int) In->InputDataSize, In.Get(), 0);
	if (Result != VPX_CODEC_OK)
	{
		PostError(Result, TEXT("Failed to decode video decoder input"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
		return IElectraDecoder::EDecoderError::Error;
	}
	// Invoke decoder for alpha channel if there is one
	if (In->InputAlphaDataCopy)
	{
		check(Decoders[EDecoderType::Alpha].Handle);
		Result = vpx_codec_decode(Decoders[EDecoderType::Alpha].Handle, reinterpret_cast<const uint8*>(In->InputAlphaDataCopy), (unsigned int) In->InputAlphaDataSize, In.Get(), 0);
		if (Result != VPX_CODEC_OK)
		{
			PostError(Result, TEXT("Failed to decode video decoder alpha channel input"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}
	}

	// Add to the list of inputs passed to the decoder.
	InDecoderInput.Emplace(MoveTemp(In));
	InDecoderInput.StableSort([](const TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe>& a, const TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe>& b)
	{
		return a->AccessUnit.PTS < b->AccessUnit.PTS;
	});

	// Did we produce a new frame?
	Decoders[EDecoderType::Color].OutputIterator = nullptr;
	Decoders[EDecoderType::Alpha].OutputIterator = nullptr;
	EConvertResult ConvResult = ConvertDecoderOutput(vpx_codec_get_frame(Decoders[EDecoderType::Color].Handle, &Decoders[EDecoderType::Color].OutputIterator)
			, Decoders[EDecoderType::Alpha].Handle ? vpx_codec_get_frame(Decoders[EDecoderType::Alpha].Handle, &Decoders[EDecoderType::Alpha].OutputIterator) : nullptr);
	if (ConvResult == EConvertResult::Failure)
	{
		return IElectraDecoder::EDecoderError::Error;
	}
	return IElectraDecoder::EDecoderError::None;
}


bool FVideoDecoderVPxElectra::PrepareSingleFrame(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions)
{
	TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe> In(new FDecoderInput);
	In->SuperFrameIndexPlusOne = 0;
	In->AdditionalOptions = InAdditionalOptions;
	In->AccessUnit = InInputAccessUnit;
	In->InputDataSize = InInputAccessUnit.DataSize;
	In->InputDataCopy = FMemory::Malloc(InInputAccessUnit.DataSize);
	FMemory::Memcpy(In->InputDataCopy, InInputAccessUnit.Data, InInputAccessUnit.DataSize);
	// Zero the input pointer and size in the copy. That data is not owned by us and it's best not to have any
	// values here that would lead us to think that we do.
	In->AccessUnit.Data = nullptr;
	In->AccessUnit.DataSize = 0;
	PendingDecoderInput.Enqueue(MoveTemp(In));
	return true;
}

bool FVideoDecoderVPxElectra::DecomposeSuperFrame(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions)
{
	TArray<uint8> AlphaFrameData = ElectraDecodersUtil::GetVariantValueUInt8Array(InAdditionalOptions, DynamicSidebandData::VPxAlpha.ToString());

	TArray<uint32> FrameSizes, AlphaFrameSizes;
	if (!ElectraDecodersUtil::VPxVideo::GetVP9SuperframeSizes(FrameSizes, InInputAccessUnit.Data, InInputAccessUnit.DataSize) ||
		(AlphaFrameData.Num() && !ElectraDecodersUtil::VPxVideo::GetVP9SuperframeSizes(AlphaFrameSizes, AlphaFrameData.GetData(), AlphaFrameData.Num())))
	{
		return false;
	}
	// If there is an alpha channel then it needs to have the same number of frames as the color channel.
	if (AlphaFrameData.Num() && FrameSizes.Num() != AlphaFrameSizes.Num())
	{
		return false;
	}

	// Create input frames.
	const uint8* Data = reinterpret_cast<const uint8*>(InInputAccessUnit.Data);
	const uint8* AlphaData = AlphaFrameData.Num() ? AlphaFrameData.GetData() : nullptr;
	for(int32 i=0; i<FrameSizes.Num(); ++i)
	{
		// Add to the list of inputs passed to the decoder.
		TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe> In(new FDecoderInput);
		In->SuperFrameIndexPlusOne = FrameSizes.Num()>1 ? i+1 : 0;
		In->AdditionalOptions = InAdditionalOptions;
		In->AccessUnit = InInputAccessUnit;
		In->InputDataSize = FrameSizes[i];
		In->InputDataCopy = FMemory::Malloc(FrameSizes[i]);
		if (AlphaData)
		{
			In->InputAlphaDataSize = AlphaFrameSizes[i];
			In->InputAlphaDataCopy = FMemory::Malloc(AlphaFrameSizes[i]);
			FMemory::Memcpy(In->InputAlphaDataCopy, AlphaData, AlphaFrameSizes[i]);
			AlphaData += AlphaFrameSizes[i];
		}
		FMemory::Memcpy(In->InputDataCopy, Data, FrameSizes[i]);
		Data += FrameSizes[i];
		// Zero the input pointer and size in the copy. That data is not owned by us and it's best not to have any
		// values here that would lead us to think that we do.
		In->AccessUnit.Data = nullptr;
		In->AccessUnit.DataSize = 0;
		PendingDecoderInput.Enqueue(MoveTemp(In));
	}
	return true;
}

IElectraDecoder::EDecoderError FVideoDecoderVPxElectra::SendEndOfData()
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}

	// Already draining?
	if (DecodeState == EDecodeState::Draining)
	{
		return IElectraDecoder::EDecoderError::EndOfData;
	}

	// If there is a transform send an end-of-stream and drain message.
	if (Decoders[EDecoderType::Color].Handle)
	{
		DecodeState = EDecodeState::Draining;
	}
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EDecoderError FVideoDecoderVPxElectra::Flush()
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}
	if (Decoders[EDecoderType::Color].Handle)
	{
		InternalDecoderDestroy();
		DecodeState = EDecodeState::Decoding;
		PendingDecoderInput.Empty();
		InDecoderInput.Empty();
		CurrentOutput.Reset();
	}
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EOutputStatus FVideoDecoderVPxElectra::HaveOutput()
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EOutputStatus::Error;
	}
	// Have output?
	if (CurrentOutput.IsValid())
	{
		return IElectraDecoder::EOutputStatus::Available;
	}

	// See if there is any additional pending output.
	if (Decoders[EDecoderType::Color].Handle && Decoders[EDecoderType::Color].OutputIterator)
	{
		EConvertResult ConvResult = ConvertDecoderOutput(vpx_codec_get_frame(Decoders[EDecoderType::Color].Handle, &Decoders[EDecoderType::Color].OutputIterator)
				, Decoders[EDecoderType::Alpha].Handle ? vpx_codec_get_frame(Decoders[EDecoderType::Alpha].Handle, &Decoders[EDecoderType::Alpha].OutputIterator) : nullptr);
		if (ConvResult == EConvertResult::Failure)
		{
			return IElectraDecoder::EOutputStatus::Error;
		}
		else if (ConvResult == EConvertResult::Success && CurrentOutput.IsValid())
		{
			return IElectraDecoder::EOutputStatus::Available;
		}
	}

	// Decode any pending input first, even when we are to drain the decoder.
	if (Decoders[EDecoderType::Color].Handle && !PendingDecoderInput.IsEmpty())
	{
		switch(DecodeNextPending())
		{
			case IElectraDecoder::EDecoderError::NoBuffer:
			{
				return IElectraDecoder::EOutputStatus::TryAgainLater;
			}
			case IElectraDecoder::EDecoderError::None:
			{
				if (CurrentOutput.IsValid())
				{
					return IElectraDecoder::EOutputStatus::Available;
				}
				break;
			}
			case IElectraDecoder::EDecoderError::Error:
			{
				return IElectraDecoder::EOutputStatus::Error;
			}
			default:
			{
				break;
			}
		}
	}
	if (DecodeState == EDecodeState::Draining && Decoders[EDecoderType::Color].Handle)
	{
		vpx_codec_err_t Result = vpx_codec_decode(Decoders[EDecoderType::Color].Handle, nullptr, 0, nullptr, 0);
		if (Decoders[EDecoderType::Alpha].Handle)
		{
			Result = vpx_codec_decode(Decoders[EDecoderType::Alpha].Handle, nullptr, 0, nullptr, 0);
		}

		EConvertResult ConvResult = ConvertDecoderOutput(vpx_codec_get_frame(Decoders[EDecoderType::Color].Handle, &Decoders[EDecoderType::Color].OutputIterator)
				, Decoders[EDecoderType::Alpha].Handle ? vpx_codec_get_frame(Decoders[EDecoderType::Alpha].Handle, &Decoders[EDecoderType::Alpha].OutputIterator) : nullptr);
		if (ConvResult == EConvertResult::Failure)
		{
			return IElectraDecoder::EOutputStatus::Error;
		}
		else if (ConvResult == EConvertResult::GotEOS)
		{
			DecodeState = EDecodeState::Decoding;
			PendingDecoderInput.Empty();
			InDecoderInput.Empty();
			return IElectraDecoder::EOutputStatus::EndOfData;
		}
		else
		{
			return CurrentOutput.IsValid() ? IElectraDecoder::EOutputStatus::Available : IElectraDecoder::EOutputStatus::EndOfData;
		}
	}
	return IElectraDecoder::EOutputStatus::NeedInput;
}

TSharedPtr<IElectraDecoderOutput, ESPMode::ThreadSafe> FVideoDecoderVPxElectra::GetOutput()
{
	TSharedPtr<IElectraDecoderOutput, ESPMode::ThreadSafe> Out = CurrentOutput;
	CurrentOutput.Reset();
	return Out;
}

bool FVideoDecoderVPxElectra::InternalDecoderCreate(const TMap<FString, FVariant>& InAdditionalOptions)
{
	FMemory::Memzero(Decoders[EDecoderType::Color].Context);
	FMemory::Memzero(Decoders[EDecoderType::Alpha].Context);
	vpx_codec_err_t Result = VPX_CODEC_INCAPABLE;
	switch(InitialCodecFormat.FourCC)
	{
		case Make4CC('v','p','0','8'):
		{
			vpx_codec_caps_t Capabilities = vpx_codec_get_caps(vpx_codec_vp8_dx());
			check((Capabilities & (VPX_CODEC_CAP_PUT_SLICE | VPX_CODEC_CAP_PUT_FRAME)) == 0);

			vpx_codec_flags_t Flags = 0;
			const int32 NumOfThreads = 1;
			const vpx_codec_dec_cfg_t CodecConfig = { NumOfThreads, 0, 0 };
			Result = vpx_codec_dec_init(&Decoders[EDecoderType::Color].Context, vpx_codec_vp8_dx(), &CodecConfig, Flags);
			break;
		}
		case Make4CC('v','p','0','9'):
		{
			vpx_codec_caps_t Capabilities = vpx_codec_get_caps(vpx_codec_vp9_dx());
			check((Capabilities & (VPX_CODEC_CAP_PUT_SLICE | VPX_CODEC_CAP_PUT_FRAME)) == 0);
			//   VPX_CODEC_CAP_HIGHBITDEPTH 0x4
			//   VPX_CODEC_CAP_EXTERNAL_FRAME_BUFFER 0x400000
			vpx_codec_flags_t Flags = 0;
			const int32 NumOfThreads = 1;
			const vpx_codec_dec_cfg_t CodecConfig = { NumOfThreads, 0, 0 };
			Result = vpx_codec_dec_init(&Decoders[EDecoderType::Color].Context, vpx_codec_vp9_dx(), &CodecConfig, Flags);

			// If there is an additional alpha channel we need a 2nd decoder
			if (InAdditionalOptions.Contains(DynamicSidebandData::VPxAlpha.ToString()) && Result == VPX_CODEC_OK)
			{
				Result = vpx_codec_dec_init(&Decoders[EDecoderType::Alpha].Context, vpx_codec_vp9_dx(), &CodecConfig, Flags);
				if (Result == VPX_CODEC_OK)
				{
					Decoders[EDecoderType::Alpha].Handle = &Decoders[EDecoderType::Alpha].Context;
					Decoders[EDecoderType::Alpha].OutputIterator = nullptr;
				}
			}
			break;
		}
	}
	if (Result != VPX_CODEC_OK)
	{
		return PostError(Result, TEXT("Failed to create decoder"), ERRCODE_INTERNAL_COULD_NOT_CREATE_DECODER);
	}
	Decoders[EDecoderType::Color].Handle = &Decoders[EDecoderType::Color].Context;
	Decoders[EDecoderType::Color].OutputIterator = nullptr;
	return true;
}

void FVideoDecoderVPxElectra::InternalDecoderDestroy()
{
	if (Decoders[EDecoderType::Alpha].Handle)
	{
		/*vpx_codec_err_t Result =*/ vpx_codec_destroy(Decoders[EDecoderType::Alpha].Handle);
		Decoders[EDecoderType::Alpha].Handle = nullptr;
		FMemory::Memzero(Decoders[EDecoderType::Alpha].Context);
		Decoders[EDecoderType::Alpha].OutputIterator = nullptr;
	}
	if (Decoders[EDecoderType::Color].Handle)
	{
		/*vpx_codec_err_t Result =*/ vpx_codec_destroy(Decoders[EDecoderType::Color].Handle);
		Decoders[EDecoderType::Color].Handle = nullptr;
		FMemory::Memzero(Decoders[EDecoderType::Color].Context);
		Decoders[EDecoderType::Color].OutputIterator = nullptr;
	}
}



FVideoDecoderVPxElectra::EConvertResult FVideoDecoderVPxElectra::ConvertDecoderOutput(vpx_image_t* InDecodedImage, vpx_image_t* InDecodedAlphaImage)
{
	if (!InDecodedImage)
	{
		check(InDecodedAlphaImage == nullptr);
		Decoders[EDecoderType::Color].OutputIterator = nullptr;
		Decoders[EDecoderType::Alpha].OutputIterator = nullptr;
		return EConvertResult::GotEOS;
	}

	SCOPE_CYCLE_COUNTER(STAT_ElectraDecoder_ConvertOutputVpx);

	// Find the input corresponding to this output.
	TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe> In;
	for(int32 nInDec=0; nInDec<InDecoderInput.Num(); ++nInDec)
	{
		if (InDecoderInput[nInDec].Get() == reinterpret_cast<FDecoderInput*>(InDecodedImage->user_priv))
		{
			In = InDecoderInput[nInDec];
			InDecoderInput.RemoveAt(nInDec);
			break;
		}
	}
	if (!In.IsValid())
	{
		PostError(0, TEXT("There is no matching decoder input for the decoded output!"), ERRCODE_INTERNAL_FAILED_TO_CONVERT_OUTPUT_SAMPLE);
		return EConvertResult::Failure;
	}
	// Remove outdated entries.
	InDecoderInput.RemoveAll([FramePTS=In->AccessUnit.PTS](const TSharedPtr<FDecoderInput, ESPMode::NotThreadSafe>& e)
	{
		return e->AccessUnit.PTS < FramePTS;
	});


	TSharedPtr<FVideoDecoderOutputVPxElectra, ESPMode::ThreadSafe> NewOutput = MakeShared<FVideoDecoderOutputVPxElectra>();
	NewOutput->PTS = In->AccessUnit.PTS;
	NewOutput->UserValue = In->AccessUnit.UserValue;

	NewOutput->Width = NewOutput->DecodedWidth = InDecodedImage->d_w;
	NewOutput->Height = NewOutput->DecodedHeight = InDecodedImage->d_h;
	NewOutput->NumBits = InDecodedImage->bit_depth;
	NewOutput->AspectW = 1;
	NewOutput->AspectH = 1;

	if (InDecodedImage->fmt == VPX_IMG_FMT_I420 || InDecodedImage->fmt == VPX_IMG_FMT_I42016)
	{
		auto CopyWithStride = [](uint8* Dest, uint32 DstStr, const void* Src, uint32 SrcStr, uint32 Height) -> void
		{
			const uint8* SrcData = reinterpret_cast<const uint8*>(Src);
			for(uint32 h=0; h<Height; ++h)
			{
				FMemory::Memcpy(Dest, SrcData, DstStr);
				Dest += DstStr;
				SrcData += SrcStr;
			}
		};

		FElectraTextureSampleYUVAPlaneDesc::FPlane& Ypl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::Y]);
		FElectraTextureSampleYUVAPlaneDesc::FPlane& Upl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::U]);
		FElectraTextureSampleYUVAPlaneDesc::FPlane& Vpl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::V]);

		const int32 BytesPerPixel = InDecodedImage->bit_depth > 8 ? 2 : 1;
		const float ScaleFactor = InDecodedImage->bit_depth == 10 ? 64.0f : InDecodedImage->bit_depth == 12 ? 16.0f : 1.0f;
		Ypl.BitDepth = Upl.BitDepth = Vpl.BitDepth = (uint8)InDecodedImage->bit_depth;
		Ypl.BytesPerPixel = Upl.BytesPerPixel = Vpl.BytesPerPixel = (uint8)BytesPerPixel;
		Ypl.BytesPerRow = InDecodedImage->d_w * BytesPerPixel;
		Upl.BytesPerRow = Vpl.BytesPerRow = (InDecodedImage->d_w + 1) / 2 * BytesPerPixel;
		Ypl.ScaleFactor = Upl.ScaleFactor = Vpl.ScaleFactor = ScaleFactor;
		Ypl.Dimension.X = InDecodedImage->d_w;
		Ypl.Dimension.Y = InDecodedImage->d_h;
		Upl.Dimension.X = Vpl.Dimension.X = (InDecodedImage->d_w + 1) / 2;
		Upl.Dimension.Y = Vpl.Dimension.Y = (InDecodedImage->d_h + 1) / 2;

		uint32 YSize = InDecodedImage->d_w * InDecodedImage->d_h * BytesPerPixel;
		TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> OutY = MakeShared<TArray64<uint8>, ESPMode::ThreadSafe>();
		OutY->AddUninitialized(YSize);
		if (Ypl.BytesPerRow == InDecodedImage->stride[0])
		{
			FMemory::Memcpy(OutY->GetData(), InDecodedImage->planes[0], YSize);
		}
		else
		{
			CopyWithStride(OutY->GetData(), Ypl.BytesPerRow, InDecodedImage->planes[0], InDecodedImage->stride[0], InDecodedImage->d_h);
		}

		uint32 UVSize = (InDecodedImage->d_w + 1) / 2 * (InDecodedImage->d_h + 1) / 2 * BytesPerPixel;
		TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> OutU = MakeShared<TArray64<uint8>, ESPMode::ThreadSafe>();
		OutU->AddUninitialized(UVSize);
		TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> OutV = MakeShared<TArray64<uint8>, ESPMode::ThreadSafe>();
		OutV->AddUninitialized(UVSize);
		if (Upl.BytesPerRow == InDecodedImage->stride[1])
		{
			FMemory::Memcpy(OutU->GetData(), InDecodedImage->planes[1], UVSize);
			FMemory::Memcpy(OutV->GetData(), InDecodedImage->planes[2], UVSize);
		}
		else
		{
			CopyWithStride(OutU->GetData(), Upl.BytesPerRow, InDecodedImage->planes[1], InDecodedImage->stride[1], (InDecodedImage->d_h + 1) / 2);
			CopyWithStride(OutV->GetData(), Vpl.BytesPerRow, InDecodedImage->planes[2], InDecodedImage->stride[1], (InDecodedImage->d_h + 1) / 2);
		}

		Ypl.Buffer = MoveTemp(OutY);
		Ypl.Address = Ypl.Buffer->GetData();
		Upl.Buffer = MoveTemp(OutU);
		Upl.Address = Upl.Buffer->GetData();
		Vpl.Buffer = MoveTemp(OutV);
		Vpl.Address = Vpl.Buffer->GetData();

		if (InDecodedAlphaImage && (InDecodedAlphaImage->fmt == VPX_IMG_FMT_I420 || InDecodedAlphaImage->fmt == VPX_IMG_FMT_I42016))
		{
			FElectraTextureSampleYUVAPlaneDesc::FPlane& Apl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::A]);

			const int32 BytesPerPixelA = InDecodedAlphaImage->bit_depth > 8 ? 2 : 1;
			const float ScaleFactorA = InDecodedAlphaImage->bit_depth == 10 ? 64.0f : InDecodedAlphaImage->bit_depth == 12 ? 16.0f : 1.0f;
			Apl.BitDepth = (uint8)InDecodedAlphaImage->bit_depth;
			Apl.BytesPerPixel = (uint8)BytesPerPixelA;
			Apl.BytesPerRow = InDecodedAlphaImage->d_w * BytesPerPixelA;
			Apl.ScaleFactor = ScaleFactorA;
			Apl.Dimension.X = InDecodedAlphaImage->d_w;
			Apl.Dimension.Y = InDecodedAlphaImage->d_h;

			uint32 ASize = InDecodedAlphaImage->d_w * InDecodedAlphaImage->d_h * BytesPerPixelA;
			TSharedPtr<TArray64<uint8>, ESPMode::ThreadSafe> OutA = MakeShared<TArray64<uint8>, ESPMode::ThreadSafe>();
			OutA->AddUninitialized(ASize);
			if (Apl.BytesPerRow == InDecodedAlphaImage->stride[0])
			{
				FMemory::Memcpy(OutA->GetData(), InDecodedAlphaImage->planes[0], ASize);
			}
			else
			{
				CopyWithStride(OutA->GetData(), Apl.BytesPerRow, InDecodedAlphaImage->planes[0], InDecodedAlphaImage->stride[0], InDecodedAlphaImage->d_h);
			}
			Apl.Buffer = MoveTemp(OutA);
			Apl.Address = Apl.Buffer->GetData();
		}
		NewOutput->ExtraValues.Emplace(TEXT("pix_datascale"), FVariant(double(ScaleFactor)));
	}
	else
	{
		PostError(0, FString::Printf(TEXT("Unsupported decoded image format (%d)"), InDecodedImage->fmt), ERRCODE_INTERNAL_FAILED_TO_CONVERT_OUTPUT_SAMPLE);
		return EConvertResult::Failure;
	}

	switch(InitialCodecFormat.FourCC)
	{
		case Make4CC('v','p','0','8'):
		{
			NewOutput->ExtraValues.Emplace(TEXT("codec"), FVariant(TEXT("vp8")));
			break;
		}
		case Make4CC('v','p','0','9'):
		{
			NewOutput->ExtraValues.Emplace(TEXT("codec"), FVariant(TEXT("vp9")));
			break;
		}
	}
	NewOutput->ExtraValues.Emplace(TEXT("platform"), FVariant(TEXT("generic")));

	CurrentOutput = MoveTemp(NewOutput);
	return EConvertResult::Success;
}
