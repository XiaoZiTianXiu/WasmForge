// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "UnrealCanvasViewersModule.h"
#include "UnrealCanvasWidgetProbe.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "SUnrealCanvasMediaPreview.h"
#include "Types/SlateAttributeMetaData.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

/**
 * `UnrealCanvas.ProbeMedia <path> [<path> ...]` -- opens each file twice and says what happened.
 *
 * Exists because the interesting half of the audio work is not decidable in a headless test. Whether
 * the split between "draw frames" and "draw a transport" is wired correctly is pure logic and is
 * covered by `UnrealCanvas.MediaPreview.Family`; whether THIS BUILD's media plugins open a `.wav` at all,
 * report no video track for it, and admit a duration, is a property of WmfMedia and Electra on this
 * machine. A test cannot assert it without becoming a test of the installed codecs, and a screenshot
 * cannot distinguish "audio playing correctly" from "video that decoded nothing" -- both are a widget
 * with no picture in it.
 *
 * Twice on purpose, and this is the part that earned its keep. Each file gets the real viewer AND a
 * bare `UMediaPlayer` opened beside it, so the report has two independent columns: what the media
 * framework says is in the file, and what the widget concluded. Reading only the widget's answer is
 * how a wrong conclusion looks like a broken codec -- the first run of this tool reported "picture=yes"
 * for a sine-wave `.wav`, which is unmistakable next to `video=0` and completely invisible without it.
 *
 * A diagnostic, not a gate: it has no expectations, it reports. A file this build cannot open is a
 * finding to read, not a failure to fix here.
 *
 * Ticked rather than pumped. The obvious implementation -- a loop calling `FTSTicker::Tick` until the
 * player settles -- is a re-entrant tick, which in this engine is how you get a crash inside something
 * unrelated three frames later. This registers a ticker and gets out of the way, so a `-ExecCmds` run
 * must NOT append `Quit`: the probe exits the process itself once every path has settled.
 */
namespace UnrealCanvasMediaProbe
{
	/** Long enough for a cold decoder on a slow disk, short enough that a hung open is still reported
	 *  within a coffee's reach. The viewer has its own, shorter open timeout and will usually resolve
	 *  to `Failed` first -- this only bounds the case where it does not. */
	static constexpr double ProbeTimeoutSeconds = 30.0;

	/** Geometry the widgets are ticked and laid out against. Nothing here is arranged by a window, so
	 *  the size only matters to the scrub band's hit test, which nothing in a probe clicks. */
	static FGeometry ProbeGeometry()
	{
		return FGeometry::MakeRoot(FVector2f(640.f, 360.f), FSlateLayoutTransform());
	}

	static const TCHAR* StateName(EUnrealCanvasMediaPreviewState State)
	{
		switch (State)
		{
		case EUnrealCanvasMediaPreviewState::Idle:    return TEXT("idle");
		case EUnrealCanvasMediaPreviewState::Opening: return TEXT("opening");
		case EUnrealCanvasMediaPreviewState::Ready:   return TEXT("ready");
		case EUnrealCanvasMediaPreviewState::Failed:  return TEXT("failed");
		case EUnrealCanvasMediaPreviewState::Missing: return TEXT("missing");
		case EUnrealCanvasMediaPreviewState::NoSlot:  return TEXT("noslot");
		default:                                return TEXT("?");
		}
	}

	static bool HasSettled(EUnrealCanvasMediaPreviewState State)
	{
		// `NoSlot` counts as settled on purpose. It is a real answer -- the budget refused this viewer --
		// and a probe that waited it out would hang forever on the tenth path of a ten-path run.
		return State != EUnrealCanvasMediaPreviewState::Idle && State != EUnrealCanvasMediaPreviewState::Opening;
	}

	/**
	 * One file, opened both ways.
	 *
	 * The bare player carries a texture of its own because `UMediaTexture::GetSurfaceWidth` is the exact
	 * signal the widget used to trust, and a probe that could not show what it answers for an audio file
	 * could not have found the bug it was pointed at.
	 */
	struct FEntry
	{
		FString Path;
		TSharedPtr<SUnrealCanvasMediaPreview> Viewer;
		TStrongObjectPtr<UMediaPlayer> Raw;
		TStrongObjectPtr<UMediaTexture> RawTexture;
	};

