// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "HAL/Platform.h"

struct FTmvMediaCodecConfiguration;

namespace UE::ApvMedia
{
	/**
	 * Describes an APV stream from one of its encoded access units: the APVDecoderConfigurationRecord of the APV ISOBMFF
	 * binding (https://github.com/AcademySoftwareFoundation/openapv/blob/main/readme/apv_isobmff.md), with one
	 * configuration entry per PBU type and one frame info per distinct frame header, and the primary frame's color
	 * description when it has one.
	 * @param InAccessUnit The access unit, starting with its 4-byte size (raw_bitstream_access_unit).
	 * @param OutConfiguration Reset, then filled with the record and the color description.
	 * @return False if the access unit couldn't be parsed or has no frame.
	 */
	bool MakeDecoderConfiguration(TConstArrayView64<uint8> InAccessUnit, FTmvMediaCodecConfiguration& OutConfiguration);
}
