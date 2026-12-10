// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ElectraMediaAPVDecoder.h"
#include "APVDecoderElectraModule.h"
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
#include "Utils/OpenAPV/ElectraBitstreamProcessor_APV.h"
#include "Utils/OpenAPV/ElectraUtilsAPVVideo.h"
#include "MP4Utilities.h"

#include "ElectraDecodersPlatformResources.h"

PRAGMA_DEFAULT_VISIBILITY_START
THIRD_PARTY_INCLUDES_START

#define OAPV_STATIC_DEFINE
#include "oapv/oapv.h"
#undef OAPV_STATIC_DEFINE

THIRD_PARTY_INCLUDES_END
PRAGMA_DEFAULT_VISIBILITY_END

#define ERRCODE_INTERNAL_NO_ERROR							0
#define ERRCODE_INTERNAL_ALREADY_CLOSED						1
#define ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT				2

namespace ElectraAPVDecoderPrivate
{
	void* OpenApvMalloc(void* /*InUserData*/, unsigned int InSize)
	{
		return FMemory::Malloc(InSize);
	}

	void* OpenApvCalloc(void* /*InUserData*/, unsigned int InCount, unsigned int InSize)
	{
		return FMemory::MallocZeroed(static_cast<SIZE_T>(InCount) * static_cast<SIZE_T>(InSize));
	}

	void* OpenApvRealloc(void* /*InUserData*/, void* InBlock, unsigned int InSize)
	{
		return FMemory::Realloc(InBlock, InSize);
	}

	void OpenApvFree(void* /*InUserData*/, void* InBlock)
	{
		FMemory::Free(InBlock);
	}

	/** Routes OpenAPV's allocations through FMemory, so they are tracked like the rest of the engine's. */
	const oapv_ops_mem_t* GetOpenApvMemoryOps()
	{
		static const oapv_ops_mem_t MemoryOps =
		{
			OAPV_OPS_MAGIC_CODE_MEM,
			OpenApvMalloc,
			OpenApvCalloc,
			OpenApvRealloc,
			OpenApvFree,
			nullptr
		};
		return &MemoryOps;
	}
}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

class FVideoDecoderAPVElectra;


class FVideoDecoderOutputAPVElectra : public IElectraDecoderVideoOutput, public IElectraDecoderVideoOutputYUVAPlanes
{
public:
	virtual ~FVideoDecoderOutputAPVElectra()
	{
	}

	FTimespan GetPTS() const override
	{
		return PTS;
	}
	uint64 GetUserValue() const override
	{
		return UserValue;
	}

	EOutputType GetOutputType() const
	{
		return EOutputType::Output;
	}

	int32 GetWidth() const override
	{
		return Width;
	}
	int32 GetHeight() const override
	{
		return Height;
	}
	int32 GetDecodedWidth() const override
	{
		return DecodedWidth;
	}
	int32 GetDecodedHeight() const override
	{
		return DecodedHeight;
	}
	FElectraVideoDecoderOutputCropValues GetCropValues() const override
	{
		return Crop;
	}
	int32 GetAspectRatioW() const override
	{
		return AspectW;
	}
	int32 GetAspectRatioH() const override
	{
		return AspectH;
	}
	int32 GetFrameRateNumerator() const override
	{
		return FrameRateN;
	}
	int32 GetFrameRateDenominator() const override
	{
		return FrameRateD;
	}
	int32 GetNumberOfBits() const override
	{
		return NumBits;
	}
	void GetExtraValues(TMap<FString, FVariant>& OutExtraValues) const override
	{
		OutExtraValues = ExtraValues;
	}
	void* GetPlatformOutputHandle(EElectraDecoderPlatformOutputHandleType InTypeOfHandle) const override
	{
		if (InTypeOfHandle == EElectraDecoderPlatformOutputHandleType::YUVAPlanes)
		{
			return static_cast<IElectraDecoderVideoOutputYUVAPlanes*>(const_cast<FVideoDecoderOutputAPVElectra*>(this));
		}
		return nullptr;
	}
	IElectraDecoderVideoOutput::EImageCopyResult CopyPlatformImage(IElectraDecoderVideoOutputCopyResources* InCopyResources) const override
	{
		return IElectraDecoderVideoOutput::EImageCopyResult::NotSupported;
	}

	// IElectraDecoderVideoOutputYUVAPlanes
	TOptional<FElectraTextureSampleYUVAPlaneDesc> GetYUVAPlaneDesc() override
	{
		return TOptional<FElectraTextureSampleYUVAPlaneDesc>(MoveTemp(Bufs));
	}

public:
	FTimespan PTS;
	uint64 UserValue = 0;

