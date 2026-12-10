// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Media/UnrealCanvasMediaJobs.h"

#include "Algo/Find.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/TmvMediaImageEncoderOptions.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "ITmvMediaModule.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Transcoder/ITmvMediaTranscodeJobRunner.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"

#if PLATFORM_WINDOWS
#include "TmvMediaWmfAudioReader.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasMediaJobs, Log, All);

namespace UE::UnrealCanvasBridge::Media
{
	namespace MediaJobs
	{
		/** How long a finished job's status stays readable. */
		constexpr double FinishedEntryLifetimeSeconds = 600.0;

		/**
		 * A trim this short reads exactly one frame, the one on screen at the trim start: the producer stops after the
		 * first frame it renders, and drops anything later.
		 */
		constexpr double SingleFrameSeconds = 0.001;

		bool IsImageExtension(const FString& InExtension)
		{
			return InExtension == TEXT("png") || InExtension == TEXT("jpg") || InExtension == TEXT("jpeg") || InExtension == TEXT("bmp") || InExtension == TEXT("tga");
		}

		ETmvMediaImageEncoderFormat GetImageFormat(const FString& InExtension)
		{
			if (InExtension == TEXT("jpg") || InExtension == TEXT("jpeg"))
			{
				return ETmvMediaImageEncoderFormat::Jpeg;
			}
			if (InExtension == TEXT("bmp"))
			{
				return ETmvMediaImageEncoderFormat::Bmp;
			}
			if (InExtension == TEXT("tga"))
			{
				return ETmvMediaImageEncoderFormat::Tga;
			}
			return ETmvMediaImageEncoderFormat::Png;
		}

		/** Splits "frame_%06d.png" into "frame_", 6 and ".png". */
		bool SplitPattern(const FString& InPattern, FString& OutPrefix, int32& OutPadding, FString& OutSuffix)
		{
			int32 TokenStart = INDEX_NONE;
			if (!InPattern.FindChar(TEXT('%'), TokenStart))
			{
				return false;
			}
			int32 TokenEnd = TokenStart + 1;
			while (TokenEnd < InPattern.Len() && FChar::IsDigit(InPattern[TokenEnd]))
			{
				++TokenEnd;
			}
			if (TokenEnd >= InPattern.Len() || InPattern[TokenEnd] != TEXT('d'))
			{
				return false;
			}
			OutPrefix = InPattern.Left(TokenStart);
			OutPadding = TokenEnd > TokenStart + 1 ? FCString::Atoi(*InPattern.Mid(TokenStart + 1, TokenEnd - TokenStart - 1)) : 0;
			OutSuffix = InPattern.Mid(TokenEnd + 1);
			return !OutSuffix.Contains(TEXT("%")) && !OutPrefix.Contains(TEXT("/")) && !OutPrefix.Contains(TEXT("\\"));
		}

		/** Largest pixel coordinate or size a plan may carry: past any frame, and well inside int32. */
		constexpr double MaxPlanPixels = 1 << 20;

		bool ReadPixels(const FJsonObject& InObject, const TCHAR* InField, int32& OutValue)
		{
			double Value = 0.0;
			if (!InObject.TryGetNumberField(InField, Value) || !(Value >= 0.0 && Value <= MaxPlanPixels))
			{
				return false;
			}
			OutValue = static_cast<int32>(Value);
			return true;
		}

