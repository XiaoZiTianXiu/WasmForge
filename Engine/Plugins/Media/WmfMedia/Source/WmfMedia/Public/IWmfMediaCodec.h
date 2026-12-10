// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "guiddef.h"

#include "Microsoft/COMPointer.h"

struct IMFTopologyNode;
struct IMFTransform;

class IWmfMediaCodec
{
public:
	virtual ~IWmfMediaCodec() = default;
	virtual bool IsCodecSupported(const GUID& InMajorType, const GUID& InSubType) const { return false; }
	virtual bool SetVideoFormat(const GUID& InSubType, GUID& OutVideoFormat) const { return false;  }
	virtual bool SetupDecoder(
		const GUID& InMajorType,
		const GUID& InSubType,
		TComPtr<IMFTopologyNode>& InDecoderNode,
		TComPtr<IMFTransform>& InTransform)
	{
		return false;
	}
	virtual bool IsHardwareAccelerated() const { return false; }
};
