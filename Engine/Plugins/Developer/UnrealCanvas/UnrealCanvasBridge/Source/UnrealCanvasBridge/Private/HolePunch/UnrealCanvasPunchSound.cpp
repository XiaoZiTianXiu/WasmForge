// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HolePunch/UnrealCanvasPunchSound.h"

#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "MediaSoundComponent.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchSound, Log, All);

namespace UnrealCanvasPunchSound
{
	/** Envelope following costs a little per sample, so only tests turn it on. Read when a sound attaches. */
	static TAutoConsoleVariable<bool> CVarSoundEnvelope(
		TEXT("UnrealCanvas.HolePunch.SoundEnvelope"), false,
		TEXT("Follow the loudness of the punch's sound and log each onset against the picture, for tests."));

	/** The Canvas port's key (UnrealCanvasMediaSound): one setting for every video in the editor. */
	static const TCHAR* ConfigSection = TEXT("UnrealCanvas.Media");
	static const TCHAR* ConfigKey = TEXT("bMuted");

	bool IsMuted()
	{
		// Sound on until someone mutes it: a clip with sound is heard without looking for a toggle, and an
		// older web build that has none still plays it.
		bool bMuted = false;
		if (GConfig != nullptr)
		{
			GConfig->GetBool(ConfigSection, ConfigKey, bMuted, GEditorPerProjectIni);
		}
		return bMuted;
	}

	void SetMuted(const bool bMuted)
	{
		if (GConfig != nullptr)
		{
			GConfig->SetBool(ConfigSection, ConfigKey, bMuted, GEditorPerProjectIni);
			GConfig->Flush(/*bRemoveFromCache*/ false, GEditorPerProjectIni);
		}
	}

	static FAutoConsoleCommand MuteCommand(
		TEXT("UnrealCanvas.HolePunch.Mute"),
		TEXT("Mute (1) or unmute (0) Unreal Canvas's video, as the speaker toggle does. For tests."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			SetMuted(Args.IsEmpty() || Args[0] != TEXT("0"));
		}));
}

FUnrealCanvasPunchSound::FUnrealCanvasPunchSound() = default;

FUnrealCanvasPunchSound::~FUnrealCanvasPunchSound()
{
	Detach();
}

void FUnrealCanvasPunchSound::Attach(UMediaPlayer* InPlayer)
{
	Detach();
	if (InPlayer == nullptr || GEngine == nullptr || !GEngine->UseSound())
	{
		return;
	}

	Component.Reset(NewObject<UMediaSoundComponent>(GetTransientPackage(), NAME_None, RF_Transient));
	Component->bIsUISound = true;
	Component->bIsPreviewSound = true;
	Component->SetMediaPlayer(InPlayer);
	Component->Initialize();
	if (UnrealCanvasPunchSound::CVarSoundEnvelope.GetValueOnGameThread())
	{
		Component->SetEnableEnvelopeFollowing(true);
		Component->SetEnvelopeFollowingsettings(1, 30);
	}
	Player = InPlayer;
	bStarted = false;
	AppliedVolume = -1.f;
}

void FUnrealCanvasPunchSound::Detach()
{
	if (!Component.IsValid())
	{
		return;
	}
	Component->Stop();
	Component->SetMediaPlayer(nullptr);
	Component->UpdatePlayer();
	Component.Reset();
	Player.Reset();
	bStarted = false;
}

void FUnrealCanvasPunchSound::Tick(const bool bAudible, const float Volume)
{
	if (!Component.IsValid())
	{
		return;
	}
	Component->UpdatePlayer();

	const UMediaPlayer* Live = Player.Get();
	const bool bWantStarted = Live != nullptr && Live->IsPlaying();
	if (bWantStarted != bStarted)
	{
		bWantStarted ? Component->Start() : Component->Stop();
		bStarted = bWantStarted;
	}

	const float Heard = bAudible ? Volume : 0.f;
	if (Heard != AppliedVolume)
	{
		Component->SetVolumeMultiplier(Heard);
		AppliedVolume = Heard;
	}
}

float FUnrealCanvasPunchSound::GetEnvelope() const
{
	return Component.IsValid() ? Component->GetEnvelopeValue() : 0.f;
}

