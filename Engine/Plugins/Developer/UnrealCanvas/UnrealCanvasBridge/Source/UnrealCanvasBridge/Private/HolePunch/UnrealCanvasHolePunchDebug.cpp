// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Console commands for driving and inspecting the hole punch with no visible
// editor window. The punch is composited Slate over a CEF rect, so the obvious
// way to check it is to look at the screen, which needs the editor in front of
// everything else. These let an offscreen editor (-RenderOffscreen) answer the
// same questions: what does the web think it is punching, and what pixels would
// it get back if it asked for a still right now.

#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "HolePunch/SUnrealCanvasHolePunchMedia.h"
#include "HolePunch/UnrealCanvasPunchMediaKinds.h"
#include "HolePunch/UnrealCanvasPunchTmvCache.h"
#include "HolePunch/UnrealCanvasPunchTileVisibilityProvider.h"
#include "HolePunch/UnrealCanvasHolePunchViewport.h"
#include "MediaTextureTracker.h"
#include "UnrealCanvasBridgeModule.h"

#include "Editor.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "Input/DragAndDrop.h"
#include "Input/HittestGrid.h"
#include "IImageWrapperModule.h"
#include "Misc/Base64.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Docking/SDockTab.h"

DEFINE_LOG_CATEGORY_STATIC(LogUnrealCanvasPunchDebug, Log, All);

/** The one binding a running editor has: SUnrealCanvasPanel makes it per-panel, and
 *  the tab is a nomad so there is a single panel. */
static UUnrealCanvasHolePunchBinding* FindPunchBinding()
{
	// Not an object iterator: a closed panel's binding lingers until the next
	// GC, and it tends to be the one found first.
	return UUnrealCanvasHolePunchBinding::GetLive();
}

/** Widgets under a screen point, from the hit-test grid of `Window`. */
static FWidgetPath PathInWindow(const TSharedPtr<SWindow>& Window, const FVector2f& Screen)
{
	if (!Window.IsValid())
	{
		return FWidgetPath();
	}
	return FWidgetPath(Window->GetHittestGrid().GetBubblePath(
		Screen, FSlateApplication::Get().GetCursorRadius(), false, 0));
}

/**
 * Widgets under a screen point in the window that holds the tier. Reads the
 * window's hit-test grid directly: FSlateApplication's own lookup first asks the
 * OS whether the point is inside the window, which an offscreen editor answers no.
 */
static FWidgetPath PunchPathAt(const TSharedRef<SWidget>& Tier, const FVector2f& Screen)
{
	FWidgetPath Path = PathInWindow(FSlateApplication::Get().FindWidgetWindow(Tier), Screen);
	UE_LOGF(LogUnrealCanvasPunchDebug, Log, "hit test at (%.0f,%.0f): %ls, leaf %ls, tier %ls",
		Screen.X, Screen.Y,
		Path.IsValid() ? TEXT("hit") : TEXT("nothing"),
		Path.IsValid() ? *Path.GetLastWidget()->GetTypeAsString() : TEXT("-"),
		Path.ContainsWidget(&Tier.Get()) ? TEXT("in path") : TEXT("NOT in path"));
	return Path;
}

/** Whether the widget and every widget above it are visible now. Evaluated, not
 *  cached: the panel collapses the whole punch while it is hidden, not ready or
 *  stale, and a widget under a collapsed ancestor keeps its last painted geometry. */
static bool IsShownNow(const TSharedRef<SWidget>& Widget)
{
	for (TSharedPtr<SWidget> Current = Widget; Current.IsValid(); Current = Current->GetParentWidget())
	{
		if (!Current->GetVisibility().IsVisible())
		{
			return false;
		}
	}
	return true;
}

static FPointerEvent PunchPointer(const FVector2f& At, const FVector2f& Last, FKey Button)
{
	return FPointerEvent(0, At, Last, TSet<FKey>({EKeys::LeftMouseButton}), Button, 0.0f, FModifierKeysState());
}

/** UnrealCanvas.HolePunch.KeepAwake. An offscreen editor has no visible window, so the
 *  editor idles it at a few frames a second, and every timing taken through the
 *  punch (a seek, a transcode) comes out in multiples of that tick. */
static bool GUnrealCanvasPunchKeepAwake = false;

static FAutoConsoleVariableRef CVarUnrealCanvasPunchKeepAwake(
	TEXT("UnrealCanvas.HolePunch.KeepAwake"),
	GUnrealCanvasPunchKeepAwake,
	TEXT("1 keeps a hidden or backgrounded editor ticking at full rate, for measuring the punch offscreen."));

