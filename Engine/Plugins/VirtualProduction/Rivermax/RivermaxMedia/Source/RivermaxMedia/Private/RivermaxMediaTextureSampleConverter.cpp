// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxMediaTextureSampleConverter.h"

namespace UE::RivermaxMedia
{
	uint32 FRivermaxMediaTextureSampleConverter::GetConverterInfoFlags() const
	{
		if (TSharedPtr<FMediaIOCoreTextureSampleBase> ProxySampleSharedPtr = JITRProxySample.Pin())
		{
			if (ProxySampleSharedPtr->HasEncodingOverride() || ProxySampleSharedPtr->HasColorSpaceOverride())
			{
				return ConverterInfoFlags_WillCreateOutputTexture | ConverterInfoFlags_PreprocessOnly;
			}
		}
		return ConverterInfoFlags_WillCreateOutputTexture;
	}
}