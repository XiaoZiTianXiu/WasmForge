// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ApvMediaTmvEncoderOptions.h"
#include "Encoder/ITmvMediaEncoder.h"

namespace UE::ApvMedia
{
	struct FApvEncoderContext;
}

/**
 * Implementation of a TMV encoder for the APV codec.
 */
class FApvMediaTmvEncoder : public ITmvMediaEncoder
{
public:
	FApvMediaTmvEncoder(const FApvMediaTmvEncoderOptions& InEncoderOptions);
	virtual ~FApvMediaTmvEncoder() override;

	//~ Begin ITmvMediaEncoder
	virtual ETmvMediaEncoderResult RequestMipInfos(
		const FTmvMediaFrameTimeInfo& InTimeInfo,
		const FTmvMediaEncoderMipInfo& InFrameInfo,
		TArray<FTmvMediaFrameMipInfo>& OutFrameMipInfo,
		FTmvMediaMessageContext* OutMessageContext) override;

	virtual ETmvMediaEncoderResult Encode(
		const FTmvMediaFrameTimeInfo& InTimeInfo,
		const FTmvMediaFrameSourceInfo& InSourceInfo,
		ITmvMediaEncoderAccessUnit& InAccessUnit,
		TArrayView<FTmvMediaEncoderMipRequest> InMipRequests,
		FTmvMediaMessageContext* OutMessageContext) override;

	virtual void SetThreadBudget(int32 InNumThreads) override;
	virtual bool GetCodecConfiguration(TConstArrayView64<uint8> InAccessUnit, FTmvMediaCodecConfiguration& OutConfiguration) const override;
	//~ End ITmvMediaEncoder

private:
	/** Copy of the Apv Encoder options for safe access in the encoding worker thread. */
	FApvMediaTmvEncoderOptions EncoderOptions;

	/** Wrapper for the OpenApv encoding related objects. Reason: the lifetime is not the same as the TmvEncoder itself. */ 
	TUniquePtr<UE::ApvMedia::FApvEncoderContext> EncoderContext;

	/** Temporary bitstream buffer for encoding. Note: encoders are already pooled, no need to pool this buffer. */
	TArray64<uint8_t> BitStreamBuffer;

	/** See SetThreadBudget. Used when EncoderOptions.NumThreads is 0. */
	int32 ThreadBudget = 0;

	/** Thread count EncoderContext was created with (0: OpenApv default). */
	int32 EncoderContextNumThreads = 0;
};