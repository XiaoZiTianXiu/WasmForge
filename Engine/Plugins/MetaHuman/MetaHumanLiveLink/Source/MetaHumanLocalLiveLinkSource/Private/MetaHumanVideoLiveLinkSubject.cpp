// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanVideoLiveLinkSubject.h"

#include "MetaHumanPipelineMediaPlayerUENode.h"
#include "MetaHumanPipelineMediaPlayerWMFNode.h"
#include "MetaHumanPipelineMediaPlayerWMFReaderNode.h"

#include "Async/Async.h"



TAutoConsoleVariable<FString> CVarMetaHumanLiveLinkMediaPlayer
{
	TEXT("mh.LiveLink.MediaPlayer"),
#if PLATFORM_WINDOWS
	"WMF",
	TEXT("Controls which media player is used. Options are \"WMF\", \"WMFReader\" or \"UE\""),
#else
	"UE",
	TEXT("Controls which media player is used. Options are \"UE\""),
#endif
	ECVF_Default
};

FMetaHumanVideoLiveLinkSubject::FMetaHumanVideoLiveLinkSubject(ILiveLinkClient* InLiveLinkClient, const FGuid& InSourceGuid, const FName& InSubjectName, UMetaHumanVideoLiveLinkSubjectSettings* InSettings) : FMetaHumanVideoBaseLiveLinkSubject(InLiveLinkClient, InSourceGuid, InSubjectName, InSettings)
{
	AnalyticsItems.Add(TEXT("DeviceFormat"), InSettings->MediaSourceCreateParams.VideoTrackFormatName);

	if (InSettings->MediaSourceCreateParams.VideoURL.StartsWith(UE::MetaHuman::Pipeline::FMediaPlayerNode::BundleURL))
	{
		AnalyticsItems.Add(TEXT("DeviceModel"), TEXT("MediaBundle"));

		MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerUENode>("MediaPlayerUE");
	}
	else if (InSettings->MediaSourceCreateParams.VideoURL.StartsWith(UE::MetaHuman::Pipeline::FMediaPlayerNode::MediaSourceURL))
	{
		AnalyticsItems.Add(TEXT("DeviceModel"), TEXT("MediaSource"));

		MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerUENode>("MediaPlayerUE");
	}
	else if (InSettings->MediaSourceCreateParams.VideoURL.StartsWith(UE::MetaHuman::Pipeline::FMediaPlayerNode::MediaProfileURL))
	{
		AnalyticsItems.Add(TEXT("DeviceModel"), TEXT("MediaProfile"));

		MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerUENode>("MediaPlayerUE");
	}
	else
	{
		AnalyticsItems.Add(TEXT("DeviceModel"), InSettings->MediaSourceCreateParams.VideoName);

		const FString MediaPlayerType = CVarMetaHumanLiveLinkMediaPlayer.GetValueOnAnyThread();

		if (MediaPlayerType == "UE")
		{
			MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerUENode>("MediaPlayerUE");
		}
#if PLATFORM_WINDOWS
		else if (MediaPlayerType == "WMF")
		{
			MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerWMFNode>("MediaPlayerWMF");
		}
		else if (MediaPlayerType == "WMFReader")
		{
			MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerWMFReaderNode>("MediaPlayerWMFReader");
		}
#endif
		else
		{
			UE_LOGF(LogMetaHumanLocalLiveLinkSubject, Warning, "Unknown media player option: %ls", *MediaPlayerType);

#if PLATFORM_WINDOWS
			MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerWMFNode>("MediaPlayerWMF");
#else
			MediaPlayer = MakeShared<UE::MetaHuman::Pipeline::FMediaPlayerUENode>("MediaPlayerUE");
#endif		
		}
	}

	UE_LOGF(LogMetaHumanLocalLiveLinkSubject, Display, "Using media player: %ls", *MediaPlayer->Name);

	MediaPlayer->StartTimeout = InSettings->MediaSourceCreateParams.StartTimeout;
	MediaPlayer->FormatWaitTime = InSettings->MediaSourceCreateParams.FormatWaitTime;
	MediaPlayer->SampleTimeout = InSettings->MediaSourceCreateParams.SampleTimeout;
	MediaPlayer->Play(InSettings->MediaSourceCreateParams.VideoURL, InSettings->MediaSourceCreateParams.VideoTrack, InSettings->MediaSourceCreateParams.VideoTrackFormat);

	for (UE::MetaHuman::Pipeline::FPin& Pin : MediaPlayer->Pins)
	{
		Pin.Address = MediaPlayer->Name + "." + Pin.Name;
	}
}

