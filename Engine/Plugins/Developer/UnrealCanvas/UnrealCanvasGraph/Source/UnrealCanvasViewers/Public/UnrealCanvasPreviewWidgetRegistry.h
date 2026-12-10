// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"
#include "Misc/Attribute.h"

class FJsonObject;
class SWidget;
struct FUnrealCanvasNodeResult;

/** What a preview is being asked to show. Describes a *result*, never a node kind. */
struct UNREALCANVASVIEWERS_API FUnrealCanvasPreviewContext
{
	/** Canvas and node this result belongs to, for viewers that need to talk to the server. */
	FString CanvasId;
	FString NodeId;

	/**
	 * What counts as the same playback across rebuilds: the node, not the file, so a pass switch keeps
	 * the frame. Set by hosts that know the node without a server id (Canvas). Empty falls back to
	 * CanvasId and NodeId, and to no remembered playhead at all when those are empty too.
	 */
	FString PlaybackKey;

	/** The specific version being previewed; empty means the node's active version. */
	FString VersionId;

	/** Absolute path of the result file on disk, when the result has one. */
	FString AbsoluteFilePath;

	/** Unreal Canvas's declared output type for the result ("image", "video", "mesh", "splat", "text", ...). */
	FString OutputType;

	/** Lower-case extension without the dot, when known. */
	FString FileExtension;

	/**
	 * Content hash of the result file, when it has one -- the key the asset conversion cache converts
	 * and mounts under.
	 *
	 * Only the 3D previews need it today, but it belongs on the context rather than in a side channel
	 * because it describes the same artifact every other field here describes, and because the thing
	 * that can compute it (the document reader) is nowhere near the thing that needs it (a viewport).
	 * Empty is normal and is not a defect: a viewer that requires one shows an explanatory state, since
	 * converting under a guessed key would mount some other artifact and look entirely convincing.
	 */
	FString ContentHash;

	/**
	 * `{canvasId}/{nodeId}/{versionId}` -- which RESULT this is, as opposed to what its bytes are.
	 *
	 * Carried because a viewer can now write as well as read: capturing "set this angle as the node's
	 * thumbnail" needs to name the version it belongs to, and ContentHash cannot -- two versions of a
	 * mesh that happen to be identical share a hash, and a thumbnail filed under it would appear on both.
	 *
	 * Empty for anything not addressed in the per-version tree, which is a legitimate state: a file the
	 * user dragged in has no version to hang a thumbnail on.
	 */
	FString CacheEntry;

	/**
	 * The result's content when it is text rather than a file -- a prompt, a constant, an LLM answer.
	 *
	 * Carried on the context rather than left for the caller to special-case, so that "what goes in
	 * this hole" has exactly one answer for every result. Without it the graph editor would need a
	 * text branch of its own beside the registry, and the first per-kind conditional always arrives
	 * disguised as a per-type one.
	 */
	FString Text;

	/** True when the preview is allowed to be expensive (selected, maximized, or slot-granted). */
	bool bAllowLiveMedia = false;

	/**
	 * True when the hole can only host a still picture -- no decoder, no viewport, at any priority.
	 *
	 * Stronger than `bAllowLiveMedia = false`, and the two are not the same statement: liveness is
	 * about whether a viewer may *play*, and a video tile that may not play still opens its file to
	 * put a frame on screen. That is right for a node body and wrong for a summary-grid cell, where
	 * six of them at thirty pixels each buy nothing and a decoder that fails prints its failure over a
	 * neighbouring cell. Set it and the result is shown as a still or not at all -- which is also what
	 * the web's grid does, since its cell resolves an image URL and never mounts a `<video>`.
	 *
	 * The stand-in comes from the result cache's recorded poster frame, so a video cell shows the same
	 * picture the web draws rather than falling back to a letter. See UnrealCanvasResultPresentation::Present.
	 */
	bool bStillOnly = false;

