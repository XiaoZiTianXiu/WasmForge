// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ApvCommon.h"
#include "ApvDecoder.h"

class FTmvMediaMessageContext;
struct FApvMediaTmvEncoderOptions;
struct FTmvMediaEncoderMipInfo;
struct FTmvMediaFrameTimeInfo;

namespace UE::ApvMedia
{
	/**
	 * Utility wrapper for OpenApv Encoder context.
	 */
	struct FApvEncoderContext
	{
		/**
		 * Construct the OpenApv encoder context.
		 * @param InOptions Encoder options (user specified)
		 * @param InMipInfo Primary Mip (mip 0) descriptor
		 * @param InTimeInfo Only Time info's frame rate is used as a hint for bit rate calculations.
		 * @param OutMessageContext Optional message context for the given operation.
		 * @remark Sequence's frame rate can't be stored by OpenApv frame header (not supported). 
		 */
		FApvEncoderContext(
			const FApvMediaTmvEncoderOptions& InOptions,
			const FTmvMediaEncoderMipInfo& InMipInfo,
			const FTmvMediaFrameTimeInfo& InTimeInfo,
			FTmvMediaMessageContext* OutMessageContext);

		// Non-copiable
		FApvEncoderContext(const FApvEncoderContext& InOther) = delete;
		FApvEncoderContext& operator=(const FApvEncoderContext& InOther) = delete;
		
		~FApvEncoderContext();

		/** returns true if the context is valid. */
		bool IsValid() const
		{
			return eid != nullptr && mid != nullptr;
		}

		/** OpenApv encoder context */
		oapve_t eid = nullptr;

		/** OpenApv metadata container */
		oapvm_t mid = nullptr;

		/** Size of the bitstream buffer an access unit needs: its worst case, capped by UApvMediaSettings::MaxEncoderBitStreamBufferSize. */
		int32 MaxBitStreamBytes = 0;
		
		/** Contains the frame buffers the encoder will read from. */
		FApvFrames Frames;
	};
}