namespace UnrealCanvasPunchSoundCompanionDefs
{
	/** How long a started sound may take to run before the picture starts without it. */
	static constexpr double StartTimeoutSeconds = 1.5;

	/** Starts that time out in a row before the picture stops waiting for the sound, so a sound that keeps
	 *  failing does not freeze every play and seek. It is still started each time, and joins when it runs. */
	static constexpr int32 MaxHeldStarts = 2;


	/** Beyond this the picture seeks to the sound instead of changing speed. A TMV seeks in a few
	 *  milliseconds, so a seek is the quicker fix for anything the eye could catch. */
	static constexpr double SeekDriftSeconds = 0.1;

	/** The picture's speed while it catches up or waits: a 5% change is not visible, and closes a frame of
	 *  drift in under a second. */
	static constexpr float CatchUpRate = 1.05f;
	static constexpr float WaitRate = 0.95f;

	/** How long the paused picture must stay put before the sound player moves there. */
	static constexpr double SettleSeconds = 0.25;

	/** A running sound whose time stops moving this long (a stall, a sound track shorter than the picture)
	 *  steers nothing: the picture goes on at its own speed until the sound moves again. */
	static constexpr double StallSeconds = 0.25;

	/** Left alone this long after a seek, and until the seek lands (up to the longer limit): the picture
	 *  reports the old frame's time until the new one arrives. */
	static constexpr double PictureSeekSettleSeconds = 0.2;
	static constexpr double PictureSeekLandSeconds = 1.0;

	/** Nothing is corrected this close to either player's loop point. The source and its TMV rarely have
	 *  quite the same length, so they wrap at slightly different moments. */
	static constexpr double LoopMarginSeconds = 0.2;

	/** Follow: a sound moved to the picture is left this long to land before its drift is read again. A
	 *  source seeks far slower than a TMV, and until it lands the sound reports its old time. */
	static constexpr double FollowSeekLandSeconds = 1.0;
}

FUnrealCanvasPunchSoundCompanion::FUnrealCanvasPunchSoundCompanion() = default;

FUnrealCanvasPunchSoundCompanion::~FUnrealCanvasPunchSoundCompanion()
{
	Close();
}

void FUnrealCanvasPunchSoundCompanion::Open(const FString& InSourcePath, const TArray<FName>& InPlayers)
{
	Reset();
	if (GEngine == nullptr || !GEngine->UseSound())
	{
		bNoSound = true;
		return;
	}
	SourcePath = InSourcePath;
	Players = InPlayers;
	if (Players.IsEmpty())
	{
		Players.Add(NAME_None);
	}
	NextPlayer = 0;
	Player.Reset(NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient));
	Player->PlayOnOpen = false;
	Sound = MakeUnique<FUnrealCanvasPunchSound>();
	Sound->Attach(Player.Get());
	if (!OpenNextPlayer())
	{
		UE_LOGF(LogUnrealCanvasPunchSound, Warning, "punch sound: no player could play the sound of %ls", *SourcePath);
		bNoSound = true;
		Close();
	}
}

bool FUnrealCanvasPunchSoundCompanion::OpenNextPlayer()
{
	while (NextPlayer < Players.Num())
	{
		// Closed first: a player that opened and then failed still holds the file.
		Player->Close();
		Player->SetDesiredPlayerName(Players[NextPlayer++]);
		if (Player->OpenFile(SourcePath))
		{
			Player->SetLooping(true);
			bVideoOff = false;
			return true;
		}
	}
	return false;
}

void FUnrealCanvasPunchSoundCompanion::Adopt(TStrongObjectPtr<UMediaPlayer>&& SourcePlayer, TUniquePtr<FUnrealCanvasPunchSound>&& SourceSound)
{
	Reset();
	Player = MoveTemp(SourcePlayer);
	Sound = MoveTemp(SourceSound);
	bWasReady = Player.IsValid() && Player->IsReady();
	// No sound component (an editor without sound): nothing is rendered, so there is nothing to follow.
	if (!Sound.IsValid() || !Sound->IsAttached())
	{
		bNoSound = true;
	}
	// Playing already, so the sound carries on and the picture joins it once the TMV is open.
	if (Player.IsValid() && Player->IsPlaying())
	{
		Phase = EPhase::Starting;
		bStartIssued = true;
		bAdopted = true;
		bAdoptArmed = false;
	}
}

