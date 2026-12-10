// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaMp4SampleEntry.h"

#include "Encoder/TmvMediaCodecConfiguration.h"
#include "MP4Utilities.h"
#include "Serialization/MemoryWriter.h"
#include "Templates/Function.h"

namespace UE::TmvMedia::Mp4
{
	namespace SampleEntry::Private
	{
		/** How a codec's ISOBMFF binding carries its decoder configuration record in the sample entry. */
		struct FCodecBinding
		{
			uint32 SampleEntryFormat;
			uint32 ConfigurationBoxType;
			bool bIsFullBox;
			const TCHAR* CompressorName;
		};

		const FCodecBinding* FindBinding(uint32 InSampleEntryFormat)
		{
			static const FCodecBinding Bindings[] =
			{
				// APV: https://github.com/AcademySoftwareFoundation/openapv/blob/main/readme/apv_isobmff.md
				{ MP4Utilities::MakeBoxAtom('a', 'p', 'v', '1'), MP4Utilities::MakeBoxAtom('a', 'p', 'v', 'C'), true, TEXT("APV Coding") },
			};
			for (const FCodecBinding& Binding : Bindings)
			{
				if (Binding.SampleEntryFormat == InSampleEntryFormat)
				{
					return &Binding;
				}
			}
			return nullptr;
		}

		/**
		 * Makes a box (ISO/IEC 14496-12): its size and type, then the payload InWritePayload writes in big-endian order.
		 * The buffer is allocated once, for the given payload size.
		 */
		TArray<uint8> MakeBox(uint32 InType, uint32 InPayloadSize, TFunctionRef<void(FArchive&)> InWritePayload)
		{
			constexpr uint32 BoxHeaderSize = 8;
			uint32 Size = BoxHeaderSize + InPayloadSize;

			TArray<uint8> Box;
			Box.Reserve(Size);
			FMemoryWriter Writer(Box);
			Writer.SetByteSwapping(true);	// Boxes are big-endian.
			Writer << Size << InType;
			InWritePayload(Writer);
			ensure(static_cast<uint32>(Box.Num()) == Size);
			return Box;
		}

		bool HasBox(const TArray<TArray<uint8>>& InBoxes, uint32 InType)
		{
			return InBoxes.ContainsByPredicate([InType](const TArray<uint8>& InBox)
			{
				MP4Utilities::FMP4AtomReader Reader(InBox);
				uint32 Size = 0;
				uint32 Type = 0;
				return Reader.Read(Size) && Reader.Read(Type) && Type == InType;
			});
		}
	}

	bool AppendCodecConfigurationBoxes(uint32 InSampleEntryFormat, const FTmvMediaCodecConfiguration& InConfiguration, TArray<TArray<uint8>>& InOutBoxes, FString& OutError)
	{
		using namespace SampleEntry::Private;

		const TArray<uint8>& Record = InConfiguration.DecoderConfigurationRecord;
		if (!Record.IsEmpty())
		{
			const FCodecBinding* Binding = FindBinding(InSampleEntryFormat);
			if (!Binding)
			{
				OutError = FString::Printf(TEXT("No ISOBMFF binding is known for the decoder configuration record of sample entry format '%ls'."),
					*MP4Utilities::Printable4CC(InSampleEntryFormat));
				return false;
			}
			if (!HasBox(InOutBoxes, Binding->ConfigurationBoxType))
			{
				constexpr uint32 FullBoxHeaderSize = 4;	// version, flags
				const uint32 PayloadSize = (Binding->bIsFullBox ? FullBoxHeaderSize : 0) + Record.Num();
				InOutBoxes.Add(MakeBox(Binding->ConfigurationBoxType, PayloadSize, [&Binding, &Record](FArchive& InWriter)
				{
					if (Binding->bIsFullBox)
					{
						uint32 VersionAndFlags = 0;	// version 0, flags 0
						InWriter << VersionAndFlags;
					}
					// Saving archives only read from the buffer.
					InWriter.Serialize(const_cast<uint8*>(Record.GetData()), Record.Num());
				}));
			}
		}

		// ColourInformationBox (ISO/IEC 14496-12) with an 'nclx' colour type: ITU-T H.273 code points.
		const uint32 ColrType = MP4Utilities::MakeBoxAtom('c', 'o', 'l', 'r');
		if (InConfiguration.ColorDescription.IsSet() && !HasBox(InOutBoxes, ColrType))
		{
			const FTmvMediaCodecColorDescription& Color = InConfiguration.ColorDescription.GetValue();
			constexpr uint32 NclxPayloadSize = 11;
			InOutBoxes.Add(MakeBox(ColrType, NclxPayloadSize, [&Color](FArchive& InWriter)
			{
				uint32 ColourType = MP4Utilities::MakeBoxAtom('n', 'c', 'l', 'x');
				uint16 ColourPrimaries = Color.ColorPrimaries;
				uint16 TransferCharacteristics = Color.TransferCharacteristics;
				uint16 MatrixCoefficients = Color.MatrixCoefficients;
				uint8 FullRangeFlag = Color.bFullRange ? 0x80 : 0;	// full_range_flag, reserved
				InWriter << ColourType << ColourPrimaries << TransferCharacteristics << MatrixCoefficients << FullRangeFlag;
			}));
		}
		return true;
	}

	FString GetBindingCompressorName(uint32 InSampleEntryFormat)
	{
		const SampleEntry::Private::FCodecBinding* Binding = SampleEntry::Private::FindBinding(InSampleEntryFormat);
		return Binding ? FString(Binding->CompressorName) : FString();
	}
}