	FElectraVideoDecoderOutputCropValues Crop;
	int32 DecodedWidth = 0;
	int32 DecodedHeight = 0;
	int32 Width = 0;
	int32 Height = 0;
	int32 NumBits = 0;
	int32 AspectW = 1;
	int32 AspectH = 1;
	int32 FrameRateN = 0;
	int32 FrameRateD = 0;
	TMap<FString, FVariant> ExtraValues;

	mutable FElectraTextureSampleYUVAPlaneDesc Bufs;
};


class FVideoDecoderAPVElectra : public IElectraDecoder
{
public:
	static void GetConfigurationOptions(TMap<FString, FVariant>& OutOptions)
	{
		OutOptions.Emplace(IElectraDecoderFeature::MinimumNumberOfOutputFrames, FVariant((int32)5));
		OutOptions.Emplace(IElectraDecoderFeature::IsAdaptive, FVariant(true));
	}

	FVideoDecoderAPVElectra(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions);
	virtual ~FVideoDecoderAPVElectra();

	IElectraDecoder::EType GetType() const override
	{
		return IElectraDecoder::EType::Video;
	}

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
		return FElectraDecoderBitstreamProcessorAPV::Create(DecoderFeatures, InitialCodecFormat, InitialCreationOptions);
	}

	void Suspend() override
	{ }
	void Resume() override
	{ }

private:
	bool PostError(int32 ApiReturnValue, FString Message, int32 Code);

	int32 CreateDecoder();
	void DestroyDecoder();

	Electra::FCodecTypeFormat InitialCodecFormat;
	TMap<FString, FVariant> InitialCreationOptions;
	int32 AspectW = 0;
	int32 AspectH = 0;

	IElectraDecoder::FError LastError;

	oapvd_t DecoderInstance = nullptr;
	oapvm_t DecoderMetaInstance = nullptr;

	TSharedPtr<FVideoDecoderOutputAPVElectra, ESPMode::ThreadSafe> CurrentOutput;
	bool bFlushPending = false;
};


/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

class FAPVVideoDecoderElectraFactory : public IElectraCodecFactory, public IElectraCodecFactory::IProviderInformation, public IElectraCodecModularFeature, public TSharedFromThis<FAPVVideoDecoderElectraFactory, ESPMode::ThreadSafe>
{
public:
	virtual ~FAPVVideoDecoderElectraFactory()
	{ }

	FAPVVideoDecoderElectraFactory()
	{
		unsigned int Ver = 0;
		Version = ANSI_TO_TCHAR(oapv_version(&Ver));
		Name = TEXT("OpenAPV");
	}

	void GetListOfFactories(TArray<TWeakPtr<IElectraCodecFactory, ESPMode::ThreadSafe>>& OutCodecFactories) override
	{
		OutCodecFactories.Add(AsShared());
	}

	void GetConfigurationOptions(TMap<FString, FVariant>& OutOptions) const override
	{
		FVideoDecoderAPVElectra::GetConfigurationOptions(OutOptions);
	}

	int32 SupportsDecoding(TMap<FString, FVariant>& OutFormatInfo, const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) const override
	{
		if (InCodecFormat.Type != Electra::FCodecTypeFormat::EType::Video || !InCodecFormat.Properties.IsType<Electra::FCodecTypeFormat::FVideo>())
		{
			return 0;
		}
		switch(InCodecFormat.FourCC)
		{
			case ElectraDecodersUtil::Make4CC('a','p','v','1'):
			{
				if (InCodecFormat.HumanReadableFormatInfo.IsEmpty())
				{
					OutFormatInfo.Emplace(IElectraDecoderFormatInfo::HumanReadableFormatName, FVariant(FString(TEXT("Advanced Professional Video (APV)"))));
				}
				else
				{
					OutFormatInfo.Emplace(IElectraDecoderFormatInfo::HumanReadableFormatName, InCodecFormat.HumanReadableFormatInfo);
				}
				OutFormatInfo.Emplace(IElectraDecoderFormatInfo::IsEveryFrameKeyframe, FVariant(true));
				return 1;
			}
			default:
			{
				break;
			}
		}
		return 0;
	}

	TSharedPtr<IElectraDecoder, ESPMode::ThreadSafe> CreateDecoder(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) override
	{
		return InCodecFormat.Properties.IsType<Electra::FCodecTypeFormat::FVideo>() ? MakeShared<FVideoDecoderAPVElectra, ESPMode::ThreadSafe>(InCodecFormat, InAdditionalOptions) : TSharedPtr<IElectraDecoder, ESPMode::ThreadSafe>();
	}