// The opt-out reads the cvar each time, so it is registered once the editor
// exists, however early the value was set (an ini, the command line). It is
// removed at engine pre-exit, while GEditor is still up, so the editor never
// calls into this module after it is gone.
static FDelegateHandle GUnrealCanvasPunchKeepAwakeHandle;
static FDelayedAutoRegisterHelper GUnrealCanvasPunchKeepAwakeRegistration(EDelayedRegisterRunPhase::EndOfEngineInit, []()
{
	if (!GEditor)
	{
		return;
	}
	UEditorEngine::FShouldDisableCPUThrottling OptOut = UEditorEngine::FShouldDisableCPUThrottling::CreateLambda([]()
	{
		return GUnrealCanvasPunchKeepAwake;
	});
	GUnrealCanvasPunchKeepAwakeHandle = OptOut.GetHandle();
	GEditor->ShouldDisableCPUThrottlingDelegates.Add(MoveTemp(OptOut));
	FCoreDelegates::OnEnginePreExit.AddLambda([]()
	{
		if (GEditor)
		{
			GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAll([](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
			{
				return Delegate.GetHandle() == GUnrealCanvasPunchKeepAwakeHandle;
			});
		}
	});
});

static FAutoConsoleCommand GUnrealCanvasOpenPanel(
	TEXT("UnrealCanvas.OpenPanel"),
	TEXT("Open the Unreal Canvas canvas tab, the same way Tools > Unreal Canvas does."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		FGlobalTabmanager::Get()->TryInvokeTab(FUnrealCanvasBridgeModule::UnrealCanvasTabId);
	}));

static FAutoConsoleCommand GUnrealCanvasPunchStatus(
	TEXT("UnrealCanvas.HolePunch.Status"),
	TEXT("Log the latest punch rect: view kind, file, visibility, geometry, ready/failed."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		const UUnrealCanvasHolePunchBinding* Binding = FindPunchBinding();
		if (!Binding)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no punch binding: is the Unreal Canvas tab open?");
			return;
		}

		const FUnrealCanvasHolePunchRect R = Binding->GetLatest();
		UE_LOGF(LogUnrealCanvasPunchDebug,
			Log,
			"punch status: view='%ls' file='%ls' src='%ls' nav='%ls' vis=%d maxed=%d rect=(%.0f,%.0f %.0fx%.0f) dpr=%.2f "
			"seq=%lld ready=%d failed=%d",
			*R.View, *R.File, *R.SrcFile, *R.Nav, R.bVisible ? 1 : 0, R.bMaximized ? 1 : 0,
			R.Pos.X, R.Pos.Y, R.Size.X, R.Size.Y, R.Dpr, R.Seq,
			Binding->IsContentReadyForLatest() ? 1 : 0,
			Binding->IsContentFailedForLatest() ? 1 : 0);

		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "punch media: %ls", *SUnrealCanvasHolePunchMedia::DescribeLiveState());
		if (!R.File2.IsEmpty())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Log, "punch media B: %ls (wipe %.2f)", *SUnrealCanvasHolePunchMedia::DescribeLiveState(1), R.Wipe);
		}
		const TArray<FUnrealCanvasHolePunchRect> Extra = Binding->GetSurfaces();
		for (int32 Index = 0; Index < Extra.Num(); ++Index)
		{
			const FUnrealCanvasHolePunchRect& S = Extra[Index];
			UE_LOGF(LogUnrealCanvasPunchDebug, Log, "surface %d (slot %d): view='%ls' key='%ls' nav='%ls' vis=%d ready=%d autoplay=%d group='%ls' offset=%.3f zoom=%.2f media: %ls",
				Index, S.SurfaceSlot, *S.View, *S.Key, *S.Nav, S.bVisible ? 1 : 0, Binding->IsSurfaceInSlotReady(S.SurfaceSlot) ? 1 : 0,
				S.bAutoplay ? 1 : 0, *S.Group, S.Offset, S.ZoomScale, *SUnrealCanvasHolePunchMedia::DescribeLiveState(S.SurfaceSlot));
		}
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "tmv mip select: %ls, %d registration(s), %d media texture(s) tracked",
			UnrealCanvasPunchMipSelect::IsEnabled() ? TEXT("on") : TEXT("off"), FUnrealCanvasPunchTileVisibilityRegistration::NumLive(),
			FMediaTextureTracker::Get().GetTextures().Num());

		const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "keyboard focus: %ls",
			Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("none"));
	}));