		/** InDefaultBackground applies when the plan names none: black under a picture, transparent for an overlay. */
		bool ReadTransform(const FJsonObject& InPlan, FTmvMediaTranscodeTransform& OutTransform, const TCHAR* InDefaultBackground, FString& OutError)
		{
			const TSharedPtr<FJsonObject>* Crop = nullptr;
			if (!InPlan.TryGetObjectField(TEXT("crop"), Crop) || !Crop || !Crop->IsValid())
			{
				OutError = TEXT("transform.crop is required.");
				return false;
			}
			if (!ReadPixels(**Crop, TEXT("x"), OutTransform.CropOrigin.X) || !ReadPixels(**Crop, TEXT("y"), OutTransform.CropOrigin.Y)
				|| !ReadPixels(**Crop, TEXT("w"), OutTransform.CropSize.X) || !ReadPixels(**Crop, TEXT("h"), OutTransform.CropSize.Y)
				|| !ReadPixels(InPlan, TEXT("layerWidth"), OutTransform.LayerSize.X) || !ReadPixels(InPlan, TEXT("layerHeight"), OutTransform.LayerSize.Y)
				|| !ReadPixels(InPlan, TEXT("canvasWidth"), OutTransform.CanvasSize.X) || !ReadPixels(InPlan, TEXT("canvasHeight"), OutTransform.CanvasSize.Y))
			{
				OutError = FString::Printf(TEXT("The transform's crop, layer and canvas need pixel numbers from 0 to %d."), static_cast<int32>(MaxPlanPixels));
				return false;
			}
			InPlan.TryGetBoolField(TEXT("flipH"), OutTransform.bFlipHorizontal);
			InPlan.TryGetBoolField(TEXT("flipV"), OutTransform.bFlipVertical);
			InPlan.TryGetNumberField(TEXT("rotateDeg"), OutTransform.RotationDegrees);
			InPlan.TryGetNumberField(TEXT("offsetX"), OutTransform.Offset.X);
			InPlan.TryGetNumberField(TEXT("offsetY"), OutTransform.Offset.Y);

			FString Background = InDefaultBackground;
			InPlan.TryGetStringField(TEXT("background"), Background);
			if (Background == TEXT("black"))
			{
				OutTransform.BackgroundColor = FLinearColor::Black;
			}
			else if (Background == TEXT("white"))
			{
				OutTransform.BackgroundColor = FLinearColor::White;
			}
			else if (Background == TEXT("transparent"))
			{
				OutTransform.BackgroundColor = FLinearColor::Transparent;
			}
			else
			{
				OutError = FString::Printf(TEXT("Unknown transform background \"%s\"."), *Background);
				return false;
			}

			if (OutTransform.CropSize.X <= 0 || OutTransform.CropSize.Y <= 0 || OutTransform.LayerSize.X <= 0 || OutTransform.LayerSize.Y <= 0
				|| OutTransform.CanvasSize.X <= 0 || OutTransform.CanvasSize.Y <= 0)
			{
				OutError = TEXT("The transform's crop, layer and canvas sizes must be positive.");
				return false;
			}
			return true;
		}

		bool ReadOverlay(const FJsonObject& InOverlay, FTmvMediaTranscodeOverlay& OutOverlay, FString& OutError)
		{
			if (!InOverlay.TryGetStringField(TEXT("input"), OutOverlay.FilePath.FilePath) || !FPaths::FileExists(OutOverlay.FilePath.FilePath))
			{
				OutError = FString::Printf(TEXT("overlay.input \"%s\" does not exist."), *OutOverlay.FilePath.FilePath);
				return false;
			}
			const TSharedPtr<FJsonObject>* Transform = nullptr;
			if (!InOverlay.TryGetObjectField(TEXT("transform"), Transform) || !Transform || !Transform->IsValid())
			{
				OutError = TEXT("overlay.transform is required.");
				return false;
			}
			if (!ReadTransform(**Transform, OutOverlay.Transform, TEXT("transparent"), OutError))
			{
				OutError = TEXT("overlay.") + OutError;
				return false;
			}

			static const TPair<const TCHAR*, ETmvMediaTranscodeBlendMode> Modes[] = {
				{ TEXT("over"), ETmvMediaTranscodeBlendMode::Over },
				{ TEXT("screen"), ETmvMediaTranscodeBlendMode::Screen },
				{ TEXT("add"), ETmvMediaTranscodeBlendMode::Add },
				{ TEXT("lighten"), ETmvMediaTranscodeBlendMode::Lighten },
				{ TEXT("darken"), ETmvMediaTranscodeBlendMode::Darken },
				{ TEXT("multiply"), ETmvMediaTranscodeBlendMode::Multiply },
				{ TEXT("difference"), ETmvMediaTranscodeBlendMode::Difference },
			};
			FString Mode = TEXT("over");
			InOverlay.TryGetStringField(TEXT("mode"), Mode);
			const TPair<const TCHAR*, ETmvMediaTranscodeBlendMode>* FoundMode = Algo::FindByPredicate(Modes,
				[&Mode](const TPair<const TCHAR*, ETmvMediaTranscodeBlendMode>& InMode) { return Mode == InMode.Key; });
			if (!FoundMode)
			{
				OutError = FString::Printf(TEXT("Unknown overlay mode \"%s\"."), *Mode);
				return false;
			}
			OutOverlay.BlendMode = FoundMode->Value;

			double Opacity = 1.0;
			InOverlay.TryGetNumberField(TEXT("opacity"), Opacity);
			if (!(Opacity >= 0.0 && Opacity <= 1.0))
			{
				OutError = TEXT("overlay.opacity must be from 0 to 1.");
				return false;
			}
			OutOverlay.Opacity = static_cast<float>(Opacity);

			FString End = TEXT("hold");
			InOverlay.TryGetStringField(TEXT("end"), End);
			if (End == TEXT("hold"))
			{
				OutOverlay.End = ETmvMediaTranscodeOverlayEnd::Hold;
			}
			else if (End == TEXT("loop"))
			{
				OutOverlay.End = ETmvMediaTranscodeOverlayEnd::Loop;
			}
			else if (End == TEXT("hide"))
			{
				OutOverlay.End = ETmvMediaTranscodeOverlayEnd::Hide;
			}
			else
			{
				OutError = FString::Printf(TEXT("Unknown overlay end \"%s\"."), *End);
				return false;
			}
			return true;
		}
	}

