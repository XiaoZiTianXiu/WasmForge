// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanAudioBaseLiveLinkSubject.h"
#include "MetaHumanAudioLiveLinkSubjectSettings.h"
#include "MetaHumanPipelineMediaPlayerNode.h"



class METAHUMANLOCALLIVELINKSOURCE_API FMetaHumanAudioLiveLinkSubject : public FMetaHumanAudioBaseLiveLinkSubject
{
public:

	FMetaHumanAudioLiveLinkSubject(ILiveLinkClient* InLiveLinkClient, const FGuid& InSourceGuid, const FName& InSubjectName, UMetaHumanAudioLiveLinkSubjectSettings* InSettings);
	virtual ~FMetaHumanAudioLiveLinkSubject();

protected:

	virtual void MediaSamplerMain() override;

private:

	TSharedPtr<UE::MetaHuman::Pipeline::FMediaPlayerNode> MediaPlayer;
};