void FUnrealCanvasPunchSoundCompanion::Close()
{
	Sound.Reset();
	if (Player.IsValid())
	{
		Player->Close();
	}
	Player.Reset();
	Players.Reset();
	NextPlayer = 0;
	bWasReady = false;
	Phase = EPhase::Idle;
	bVideoOff = false;
	bOwesPicturePlay = false;
	bStartIssued = false;
	bAdopted = false;
	LastRenderedTicks = -1;
	StillPictureTicks = -1;
	PositionedAtTicks = -1;
}

void FUnrealCanvasPunchSoundCompanion::Reset()
{
	Close();
	SourcePath.Reset();
	bNoSound = false;
	bNoSoundTrack = false;
	FailedStarts = 0;
	bStartSeeked = false;
	bStartFlushed = false;
	bLastWantsPlaying = false;
	StartDeadline = 0.0;
	StartFromTicks = 0;
	StartSnapshotTicks = -1;
	bAdoptArmed = false;
	LastAdvanceAt = 0.0;
	LastPictureSeekAt = 0.0;
	LastFollowSeekAt = 0.0;
	StillSince = 0.0;
}

void FUnrealCanvasPunchSoundCompanion::TickSound(const bool bAudible, const float Volume)
{
	if (!Player.IsValid() || bNoSound)
	{
		return;
	}
	// A player that turns the file down hands it to the next. A failure after it played, or with none left
	// to try, is the end of the sound. Not closed here: Tick hands the picture back first, and closing
	// forgets what it held.
	if (Player->HasError())
	{
		if (bWasReady || !OpenNextPlayer())
		{
			UE_LOGF(LogUnrealCanvasPunchSound, Warning, "punch sound: no player could play the sound of %ls", *SourcePath);
			bNoSound = true;
			if (Player->IsPlaying())
			{
				Player->Pause();
			}
		}
		return;
	}
	if (Player->IsReady())
	{
		bWasReady = true;
	}
	// Its pictures go nowhere, so it does not decode them.
	if (!bVideoOff && Player->IsReady() && Player->GetNumTracks(EMediaPlayerTrack::Video) > 0)
	{
		Player->SelectTrack(EMediaPlayerTrack::Video, INDEX_NONE);
		bVideoOff = true;
	}
	if (Sound.IsValid())
	{
		Sound->Tick(bAudible, Volume);
	}
}

void FUnrealCanvasPunchSoundCompanion::Follow(const UMediaPlayer& Picture, const bool bWantsPlaying, const bool bAudible, const float Volume)
{
	using namespace UnrealCanvasPunchSoundCompanionDefs;

	if (!Player.IsValid())
	{
		return;
	}
	TickSound(bAudible, Volume);

	// A source with no sound needs no companion.
	if (Player.IsValid() && Player->IsReady() && Player->GetDuration().GetTicks() > 0
		&& Player->GetNumTracks(EMediaPlayerTrack::Audio) == 0)
	{
		bNoSound = true;
		bNoSoundTrack = true;
	}
	if (!Player.IsValid() || bNoSound)
	{
		Close();
		return;
	}

	if (!bWantsPlaying || !bAudible || !Picture.IsPlaying())
	{
		if (Player->IsPlaying())
		{
			Player->Pause();
		}
		return;
	}
	if (!Player->IsReady())
	{
		return;
	}

	const double Now = FPlatformTime::Seconds();
	const int64 PictureTicks = Picture.GetTime().GetTicks();
	if (!Player->IsPlaying())
	{
		Player->Seek(FTimespan(PictureTicks));
		Player->Play();
		LastFollowSeekAt = Now;
		return;
	}
	const int64 SoundTicks = RenderedTicks();
	if (SoundTicks >= 0 && Now - LastFollowSeekAt > FollowSeekLandSeconds
		&& FMath::Abs(SoundTicks - PictureTicks) > FTimespan::FromSeconds(SeekDriftSeconds).GetTicks())
	{
		UE_LOGF(LogUnrealCanvasPunchSound, Verbose, "punch sound moved from %.3fs to the picture at %.3fs",
			FTimespan(SoundTicks).GetTotalSeconds(), FTimespan(PictureTicks).GetTotalSeconds());
		Player->Seek(FTimespan(PictureTicks));
		LastFollowSeekAt = Now;
	}
}