	FFrameRate MakeFrameRate(double InFramesPerSecond)
	{
		for (const int32 Base : { 24, 30, 60, 120 })
		{
			const double Ntsc = Base * 1000.0 / 1001.0;
			if (FMath::Abs(InFramesPerSecond - Ntsc) < 0.01)
			{
				return FFrameRate(Base * 1000, 1001);
			}
		}
		const double Rounded = FMath::RoundToDouble(InFramesPerSecond);
		if (FMath::Abs(InFramesPerSecond - Rounded) < 1.0e-4)
		{
			return FFrameRate(static_cast<int32>(Rounded), 1);
		}
		return FFrameRate(FMath::RoundToInt32(InFramesPerSecond * 1000.0), 1000);
	}

	const TCHAR* LexToString(EMediaJobState InState)
	{
		switch (InState)
		{
		case EMediaJobState::Running:
			return TEXT("running");
		case EMediaJobState::Done:
			return TEXT("done");
		case EMediaJobState::Failed:
			return TEXT("failed");
		case EMediaJobState::Cancelled:
			return TEXT("cancelled");
		}
		return TEXT("unknown");
	}

	bool ParseMediaJobRequest(const FJsonObject& InParams, FMediaJobRequest& OutRequest, FString& OutError)
	{
		using namespace MediaJobs;
		FMediaJobRequest Request;

		const TSharedPtr<FJsonObject>* Sequence = nullptr;
		if (InParams.TryGetStringField(TEXT("input"), Request.InputPath) && !Request.InputPath.IsEmpty())
		{
			if (!FPaths::FileExists(Request.InputPath))
			{
				OutError = FString::Printf(TEXT("Input \"%s\" does not exist."), *Request.InputPath);
				return false;
			}
		}
		else if (InParams.TryGetObjectField(TEXT("sequence"), Sequence) && Sequence && Sequence->IsValid())
		{
			Request.bInputIsSequence = true;
			Request.InputPath = (*Sequence)->GetStringField(TEXT("pattern"));
			double Rate = 0.0;
			if (!(*Sequence)->TryGetNumberField(TEXT("frameRate"), Rate) || Rate <= 0.0)
			{
				OutError = TEXT("sequence.frameRate is required.");
				return false;
			}
			Request.SequenceFrameRate = MakeFrameRate(Rate);
			FString Prefix;
			FString Suffix;
			int32 Padding = 0;
			if (!SplitPattern(FPaths::GetCleanFilename(Request.InputPath), Prefix, Padding, Suffix) || !FPaths::DirectoryExists(FPaths::GetPath(Request.InputPath)))
			{
				OutError = FString::Printf(TEXT("sequence.pattern \"%s\" must be a %%0Nd pattern in an existing directory."), *Request.InputPath);
				return false;
			}
		}
		else
		{
			OutError = TEXT("Either 'input' (a media file) or 'sequence' (an image sequence) is required.");
			return false;
		}

		const TSharedPtr<FJsonObject>* OutputSequence = nullptr;
		if (InParams.TryGetStringField(TEXT("output"), Request.OutputPath) && !Request.OutputPath.IsEmpty())
		{
			Request.OutputExtension = FPaths::GetExtension(Request.OutputPath).ToLower();
			if (Request.OutputExtension == TEXT("mp4") || Request.OutputExtension == TEXT("tmv"))
			{
				Request.OutputKind = EMediaOutputKind::Video;
			}
			else if (IsImageExtension(Request.OutputExtension))
			{
				Request.OutputKind = EMediaOutputKind::Image;
			}
			else if (Request.OutputExtension == TEXT("wav"))
			{
				Request.OutputKind = EMediaOutputKind::Audio;
			}
			else
			{
				OutError = FString::Printf(TEXT("Unsupported output format \".%s\": write mp4, tmv, png, jpg, bmp, tga or wav."), *Request.OutputExtension);
				return false;
			}
		}
		else if (InParams.TryGetObjectField(TEXT("outputSequence"), OutputSequence) && OutputSequence && OutputSequence->IsValid())
		{
			Request.OutputKind = EMediaOutputKind::ImageSequence;
			Request.OutputPath = (*OutputSequence)->GetStringField(TEXT("dir"));
			Request.OutputPattern = (*OutputSequence)->GetStringField(TEXT("pattern"));
			FString Prefix;
			FString Suffix;
			int32 Padding = 0;
			if (Request.OutputPath.IsEmpty() || !SplitPattern(Request.OutputPattern, Prefix, Padding, Suffix) || Prefix.IsEmpty())
			{
				// The image sequence writer names files after a base name, so the pattern needs one before the number.
				OutError = TEXT("outputSequence needs a 'dir' and a 'pattern' with a name before its %0Nd.");
				return false;
			}
			Request.OutputExtension = FPaths::GetExtension(Suffix).ToLower();
			if (!IsImageExtension(Request.OutputExtension) || Suffix != TEXT(".") + FPaths::GetExtension(Suffix))
			{
				OutError = FString::Printf(TEXT("outputSequence.pattern \"%s\" must end in the frame number and an image extension."), *Request.OutputPattern);
				return false;
			}
		}
		else
		{
			OutError = TEXT("Either 'output' (a file) or 'outputSequence' (a directory and pattern) is required.");
			return false;
		}
		bool bAudioOnly = false;
		if (InParams.TryGetBoolField(TEXT("audioOnly"), bAudioOnly) && bAudioOnly != (Request.OutputKind == EMediaOutputKind::Audio))
		{
			OutError = TEXT("audioOnly writes a .wav output, and a .wav output is audio only.");
			return false;
		}
		if (Request.bInputIsSequence && Request.OutputKind != EMediaOutputKind::Video)
		{
			OutError = TEXT("An image sequence input can only be encoded to a video.");
			return false;
		}

		const TSharedPtr<FJsonObject>* TransformObject = nullptr;
		if (InParams.TryGetObjectField(TEXT("transform"), TransformObject) && TransformObject && TransformObject->IsValid())
		{
			FTmvMediaTranscodeTransform Transform;
			if (!ReadTransform(**TransformObject, Transform, TEXT("black"), OutError))
			{
				return false;
			}
			Request.Transform = Transform;
		}

		const TSharedPtr<FJsonObject>* OverlayObject = nullptr;
		if (InParams.TryGetObjectField(TEXT("overlay"), OverlayObject) && OverlayObject && OverlayObject->IsValid())
		{
			FTmvMediaTranscodeOverlay Overlay;
			if (!ReadOverlay(**OverlayObject, Overlay, OutError))
			{
				return false;
			}
			if (!Request.Transform.IsSet() || Request.Transform->CanvasSize != Overlay.Transform.CanvasSize)
			{
				OutError = TEXT("An overlay needs a 'transform' with the same canvas as its own: it is placed on that canvas.");
				return false;
			}
			Request.Overlay = MoveTemp(Overlay);
		}

		const TSharedPtr<FJsonObject>* Trim = nullptr;
		if (InParams.TryGetObjectField(TEXT("trim"), Trim) && Trim && Trim->IsValid())
		{
			double Start = 0.0;
			double Duration = 0.0;
			if ((*Trim)->TryGetNumberField(TEXT("start"), Start))
			{
				Request.TrimStartSeconds = FMath::Max(Start, 0.0);
			}
			if ((*Trim)->TryGetNumberField(TEXT("duration"), Duration) && Duration > 0.0)
			{
				Request.TrimDurationSeconds = Duration;
			}
		}

		double FrameRate = 0.0;
		if (InParams.TryGetNumberField(TEXT("frameRate"), FrameRate) && FrameRate > 0.0)
		{
			Request.OutputFrameRate = MakeFrameRate(FrameRate);
		}

		if (Request.bInputIsSequence && (Request.Transform.IsSet() || Request.Overlay.IsSet() || Request.TrimStartSeconds.IsSet() || Request.TrimDurationSeconds.IsSet()
			|| Request.OutputFrameRate.IsSet()))
		{
			OutError = TEXT("Transform, overlay, trim and frame rate need a video input, not an image sequence.");
			return false;
		}

		InParams.TryGetBoolField(TEXT("audio"), Request.bAudio);
		InParams.TryGetStringField(TEXT("audioInput"), Request.AudioInputPath);
		if (!Request.AudioInputPath.IsEmpty() && !FPaths::FileExists(Request.AudioInputPath))
		{
			OutError = FString::Printf(TEXT("audioInput \"%s\" does not exist."), *Request.AudioInputPath);
			return false;
		}

		const TSharedPtr<FJsonObject>* AudioTrim = nullptr;
		if (InParams.TryGetObjectField(TEXT("audioTrim"), AudioTrim) && AudioTrim && AudioTrim->IsValid())
		{
			if (Request.AudioInputPath.IsEmpty())
			{
				OutError = TEXT("audioTrim trims audioInput, which is not set.");
				return false;
			}
			double Start = 0.0;
			double Duration = 0.0;
			(*AudioTrim)->TryGetNumberField(TEXT("start"), Start);
			Request.AudioTrimStartSeconds = FMath::Max(Start, 0.0);
			if ((*AudioTrim)->TryGetNumberField(TEXT("duration"), Duration) && Duration > 0.0)
			{
				Request.AudioTrimDurationSeconds = Duration;
			}
		}

		if (Request.OutputKind == EMediaOutputKind::Audio
			&& (Request.Transform.IsSet() || Request.Overlay.IsSet() || Request.OutputFrameRate.IsSet() || !Request.AudioInputPath.IsEmpty()))
		{
			OutError = TEXT("An audio-only job takes a trim, not a transform, overlay, frame rate or audioInput.");
			return false;
		}

		OutRequest = MoveTemp(Request);
		return true;
	}