	/** What the transport bar is currently drawing, or empty when there is no readout. The clip's
	 *  duration by the only public route there is -- and, more usefully, proof that the readout
	 *  formats real media rather than the synthetic timespans the unit test feeds it. */
	static FString Readout(const TSharedRef<SWidget>& Viewer)
	{
		const TSharedPtr<SWidget> Bar =
			UE::UnrealCanvas::WidgetProbe::Find(Viewer, TEXT("UnrealCanvas.TransportBar"));
		if (!Bar.IsValid())
		{
			return FString();
		}

		for (const FString& Text : UE::UnrealCanvas::WidgetProbe::Texts(Bar.ToSharedRef()))
		{
			if (!Text.IsEmpty())
			{
				return Text;
			}
		}

		return FString();
	}

	/** What the media framework says is in the file, with no Unreal Canvas opinion applied. */
	static FString RawFacts(const FEntry& Entry)
	{
		if (!Entry.Raw.IsValid())
		{
			return TEXT("(not opened)");
		}

		const UMediaPlayer* Player = Entry.Raw.Get();
		const UMediaTexture* Texture = Entry.RawTexture.Get();

		return FString::Printf(
			TEXT("video=%d audio=%d dur=%.2fs surface=%.0fx%.0f%s"),
			Player->GetNumTracks(EMediaPlayerTrack::Video),
			Player->GetNumTracks(EMediaPlayerTrack::Audio),
			Player->GetDuration().GetTotalSeconds(),
			Texture ? Texture->GetSurfaceWidth() : 0.f,
			Texture ? Texture->GetSurfaceHeight() : 0.f,
			Player->HasError() ? TEXT(" ERROR") : TEXT(""));
	}

	static void Report(const FEntry& Entry)
	{
		const TSharedRef<SUnrealCanvasMediaPreview> Viewer = Entry.Viewer.ToSharedRef();
		const FUnrealCanvasLiveMediaReport Live = Viewer->ReportLiveMedia();

		const TSharedPtr<SWidget> Bar =
			UE::UnrealCanvas::WidgetProbe::Find(Viewer, TEXT("UnrealCanvas.TransportBar"));

		// Refreshed by hand, and a prepass is NOT enough. A bound `Visibility` is a `TSlateAttribute`,
		// and attributes are re-evaluated by the invalidation root that owns the widget -- of which
		// there is none here, because nothing put these in a window. Left unrefreshed, every widget
		// reports the visibility it was constructed with, so the column would read `yes` for a missing
		// file and for a video, which is how this tool would quietly stop testing anything.
		if (Bar.IsValid())
		{
			FSlateAttributeMetaData::UpdateAllAttributes(
				*Bar, FSlateAttributeMetaData::EInvalidationPermission::DenyInvalidation);
		}

		const bool bTransportShown = Bar.IsValid() && Bar->GetVisibility().IsVisible();

		// The status line is the widget's own words for whatever went wrong, and it is only visible when
		// there is nothing else to show -- so an empty one here means the viewer is content.
		FString Status;
		const FString Time = Readout(Viewer);
		for (const FString& Text : UE::UnrealCanvas::WidgetProbe::Texts(Viewer))
		{
			if (!Text.IsEmpty() && Text != Time)
			{
				Status = Text;
				break;
			}
		}

		UE_LOGF(LogUnrealCanvasViewers, Display,
			"  %-18ls | %-38ls | %-7ls picture=%-3ls transport=%-3ls says=%-5ls %ls%ls",
			*FPaths::GetCleanFilename(Entry.Path),
			*RawFacts(Entry),
			StateName(Viewer->GetState()),
			Viewer->HasPicture() ? TEXT("yes") : TEXT("no"),
			bTransportShown ? TEXT("yes") : TEXT("no"),
			*Live.Kind,
			*Time,
			Status.IsEmpty() ? TEXT("") : *FString::Printf(TEXT("  \"%s\""), *Status));
	}

