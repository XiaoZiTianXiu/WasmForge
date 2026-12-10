// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Helpers.h"

#include <vector>


namespace AJA
{
	namespace Private
	{
		/* VideoFormatsScanner definition
		*****************************************************************************/
		class VideoFormatsScanner
		{
		public:
			VideoFormatsScanner(int32_t InDeviceId);

			static AJAVideoFormats::VideoFormatDescriptor GetVideoFormat(FAJAVideoFormat InAjaVideoFormat);

			std::vector<AJAVideoFormats::VideoFormatDescriptor> FormatList;
		};
	}
}
