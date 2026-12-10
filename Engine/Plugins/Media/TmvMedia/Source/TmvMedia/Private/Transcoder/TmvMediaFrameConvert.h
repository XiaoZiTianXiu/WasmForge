// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FTmvMediaFrameMipBuffer;

namespace UE::TmvMedia::FrameConverter
{
	/**
	 * Top level mip buffer conversion function.
	 * This still under construction. Not all possible conversions are supported and
	 * this also combines with the gpu conversion the frame producer can do prior to this.
	 * The minimum support has been done for use cases and optimized up to "good enough" (not realtime) speed i.e. up to
	 * a point where the cpu encoder is the main bottleneck.
	 */
	bool Convert(FTmvMediaFrameMipBuffer* InMipBuffer, FTmvMediaFrameMipBuffer* OutMipBuffer);
}