static FAutoConsoleCommand GUnrealCanvasPunchKey(
	TEXT("UnrealCanvas.HolePunch.Key"),
	TEXT("Press and release a key the way the Windows message pump does, through "
	     "FSlateApplication::OnKeyDown/OnKeyChar/OnKeyUp with the Windows virtual-key code, "
	     "so it reaches whatever holds keyboard focus as a real keystroke would. "
	     "Argument: SpaceBar, Escape, Period, Comma, a letter or a digit, or a key name plus its VK code in hex."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.HolePunch.Key <KeyName> [vkHex]");
			return;
		}

		// A synthesized FKeyEvent carries whatever GetCodesFromKey knows, which is
		// nothing for OEM keys like Period, and CEF then reports the key as
		// "Unidentified". The platform codes are what a real press delivers.
		struct FKeyCodes
		{
			const TCHAR* Name;
			int32 Vk;
			TCHAR Char;
		};
		static const FKeyCodes Known[] = {
			{ TEXT("SpaceBar"), 0x20, TEXT(' ') },
			{ TEXT("Escape"), 0x1B, 0 },
			{ TEXT("Period"), 0xBE, TEXT('.') },
			{ TEXT("Comma"), 0xBC, TEXT(',') },
		};
		int32 Vk = 0;
		TCHAR Char = 0;
		for (const FKeyCodes& K : Known)
		{
			if (Args[0].Equals(K.Name, ESearchCase::IgnoreCase))
			{
				Vk = K.Vk;
				Char = K.Char;
			}
		}
		if (Args.Num() > 1)
		{
			Vk = FParse::HexNumber(*Args[1]);
		}
		// Slate finds a letter's or a digit's key by the character a real press
		// carries with its key code, which is upper case, and types the lower case.
		TCHAR DownChar = Char;
		if (Args[0].Len() == 1 && FChar::IsAlnum(Args[0][0]))
		{
			Vk = DownChar = FChar::ToUpper(Args[0][0]);
			Char = FChar::ToLower(Args[0][0]);
		}
		if (Vk == 0)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no VK code for '%ls': pass it as a second argument", *Args[0]);
			return;
		}

		FSlateApplication& Slate = FSlateApplication::Get();
		const TSharedPtr<SWidget> Focused = Slate.GetKeyboardFocusedWidget();
		Slate.OnKeyDown(Vk, DownChar, false);
		if (Char != 0)
		{
			Slate.OnKeyChar(Char, false);
		}
		Slate.OnKeyUp(Vk, DownChar, false);

		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "key %ls (vk 0x%X) sent to %ls", *Args[0], Vk,
			Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("nothing focused"));
	}));

static FAutoConsoleCommand GUnrealCanvasPunchFocus(
	TEXT("UnrealCanvas.HolePunch.Focus"),
	TEXT("Frame the 3D content again, as F over the punch does: outside a drag the punch hands keys to the page, "
	     "and the page asks the binding to focus."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		UUnrealCanvasHolePunchBinding* Binding = FindPunchBinding();
		if (!Binding)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no punch binding: is the Unreal Canvas tab open?");
			return;
		}
		Binding->Focus();
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "focus requested");
	}));

static FAutoConsoleCommand GUnrealCanvasPunchClick(
	TEXT("UnrealCanvas.HolePunch.Click"),
	TEXT("Synthesize a left click inside the punch rect through Slate's real hit test. "
	     "The video punch takes no input, so the click reaches the page under it, which "
	     "toggles play on the picture. Optional arguments: u v in 0..1 across the rect, "
	     "default 0.5 0.5."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const TSharedPtr<SUnrealCanvasHolePunchMedia> Tier = SUnrealCanvasHolePunchMedia::GetLive();
		if (!Tier.IsValid())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no media tier");
			return;
		}

		const float U = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.5f;
		const float V = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.5f;

		// From the tier's own geometry: the punch rect arrives in the web page's
		// coordinate space, which is not the panel's, and guessing the offset
		// between them is how a click lands next to the thing it meant to hit.
		// A collapsed widget, or one under a collapsed ancestor, keeps the geometry
		// of the last frame it was painted: a click aimed from it would land on
		// whatever UI is there now.
		const UUnrealCanvasHolePunchBinding* PunchBinding = FindPunchBinding();
		const FGeometry Geometry = Tier->GetCachedGeometry();
		if (!PunchBinding || !FUnrealCanvasPunchMediaKinds::Contains(PunchBinding->GetLatest().View)
			|| !IsShownNow(Tier.ToSharedRef())
			|| Geometry.GetLocalSize().X < 1.0 || Geometry.GetLocalSize().Y < 1.0)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no video on the punch");
			return;
		}
		const FVector2f Screen = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2f(static_cast<float>(U), static_cast<float>(V)));

		FSlateApplication& Slate = FSlateApplication::Get();
		const FWidgetPath Path = PunchPathAt(Tier.ToSharedRef(), Screen);
		if (Path.IsValid())
		{
			Slate.RoutePointerDownEvent(Path, PunchPointer(Screen, Screen, EKeys::LeftMouseButton));
			Slate.RoutePointerUpEvent(Path, PunchPointer(Screen, Screen, EKeys::LeftMouseButton));
		}

		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "clicked punch at u=%.2f v=%.2f (screen %.0f,%.0f); media now: %ls",
			U, V, Screen.X, Screen.Y, *SUnrealCanvasHolePunchMedia::DescribeLiveState());
	}));