void FUnrealCanvasPunchSoundCompanion::NoteSeek()
{
	PositionedAtTicks = -1;
	// The restore after a swap to the TMV seeks the picture to where the swap began, before this first ticks,
	// and the adopted sound has played on since. That seek is left alone. Any later one is the user's.
	if (Phase == EPhase::Starting && bAdopted && !bAdoptArmed)
	{
		return;
	}
	Phase = EPhase::Idle;
	bAdopted = false;
	// The old position's sound stops now, rather than play on under the held picture until the seek lands.
	if (Player.IsValid() && Player->IsPlaying())
	{
		Player->Pause();
	}
}

void FUnrealCanvasPunchSoundCompanion::Pause()
{
	if (Player.IsValid() && Player->IsPlaying())
	{
		Player->Pause();
	}
	Phase = EPhase::Idle;
	bAdopted = false;
}

bool FUnrealCanvasPunchSoundCompanion::HoldsStarts() const
{
	return bAdopted || FailedStarts < UnrealCanvasPunchSoundCompanionDefs::MaxHeldStarts;
}

bool FUnrealCanvasPunchSoundCompanion::Leads() const
{
	return Player.IsValid() && !bNoSound && Phase != EPhase::Alone && HoldsStarts();
}

bool FUnrealCanvasPunchSoundCompanion::IsHoldingPicture() const
{
	return (Phase == EPhase::Starting && HoldsStarts()) || bOwesPicturePlay;
}

int64 FUnrealCanvasPunchSoundCompanion::RenderedTicks() const
{
	if (!Player.IsValid())
	{
		return -1;
	}
	// The sound being heard: the last sample the sound component rendered. The player's own time is ahead of
	// it by its queue of decoded audio (about 150 ms), and following that would put the picture early.
	const FTimespan Rendered = Player->GetPlayerFacade()->GetLastAudioRenderedSampleTime();
	return Rendered >= FTimespan::Zero() ? Rendered.GetTicks() : -1;
}

FTimespan FUnrealCanvasPunchSoundCompanion::GetSoundTime() const
{
	const int64 Rendered = RenderedTicks();
	return Rendered >= 0 ? FTimespan(Rendered) : (Player.IsValid() ? Player->GetTime() : FTimespan::Zero());
}

bool FUnrealCanvasPunchSoundCompanion::HasSoundTrack() const
{
	return Player.IsValid() && Player->IsReady() && Player->GetNumTracks(EMediaPlayerTrack::Audio) > 0;
}

float FUnrealCanvasPunchSoundCompanion::GetEnvelope() const
{
	return Sound.IsValid() ? Sound->GetEnvelope() : 0.f;
}

void FUnrealCanvasPunchSoundCompanion::ReleasePicture(UMediaPlayer& Picture, const bool bWantsPlaying)
{
	if (bWantsPlaying && bOwesPicturePlay && !Picture.IsPlaying())
	{
		Picture.Play();
	}
	if (bWantsPlaying && Phase == EPhase::Running && Picture.GetRate() != 1.f)
	{
		Picture.SetRate(1.f);
	}
	bOwesPicturePlay = false;
}