	bool BuildTranscodeItem(const FMediaJobRequest& InRequest, const FString& InStagingDir, FTmvMediaTranscodeListItem& OutItem, FString& OutError)
	{
		using namespace MediaJobs;
		FTmvMediaTranscodeListItem Item;
		Item.Id = FGuid::NewGuid();
		Item.Name = FString::Printf(TEXT("Unreal Canvas media job: %s"), *FPaths::GetCleanFilename(InRequest.OutputPath));

		FTmvMediaTranscodeJobSettings& Settings = Item.Settings;
		Settings.InputSource = ETmvMediaTranscodeInputSource::File;
		Settings.InputPath.FilePath = InRequest.InputPath;
		Settings.bUseMediaPlayer = !InRequest.bInputIsSequence;
		// A sequence's frames are output one for one at the rate the request states, not the image player's own.
		Settings.bOverrideFrameRate = InRequest.bInputIsSequence;
		Settings.FrameRate = InRequest.SequenceFrameRate;
		Settings.bEnableMipMapping = InRequest.OutputExtension == TEXT("tmv");

		if (InRequest.Transform.IsSet())
		{
			Settings.bEnableTransform = true;
			Settings.Transform = InRequest.Transform.GetValue();
		}
		if (InRequest.Overlay.IsSet())
		{
			Settings.bEnableOverlay = true;
			Settings.Overlay = InRequest.Overlay.GetValue();
		}
		if (InRequest.TrimStartSeconds.IsSet() || InRequest.TrimDurationSeconds.IsSet())
		{
			Settings.bEnableTrim = true;
			Settings.TrimStartSeconds = InRequest.TrimStartSeconds.Get(0.0);
			Settings.TrimDurationSeconds = InRequest.TrimDurationSeconds.Get(0.0);
		}
		if (InRequest.OutputKind == EMediaOutputKind::Image)
		{
			Settings.bEnableTrim = true;
			Settings.TrimStartSeconds = InRequest.TrimStartSeconds.Get(0.0);
			Settings.TrimDurationSeconds = SingleFrameSeconds;
		}
		if (InRequest.OutputFrameRate.IsSet())
		{
			Settings.bEnableOutputFrameRate = true;
			Settings.OutputFrameRate = InRequest.OutputFrameRate.GetValue();
		}
		// An image sequence has no sound of its own; it only gets the audio input's.
		Settings.bIncludeAudio = InRequest.OutputKind == EMediaOutputKind::Video && InRequest.bAudio
			&& (!InRequest.bInputIsSequence || !InRequest.AudioInputPath.IsEmpty());
		Settings.AudioInputPath.FilePath = InRequest.AudioInputPath;
		if (InRequest.AudioTrimStartSeconds.IsSet())
		{
			Settings.bEnableAudioInputTrim = true;
			Settings.AudioInputTrimStartSeconds = InRequest.AudioTrimStartSeconds.GetValue();
			Settings.AudioInputTrimDurationSeconds = InRequest.AudioTrimDurationSeconds.Get(0.0);
		}

		switch (InRequest.OutputKind)
		{
		case EMediaOutputKind::Video:
			Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
			Settings.OutputPath.Path = InStagingDir;
			Settings.OutputBaseName = TEXT("Out");
			if (InRequest.OutputExtension == TEXT("mp4"))
			{
				Settings.Muxer.Name = TEXT("Mp4");
				Item.EncoderOptions.InitializeAs<FTmvMediaBgra8EncoderOptions>();
			}
			else
			{
				Settings.Muxer.Name = TEXT("Tmv");
				const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> Apv = ITmvMediaModule::GetOrLoad().FindEncoderFactory(TEXT("OpenApv"));
				if (!Apv)
				{
					OutError = TEXT("TMV output needs the OpenApv encoder, which this editor does not have.");
					return false;
				}
				Apv->GetEncoderOptions(Item.EncoderOptions);
			}
			break;

		case EMediaOutputKind::Image:
		case EMediaOutputKind::ImageSequence:
		{
			Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
			FTmvMediaImageEncoderOptions ImageOptions;
			ImageOptions.Format = GetImageFormat(InRequest.OutputExtension);
			Item.EncoderOptions.InitializeAs<FTmvMediaImageEncoderOptions>(ImageOptions);
			if (InRequest.OutputKind == EMediaOutputKind::Image)
			{
				Settings.OutputPath.Path = InStagingDir;
				Settings.OutputBaseName = TEXT("Out");
			}
			else
			{
				FString Prefix;
				FString Suffix;
				int32 Padding = 0;
				SplitPattern(InRequest.OutputPattern, Prefix, Padding, Suffix);
				Settings.OutputPath.Path = InRequest.OutputPath;
				Settings.OutputBaseName = Prefix;
				Settings.ZeroPadFrameNumbers = Padding;
			}
			break;
		}
		}

		FString ValidationError;
		if (!UTmvMediaTranscodeList::ValidateJobItem(Item, &ValidationError))
		{
			OutError = ValidationError;
			return false;
		}
		OutItem = MoveTemp(Item);
		return true;
	}