/** A drag's arguments after its four coordinates, in any order: a step count,
 *  a button (Left, Right or Middle) and PerTick. */
struct FUnrealCanvasDragOptions
{
	int32 Steps = 12;
	FKey Button = EKeys::LeftMouseButton;
	bool bPerTick = false;
};

static FUnrealCanvasDragOptions ParseDragOptions(const TArray<FString>& Args, int32 First)
{
	FUnrealCanvasDragOptions Options;
	for (int32 Index = First; Index < Args.Num(); ++Index)
	{
		const FString& Arg = Args[Index];
		if (Arg == TEXT("PerTick"))
		{
			Options.bPerTick = true;
		}
		else if (Arg == TEXT("Left") || Arg == TEXT("Right") || Arg == TEXT("Middle"))
		{
			Options.Button = Arg == TEXT("Right") ? EKeys::RightMouseButton
				: Arg == TEXT("Middle") ? EKeys::MiddleMouseButton : EKeys::LeftMouseButton;
		}
		else if (Arg.IsNumeric())
		{
			Options.Steps = FMath::Max(1, FCString::Atoi(*Arg));
		}
		else
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "ignored drag argument '%ls'", *Arg);
		}
	}
	return Options;
}

static FAutoConsoleCommand GUnrealCanvasPunchDrag(
	TEXT("UnrealCanvas.HolePunch.Drag"),
	TEXT("Synthesize a mouse drag across the 3D punch through Slate's real hit test, to "
	     "check orbiting and a mesh wipe's divider offscreen. Arguments: u0 v0 u1 v1 in "
	     "0..1 across the rect, then optionally and in any order the step count (default "
	     "12), the button (Left, Right or Middle; default Left), PerTick to send one move "
	     "per editor tick (a drag that lasts, as a hand's does) instead of all in one "
	     "frame, and Slot=N to drag on another viewport: 1 a wipe's B side, 2+ the extra "
	     "surfaces."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& AllArgs)
	{
		// Slot=N comes out first, so the positions below hold wherever it was given.
		int32 Slot = 0;
		TArray<FString> Args;
		for (const FString& Arg : AllArgs)
		{
			if (Arg.StartsWith(TEXT("Slot=")))
			{
				Slot = FCString::Atoi(*Arg.RightChop(5));
			}
			else
			{
				Args.Add(Arg);
			}
		}
		const TSharedPtr<SUnrealCanvasHolePunchViewport> Viewport = SUnrealCanvasHolePunchViewport::GetLive(Slot);
		if (Args.Num() < 4 || !Viewport.IsValid() || !IsShownNow(Viewport.ToSharedRef()))
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.HolePunch.Drag u0 v0 u1 v1 [steps] [Left|Right|Middle], with a 3D punch showing");
			return;
		}
		const FGeometry Geometry = Viewport->GetCachedGeometry();
		auto At = [&Geometry](const FString& U, const FString& V)
		{
			return Geometry.LocalToAbsolute(Geometry.GetLocalSize() * FVector2f(FCString::Atof(*U), FCString::Atof(*V)));
		};
		const FVector2f From = At(Args[0], Args[1]);
		const FVector2f To = At(Args[2], Args[3]);
		const FUnrealCanvasDragOptions Options = ParseDragOptions(Args, 4);
		const int32 Steps = Options.Steps;
		const FKey Button = Options.Button;

		// Every event goes down the press's path, as a captured drag does:
		// the widget that took the press may not be under the cursor later.
		FSlateApplication& Slate = FSlateApplication::Get();
		const FWidgetPath Path = PunchPathAt(Viewport.ToSharedRef(), From);
		if (!Path.IsValid())
		{
			return;
		}
		const TSet<FKey> Pressed({Button});
		Slate.RoutePointerDownEvent(Path, FPointerEvent(0, From, From, Pressed, Button, 0.0f, FModifierKeysState()));
		if (Options.bPerTick)
		{
			// One move per tick, then the release: the camera moves across many frames.
			// The path is held weakly and resolved every tick, so a panel closed or
			// rebuilt meanwhile (F11) ends the drag rather than feeding stale widgets.
			int32 Step = 0;
			FVector2f Last = From;
			const FWeakWidgetPath WeakPath(Path);
			const TWeakPtr<SUnrealCanvasHolePunchViewport> WeakViewport = Viewport;
			FTSTicker::GetCoreTicker().AddTicker(TEXT("UnrealCanvasPunchDrag"), 0.0f,
				[WeakPath, WeakViewport, From, To, Steps, Button, Pressed, Step, Last](float) mutable
				{
					const TSharedPtr<SUnrealCanvasHolePunchViewport> LiveViewport = WeakViewport.Pin();
					FWidgetPath LivePath;
					if (!LiveViewport.IsValid() || !IsShownNow(LiveViewport.ToSharedRef())
						|| WeakPath.ToWidgetPath(LivePath) != FWeakWidgetPath::EPathResolutionResult::Live)
					{
						// Release through Slate's own routing, so whatever holds the
						// capture from the press lets go of the button.
						FSlateApplication::Get().ProcessMouseButtonUpEvent(
							FPointerEvent(0, Last, Last, TSet<FKey>(), Button, 0.0f, FModifierKeysState()));
						UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "the punch went away during the drag");
						return false;
					}
					FSlateApplication& App = FSlateApplication::Get();
					if (++Step <= Steps)
					{
						const FVector2f Point = FMath::Lerp(From, To, float(Step) / float(Steps));
						App.RoutePointerMoveEvent(LivePath, FPointerEvent(0, Point, Last, Pressed, EKeys::Invalid, 0.0f, FModifierKeysState()), false);
						Last = Point;
						return true;
					}
					App.RoutePointerUpEvent(LivePath, FPointerEvent(0, To, Last, TSet<FKey>(), Button, 0.0f, FModifierKeysState()));
					return false;
				});
			UE_LOGF(LogUnrealCanvasPunchDebug, Log, "dragging %ls over %d ticks, pressed on %ls", *Button.ToString(), Steps, *Path.GetLastWidget()->GetTypeAsString());
			return;
		}
		FVector2f Last = From;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const FVector2f Point = FMath::Lerp(From, To, float(Step) / float(Steps));
			Slate.RoutePointerMoveEvent(Path, FPointerEvent(0, Point, Last, Pressed, EKeys::Invalid, 0.0f, FModifierKeysState()), false);
			Last = Point;
		}
		Slate.RoutePointerUpEvent(Path, FPointerEvent(0, To, Last, TSet<FKey>(), Button, 0.0f, FModifierKeysState()));
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "dragged %ls from (%ls,%ls) to (%ls,%ls) in %d steps, pressed on %ls",
			*Button.ToString(), *Args[0], *Args[1], *Args[2], *Args[3], Steps, *Path.GetLastWidget()->GetTypeAsString());
	}));