	/**
	 * Standing rank this preview should carry in the live-media pool, on top of whatever it earns for
	 * itself by being hovered or playing.
	 *
	 * An attribute rather than a value because the thing it expresses -- "the user is looking at this
	 * one" -- changes constantly and without rebuilding anything: selecting a node must re-rank its
	 * tiles, and a widget rebuild per selection change would tear down and re-open every decoder on the
	 * canvas, which is precisely the cost the pool exists to avoid. The budget re-reads priorities at
	 * every decision, so a bound attribute is all the plumbing this needs.
	 *
	 * On the context rather than in each host's own arguments because the host knows *why* a preview
	 * matters and the viewer knows what it costs, and every viewer family needs the same answer. Left
	 * unset it evaluates to 0, which is what an unselected tile should be worth.
	 */
	TAttribute<int32> LiveMediaBonus;

	/**
	 * True when the preview owns a large, focused surface and may offer navigation of its own --
	 * zoom and pan for a still, orbit for a mesh, a scrub bar for a video.
	 *
	 * Separate from bAllowLiveMedia because they answer different questions: liveness is about what
	 * the preview may *cost*, navigation is about whose gesture the mouse belongs to. In a node tile
	 * a scroll wheel is the graph's zoom and a drag is a node move, so a tile that quietly ate either
	 * would break the canvas -- which is why this is off by default and the caller, who knows what
	 * kind of hole it is filling, turns it on.
	 */
	bool bAllowNavigation = false;

	/**
	 * Longest edge, in pixels, the preview will actually be drawn at -- 0 means full resolution.
	 *
	 * A hint about the *destination*, not the source: a node tile asks for ~256 and a maximized view
	 * asks for 0, and the same result file then costs wildly different amounts to show. It is on the
	 * context rather than baked into each viewer because it is the caller who knows how big the hole
	 * is, and because it is what lets one widget class serve the node body and the detail panel.
	 */
	int32 DesiredMaxDim = 0;

	/**
	 * Fills the file/type fields from a resolved node result.
	 *
	 * Here rather than at each call site so "which of a result's files does a preview show" has one
	 * answer; the caller still supplies the ids and the size and liveness it is willing to pay for.
	 */
	static FUnrealCanvasPreviewContext FromNodeResult(
		const FUnrealCanvasNodeResult& Result,
		const FString& CanvasId,
		const FString& NodeId);
};

/**
 * Where a viewer's user is looking, in a form the host can carry but not read.
 *
 * The host's job is to move this from a viewer it is throwing away to the one replacing it -- a
 * version step rebuilds the body from scratch, and without a carrier the camera you orbited to and
 * the zoom you pushed in are gone every time you press Right. What it must NOT do is understand the
 * contents, because the moment it does, "keep the camera" becomes a per-viewer-family branch in a
 * host that has been carefully kept blind to viewer families.
 *
 * `Schema` is what makes an opaque payload safe to hand around. A host stepping from a mesh version
 * to an image one and back offers the mesh's state to the image viewer on the way through; the
 * receiver compares the tag and declines, rather than reading an orbit as a pan. It is the receiver
 * that checks, not the host -- the host does not know what to compare against.
 *
 * JSON rather than a variant or a blob for one concrete reason beyond taste: the debug-state channel
 * already serialises `FJsonObject`, so a carried camera is something a driven test can *assert on*.
 * A gate that can only see "the picture changed" cannot tell a restored camera from a lucky reframe.
 */
struct UNREALCANVASVIEWERS_API FUnrealCanvasNavigationState
{
	/** Stamped by the producer; a consumer that does not recognise it must decline. */
	FName Schema;

	TSharedPtr<FJsonObject> Data;

	bool IsValid() const { return !Schema.IsNone() && Data.IsValid(); }

	/**
	 * The whole state as one string, for change detection -- never for reading.
	 *
	 * A restore is not free (on a 3D preview it moves a camera and invalidates the viewport), so anything
	 * pushing one view into another needs to know whether it changed. Comparing the serialised payload
	 * answers that without the pusher learning what is inside, which would grow a branch per viewer
	 * family. Empty for an invalid state.
	 */
	FString ToDescriptor() const;
};