	const IProviderInformation& GetProviderInformation() const override
	{ return *this; }
	FString GetName() const override
	{ return Name; }
	FString GetVersion() const override
	{ return Version; }
	FString GetImplementation() const override
	{ return FString(); }
	FString GetVendor() const override
	{ return FString(); }

	FString Name;
	FString Version;

	static TSharedPtr<FAPVVideoDecoderElectraFactory, ESPMode::ThreadSafe> Self;
};
TSharedPtr<FAPVVideoDecoderElectraFactory, ESPMode::ThreadSafe> FAPVVideoDecoderElectraFactory::Self;

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

void FElectraMediaAPVDecoder::Startup()
{
	// Make sure the codec factory module has been loaded.
	FModuleManager::Get().LoadModule(TEXT("ElectraCodecFactory"));

	// Create an instance of the factory, which is also the modular feature.
	// Called once from StartupModule; the module doesn't support dynamic reloading.
	check(!FAPVVideoDecoderElectraFactory::Self.IsValid());
	FAPVVideoDecoderElectraFactory::Self = MakeShared<FAPVVideoDecoderElectraFactory, ESPMode::ThreadSafe>();
	// Register as modular feature.
	IModularFeatures::Get().RegisterModularFeature(IElectraCodecFactoryModule::GetModularFeatureName(), FAPVVideoDecoderElectraFactory::Self.Get());
}

void FElectraMediaAPVDecoder::Shutdown()
{
	IModularFeatures::Get().UnregisterModularFeature(IElectraCodecFactoryModule::GetModularFeatureName(), FAPVVideoDecoderElectraFactory::Self.Get());
	FAPVVideoDecoderElectraFactory::Self.Reset();
}

/*********************************************************************************************************************/
/*********************************************************************************************************************/
/*********************************************************************************************************************/

FVideoDecoderAPVElectra::FVideoDecoderAPVElectra(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions)
	: InitialCodecFormat(InCodecFormat)
	, InitialCreationOptions(InAdditionalOptions)
{
	if (InitialCodecFormat.Type == Electra::FCodecTypeFormat::EType::Video && InitialCodecFormat.Properties.IsType<Electra::FCodecTypeFormat::FVideo>())
	{
		const Electra::FCodecTypeFormat::FVideo& vid(InitialCodecFormat.Properties.Get<Electra::FCodecTypeFormat::FVideo>());
		AspectW = (int32) vid.AspectRatioW;
		AspectH = (int32) vid.AspectRatioH;
	}
}

FVideoDecoderAPVElectra::~FVideoDecoderAPVElectra()
{
	// Close() must have been called already!
	check(LastError.Code == ERRCODE_INTERNAL_ALREADY_CLOSED);
	// We do it nonetheless...
	Close();
}

void FVideoDecoderAPVElectra::GetFeatures(TMap<FString, FVariant>& OutFeatures) const
{
	GetConfigurationOptions(OutFeatures);
}

IElectraDecoder::FError FVideoDecoderAPVElectra::GetError() const
{
	return LastError;
}

bool FVideoDecoderAPVElectra::PostError(int32 ApiReturnValue, FString Message, int32 Code)
{
	LastError.Code = Code;
	LastError.SdkCode = ApiReturnValue;
	LastError.Message = MoveTemp(Message);
	return false;
}

void FVideoDecoderAPVElectra::Close()
{
	ResetToCleanStart();
	// Set the error state that all subsequent calls will fail.
	PostError(0, TEXT("Already closed"), ERRCODE_INTERNAL_ALREADY_CLOSED);
}

IElectraDecoder::ECSDCompatibility FVideoDecoderAPVElectra::IsCompatibleWith(const TMap<FString, FVariant>& CSDAndAdditionalOptions)
{
	return IElectraDecoder::ECSDCompatibility::Compatible;
}

bool FVideoDecoderAPVElectra::ResetToCleanStart()
{
	bFlushPending = false;
	CurrentOutput.Reset();
	DestroyDecoder();
	return true;
}