	FMediaJobs& FMediaJobs::Get()
	{
		static FMediaJobs Instance;
		return Instance;
	}

	FString FMediaJobs::Start(const FMediaJobRequest& InRequest, FString& OutError)
	{
		check(IsInGameThread());
		Prune();

		ITmvMediaTranscodeJobRunner* Runner = ITmvMediaModule::GetOrLoad().GetTranscodeJobRunner();
		if (!Runner)
		{
			OutError = TEXT("The TMV transcoder is not available.");
			return FString();
		}

		const FString JobId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
		const FString StagingDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasMediaJobs"), JobId));
		if (InRequest.OutputKind == EMediaOutputKind::Audio)
		{
			FEntry& Entry = Entries.Add(JobId);
			Entry.Request = InRequest;
			Entry.StagingDir = StagingDir;
			StartAudioJob(JobId, InRequest);
			return JobId;
		}
		FTmvMediaTranscodeListItem Item;
		if (!BuildTranscodeItem(InRequest, StagingDir, Item, OutError))
		{
			return FString();
		}
		IFileManager::Get().MakeDirectory(*StagingDir, true);
		if (InRequest.OutputKind == EMediaOutputKind::ImageSequence)
		{
			IFileManager::Get().MakeDirectory(*InRequest.OutputPath, true);
		}

		UTmvMediaTranscodeJob* Job = FTmvMediaTranscodeJobBuilder(Item).Build();
		if (!Job)
		{
			OutError = TEXT("The transcode job could not be built.");
			IFileManager::Get().DeleteDirectory(*StagingDir, false, true);
			return FString();
		}

		if (!bThrottleOptOutRegistered && GEditor)
		{
			// The transcoder reads through a media player that advances with the engine tick; a backgrounded editor
			// idling at a few frames a second would crawl through the job.
			GEditor->ShouldDisableCPUThrottlingDelegates.Add(UEditorEngine::FShouldDisableCPUThrottling::CreateLambda([]()
			{
				return FMediaJobs::Get().IsAnyRunning();
			}));
			FCoreDelegates::OnEnginePreExit.AddLambda([]()
			{
				// Jobs hold UObjects; let them go while the object system is still up.
				FMediaJobs& Jobs = FMediaJobs::Get();
				if (ITmvMediaTranscodeJobRunner* ExitRunner = ITmvMediaModule::Get() ? ITmvMediaModule::Get()->GetTranscodeJobRunner() : nullptr)
				{
					for (TPair<FString, FEntry>& Pair : Jobs.Entries)
					{
						if (Pair.Value.Job)
						{
							ExitRunner->CancelJob(Pair.Value.Job->GetId());
						}
					}
				}
				Jobs.Entries.Empty();
			});
			bThrottleOptOutRegistered = true;
		}

		FEntry& Entry = Entries.Add(JobId);
		Entry.Request = InRequest;
		Entry.StagingDir = StagingDir;
		Entry.Job.Reset(Job);

		// May finish synchronously if the job fails to start, which settles the entry before this returns.
		Job->GetOnTranscodeJobFinished().AddLambda([JobId](UTmvMediaTranscodeJob*)
		{
			FMediaJobs::Get().OnJobFinished(JobId);
		});
		UE_LOGF(LogUnrealCanvasMediaJobs, Log, "Media job %ls: %ls -> %ls", *JobId, *InRequest.InputPath, *InRequest.OutputPath);
		Runner->EnqueueJob(Job);
		return JobId;
	}