static FAutoConsoleCommand GUnrealCanvasPanelDrag(
	TEXT("UnrealCanvas.Panel.Drag"),
	TEXT("Synthesize a left-button drag across the Unreal Canvas page through Slate's real hit test, "
	     "the path a hand's mouse takes (Slate, the browser viewport, CEF), unlike CDP input, "
	     "which goes straight into CEF. Arguments: x0 y0 x1 y1 in the page's CSS pixels, then "
	     "optionally and in any order the step count (default 12) and PerTick for one move "
	     "per editor tick."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const UUnrealCanvasHolePunchBinding* PunchBinding = FindPunchBinding();
		const TSharedPtr<SWidget> Browser = PunchBinding ? PunchBinding->GetBrowserWidget() : nullptr;
		if (Args.Num() < 4 || !PunchBinding || !Browser.IsValid())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.Panel.Drag x0 y0 x1 y1 [steps] [PerTick], with the Unreal Canvas panel open");
			return;
		}
		// CSS pixels to the browser's local units, as the punch rect converts them.
		const FGeometry Geometry = Browser->GetTickSpaceGeometry();
		const float Dpr = PunchBinding->GetLatest().Dpr > 0.0f ? PunchBinding->GetLatest().Dpr : 1.0f;
		const float CssToLocal = Geometry.Scale > 0.0f ? Dpr / Geometry.Scale : 1.0f;
		auto At = [&](const FString& X, const FString& Y)
		{
			return Geometry.LocalToAbsolute(FVector2f(FCString::Atof(*X), FCString::Atof(*Y)) * CssToLocal);
		};
		const FVector2f From = At(Args[0], Args[1]);
		const FVector2f To = At(Args[2], Args[3]);
		const FUnrealCanvasDragOptions Options = ParseDragOptions(Args, 4);
		const int32 Steps = Options.Steps;
		const bool bPerTick = Options.bPerTick;

		const FWidgetPath Path = PathInWindow(FSlateApplication::Get().FindWidgetWindow(Browser.ToSharedRef()), From);
		if (!Path.IsValid())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "nothing under (%.0f,%.0f)", From.X, From.Y);
			return;
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSet<FKey> Pressed({EKeys::LeftMouseButton});
		Slate.RoutePointerDownEvent(Path, FPointerEvent(0, From, From, Pressed, EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "page drag from (%ls,%ls) to (%ls,%ls), pressed on %ls",
			*Args[0], *Args[1], *Args[2], *Args[3], *Path.GetLastWidget()->GetTypeAsString());
		// Moves and the release follow the capture the press took, as Slate
		// routes them for a real drag. Without a captor they go down the
		// press's path: Slate's own lookup finds no window offscreen.
		const FWeakWidgetPath WeakPath(Path);
		auto Move = [Pressed, WeakPath](const FVector2f& Point, const FVector2f& Last)
		{
			FSlateApplication& App = FSlateApplication::Get();
			const FPointerEvent Event(0, Point, Last, Pressed, EKeys::Invalid, 0.0f, FModifierKeysState());
			FWidgetPath LivePath;
			if (App.HasAnyMouseCaptor())
			{
				App.ProcessMouseMoveEvent(Event, false);
			}
			else if (WeakPath.ToWidgetPath(LivePath) == FWeakWidgetPath::EPathResolutionResult::Live)
			{
				App.RoutePointerMoveEvent(LivePath, Event, false);
			}
		};
		auto Release = [WeakPath](const FVector2f& Point, const FVector2f& Last)
		{
			FSlateApplication& App = FSlateApplication::Get();
			const FPointerEvent Event(0, Point, Last, TSet<FKey>(), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			FWidgetPath LivePath;
			if (App.HasAnyMouseCaptor())
			{
				App.ProcessMouseButtonUpEvent(Event);
			}
			else if (WeakPath.ToWidgetPath(LivePath) == FWeakWidgetPath::EPathResolutionResult::Live)
			{
				App.RoutePointerUpEvent(LivePath, Event);
			}
		};
		if (bPerTick)
		{
			int32 Step = 0;
			FVector2f Last = From;
			FTSTicker::GetCoreTicker().AddTicker(TEXT("UnrealCanvasPanelDrag"), 0.0f,
				[From, To, Steps, Step, Last, Move, Release](float) mutable
				{
					if (++Step <= Steps)
					{
						const FVector2f Point = FMath::Lerp(From, To, float(Step) / float(Steps));
						Move(Point, Last);
						Last = Point;
						return true;
					}
					Release(To, Last);
					return false;
				});
			return;
		}
		FVector2f Last = From;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const FVector2f Point = FMath::Lerp(From, To, float(Step) / float(Steps));
			Move(Point, Last);
			Last = Point;
		}
		Release(To, Last);
	}));

