// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioDefines.h"
#include "Internationalization/Text.h"
#include "Widgets/SCompoundWidget.h"

class SAudioMeterWidget;
class SBox;

namespace UE::Audio::Insights
{
	struct FAudioMeterInfo;

	class SAudioMeterView : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SAudioMeterView)
			: _NameText(FText::GetEmpty())
			, _NameTextColor(FSlateColor(FColor::White))
#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
			, _AssetName(NAME_None)
#endif
		{}
			SLATE_ARGUMENT(FText, NameText)
			SLATE_ARGUMENT(FSlateColor, NameTextColor)
#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
			SLATE_ARGUMENT(FName, AssetName)
#endif
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<FAudioMeterInfo>& InAudioMeterInfo);

		void SetAudioMeterChannelInfo(const TSharedRef<FAudioMeterInfo>& InAudioMeterInfo);
		void SetName(const FText& InName);

	protected:
		TSharedPtr<SAudioMeterWidget> AudioMeterWidget;
		TSharedPtr<SBox> AudioMeterContainer;
		TSharedPtr<SBox> NameBox;
		FText NameText;

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
		FName AssetName;
#endif
	};
} // namespace UE::Audio::Insights
