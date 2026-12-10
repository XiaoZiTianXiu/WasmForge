// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlayerCore.h"
#include "StreamTypes.h"


namespace Electra
{

	class IPlayerStreamFilter
	{
	public:
		virtual ~IPlayerStreamFilter() = default;

		virtual bool CanDecodeStream(const FStreamCodecInformation& InStreamCodecInfo) const = 0;

		virtual bool CanDecodeSubtitle(const FString& MimeType, const FString& Codec) const = 0;
	};



} // namespace Electra