	static void Run(const TArray<FString>& Args)
	{
		if (Args.Num() == 0)
		{
			UE_LOGF(LogUnrealCanvasViewers, Warning,
				"UnrealCanvas.ProbeMedia: give it one or more absolute paths to open.");
			return;
		}

		// Kept alive by the ticker's capture rather than by a static, so a second invocation does not
		// silently inherit the first run's decoders -- which is the shape that makes a probe agree with
		// itself and disagree with the editor.
		TArray<FEntry> Entries;
		for (const FString& Arg : Args)
		{
			FEntry Entry;
			Entry.Path = FPaths::ConvertRelativePathToFull(Arg);
			Entry.Viewer =
				SNew(SUnrealCanvasMediaPreview)
				.FilePath(Entry.Path)
				.NodeId(FString::Printf(TEXT("probe-%d"), Entries.Num()));

			// Opened unconditionally, including for paths that do not exist: "the player refused it" and
			// "there was nothing there" are different findings and the second column should say which.
			Entry.Raw.Reset(NewObject<UMediaPlayer>(GetTransientPackage()));

			// Set up exactly as the viewer sets its own up, so the `surface=` column is the number the
			// widget would be looking at rather than a number this tool invented. That column is the
			// trap it exists to expose: it reads non-empty for a `.wav`, because `UpdateResource` builds
			// a placeholder surface at open time and nothing about it says whether a frame ever came.
			Entry.RawTexture.Reset(NewObject<UMediaTexture>(GetTransientPackage()));
			Entry.RawTexture->AutoClear = false;
			Entry.RawTexture->NewStyleOutput = true;
			Entry.RawTexture->SetMediaPlayer(Entry.Raw.Get());
			Entry.RawTexture->UpdateResource();
			Entry.Raw->PlayOnOpen = true;
			Entry.Raw->OpenFile(Entry.Path);

			Entries.Add(MoveTemp(Entry));
		}

		UE_LOGF(LogUnrealCanvasViewers, Display, "UnrealCanvas.ProbeMedia: opening %d file(s)", Entries.Num());

		const double Deadline = FPlatformTime::Seconds() + ProbeTimeoutSeconds;

		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([Entries, Deadline](float DeltaTime) mutable
			{
				const double Now = FPlatformTime::Seconds();

				bool bAllSettled = true;
				for (const FEntry& Entry : Entries)
				{
					// Hand-ticked because no window is arranging these. Everything the widget does with a
					// decoder happens here -- the pause reconcile, the scrub reconcile, the latch that
					// decides there is a picture -- so a probe that skipped it would report `opening`
					// forever and read as a broken build.
					Entry.Viewer->Tick(ProbeGeometry(), Now, DeltaTime);
					bAllSettled &= HasSettled(Entry.Viewer->GetState());
				}

				if (!bAllSettled && Now < Deadline)
				{
					return true;
				}

				if (!bAllSettled)
				{
					UE_LOGF(LogUnrealCanvasViewers, Warning,
						"UnrealCanvas.ProbeMedia: gave up after %.0fs; unsettled viewers are shown as-is.",
						ProbeTimeoutSeconds);
				}

				UE_LOGF(LogUnrealCanvasViewers, Display,
					"UnrealCanvas.ProbeMedia: results -- what the media framework found | what the viewer did");
				for (const FEntry& Entry : Entries)
				{
					Report(Entry);
				}

				// Dropped before the exit request so the decoders are handed back and the live-media
				// budget is empty on the way out -- a probe that leaves holders behind makes the next
				// thing to run in this process look like it is competing with something.
				for (FEntry& Entry : Entries)
				{
					if (Entry.Raw.IsValid())
					{
						Entry.Raw->Close();
					}
				}
				Entries.Empty();

				// The probe owns the exit, because the caller cannot: appending `Quit` to `-ExecCmds`
				// would fire on the frame the command was issued, before any file had opened.
				if (!FApp::IsUnattended())
				{
					UE_LOGF(LogUnrealCanvasViewers, Display,
						"UnrealCanvas.ProbeMedia: done (interactive -- not exiting).");
					return false;
				}

				RequestEngineExit(TEXT("UnrealCanvas.ProbeMedia finished"));
				return false;
			}),
			0.f);
	}

	static FAutoConsoleCommand ProbeCommand(
		TEXT("UnrealCanvas.ProbeMedia"),
		TEXT("Open one or more media files in a real Unreal Canvas viewer and report what each turned out to be."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&Run));
}
