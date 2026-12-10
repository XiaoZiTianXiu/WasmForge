// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Common.h"
#include "BlackmagicLib.h"
#include <vector>


namespace BlackmagicDesign
{
	namespace Private
	{
		/* VideoFormatsScanner definition
		*****************************************************************************/
		class VideoFormatsScanner
		{
		public:
			VideoFormatsScanner(int32_t InDeviceId, bool bForOutput);

			static BlackmagicDesign::BlackmagicVideoFormats::VideoFormatDescriptor GetVideoFormat(IDeckLinkDisplayMode* InBlackmagicVideoMode);

			std::vector<BlackmagicDesign::BlackmagicVideoFormats::VideoFormatDescriptor> FormatList;
		};
	}
}
