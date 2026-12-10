// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasMediaPreviewFactory.h"

#include "UnrealCanvasMediaSupport.h"

#include "IMediaModule.h"
#include "IMediaPlayerFactory.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasResultPresentation.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "SUnrealCanvasMediaPreview.h"

namespace
{
	/**
	 * The URL `UMediaPlayer::OpenFile` will actually be given.
	 *
	 * Built here rather than probed as a bare path because every player factory splits on `://` first
	 * and rejects anything without a scheme -- so probing the raw path would answer "nothing can play
	 * this" for every file on disk.
	 */
	FString MakeFileUrl(const FString& AbsolutePath)
	{
		return FString(TEXT("file://")) + FPaths::ConvertRelativePathToFull(AbsolutePath);
	}

	/** True when some registered player claims the exact URL we would open. */
	bool AnyPlayerAccepts(const FString& AbsolutePath)
	{
		IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>(TEXT("Media"));
		if (!MediaModule)
		{
			return false;
		}

		const FString Url = MakeFileUrl(AbsolutePath);
		for (IMediaPlayerFactory* Factory : MediaModule->GetPlayerFactories())
		{
			// No options object: Unreal Canvas opens plain local files with no per-source overrides, so passing
			// null is not a shortcut here, it is the same thing the real open will do.
			if (Factory && Factory->CanPlayUrl(Url, nullptr))
			{
				return true;
			}
		}

		return false;
	}
}

namespace UE::UnrealCanvas::MediaSupport
{
	FString PlayerForFile(const FString& AbsolutePath)
	{
		IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>(TEXT("Media"));
		if (MediaModule == nullptr || AbsolutePath.IsEmpty())
		{
			return FString();
		}

		/**
		 * Which player CLAIMS the file, asked without opening it.
		 *
		 * The player is chosen by format, so its name is the honest answer to "what am I actually reading"
		 * -- and it is an answer no extension can give: a `.mp4` holding only audio is read by the same
		 * factory as one holding video, while a `.tmv` proxy standing in for that same mp4 is read by a
		 * different one entirely. `CanPlayUrl` is what the real open consults, so this reports the decision
		 * that will be made rather than predicting it.
		 *
		 * First match, because that is what opening does too. Several factories claiming one URL is a
		 * property of the build's plugin set, and reporting the one that will win is more use than a list.
		 */
		const FString Url = MakeFileUrl(AbsolutePath);
		for (IMediaPlayerFactory* Factory : MediaModule->GetPlayerFactories())
		{
			if (Factory && Factory->CanPlayUrl(Url, nullptr))
			{
				return Factory->GetPlayerName().ToString();
			}
		}

		return FString();
	}
}

FName FUnrealCanvasMediaPreviewFactory::StaticFactoryName()
{
	static const FName Name(TEXT("UnrealCanvasMediaPreview"));
	return Name;
}

bool FUnrealCanvasMediaPreviewFactory::CanPreview(const FUnrealCanvasPreviewContext& Context) const
{
	if (Context.AbsoluteFilePath.IsEmpty())
	{
		return false;
	}

	// The family check comes first only to keep the probe off every text and mesh result -- the probe
	// is the authority on whether it can actually be played.
	//
	// Both timed families, not one: the widget draws frames when there are frames and a transport when
	// there are not, so admitting audio here is admitting a case it already handles rather than relaxing
	// a gate. Which of the two an accepted file turns out to be is not decided here at all -- an
	// audio-only `.mp4` is `Video` by extension and pictureless in fact, and the widget believes the
	// media. This test only keeps `.glb` and `.txt` from paying for a media-framework probe.
	const FString Extension = Context.FileExtension.IsEmpty()
		? UnrealCanvasFileTypes::GetExtension(Context.AbsoluteFilePath)
		: Context.FileExtension.ToLower();

	const EUnrealCanvasMediaKind Kind = UnrealCanvasFileTypes::KindFromExtension(Extension);
	if (Kind != EUnrealCanvasMediaKind::Video && Kind != EUnrealCanvasMediaKind::Audio)
	{
		return false;
	}

	// Stills only, and a clip is not one. `bStillOnly` is how a host says it has somewhere to put a
	// picture and nowhere to put a playhead -- a versions strip, a grid cell.
	//
	// Belt and braces, and the same pair `UnrealCanvasResultPresentation` already describes: `AimAtStill`
	// retargets such a context at a poster frame before the registry ever sees it, so in practice this
	// never fires. It is here because the consequence of the retarget being bypassed is not a wrong
	// picture -- it is a thirty-pixel cell taking a decoder slot away from the viewer someone is
	// actually looking at, which reads as the live-media cap misbehaving.
	if (Context.bStillOnly)
	{
		return false;
	}

	// Deliberately probes the path as it stands rather than one patched up with the context's
	// extension. A blob path with no extension cannot be opened either -- the factories check the
	// URL's extension, not the bytes -- so accepting it here would trade an honest "no viewer" for a
	// tile that stays empty with no explanation. Unreal Canvas's blob layout keeps the filename inside the
	// hash directory, so in practice the extension is there.
	//
	// Two of Unreal Canvas's audio extensions lose here, and it is worth knowing which before reading this as a
	// bug in the widget above: no engine media plugin claims `ogg` or `flac`. Between WmfMedia and
	// Electra the practical set -- `wav`, `mp3`, `m4a`, `aac`, and audio-only `mp4` -- is covered, which
	// is everything Unreal Canvas's own nodes emit; `ogg` and `flac` only ever arrive by a user dropping one on
	// an audio input, and they get the same "no viewer for .ogg" a `.psd` gets. That is a media-plugin
	// gap rather than a Unreal Canvas one, and the honest label is the right answer to it either way.
	return AnyPlayerAccepts(Context.AbsoluteFilePath);
}

