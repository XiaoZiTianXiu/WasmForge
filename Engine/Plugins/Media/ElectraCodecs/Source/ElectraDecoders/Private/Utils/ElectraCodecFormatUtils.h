// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IElectraCodecFormatUtils.h"

class FElectraCodecFormatUtilsModularFeature : public IElectraCodecFormatUtilsModularFeature
{
public:
	static void Startup();
	static void Shutdown();

	virtual ~FElectraCodecFormatUtilsModularFeature() = default;
	bool PrepareCodecTypeFormat(Electra::FCodecTypeFormat& InOutCodecTypeFormat, const FCodecTypeFormatParams& InCodecTypeFormatParams) override;

	ELECTRADECODERS_API	static bool SetupCodecTypeFormat(Electra::FCodecTypeFormat& InOutCodecTypeFormat, const FCodecTypeFormatParams& InCodecTypeFormatParams);
	ELECTRADECODERS_API	static bool SetupCodecTypeFormat(Electra::FCodecTypeFormat& InOutCodecTypeFormat);
private:
	static FElectraCodecFormatUtilsModularFeature* Self;
};
