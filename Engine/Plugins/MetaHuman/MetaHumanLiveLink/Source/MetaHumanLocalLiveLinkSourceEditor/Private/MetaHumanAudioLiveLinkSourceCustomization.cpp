// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAudioLiveLinkSourceCustomization.h"



TSharedRef<IDetailCustomization> FMetaHumanAudioLiveLinkSourceCustomization::MakeInstance()
{
	return MakeShared<FMetaHumanAudioLiveLinkSourceCustomization>();
}

void FMetaHumanAudioLiveLinkSourceCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	constexpr bool bIsVideo = false;

	Setup(InDetailBuilder, bIsVideo);
}