void FUnrealCanvasPunchSoundCompanion::Tick(UMediaPlayer& Picture, const bool bWantsPlaying, const bool bAudible, const float PictureFps,
	const int64 IntendedTicks)
{
	using namespace UnrealCanvasPunchSoundCompanionDefs;

	if (!Player.IsValid())
	{
		return;
	}

	// The viewer does not play the picture while the sound leads, so a play asked for is this one's to start.
	if (bWantsPlaying && !bLastWantsPlaying)
	{
		bOwesPicturePlay = true;
	}
	bLastWantsPlaying = bWantsPlaying;

	TickSound(bAudible);

	// A source with no sound needs no companion.
	if (Player.IsValid() && Player->IsReady() && Player->GetDuration().GetTicks() > 0
		&& Player->GetNumTracks(EMediaPlayerTrack::Audio) == 0)
	{
		bNoSound = true;
		bNoSoundTrack = true;
	}
	if (!Player.IsValid() || bNoSound)
	{
		ReleasePicture(Picture, bWantsPlaying);
		Close();
		return;
	}

	// Only ever asked of a picture that should be playing: a rate on a paused player starts it.
	auto SetPictureRate = [&Picture](const float Rate)
	{
		if (Picture.GetRate() != Rate)
		{
			Picture.SetRate(Rate);
		}
	};
	const int64 PictureDuration = Picture.GetDuration().GetTicks();
	const int64 FrameTicks = PictureFps > 0.f
		? static_cast<int64>(ETimespan::TicksPerSecond / PictureFps)
		: ETimespan::TicksPerSecond / 30;
	// ImgMedia refuses a seek at or past its end, and the source's sound can run a little longer.
	auto SeekPicture = [&Picture, PictureDuration, FrameTicks, this](const int64 Ticks, const double Now)
	{
		const FTimespan Target(PictureDuration > FrameTicks ? FMath::Clamp<int64>(Ticks, 0, PictureDuration - FrameTicks) : Ticks);
		UE_LOGF(LogUnrealCanvasPunchSound, Verbose, "punch sound moved the picture from %.3fs to %.3fs", Picture.GetTime().GetTotalSeconds(), Target.GetTotalSeconds());
		Picture.Seek(Target);
		LastPictureSeekAt = Now;
	};

	const int64 PictureTicks = Picture.GetTime().GetTicks();
	const double Now = FPlatformTime::Seconds();

	// Not heard: the picture runs on its own, at its own speed.
	if (!bAudible)
	{
		ReleasePicture(Picture, bWantsPlaying);
		Phase = EPhase::Idle;
		bAdopted = false;
		if (Player->IsPlaying())
		{
			Player->Pause();
		}
		return;
	}

	if (!bWantsPlaying)
	{
		Phase = EPhase::Idle;
		bAdopted = false;
		bOwesPicturePlay = false;
		if (Player->IsPlaying())
		{
			Player->Pause();
		}
		// Moved to the playhead once it settles, so the next play starts at once.
		if (IntendedTicks != StillPictureTicks)
		{
			StillPictureTicks = IntendedTicks;
			StillSince = Now;
		}
		else if (PositionedAtTicks != IntendedTicks && Now - StillSince >= SettleSeconds && Player->IsReady())
		{
			Player->Seek(FTimespan(IntendedTicks));
			PositionedAtTicks = IntendedTicks;
		}
		return;
	}

	if (Phase == EPhase::Alone)
	{
		return;
	}

	// Running but the picture stopped (paused and played again between two ticks): start again, sound first.
	if (Phase == EPhase::Running && !Picture.IsPlaying())
	{
		Phase = EPhase::Idle;
	}

	if (Phase == EPhase::Idle)
	{
		// Sound first, from the playhead; the picture holds its frame until the sound runs.
		StartFromTicks = IntendedTicks;
		StartDeadline = Now + StartTimeoutSeconds;
		bStartIssued = false;
		Phase = EPhase::Starting;
	}

	const int64 SoundTicks = RenderedTicks();

	if (Phase == EPhase::Starting)
	{
		if (HoldsStarts())
		{
			if (Picture.IsPlaying())
			{
				Picture.Pause();
			}
			bOwesPicturePlay = true;
		}
		else
		{
			// The sound has kept failing to start: the picture goes now, and the sound joins it when it runs.
			ReleasePicture(Picture, bWantsPlaying);
		}
		if (bAdopted && !bAdoptArmed)
		{
			StartDeadline = Now + StartTimeoutSeconds;
			StartSnapshotTicks = SoundTicks;
			bAdoptArmed = true;
		}
		if (!bStartIssued && Player->IsReady())
		{
			bStartSeeked = PositionedAtTicks != StartFromTicks && FMath::Abs(Player->GetTime().GetTicks() - StartFromTicks) > FrameTicks;
			if (bStartSeeked)
			{
				Player->Seek(FTimespan(StartFromTicks));
			}
			PositionedAtTicks = -1;
			Player->Play();
			bStartIssued = true;
			StartSnapshotTicks = SoundTicks;
			bStartFlushed = SoundTicks < 0;
		}
		else if (bStartIssued && SoundTicks < 0)
		{
			bStartFlushed = true;
		}

		// Running once the sound's time moves. A fresh start must also be past where it started (or past the
		// loop point, from the last moments of the clip), and after a seek, the old position must be gone:
		// flushed, or the sound is before where it was (a seek back that landed).
		bool bSoundRunning = bStartIssued && Player->IsPlaying() && SoundTicks >= 0 && SoundTicks != StartSnapshotTicks;
		if (bSoundRunning && !bAdopted)
		{
			int64 Ahead = SoundTicks - StartFromTicks;
			const int64 SoundDuration = Player->GetDuration().GetTicks();
			if (Ahead < 0 && SoundDuration > 0)
			{
				Ahead += SoundDuration;
			}
			const bool bLanded = !bStartSeeked || bStartFlushed || SoundTicks < StartSnapshotTicks;
			bSoundRunning = bLanded && Ahead > 0 && Ahead <= FTimespan::FromSeconds(StartTimeoutSeconds).GetTicks();
		}
		if (bSoundRunning)
		{
			// After a start that did not hold the picture, this steps it back by however long the sound took.
			if (FMath::Abs(SoundTicks - PictureTicks) > FrameTicks / 2)
			{
				SeekPicture(SoundTicks, Now);
			}
			Picture.Play();
			SetPictureRate(1.f);
			bOwesPicturePlay = false;
			bAdopted = false;
			FailedStarts = 0;
			LastRenderedTicks = SoundTicks;
			LastAdvanceAt = Now;
			Phase = EPhase::Running;
		}
		else if (Now > StartDeadline)
		{
			// The sound would not start. The picture plays without it rather than wait, or be pulled to
			// wherever a stuck sound player is. The next play tries again: a slow start is not a verdict.
			++FailedStarts;
			UE_LOGF(LogUnrealCanvasPunchSound, Warning, "punch sound did not start within %.1fs (%d in a row), playing without it", StartTimeoutSeconds, FailedStarts);
			Player->Pause();
			ReleasePicture(Picture, bWantsPlaying);
			Phase = EPhase::Alone;
			bAdopted = false;
		}
		return;
	}

	// Running: the picture follows the sound.
	if (!Player->IsPlaying())
	{
		Player->Play();
	}
	if (SoundTicks != LastRenderedTicks)
	{
		LastRenderedTicks = SoundTicks;
		LastAdvanceAt = Now;
	}
	if (SoundTicks < 0 || Now - LastAdvanceAt > StallSeconds)
	{
		SetPictureRate(1.f);
		return;
	}
	const int64 LoopMargin = FTimespan::FromSeconds(LoopMarginSeconds).GetTicks();
	auto NearLoop = [LoopMargin](const int64 Ticks, const int64 Duration)
	{
		return Duration > 0 && (Ticks < LoopMargin || Ticks > Duration - LoopMargin);
	};
	const double SinceSeek = Now - LastPictureSeekAt;
	const bool bPictureSeeking = SinceSeek < PictureSeekSettleSeconds
		|| (SinceSeek < PictureSeekLandSeconds && Picture.GetPlayerFacade()->IsSeeking());
	if (bPictureSeeking || NearLoop(PictureTicks, PictureDuration) || NearLoop(SoundTicks, Player->GetDuration().GetTicks()))
	{
		return;
	}

	// Wrapped, so the two looping at slightly different moments is not read as a clip's length of drift.
	int64 Drift = PictureTicks - SoundTicks;
	if (PictureDuration > 0)
	{
		if (Drift > PictureDuration / 2)
		{
			Drift -= PictureDuration;
		}
		else if (Drift < -PictureDuration / 2)
		{
			Drift += PictureDuration;
		}
	}
	if (FMath::Abs(Drift) > FTimespan::FromSeconds(SeekDriftSeconds).GetTicks())
	{
		SeekPicture(SoundTicks, Now);
		SetPictureRate(1.f);
	}
	else if (Drift > FrameTicks)
	{
		SetPictureRate(WaitRate);
	}
	else if (Drift < -FrameTicks)
	{
		SetPictureRate(CatchUpRate);
	}
	else if (FMath::Abs(Drift) < FrameTicks / 2)
	{
		SetPictureRate(1.f);
	}
}