	bool FMediaJobs::GetStatus(const FString& InJobId, FMediaJobStatus& OutStatus) const
	{
		const FEntry* Entry = Entries.Find(InJobId);
		if (!Entry)
		{
			return false;
		}
		OutStatus = Entry->Status;
		if (Entry->Status.State == EMediaJobState::Running && Entry->Job)
		{
			const FTmvMediaTranscodingJobStats Stats = Entry->Job->GetJobStats();
			OutStatus.Progress = Stats.TotalFramesToProcess > 0
				? FMath::Clamp(static_cast<float>(Stats.ProcessedFrame) / Stats.TotalFramesToProcess, 0.0f, 0.99f)
				: 0.0f;
		}
		return true;
	}

	bool FMediaJobs::Cancel(const FString& InJobId)
	{
		FEntry* Entry = Entries.Find(InJobId);
		if (Entry && Entry->Status.State == EMediaJobState::Running && Entry->Request.OutputKind == EMediaOutputKind::Audio)
		{
			Entry->Status.State = EMediaJobState::Cancelled;
			Entry->FinishedTime = FPlatformTime::Seconds();
			return true;
		}
		if (!Entry || Entry->Status.State != EMediaJobState::Running || !Entry->Job)
		{
			return false;
		}
		Entry->Status.State = EMediaJobState::Cancelled;
		if (ITmvMediaTranscodeJobRunner* Runner = ITmvMediaModule::GetOrLoad().GetTranscodeJobRunner())
		{
			Runner->CancelJob(Entry->Job->GetId());
		}
		// A job cancelled before it started never reports finishing.
		if (Entry->Job)
		{
			OnJobFinished(InJobId);
		}
		return true;
	}