TSharedRef<SWidget> FUnrealCanvasMediaPreviewFactory::MakePreview(const FUnrealCanvasPreviewContext& Context)
{
	// `DesiredMaxDim` of 0 means "no destination constraint", which only the maximized view passes.
	const bool bIsTile = Context.DesiredMaxDim > 0;

	return SNew(SUnrealCanvasMediaPreview)
		.FilePath(Context.AbsoluteFilePath)
		// Identity for the live-media report only. Two tiles on one canvas are routinely both
		// `original.mp4`, so the filename alone cannot say which viewer a reading is about.
		.NodeId(Context.NodeId)
		.MaxDim(Context.DesiredMaxDim)
		// A caller that has granted live media has already decided this viewer matters -- maximized, or
		// a details panel for the selected node -- so it outranks every tile in the budget and plays
		// without waiting to be clicked.
		.BasePriority(Context.bAllowLiveMedia ? UnrealCanvasLiveMedia::ForegroundPriority : 0)
		// Whatever the host says this tile is worth right now -- selection, typically. Passed through
		// rather than interpreted: the factory has no way to know why one tile outranks another.
		.PriorityBonus(Context.LiveMediaBonus)
		.Autoplay(Context.bAllowLiveMedia)
		// Where the playhead is remembered across a rebuild. The node, NOT the file: switching render
		// pass hands this factory a different file for the same node, and keeping the frame across that
		// switch is the entire point -- the user is comparing one moment under Beauty, Depth and Normal.
		.ResumeKey(ResumeKeyFor(Context))
		// Below roughly a third of the shortest sensible node, the band would be most of the tile and
		// there is no room to aim at it anyway.
		.ShowScrubBar(!bIsTile || Context.DesiredMaxDim >= 96)
		// A surface has room for the full transport: frame steps, the frame readout, the TMV badge.
		.ShowTransport(!bIsTile && !Context.bStillOnly)
		// What the tile draws instead of an empty box when the budget refuses it a slot. Built here
		// because the context -- and so the version this result came from -- is the factory's to know;
		// the decoder's job is to draw frames, not to learn what a canvas is.
		.StandInFactory(UnrealCanvasResultPresentation::MakeSlotStandInFactory(Context));
}

FString FUnrealCanvasMediaPreviewFactory::ResumeKeyFor(const FUnrealCanvasPreviewContext& Context)
{
	if (!Context.PlaybackKey.IsEmpty())
	{
		return Context.PlaybackKey;
	}

	// A host with no identity for the node. Keyed as "|", every such viewer shared one playhead and a
	// clip opened where some other clip had been left.
	if (Context.CanvasId.IsEmpty() && Context.NodeId.IsEmpty())
	{
		return FString();
	}

	// Canvas-qualified because node ids are only unique within a canvas, and a subgraph is a canvas.
	return FString::Printf(TEXT("%s|%s"), *Context.CanvasId, *Context.NodeId);
}

TSharedPtr<IUnrealCanvasPlayablePreview> FUnrealCanvasMediaPreviewFactory::GetPlayback(const TSharedRef<SWidget>& Widget) const
{
	// Sound for the same reason the image factory's GetNavigation is: the contract is "a widget THIS
	// factory made", and MakePreview above has exactly one return.
	return StaticCastSharedRef<SUnrealCanvasMediaPreview>(Widget);
}
