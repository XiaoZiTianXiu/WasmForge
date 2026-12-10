// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

struct FTmvMediaCodecConfiguration;

namespace UE::TmvMedia::Mp4
{
	/**
	 * Appends the sample entry boxes that frame a codec configuration, as the ISOBMFF binding of the sample entry format
	 * requires (for 'apv1': an 'apvC' FullBox), then a 'colr' (nclx) box when the configuration has a color description.
	 * A box type already in OutBoxes (for example copied from a demuxed track) isn't added again.
	 * @param InSampleEntryFormat The track's sample entry format (4CC).
	 * @param InConfiguration The codec configuration.
	 * @param InOutBoxes Complete boxes (size, type, payload) of the sample entry.
	 * @param OutError Set when the function fails.
	 * @return False if the configuration has a decoder configuration record and no binding is known for the format.
	 */
	bool AppendCodecConfigurationBoxes(uint32 InSampleEntryFormat, const FTmvMediaCodecConfiguration& InConfiguration, TArray<TArray<uint8>>& InOutBoxes, FString& OutError);

	/** Returns the compressor name the ISOBMFF binding of the sample entry format requires, or an empty string. */
	FString GetBindingCompressorName(uint32 InSampleEntryFormat);
}
