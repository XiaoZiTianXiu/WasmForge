// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanVideoLiveLinkSourceCustomization.h"



TSharedRef<IDetailCustomization> FMetaHumanVideoLiveLinkSourceCustomization::MakeInstance()
{
	return MakeShared<FMetaHumanVideoLiveLinkSourceCustomization>();
}

void FMetaHumanVideoLiveLinkSourceCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	constexpr bool bIsVideo = true;

	Setup(InDetailBuilder, bIsVideo);
}