FMetaHumanVideoLiveLinkSubject::~FMetaHumanVideoLiveLinkSubject()
{
	// The media player must be closed from the game thread. In LLH when we delete a subject in the GUI
	// we are in the LLH ticker thread, not game thread so have to schedule a delayed close.
	// However, the media player must be closed before it can be re-opened, so for subject reloading
	// we need the close to happen immediately. Fortunately in UE we are always in the game 
	// thread and for LLH the subject reload call also happens in the game thread, even if other
	// calls to this destructor are in non-game thread. So close media player immediately if in game thread
	// (which is all UE cases and LLH subject reload) but delay close if not in game thread (other LLH
	// cases besides subject reload).

	if (IsInGameThread())
	{
		if (!MediaPlayer->Close())
		{
			UE_LOGF(LogMetaHumanLocalLiveLinkSubject, Warning, "Failed to close media player");
		}
	}
	else
	{ 
		AsyncTask(ENamedThreads::GameThread, [MediaPlayer = this->MediaPlayer]()
		{
			if (!MediaPlayer->Close())
			{
				UE_LOGF(LogMetaHumanLocalLiveLinkSubject, Warning, "Failed to close media player");
			}
		});
	}

	MediaPlayer.Reset();
}

void FMetaHumanVideoLiveLinkSubject::MediaSamplerMain()
{
	TSharedPtr<UE::MetaHuman::Pipeline::FPipelineData> PipelineData;

	MediaPlayer->bAbort = GetIsRunningPtr();

	PipelineData = MakeShared<UE::MetaHuman::Pipeline::FPipelineData>();
	if (!MediaPlayer->Start(PipelineData))
	{
		SetError(PipelineData->GetErrorNodeMessage());
		return;
	}

	int32 Frame = 0;

	while (IsRunning())
	{
		PipelineData = MakeShared<UE::MetaHuman::Pipeline::FPipelineData>();
		PipelineData->SetFrameNumber(Frame++);
		if (!MediaPlayer->Process(PipelineData))
		{
			SetError(PipelineData->GetErrorNodeMessage());
			break;
		}

		UE::MetaHuman::Pipeline::FUEImageDataType Image = PipelineData->MoveData<UE::MetaHuman::Pipeline::FUEImageDataType>(MediaPlayer->Name + ".UE Image Out");

		FVideoSample VideoSample;
		VideoSample.Width = Image.Width;
		VideoSample.Height = Image.Height;
		VideoSample.Data = MoveTemp(Image.Data);
		VideoSample.Time = PipelineData->GetData<FQualifiedFrameTime>(MediaPlayer->Name + TEXT(".UE Image Sample Time Out"));
		VideoSample.TimeSource = static_cast<ETimeSource>(PipelineData->GetData<int32>(MediaPlayer->Name + TEXT(".UE Image Sample Time Source Out")));
		VideoSample.NumDropped = PipelineData->GetData<int32>(MediaPlayer->Name + ".Dropped Frame Count Out");

		AddVideoSample(MoveTemp(VideoSample));
	}

	PipelineData = MakeShared<UE::MetaHuman::Pipeline::FPipelineData>();
	if (!MediaPlayer->End(PipelineData))
	{
		SetError(PipelineData->GetErrorNodeMessage());
		return;
	}
}