/**
 * The navigation face of a preview that has one -- a zoomable still, a scrubable video, an orbiting
 * mesh.
 *
 * Exists so a host can put "where am I" on screen and offer a way back without knowing which viewer
 * it was handed. Deliberately says nothing about *how* one navigates: the status is a string the
 * viewer writes and the host only displays, which is what lets "Fit" / "240%" and "0:12 / 1:30" and
 * "front" all be the same field.
 */
class IUnrealCanvasNavigablePreview
{
public:
	virtual ~IUnrealCanvasNavigablePreview() = default;

	/** Short, human-readable state. Empty when the viewer has nothing worth saying. */
	virtual FText GetNavigationStatus() const = 0;

	/**
	 * Whether the user has moved off the default view -- i.e. whether there is anything to go back to.
	 *
	 * Separate from the status text because those are a readout and a decision, and one string cannot
	 * be both: an image at fit wants to *say* "Fit" while offering no way back, and inferring the
	 * second from the first forces the viewer to go quiet in order to hide a button. That inference is
	 * what put a live "Reset view" on an untouched picture.
	 *
	 * The default answers by asking `SaveNavigation`, so the two can never disagree and a viewer that
	 * implements only the carry gets a correct button for free. Override it when the answer is cheap
	 * and the save is not -- the host reads this from a Slate visibility attribute, every frame.
	 */
	virtual bool HasNavigationState() const { return SaveNavigation().IsValid(); }

	/** Back to the default view. What a Reset button, or a viewer showing a different result, calls. */
	virtual void ResetNavigation() = 0;

	/**
	 * Where the user is looking, for a host to hand to this viewer's replacement.
	 *
	 * Optional, and the default is the right answer for a viewer whose position means nothing across a
	 * change of result -- a video's playhead is a point in *that* video, and carrying 0:47 onto a
	 * twelve-second re-render would be worse than starting at the beginning. Returning an invalid
	 * state is how a viewer says "start fresh", which is a decision rather than an omission.
	 */
	virtual FUnrealCanvasNavigationState SaveNavigation() const { return {}; }

	/**
	 * Adopt a state a previous viewer saved. Returns whether it was taken.
	 *
	 * Must check `Schema` and decline anything foreign -- see FUnrealCanvasNavigationState. Declining is
	 * normal, not an error: the host offers whatever it is carrying to whatever it just built.
	 *
	 * May arrive before there is anything to look at. A 3D preview is handed its state while the
	 * import is still running, so an implementation that only applied it to a live viewport would
	 * silently drop every restore that mattered; stash it and apply it when content lands.
	 */
	virtual bool RestoreNavigation(const FUnrealCanvasNavigationState& State) { return false; }
};

/**
 * Where a time-based viewer is in its clip, and whether it is running.
 *
 * The transport axis, and it is a **third** question rather than a variant of the other two. It is not
 * navigation: `FUnrealCanvasNavigationState` is deliberately opaque and deliberately *not* carried across a
 * change of result -- see its comment, which says in as many words that hauling 0:47 onto a
 * twelve-second re-render is worse than starting over. And it is not a control: a control is a thing
 * the user pushes, while this is a continuous quantity two viewers have to agree on frame by frame.
 *
 * Where it is needed is a compare. Two takes of the same shot under one seam are only a comparison if
 * they are at the same *moment*; two clips running free is a slideshow of unrelated frames, and worse,
 * a reference the user cannot pause -- the second side is hit-test-invisible by design, so without a
 * push there is no gesture that reaches it at all. The web already does this
 * (`VideoComparisonWiper.tsx`: "playback is synchronized: both videos play/pause/seek together").
 *
 * Ticks rather than seconds or a fraction: `FTimespan`'s unit is absolute, so two encodes at different
 * frame rates land on the same instant, and a fraction would align two clips of different lengths at
 * the wrong place entirely.
 *
 * Nothing here is video-specific. An animated skeletal mesh compared against another take wants the
 * same push, and will get it by implementing this rather than by the wiper learning what a mesh is.
 */
