// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Attribute.h"
#include "Widgets/SCompoundWidget.h"

/**
 * Play/pause, a scrub track, and a time readout -- for anything with a playhead.
 *
 * Knows nothing about media players, files, or Unreal Canvas. It is handed where the playhead is and how
 * long the clip is, and it hands back "the user pressed play" and "the user asked for 62% of the
 * way in". That is the whole contract, and it is deliberately the same one
 * `IUnrealCanvasPlayablePreview` describes, so a viewer that already answers a transport can mount this
 * with no adapter.
 *
 * Separate from SUnrealCanvasMediaPreview rather than drawn inside it because the two have different
 * reasons to change and one of them is hard. The media widget is a decoder wrangler -- slot budget,
 * seek reconcile, resume marks -- and none of that has an opinion about where a button goes; this
 * is a row of controls whose only tricky part is turning a click into a fraction of the right
 * widget's width. Keeping them apart is also what makes the bar reusable: an animated skeletal mesh
 * or a compare host wanting a transport gets one by binding attributes, not by growing a media
 * player.
 *
 * The track is measured, not assumed. A click is converted against the *track's* geometry rather
 * than the row's, because the button and the readout take real width off both ends -- computing the
 * fraction over the whole row would put every seek a few percent early, which is invisible in a test
 * and infuriating in use.
 */
class UNREALCANVASVIEWERS_API SUnrealCanvasTransportBar : public SCompoundWidget
{
public:
	DECLARE_DELEGATE(FOnTogglePlay);

	/** The user asked for this fraction of the duration, 0..1. */
	DECLARE_DELEGATE_OneParam(FOnScrub, float);

	/** The user asked to move this many frames, -1 or +1. */
	DECLARE_DELEGATE_OneParam(FOnStepFrame, int32);

	/** How smoothly a playing video shows its frames, over the last second. */
	struct FSmoothness
	{
		float ShownFps = 0.f;
		int32 WorstGapMs = 0;
		int32 Skipped = 0;
	};

	SLATE_BEGIN_ARGS(SUnrealCanvasTransportBar)
		: _ShowTime(true)
	{}
		/** Whether the clip is running, as the owner *intends* it -- see the note in
		 *  FUnrealCanvasPlaybackTransport about why intent beats the decoder's instantaneous truth. */
		SLATE_ATTRIBUTE(bool, IsPlaying)

		/** Playhead as a fraction of the duration, 0..1. The readout is derived from this and the
		 *  duration rather than supplied separately, so the number and the bar can never disagree --
		 *  including mid-drag, where both should show where the user is pointing. */
		SLATE_ATTRIBUTE(float, Progress)

		/** Total length. Zero means "not known yet", which suppresses the readout rather than
		 *  drawing 0:00 / 0:00 over a clip that is still opening. */
		SLATE_ATTRIBUTE(FTimespan, Duration)

		/** Off for a host too narrow to spare the width. The track and the button stay. */
		SLATE_ARGUMENT(bool, ShowTime)

		/** Frames per second, or 0 when unknown. When known the readout leads with the frame number and
		 *  the last frame (`f 240 / 479`), which is what the step buttons and `,` / `.` move through. */
		SLATE_ATTRIBUTE(float, FrameRate)

		SLATE_EVENT(FOnTogglePlay, OnTogglePlay)
		SLATE_EVENT(FOnScrub, OnScrub)

		/** Bound: previous and next frame buttons either side of play, while the frame rate is known. */
		SLATE_EVENT(FOnStepFrame, OnStepFrame)

		/** Whether the clip has sound. True shows the mute toggle, which is one setting for every viewer. */
		SLATE_ATTRIBUTE(bool, HasSound)

		/** While playing, how smoothly: shown as the measured fps ahead of the readout, amber on a hitch. Unset
		 *  hides it. */
		SLATE_ATTRIBUTE(TOptional<FSmoothness>, Smoothness)

		/** Controls after the readout, for what the owner knows and the bar does not (a TMV badge). */
		SLATE_NAMED_SLOT(FArguments, Trailing)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	//~ SWidget
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	/**
	 * Where in the track a screen position falls, 0..1 -- or unset when it falls outside it.
	 *
	 * Unset is a real answer and the caller must respect it: the row is wider than its track, and a
	 * press on the readout that silently clamped to 1.0 would jump the clip to the end.
	 */
	TOptional<float> FractionAt(const FGeometry& MyGeometry, const FVector2D& ScreenPosition) const;

	FText TimeText() const;

	/** The measured fps, and whether it shows a hitch: fewer pictures than the video has, a wait longer than two
	 *  frames, or a frame jumped over (the web player's rule). */
	FText SmoothnessText() const;
	bool IsSmoothnessRough() const;
	TOptional<float> ScrubPercent() const;
	const FSlateBrush* PlayPauseBrush() const;
	FReply OnPlayPauseClicked();
	EVisibility GetStepVisibility() const;

	/** A frame-step button, `Delta` frames. */
	TSharedRef<SWidget> MakeStepButton(int32 Delta);

	TAttribute<bool> IsPlaying;
	TAttribute<float> Progress;
	TAttribute<FTimespan> Duration;
	TAttribute<float> FrameRate;
	TAttribute<TOptional<FSmoothness>> Smoothness;
	bool bShowTime = true;

	FOnTogglePlay OnTogglePlay;
	FOnScrub OnScrub;
	FOnStepFrame OnStepFrame;

	/** The scrub track, kept so a click can be measured against its geometry rather than the row's. */
	TSharedPtr<SWidget> TrackHost;

	/** True while the pointer is down inside the track. */
	bool bScrubbing = false;
};