static FAutoConsoleCommand GUnrealCanvasPunchControl(
	TEXT("UnrealCanvas.HolePunch.Control"),
	TEXT("Send one transport command through the same entry point the web player uses "
	     "and log the state it answers with. Arguments: play | pause | state | seek <seconds>."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UUnrealCanvasHolePunchBinding* Binding = FindPunchBinding();
		const bool bSeek = Args.Num() > 0 && Args[0] == TEXT("seek");
		if (!Binding || Args.Num() < 1 || (bSeek && (Args.Num() < 2 || !FCString::IsNumeric(*Args[1]))))
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.HolePunch.Control play|pause|state|seek <seconds>");
			return;
		}

		const FString Command = bSeek
			? FString::Printf(TEXT("{\"op\":\"seek\",\"time\":%s}"), *Args[1])
			: FString::Printf(TEXT("{\"op\":\"%s\"}"), *Args[0]);
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "control %ls -> %ls", *Command, *Binding->MediaControl(Command));
	}));

static FAutoConsoleCommand GUnrealCanvasPunchGroup(
	TEXT("UnrealCanvas.HolePunch.Group"),
	TEXT("Drive a video sync group through the same entry point the web transport uses (MediaControl's group ops) "
	     "and log the group state it answers with: every member's time, readiness and offset. "
	     "Arguments: <group id> play | pause | state | seek <seconds>."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UUnrealCanvasHolePunchBinding* Binding = FindPunchBinding();
		const bool bSeek = Args.Num() > 1 && Args[1] == TEXT("seek");
		const bool bKnown = Args.Num() > 1
			&& (bSeek || Args[1] == TEXT("play") || Args[1] == TEXT("pause") || Args[1] == TEXT("state"));
		if (!Binding || !bKnown || (bSeek && (Args.Num() < 3 || !FCString::IsNumeric(*Args[2]))))
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.HolePunch.Group <group id> play|pause|state|seek <seconds>");
			return;
		}

		const TSharedRef<FJsonObject> Command = MakeShared<FJsonObject>();
		Command->SetStringField(TEXT("op"), TEXT("group"));
		Command->SetStringField(TEXT("group"), Args[0]);
		Command->SetStringField(TEXT("action"), Args[1]);
		if (bSeek)
		{
			Command->SetNumberField(TEXT("time"), FCString::Atod(*Args[2]));
		}
		FString Json;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		FJsonSerializer::Serialize(Command, Writer);
		const FString State = Binding->MediaControl(Json);
		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "group %ls -> %ls", *Json, State.IsEmpty() ? TEXT("\"\" (no punched surface names the group)") : *State);
	}));