struct UNREALCANVASVIEWERS_API FUnrealCanvasPlaybackTransport
{
	/** Playhead. */
	int64 Ticks = 0;

	/** Total length. Zero until the viewer knows, which is what `IsValid` reads. */
	int64 DurationTicks = 0;

	/** What the viewer was *asked* for, not what its decoder is doing this instant -- the same
	 *  intent-not-command distinction `SUnrealCanvasMediaPreview::bWantsPlaying` exists for. A follower told
	 *  the reality would chase a player that is briefly stalled mid-seek. */
	bool bPlaying = false;

	bool IsValid() const { return DurationTicks > 0; }
};

/**
 * The transport face of a preview that has one -- anything with a playhead.
 *
 * Two methods and no schema tag, unlike navigation, because there is nothing to misread: a playhead is
 * a playhead whatever produced it, and a viewer with no clip simply does not implement this.
 */
class IUnrealCanvasPlayablePreview
{
public:
	virtual ~IUnrealCanvasPlayablePreview() = default;

	/** Where this viewer is now. Invalid until it knows its own length. */
	virtual FUnrealCanvasPlaybackTransport GetTransport() const = 0;

	/**
	 * Match another viewer's transport. Returns whether anything was taken.
	 *
	 * Called every frame while a compare is up, so an implementation must be idempotent and must decide
	 * for itself what "close enough" is -- seeking a decoder to where it already is, sixty times a
	 * second, is how this becomes a stutter instead of a sync.
	 */
	virtual bool AdoptTransport(const FUnrealCanvasPlaybackTransport& Transport) = 0;
};

/** How a host should draw a control it knows nothing else about. */
enum class EUnrealCanvasPreviewControlKind : uint8
{
	/** A button. `Execute` runs it and `IsChecked` is never read. */
	Action,

	/** An on/off button that shows its own state, read from `IsChecked` and written by `SetChecked`. */
	Toggle,

	/**
	 * A continuous value, read from `GetValue` and written by `SetValue` between `MinValue` and `MaxValue`.
	 *
	 * A third KIND rather than a third control, and the distinction is what keeps this from being the enum
	 * the comment below warns about: a kind says how the host DRAWS the thing, not what it means. Two
	 * booleans and a number is the whole vocabulary of a control bar, and a viewer still describes its own
	 * behaviour in closures -- so light intensity, mesh opacity and a future playback speed are all this
	 * one entry, and the host learns nothing about any of them.
	 */
	Slider,
};

/**
 * One thing a viewer can be asked to do, described well enough for a host to draw it blind.
 *
 * Behaviour is carried as closures rather than as an id the host switches on, which is the whole
 * point: the alternative is an enum of every control any viewer might ever want, and a host that
 * grows a case per entry -- a per-kind conditional wearing a different hat. Here a viewer that
 * invents a control gets it on screen with no edit anywhere else.
 */
struct UNREALCANVASVIEWERS_API FUnrealCanvasPreviewControl
{
	/**
	 * Stable identifier. The host tags its widget `UnrealCanvas.PreviewControl.<Id>`, and that tag is what a
	 * driven test aims at -- so this is API rather than decoration, and renaming one breaks gates.
	 */
	FName Id;

	FText Label;
	FText ToolTip;

	EUnrealCanvasPreviewControlKind Kind = EUnrealCanvasPreviewControlKind::Action;

	/**
	 * Re-read every frame, and it has to be.
	 *
	 * What a viewer can do changes without the widget being rebuilt: stepping from a rigged version of
	 * a mesh to an unrigged one leaves the same viewer showing something with no skeleton, and the
	 * import that decides it finishes long after the controls were handed over. Unset means always.
	 */
	TFunction<bool()> IsAvailable;

	/** Toggle only. */
	TFunction<bool()> IsChecked;
	TFunction<void(bool)> SetChecked;

	/** Action only. */
	TFunction<void()> Execute;

	/** Slider only. `GetValue` is re-read every frame, so a viewer changed from elsewhere stays honest. */
	TFunction<float()> GetValue;
	TFunction<void(float)> SetValue;
	float MinValue = 0.f;
	float MaxValue = 1.f;