	bool FMediaJobs::IsAnyRunning() const
	{
		for (const TPair<FString, FEntry>& Pair : Entries)
		{
			if (Pair.Value.Status.State == EMediaJobState::Running)
			{
				return true;
			}
		}
		return false;
	}

	void FMediaJobs::OnJobFinished(const FString& InJobId)
	{
		FEntry* Entry = Entries.Find(InJobId);
		if (!Entry || !Entry->Job)
		{
			return;
		}
		UTmvMediaTranscodeJob* Job = Entry->Job.Get();
		// An error stops the job with the Cancelled reason too, so the error flag decides first.
		if (!Job->bIsError && (Entry->Status.State == EMediaJobState::Cancelled || Job->StopReason == ETmvMediaTranscodeJobStopReason::Cancelled))
		{
			Entry->Status.State = EMediaJobState::Cancelled;
		}
		else if (Job->bIsError || Job->StopReason != ETmvMediaTranscodeJobStopReason::Completed)
		{
			Entry->Status.State = EMediaJobState::Failed;
			Entry->Status.Error = Job->GetErrorMessage().ToString();
			if (Entry->Status.Error.IsEmpty())
			{
				Entry->Status.Error = TEXT("The transcode did not complete.");
			}
		}
		else
		{
			FString Error;
			if (CollectOutputs(*Entry, Error))
			{
				Entry->Status.State = EMediaJobState::Done;
				Entry->Status.Progress = 1.0f;
			}
			else
			{
				Entry->Status.State = EMediaJobState::Failed;
				Entry->Status.Error = Error;
			}
		}

		UE_LOGF(LogUnrealCanvasMediaJobs, Log, "Media job %ls %ls%ls%ls", *InJobId, LexToString(Entry->Status.State),
			Entry->Status.Error.IsEmpty() ? TEXT("") : TEXT(": "), *Entry->Status.Error);
		IFileManager::Get().DeleteDirectory(*Entry->StagingDir, false, true);
		Entry->FinishedTime = FPlatformTime::Seconds();
		Entry->Job.Reset();
	}