static FAutoConsoleCommand GUnrealCanvasMakeTmv(
	TEXT("UnrealCanvas.HolePunch.MakeTmv"),
	TEXT("Queue a TMV transcode of a file into the punch's cache, as Make TMV does, with no player open. "
	     "Arguments: absolute path, then optionally the player that reads it (default ElectraPlayer)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.HolePunch.MakeTmv <path> [player]");
			return;
		}
		FUnrealCanvasPunchTmvCache::Request(Args[0], FName(Args.Num() > 1 ? *Args[1] : TEXT("ElectraPlayer")), /*bRetryFailed*/ true);
	}));

static FAutoConsoleCommand GUnrealCanvasDropFiles(
	TEXT("UnrealCanvas.DropFiles"),
	TEXT("Drop files from disk on the Unreal Canvas panel as an OS drag would, routed through the "
	     "panel's widgets the way Slate routes one: drag-enter to every widget under the point, "
	     "drag-over and drop bubbling up from the innermost. Arguments: u v (0..1 across the "
	     "panel) then one or more absolute paths."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(FUnrealCanvasBridgeModule::UnrealCanvasTabId);
		if (!Tab.IsValid() || Args.Num() < 3)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "usage: UnrealCanvas.DropFiles u v <path> [path...] (with the Unreal Canvas tab open)");
			return;
		}

		const TSharedRef<SWidget> Content = Tab->GetContent();
		const FGeometry Geometry = Content->GetCachedGeometry();
		const FVector2f Screen = Geometry.LocalToAbsolute(
			Geometry.GetLocalSize() * FVector2f(FCString::Atof(*Args[0]), FCString::Atof(*Args[1])));
		const FWidgetPath Path = PathInWindow(FSlateApplication::Get().FindWidgetWindow(Content), Screen);
		if (!Path.IsValid())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "nothing under (%.0f,%.0f)", Screen.X, Screen.Y);
			return;
		}

		TArray<FString> Files(Args.GetData() + 2, Args.Num() - 2);
		const TSharedRef<FExternalDragOperation> Operation = FExternalDragOperation::NewFiles(Files);
		const FPointerEvent Pointer(0, Screen, Screen, TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
		const FDragDropEvent Event(Pointer, Operation);

		for (int32 i = 0; i < Path.Widgets.Num(); ++i)
		{
			Path.Widgets[i].Widget->OnDragEnter(Path.Widgets[i].Geometry, Event);
		}

		// Drag-over every tick for a while before the drop, as a real drag does:
		// the browser only takes a drop the page has answered a drag-over for,
		// and that answer comes back from the renderer a few frames later. The
		// panel is looked up again every tick, so a tab closed or rebuilt
		// meanwhile (F11) ends the drag rather than feeding stale widgets.
		const double DropAt = FPlatformTime::Seconds() + 0.5;
		const FVector2f UV(FCString::Atof(*Args[0]), FCString::Atof(*Args[1]));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Operation, UV, DropAt, NumFiles = Files.Num()](float) -> bool
			{
				const TSharedPtr<SDockTab> LiveTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FUnrealCanvasBridgeModule::UnrealCanvasTabId);
				if (!LiveTab.IsValid())
				{
					UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "Unreal Canvas tab closed during the drag");
					return false;
				}
				const TSharedRef<SWidget> LiveContent = LiveTab->GetContent();
				const FGeometry LiveGeometry = LiveContent->GetCachedGeometry();
				const FVector2f Screen = LiveGeometry.LocalToAbsolute(LiveGeometry.GetLocalSize() * UV);
				const FWidgetPath Path = PathInWindow(FSlateApplication::Get().FindWidgetWindow(LiveContent), Screen);
				if (!Path.IsValid())
				{
					UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "the drag point left the panel");
					return false;
				}
				const FPointerEvent Pointer(0, Screen, Screen, TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
				const FDragDropEvent Event(Pointer, Operation);

				for (int32 i = Path.Widgets.Num() - 1; i >= 0; --i)
				{
					if (Path.Widgets[i].Widget->OnDragOver(Path.Widgets[i].Geometry, Event).IsEventHandled())
					{
						break;
					}
				}
				if (FPlatformTime::Seconds() < DropAt)
				{
					return true;
				}

				FString DroppedOn = TEXT("nothing");
				for (int32 i = Path.Widgets.Num() - 1; i >= 0; --i)
				{
					if (Path.Widgets[i].Widget->OnDrop(Path.Widgets[i].Geometry, Event).IsEventHandled())
					{
						DroppedOn = Path.Widgets[i].Widget->GetTypeAsString();
						break;
					}
				}
				UE_LOGF(LogUnrealCanvasPunchDebug, Log, "dropped %d file(s) at (%.0f,%.0f), taken by %ls",
					NumFiles, Screen.X, Screen.Y, *DroppedOn);
				return false;
			}));
	}));