IElectraDecoder::EDecoderError FVideoDecoderAPVElectra::DecodeAccessUnit(const FInputAccessUnit& InInputAccessUnit, const TMap<FString, FVariant>& InAdditionalOptions)
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}

	// Can not feed new input until draining has finished.
	if (bFlushPending)
	{
		return IElectraDecoder::EDecoderError::EndOfData;
	}

	// If there is pending output it is very likely that decoding this access unit would also generate output.
	// Since that would result in loss of the pending output we return now.
	if (CurrentOutput.IsValid())
	{
		return IElectraDecoder::EDecoderError::NoBuffer;
	}

	if (!DecoderInstance)
	{
		int32 Result = CreateDecoder();
		if (Result)
		{
			PostError(Result, TEXT("Failed to create APV decoder"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}
	}

	// Decode data. This immediately produces a new output frame.
	if (InInputAccessUnit.Data && InInputAccessUnit.DataSize > 4)
	{
		TArray<ElectraDecodersUtil::APVVideo::FFramePBUInfo> FramePBUs;
		ElectraDecodersUtil::APVVideo::ParseAUIntoFramePBUSubsamples(FramePBUs, MakeConstArrayView<uint8>(reinterpret_cast<const uint8*>(InInputAccessUnit.Data), InInputAccessUnit.DataSize));
		// We only decode the first frame PBU, whatever it is.
		if (FramePBUs.IsEmpty())
		{
			PostError(0, TEXT("Failed to parse APV access unit for frame PBUs"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}
		// Parse the frame information.
		ElectraDecodersUtil::APVVideo::FFrameInfo FrameInfo;
		if (!ElectraDecodersUtil::APVVideo::ParseFrameHeader(FrameInfo, MakeConstArrayView<uint8>(reinterpret_cast<const uint8*>(InInputAccessUnit.Data) + 4 + FramePBUs[0].PBUOffset, FramePBUs[0].PBUSize - 4)))
		{
			PostError(0, TEXT("Failed to parse first APV frame PBU in access unit"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}
		if (FrameInfo.BitDepthMinus8 != 2 && FrameInfo.BitDepthMinus8 != 4)
		{
			PostError(0, TEXT("Unsupported APV frame format (bitdepth)"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}

		TSharedPtr<FVideoDecoderOutputAPVElectra, ESPMode::ThreadSafe> NewOutput = MakeShared<FVideoDecoderOutputAPVElectra>();
		NewOutput->PTS = InInputAccessUnit.PTS;
		NewOutput->UserValue = InInputAccessUnit.UserValue;

		NewOutput->Width = NewOutput->DecodedWidth = FrameInfo.FrameWidth;
		NewOutput->Height = NewOutput->DecodedHeight = FrameInfo.FrameHeight;
		if (AspectW && AspectH)
		{
			NewOutput->AspectW = AspectW;
			NewOutput->AspectH = AspectH;
		}
		NewOutput->ExtraValues.Emplace(TEXT("codec"), FVariant(TEXT("apv")));
		NewOutput->ExtraValues.Emplace(TEXT("codec_4cc"), FVariant(InitialCodecFormat.FourCC));

		FElectraTextureSampleYUVAPlaneDesc::FPlane& Ypl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::Y]);
		FElectraTextureSampleYUVAPlaneDesc::FPlane& Upl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::U]);
		FElectraTextureSampleYUVAPlaneDesc::FPlane& Vpl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::V]);
		//FElectraTextureSampleYUVAPlaneDesc::FPlane& Apl(NewOutput->Bufs.Planes[FElectraTextureSampleYUVAPlaneDesc::EPlaneIndex::A]);
		Ypl.BytesPerPixel = Upl.BytesPerPixel = Vpl.BytesPerPixel = (FrameInfo.BitDepthMinus8 ? 2 : 1);
		Ypl.BitDepth = Upl.BitDepth = Vpl.BitDepth = 8 + FrameInfo.BitDepthMinus8;
		Ypl.ScaleFactor = Upl.ScaleFactor = Vpl.ScaleFactor = (FrameInfo.BitDepthMinus8 == 2 ? 64.0f : FrameInfo.BitDepthMinus8 == 4 ? 16.0f : 1.0f);	//-V547
		Ypl.Dimension.X = FrameInfo.FrameWidth;
		Ypl.Dimension.Y = FrameInfo.FrameHeight;
		int32 cs = 0;

		NewOutput->NumBits = Ypl.BitDepth;
		NewOutput->ExtraValues.Emplace(TEXT("pix_datascale"), FVariant((double)Ypl.ScaleFactor));

		switch(FrameInfo.ChromaFormatIDC)
		{
			case 1:		// OAPV_CF_YCBCR420
			{
				Upl.Dimension.X = Vpl.Dimension.X = (FrameInfo.FrameWidth + 1) / 2;
				Upl.Dimension.Y = Vpl.Dimension.Y = (FrameInfo.FrameHeight + 1) / 2;
				cs = OAPV_CS_SET(OAPV_CF_YCBCR420, Ypl.BitDepth, 0);
				break;
			}
			case 2:		// OAPV_CF_YCBCR422
			{
				Upl.Dimension.X = Vpl.Dimension.X = (FrameInfo.FrameWidth + 1) / 2;
				Upl.Dimension.Y = Vpl.Dimension.Y = FrameInfo.FrameHeight;
				cs = OAPV_CS_SET(OAPV_CF_YCBCR422, Ypl.BitDepth, 0);
				break;
			}
			case 3:		// OAPV_CF_YCBCR444
			{
				Upl.Dimension.X = Vpl.Dimension.X = FrameInfo.FrameWidth;
				Upl.Dimension.Y = Vpl.Dimension.Y = FrameInfo.FrameHeight;
				cs = OAPV_CS_SET(OAPV_CF_YCBCR444, Ypl.BitDepth, 0);
				break;
			}
			default:	// all others
			{
				PostError(0, TEXT("Unsupported APV frame format (chroma format)"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
		}

		oapv_frms_t OutFrames;
		FMemory::Memzero(OutFrames);
		OutFrames.num_frms = 1;
		oapv_frm_t* of = &OutFrames.frm[0];
		oapv_imgb_t ib;
		of->imgb = &ib;
		FMemory::Memzero(ib);
		for(int32 i=0; i<4; ++i)
		{
			FElectraTextureSampleYUVAPlaneDesc::FPlane& Pl(NewOutput->Bufs.Planes[i]);
			if (Pl.Dimension.X == 0)
			{
				continue;
			}
			const uint32 OutputW = Align(Pl.Dimension.X, OAPV_MB_W);
			const uint32 OutputH = Align(Pl.Dimension.Y, OAPV_MB_H);
			const uint32 PSize = OutputW * OutputH * Pl.BytesPerPixel;
			Pl.Buffer = MakeShared<TArray64<uint8>, ESPMode::ThreadSafe>();
			Pl.Buffer->AddUninitialized(PSize);
			Pl.Address = Pl.Buffer->GetData();
			Pl.BytesPerRow = OutputW * Pl.BytesPerPixel;

			ib.w[ib.np] = Pl.Dimension.X;
			ib.h[ib.np] = Pl.Dimension.Y;
			ib.aw[ib.np] = OutputW;
			ib.ah[ib.np] = ib.e[ib.np] = OutputH;
			ib.s[ib.np] = Pl.BytesPerRow;
			ib.bsize[ib.np] = PSize;
			ib.a[ib.np] = ib.baddr[ib.np] = Pl.Address;
			++ib.np;
		}
		ib.cs = cs;
		ib.refcnt = 1;
		ib.addref = [](oapv_imgb_t* InImg) { return ++InImg->refcnt; };
		ib.getref = [](oapv_imgb_t* InImg) { return InImg->refcnt; };
		ib.release = [](oapv_imgb_t* InImg) { return --InImg->refcnt; };

		oapv_bitb_t InputBS;
		FMemory::Memzero(InputBS);
		// The decoder checks for the `aPv1` magic which may not be present if we decode one sub frame from
		// the access unit. In this case we have to create a temporary buffer to prepend the magic.
		uint8* TempAU = nullptr;
		bool bHaveMagic = FramePBUs[0].PBUOffset >= 4 && *reinterpret_cast<const uint32*>(reinterpret_cast<const uint8*>(InInputAccessUnit.Data) + FramePBUs[0].PBUOffset - 4) == MP4Utilities::EndianSwap((uint32)0x61507631U);
		if (!bHaveMagic)
		{
			TempAU = reinterpret_cast<uint8*>(FMemory::Malloc(FramePBUs[0].PBUSize + 4));
			if (!TempAU)
			{
				PostError(0, TEXT("APV decoding failed, out of memory"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
			}
			FMemory::Memcpy(TempAU + 4, reinterpret_cast<const uint8*>(InInputAccessUnit.Data) + FramePBUs[0].PBUOffset, FramePBUs[0].PBUSize);
			*reinterpret_cast<uint32*>(TempAU) = MP4Utilities::EndianSwap((uint32)0x61507631U);
			InputBS.addr = TempAU;
			InputBS.ssize = FramePBUs[0].PBUSize + 4;
		}
		else if (FramePBUs[0].PBUOffset >= 4)
		{
			InputBS.addr = (void*)(reinterpret_cast<const uint8*>(InInputAccessUnit.Data) + FramePBUs[0].PBUOffset - 4);
			InputBS.ssize = FramePBUs[0].PBUSize + 4;
		}
		else
		{
			PostError(0, TEXT("Failed to decode APV. Malformed PBU?"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}

		oapvd_stat_t Stats;
		FMemory::Memzero(Stats);
        int Result = oapvd_decode(DecoderInstance, &InputBS, &OutFrames, DecoderMetaInstance, &Stats);
		if (TempAU)
		{
			FMemory::Free(TempAU);
			TempAU = nullptr;
		}

		if (OAPV_FAILED(Result))
		{
			PostError(Result, TEXT("APV decoding failed"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}

		// We need to have the decoder not retain any references to the image!
		if (ib.refcnt != 1)	//-V547
		{
			PostError(Result, TEXT("APV decoding failed, image is still referenced"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}

		// Handle metadata
		int num_plds = 0; // number of metadata payload
		Result = oapvm_get_all(DecoderMetaInstance, nullptr, &num_plds);
		if (OAPV_FAILED(Result))
		{
			PostError(Result, TEXT("APV decoding failed to get metadata"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
			return IElectraDecoder::EDecoderError::Error;
		}
		else if (num_plds > 0)
		{
			oapvm_payload_t *pld = new oapvm_payload_t[num_plds];
			Result = oapvm_get_all(DecoderMetaInstance, pld, &num_plds);
			if (OAPV_FAILED(Result))
			{
				delete [] pld;
				pld = nullptr;
				PostError(Result, TEXT("APV decoding failed to get metadata"), ERRCODE_INTERNAL_FAILED_TO_DECODE_INPUT);
				return IElectraDecoder::EDecoderError::Error;
            }
			else
			{
			}
			if (pld)
			{
				delete [] pld;
			}
		}

		CurrentOutput = MoveTemp(NewOutput);
	}
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EDecoderError FVideoDecoderAPVElectra::SendEndOfData()
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}
	// Already draining?
	if (bFlushPending)
	{
		return IElectraDecoder::EDecoderError::EndOfData;
	}
	bFlushPending = true;
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EDecoderError FVideoDecoderAPVElectra::Flush()
{
	// If already in error do nothing!
	if (LastError.IsSet())
	{
		return IElectraDecoder::EDecoderError::Error;
	}
	ResetToCleanStart();
	return IElectraDecoder::EDecoderError::None;
}

IElectraDecoder::EOutputStatus FVideoDecoderAPVElectra::HaveOutput()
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
	// Pending flush?
	if (bFlushPending)
	{
		bFlushPending = false;
		return IElectraDecoder::EOutputStatus::EndOfData;
	}
	return IElectraDecoder::EOutputStatus::NeedInput;
}

TSharedPtr<IElectraDecoderOutput, ESPMode::ThreadSafe> FVideoDecoderAPVElectra::GetOutput()
{
	TSharedPtr<IElectraDecoderOutput, ESPMode::ThreadSafe> Out = CurrentOutput;
	CurrentOutput.Reset();
	return Out;
}

int32 FVideoDecoderAPVElectra::CreateDecoder()
{
	oapvd_cdesc_t DecoderDescriptor;
	FMemory::Memzero(&DecoderDescriptor, sizeof(oapvd_cdesc_t));
	DecoderDescriptor.threads = 16;
	DecoderDescriptor.ops_mem = ElectraAPVDecoderPrivate::GetOpenApvMemoryOps();
	int Result = 0;
	DecoderInstance = oapvd_create(&DecoderDescriptor, &Result);
	if (!DecoderInstance)
	{
		return Result;
	}
	Result = 0;
	oapvm_cdesc_t MetadataDescriptor;
	FMemory::Memzero(&MetadataDescriptor, sizeof(oapvm_cdesc_t));
	MetadataDescriptor.ops_mem = ElectraAPVDecoderPrivate::GetOpenApvMemoryOps();
	DecoderMetaInstance = oapvm_create(&MetadataDescriptor, &Result);
	return Result;
}

void FVideoDecoderAPVElectra::DestroyDecoder()
{
	if (DecoderMetaInstance)
	{
		oapvm_delete(DecoderMetaInstance);
		DecoderMetaInstance = nullptr;
	}
	if (DecoderInstance)
	{
		oapvd_delete(DecoderInstance);
		DecoderInstance = nullptr;
	}
}