	void FMediaJobs::StartAudioJob(const FString& InJobId, const FMediaJobRequest& InRequest)
	{
		const FString Staged = FPaths::Combine(Entries[InJobId].StagingDir, TEXT("Out.wav"));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Staged), true);
		const FTimespan Start = FTimespan::FromSeconds(InRequest.TrimStartSeconds.Get(0.0));
		const FTimespan Duration = FTimespan::FromSeconds(InRequest.TrimDurationSeconds.Get(0.0));
		UE_LOGF(LogUnrealCanvasMediaJobs, Log, "Media job %ls (audio): %ls -> %ls", *InJobId, *InRequest.InputPath, *InRequest.OutputPath);
		Async(EAsyncExecution::Thread, [InJobId, Input = InRequest.InputPath, Staged, Start, Duration]()
		{
			FString Error;
#if PLATFORM_WINDOWS
			using UE::TmvMedia::Wmf::EAudioReadResult;
			const EAudioReadResult Result = UE::TmvMedia::Wmf::WriteAudioWav(Input, Start, Duration, Staged, Error);
			if (Result == EAudioReadResult::NoAudio)
			{
				Error = FString::Printf(TEXT("\"%s\" has no audio track."), *Input);
			}
			const bool bSucceeded = Result == EAudioReadResult::Read;
#else
			Error = TEXT("Audio-only jobs need Media Foundation (Windows).");
			const bool bSucceeded = false;
#endif
			AsyncTask(ENamedThreads::GameThread, [InJobId, bSucceeded, Error]()
			{
				FMediaJobs::Get().OnAudioJobFinished(InJobId, bSucceeded, Error);
			});
		});
	}

	void FMediaJobs::OnAudioJobFinished(const FString& InJobId, bool bInSucceeded, const FString& InError)
	{
		FEntry* Entry = Entries.Find(InJobId);
		if (!Entry)
		{
			return;
		}
		if (Entry->Status.State == EMediaJobState::Running)
		{
			FString Error = InError;
			if (bInSucceeded && CollectOutputs(*Entry, Error))
			{
				Entry->Status.State = EMediaJobState::Done;
				Entry->Status.Progress = 1.0f;
			}
			else
			{
				Entry->Status.State = EMediaJobState::Failed;
				Entry->Status.Error = Error.IsEmpty() ? TEXT("The audio could not be written.") : Error;
			}
		}
		UE_LOGF(LogUnrealCanvasMediaJobs, Log, "Media job %ls %ls%ls%ls", *InJobId, LexToString(Entry->Status.State),
			Entry->Status.Error.IsEmpty() ? TEXT("") : TEXT(": "), *Entry->Status.Error);
		IFileManager::Get().DeleteDirectory(*Entry->StagingDir, false, true);
		Entry->FinishedTime = FPlatformTime::Seconds();
	}

	bool FMediaJobs::CollectOutputs(FEntry& InOutEntry, FString& OutError)
	{
		const FMediaJobRequest& Request = InOutEntry.Request;
		if (Request.OutputKind == EMediaOutputKind::ImageSequence)
		{
			InOutEntry.Status.Outputs = { Request.OutputPath };
			return true;
		}

		// The video muxers write the request's extension; the image encoder its format's (a .jpeg request writes .jpg).
		FString Extension = Request.OutputExtension;
		if (Request.OutputKind == EMediaOutputKind::Image)
		{
			FTmvMediaImageEncoderOptions ImageOptions;
			ImageOptions.Format = MediaJobs::GetImageFormat(Request.OutputExtension);
			Extension = ImageOptions.GetFileSequenceExtension();
		}
		TArray<FString> Written;
		IFileManager::Get().FindFiles(Written, *InOutEntry.StagingDir, *Extension);
		if (Written.IsEmpty())
		{
			OutError = TEXT("The transcode completed but wrote no file.");
			return false;
		}
		Written.Sort();

		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Request.OutputPath), true);
		const FString Staged = FPaths::Combine(InOutEntry.StagingDir, Written[0]);
		if (!IFileManager::Get().Move(*Request.OutputPath, *Staged, /*bReplace*/ true))
		{
			OutError = FString::Printf(TEXT("Could not move the output to \"%s\"."), *Request.OutputPath);
			return false;
		}
		InOutEntry.Status.Outputs = { Request.OutputPath };
		return true;
	}

	void FMediaJobs::Prune()
	{
		const double Now = FPlatformTime::Seconds();
		for (auto It = Entries.CreateIterator(); It; ++It)
		{
			if (It->Value.Status.State != EMediaJobState::Running && Now - It->Value.FinishedTime > MediaJobs::FinishedEntryLifetimeSeconds)
			{
				It.RemoveCurrent();
			}
		}
	}
}
