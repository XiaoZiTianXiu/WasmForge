// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Containers/Map.h"
#include "Misc/Variant.h"
#include "CodecTypeFormat.h"

class IElectraDecoder;


class IElectraCodecFactory
{
public:
	virtual ~IElectraCodecFactory() = default;

	/**
	 * Populates the provided map with decoder configuration options (see IElectraDecoderFeature).
	 * Some required options must be available through the factory prior to creating a decoder instance.
	 */
	virtual void GetConfigurationOptions(TMap<FString, FVariant>& OutOptions) const = 0;

	/**
	 * Queries whether or not this codec factory can create a decoder capable of decoding the specified format.
	 *
	 * The following FCodecTypeFormat members need to be set up
	 *	.Type
	 *  .FourCC
	 *  .RFC6381
	 *  .Properties
	 *     to the appropriate type like FVideo, FAudio, etc.
	 *
	 *  For video decoders:
	 *    Required:
	 *       .Properties.FVideo.Profile
	 *    Optional, but recommended:
	 *       .Properties.FVideo.Width
	 *       .Properties.FVideo.Height
	 *       .Properties.FVideo.FrameRate
	 *
	 * For convenience you can just set .RFC6381 and .DCR and have ElectraDecodersUtil::PrepareCodecTypeFormat()
	 * from the ElectraCodecs plugin fill in all other parameters.
	 *
	 * Additional options may be provided to specify the format more closely, which may help selecting
	 * the best suited implementation. See below.
	 *
	 * Returns 0 if not supported.
	 * If supported the return value indicates a priority value. If multiple factories are registered
	 * that claim support for the format the one with the highest priority is chosen.
	 */
	virtual int32 SupportsDecoding(TMap<FString, FVariant>& OutFormatInfo, const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) const = 0;

	/**
	 * Called to create a decoder for the given format.
	 */
	virtual TSharedPtr<IElectraDecoder, ESPMode::ThreadSafe> CreateDecoder(const Electra::FCodecTypeFormat& InCodecFormat, const TMap<FString, FVariant>& InAdditionalOptions) = 0;


	class IProviderInformation
	{
	public:
		virtual ~IProviderInformation() = default;
		/**
		 * Returns the name of the implementation, like `VideoToolbox` or similar.
		 * Could be an empty string if information is not provided.
		 */
		virtual FString GetName() const = 0;

		/**
		 * Returns a version number of the implementation.
		 * Could be an empty string if information is not provided.
		 */
		virtual FString GetVersion() const = 0;

		/**
		 * Returns implementation, which could be platform specific, or a version specific value.
		 * Could be an empty string if information is not provided.
		 */
		virtual FString GetImplementation() const = 0;

		/**
		 * Returns the name of the vendor, if the codec is provided by the OS manufacturer.
		 * Could be an empty string if information is not provided.
		 */
		virtual FString GetVendor() const = 0;
	};
	/**
	 * Returns an interface to query decoder provider information.
	 */
	virtual const IProviderInformation& GetProviderInformation() const = 0;
};

/*
	Additional decoder options

	Video decoder:

		"max_width" (uint32)
		"max_height" (uint32)
		"max_fps" (double) or "max_fps_n" (int64) and "max_fps_d" (uint32)
			The max values that are expected to be used.
			When decoding an adaptive stream the max values are the ones of the highest stream
			whereas the non-max ones are that of the current stream.

		"max_codecprofile" (FString)
			A codec profile string like `avc1.4d002a` indicating the maximum decoder profile and level
			that is expected to be handled.

		"with_alpha" (int32)
			If the video contains an alpha channel in addition to the color channel, this option
			may be set to indicate whether decoding of alpha is required (2) or optional (1).
			If not set or set to 0 no alpha channel is present.
			This option should only be set for a codec where an alpha channel is optional. If
			it is implicitly present with that codec this option should not be set.
*/