	/**
	 * Slider only, optional: what "default" means, so the host can offer a way back to it.
	 *
	 * A function rather than a float because the default is not always a constant -- a preview's lighting
	 * defaults are whatever the scene PROFILE lit it with, and are not known until a scene exists. Baked
	 * as a number at description time it would be wrong on the first frame, which is precisely when the
	 * host asks, and every untouched slider would sprout a reset affordance for a value it already holds.
	 */
	TFunction<float()> GetDefaultValue;
};

/**
 * The controls face of a preview that has one -- the counterpart to IUnrealCanvasNavigablePreview, and
 * separate from it for the same reason the two questions are separate.
 *
 * Navigation asks "where is the user looking", which every viewer answers the same way and which the
 * host displays as one string. This asks "what can this thing be told to do", where the answers have
 * nothing in common between viewer families: a skeletal mesh offers bones, a splat offers none, a
 * video might one day offer loop. Returning a described list rather than named methods is what keeps
 * the host from having to know which family it is hosting.
 */
class IUnrealCanvasPreviewControls
{
public:
	virtual ~IUnrealCanvasPreviewControls() = default;

	/**
	 * The controls this viewer offers right now.
	 *
	 * Built per call rather than cached, because the closures capture the viewer and the list is short.
	 * Availability is *not* expressed by omitting an entry -- see FUnrealCanvasPreviewControl::IsAvailable:
	 * a control that vanishes from the list only disappears the next time a host happens to ask, and
	 * hosts ask on rebuild, which is exactly when nothing has changed.
	 */
	virtual TArray<FUnrealCanvasPreviewControl> GetPreviewControls() = 0;
};

/**
 * Makes a preview widget for a result.
 *
 * Factories must decide from the result's capabilities -- output type, file extension, what is on
 * disk -- and never from the node kind that produced it. A new node kind that emits an existing
 * output type has to light up with no changes here; that is the project's "generalize, don't
 * specialize" rule expressed as an interface.
 */
class IUnrealCanvasPreviewWidgetFactory
{
public:
	virtual ~IUnrealCanvasPreviewWidgetFactory() = default;

	/** Can this factory show the given result? */
	virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const = 0;

	/** Builds the widget. Only called when CanPreview returned true. */
	virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) = 0;

	/**
	 * The navigation face of a widget THIS factory made, or null when it offers none.
	 *
	 * Asked of the factory rather than of the widget because UE builds without RTTI, so a host holding
	 * a `TSharedRef<SWidget>` has no safe way to ask what it is -- but the factory that built it always
	 * knows, and a static cast there is sound. A host that wants navigation therefore keeps the factory
	 * it used (`FindFactory` then `MakePreview` on it) rather than the registry's one-shot convenience.
	 */
	virtual TSharedPtr<IUnrealCanvasNavigablePreview> GetNavigation(const TSharedRef<SWidget>& Widget) const
	{
		return nullptr;
	}

	/** The controls face of a widget THIS factory made, or null when it offers none. Asked of the
	 *  factory for the same no-RTTI reason as GetNavigation. */
	virtual TSharedPtr<IUnrealCanvasPreviewControls> GetControls(const TSharedRef<SWidget>& Widget) const
	{
		return nullptr;
	}

	/** The transport face of a widget THIS factory made, or null when it has no playhead. Same no-RTTI
	 *  reason as GetNavigation. */
	virtual TSharedPtr<IUnrealCanvasPlayablePreview> GetPlayback(const TSharedRef<SWidget>& Widget) const
	{
		return nullptr;
	}

	/** Higher wins when several factories accept the same result. */
	virtual int32 GetPriority() const { return 0; }

	/** Identifies the factory in logs and in the agent-facing introspection surface. */
	virtual FName GetFactoryName() const = 0;
};