static FAutoConsoleCommand GUnrealCanvasPunchDumpFrame(
	TEXT("UnrealCanvas.HolePunch.DumpFrame"),
	TEXT("Write the still the web probe would receive from getframe to a JPEG. "
	     "Optional argument: output path, default <ProjectSaved>/UnrealCanvasPunchFrame.jpg"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UUnrealCanvasHolePunchBinding* Binding = FindPunchBinding();
		if (!Binding)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "no punch binding: is the Unreal Canvas tab open?");
			return;
		}

		// Goes through the binding, not straight to a tier, so the tier routing is
		// part of what gets tested. Answered when the capture finishes.
		const FString Path = Args.Num() > 0
			? Args[0]
			: FPaths::ProjectSavedDir() / TEXT("UnrealCanvasPunchFrame.jpg");
		const FString View = Binding->GetLatest().View;
		Binding->RequestFrame([Path, View](const FString& DataUrl)
		{
			int32 Comma = INDEX_NONE;
			if (DataUrl.IsEmpty() || !DataUrl.FindChar(TEXT(','), Comma))
			{
				UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "getframe returned nothing (view '%ls')", *View);
				return;
			}

			TArray<uint8> Bytes;
			if (!FBase64::Decode(DataUrl.Mid(Comma + 1), Bytes))
			{
				UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "getframe payload was not valid base64");
				return;
			}

			if (!FFileHelper::SaveArrayToFile(Bytes, *Path))
			{
				UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "could not write %ls", *Path);
				return;
			}

			UE_LOGF(LogUnrealCanvasPunchDebug, Log, "punch frame (view '%ls'): %d bytes -> %ls", *View, Bytes.Num(), *Path);
		});
	}));

static FAutoConsoleCommand GUnrealCanvasPunchDumpPanel(
	TEXT("UnrealCanvas.HolePunch.DumpPanel"),
	TEXT("Write a PNG of the whole Unreal Canvas panel: the CEF page with the punch overlay "
	     "composited over it, which is what the user actually sees. "
	     "Optional argument: output path, default <ProjectSaved>/UnrealCanvasPanel.png"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const TSharedPtr<SDockTab> Tab =
			FGlobalTabmanager::Get()->FindExistingLiveTab(FUnrealCanvasBridgeModule::UnrealCanvasTabId);
		if (!Tab.IsValid())
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "Unreal Canvas tab is not open");
			return;
		}

		TArray<FColor> Pixels;
		FIntVector Size(0, 0, 0);
		if (!FSlateApplication::Get().TakeScreenshot(Tab->GetContent(), Pixels, Size)
			|| Size.X <= 0 || Size.Y <= 0)
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "Slate screenshot failed");
			return;
		}

		// Slate hands back the window's alpha, which is not meaningful here and
		// would make the PNG read as transparent.
		for (FColor& C : Pixels)
		{
			C.A = 255;
		}

		IImageWrapperModule& Wrappers =
			FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Png = Wrappers.CreateImageWrapper(EImageFormat::PNG);
		if (!Png.IsValid()
			|| !Png->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8))
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "PNG encode failed");
			return;
		}

		const FString Path = Args.Num() > 0
			? Args[0]
			: FPaths::ProjectSavedDir() / TEXT("UnrealCanvasPanel.png");
		if (!FFileHelper::SaveArrayToFile(Png->GetCompressed(), *Path))
		{
			UE_LOGF(LogUnrealCanvasPunchDebug, Warning, "could not write %ls", *Path);
			return;
		}

		UE_LOGF(LogUnrealCanvasPunchDebug, Log, "panel shot: %dx%d -> %ls", Size.X, Size.Y, *Path);
	}));