/**
 * A preview and the faces it turned out to have.
 *
 * Exists because the faces can only be asked of the FACTORY that built the widget (no RTTI -- see
 * IUnrealCanvasPreviewWidgetFactory::GetNavigation), so every host that wants more than a picture has to
 * do the same three-step dance: find the factory, keep it, make the widget, ask it back. Three hosts
 * did; the third one is what made it a struct. A host that only wants a picture keeps calling
 * `MakePreview` and pays for none of this.
 *
 * Null `Widget` means nothing accepted the result, which is a normal answer and not an error: it is
 * how a host knows to draw its own "no viewer for this" state.
 */
struct UNREALCANVASVIEWERS_API FUnrealCanvasBuiltPreview
{
	TSharedPtr<SWidget> Widget;

	/** Null when the viewer offers no navigation, which is most of them at tile size. */
	TSharedPtr<IUnrealCanvasNavigablePreview> Navigation;

	/** Null when the viewer has no playhead. */
	TSharedPtr<IUnrealCanvasPlayablePreview> Playback;

	/** Null when the viewer offers no controls. */
	TSharedPtr<IUnrealCanvasPreviewControls> Controls;

	/** Which factory built it, for diagnostics and for the agent-facing introspection surface. */
	FName FactoryName;

	bool IsValid() const { return Widget.IsValid(); }
};

/**
 * Driving one preview's view from another's -- the rules both compare modes obey.
 *
 * A seam and a grid are the same contract at different arities: one leader owns the gestures, the
 * followers are display-only. Sharing the decision keeps the two from drifting into one mode syncing and
 * the other not. Not a base class: the call sites still own their own iteration (two sides vs N cells).
 */
namespace UnrealCanvasViewSync
{
	/**
	 * The leader's view, but only when it differs from what was last pushed; unset means no change.
	 *
	 * An invalid state is a real answer and is returned once -- the leader has gone back to its default
	 * and the followers must follow, or resetting the leader leaves them zoomed.
	 */
	UNREALCANVASVIEWERS_API TOptional<FUnrealCanvasNavigationState> ConsumeChangedView(
		const TSharedPtr<IUnrealCanvasNavigablePreview>& Leader, FString& InOutLastPushed);

	/** Apply a leader state to one follower: restore, or reset when the leader is at its default. A
	 *  follower that does not speak the schema declines and keeps its own framing. */
	UNREALCANVASVIEWERS_API void ApplyView(IUnrealCanvasNavigablePreview& Follower, const FUnrealCanvasNavigationState& State);
}

/**
 * The registry of preview factories, published as a modular feature.
 *
 * Consumers link this module for the API but never for the implementations: viewers register
 * themselves at module startup, so adding a mesh or splat viewer -- including one owned by another
 * plugin such as UnrealCanvasBridge -- requires no change to the graph editor.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasPreviewWidgetRegistry : public IModularFeature
{
public:
	static FName GetModularFeatureName();

	/** Returns the registered instance, registering the process-wide one on first use. */
	static FUnrealCanvasPreviewWidgetRegistry& Get();

	void RegisterFactory(TSharedRef<IUnrealCanvasPreviewWidgetFactory> Factory);
	void UnregisterFactory(FName FactoryName);

	/** Highest-priority factory accepting the result, or null when nothing can show it. */
	TSharedPtr<IUnrealCanvasPreviewWidgetFactory> FindFactory(const FUnrealCanvasPreviewContext& Context) const;

	/** Convenience: the preview widget, or null when no factory accepts the result. */
	TSharedPtr<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) const;

	/**
	 * The preview widget together with whatever faces its factory offers on it.
	 *
	 * What a maximized view, a compare and a version strip all need, and what none of them can get from
	 * `MakePreview`: the faces are asked of the factory, so a host that threw the factory away has a
	 * widget it can draw and cannot drive. Returns an invalid result when nothing accepts the context,
	 * exactly as `MakePreview` returns null.
	 */
	FUnrealCanvasBuiltPreview Build(const FUnrealCanvasPreviewContext& Context) const;

	/** Names of everything registered -- for diagnostics and agent-driven tests. */
	TArray<FName> GetRegisteredFactoryNames() const;

private:
	TArray<TSharedRef<IUnrealCanvasPreviewWidgetFactory>> Factories;
};
