// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/Text/WasmPlatformTextField.h"
#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Internationalization/Text.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/ConfigCacheIni.h"
#include "Templates/UniquePtr.h"
#include "Widgets/Input/IVirtualKeyboardEntry.h"
#include <atomic>
#include <pthread.h>
#include <stdlib.h>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DEFINE_LOG_CATEGORY_STATIC(LogWasmTextField, Log, All);

namespace UE::Wasm::TextField
{
	/** The page field's kind, which picks the keyboard's layout. The page has the same numbers */
	enum class EKind : int32 { Text, Number, Url, Email, Password };

	namespace
	{
		// Game thread only
		TWeakPtr<IVirtualKeyboardEntry> GEntry;
		/** Counts the text boxes shown, so text the page sent for an earlier one is dropped */
		int32 GSession = 0;
		/** The text the page field and the text box last agreed on: what the last show gave the field, or what the field
		 *  last sent */
		FString GPageText;
		/** Written by the game thread at each show, read by the main thread when the page sends text */
		std::atomic<pthread_t> GGameThread{};

		struct FShowRequest
		{
			int32 Session = 0;
			EKind Kind = EKind::Text;
			bool bMultiline = false;
			bool bAutocorrect = false;
			/** The field keeps its text and caret: a show for the text box that already has the keyboard */
			bool bKeepText = false;
			int32 RevealDelayMs = 0;
			int32 FadeInMs = 0;
			TArray<ANSICHAR> Utf8Text;
		};

		/** The text bar's timing, UWasmTargetSettings' KeyboardTextBarRevealDelayMs and KeyboardTextBarFadeInMs (the defaults
		 *  here are that class's and BaseWasmEngine.ini's) */
		struct FBarTiming
		{
			int32 RevealDelayMs = 150;
			int32 FadeInMs = 100;
		};

		const FBarTiming& GetBarTiming()
		{
			static const FBarTiming Timing = []()
			{
				constexpr int32 MaxMs = 1000;
				const TCHAR* Section = TEXT("/Script/WasmTargetPlatform.WasmTargetSettings");
				FBarTiming Read;
				if (GConfig)
				{
					GConfig->GetInt(Section, TEXT("KeyboardTextBarRevealDelayMs"), Read.RevealDelayMs, GEngineIni);
					GConfig->GetInt(Section, TEXT("KeyboardTextBarFadeInMs"), Read.FadeInMs, GEngineIni);
				}
				Read.RevealDelayMs = FMath::Clamp(Read.RevealDelayMs, 0, MaxMs);
				Read.FadeInMs = FMath::Clamp(Read.FadeInMs, 0, MaxMs);
				UE_LOGF(LogWasmTextField, Display, "Wasm text field: the text bar waits %d ms and fades in over %d ms", Read.RevealDelayMs, Read.FadeInMs);
				return Read;
			}();
			return Timing;
		}

		struct FPageText
		{
			int32 Session = 0;
			FString Text;
		};

		EKind KindOf(EKeyboardType Type)
		{
			switch (Type)
			{
			case EKeyboardType::Keyboard_Number: return EKind::Number;
			case EKeyboardType::Keyboard_Web: return EKind::Url;
			case EKeyboardType::Keyboard_Email: return EKind::Email;
			case EKeyboardType::Keyboard_Password: return EKind::Password;
			default: return EKind::Text;
			}
		}

		void ApplyPageText(const FPageText& PageText)
		{
			const TSharedPtr<IVirtualKeyboardEntry> Entry = GEntry.Pin();
			if (PageText.Session == GSession && Entry.IsValid())
			{
				Entry->SetTextFromVirtualKeyboard(FText::FromString(PageText.Text), ETextEntryType::TextEntryUpdated);
				GPageText = PageText.Text;
			}
		}
	}
}

/**
 * Main thread: focuses the page's field for a text box, with that box's text. An input (a single line), a password input (a
 * password box) and a textarea (several lines), made on the first call and kept; Module.ueTextField is their state.
 * - A field no text box is using is not rendered, and holds no text. The field of a text box whose keyboard is not up (a
 *   hardware keyboard, a keyboard the player closed) is 1 CSS pixel, transparent and fixed at the page's corner, with a 16px
 *   font: the browser neither scrolls to it nor zooms in on it (iOS zooms on a smaller font).
 * - While the keyboard is up (the visual viewport is shorter than the page) the field is a white bar across the bottom of the
 *   visual viewport, just above the keyboard, as the native Android keyboard's input field is (GameActivity's
 *   VirtualKeyboardInput): the keyboard can cover the text box itself, and the player sees and edits the text in the bar.
 * - The browser opens the keyboard only inside a user activation. A tap's touchstart gives none and Slate focuses the text box
 *   on it, so this call can come before the activation, and Safari wants the focus made inside the tap's own event: the
 *   touchend listener focuses the field again there while the keyboard is wanted and not up.
 * - A field that already has the focus is blurred first: focusing it again would be no change, and no keyboard.
 * - The canvas keeps its CSS height while the keyboard is wanted. The keyboard changes the page's bottom safe-area inset and
 *   with it the canvas's box; the engine then sizes the canvas again, and a canvas given a new size is cleared, which flashed
 *   the game each time the keyboard opened and closed. The height is the page's again at the first window resize after the
 *   keyboard is no longer wanted (the browser sends one when the keyboard has closed) and after a second without one. At a
 *   resize that changes the window's width (a rotation) the canvas takes and keeps the new orientation's height.
 */
EM_JS(void, WasmTextField_Show, (int Session, double TextAddress, int KeepText, int Kind, int Multiline, int Autocorrect, int RevealDelayMs, int FadeInMs), {
	if (typeof document === "undefined" || typeof Module === "undefined" || !document.body) { return; }
	var State = Module["ueTextField"];
	if (!State) {
		State = Module["ueTextField"] = { session: 0, wanted: false, element: null };
		// Both styles say the field's text can be selected: a page that turns selection off for everything (user-select: none
		// on the body, as a game page does to stop long-press menus) hands that to the fields, and Safari opens no keyboard
		// for such a field
		State.hiddenCss = "position:fixed;left:0;top:0;width:1px;height:1px;margin:0;padding:0;border:0;outline:0;opacity:0;font-size:16px;resize:none;pointer-events:none;-webkit-user-select:text;user-select:text";
		State.barCss = "position:fixed;left:env(safe-area-inset-left);top:0;width:calc(100% - env(safe-area-inset-left) - env(safe-area-inset-right));height:auto;box-sizing:border-box;margin:0;padding:8px 12px;border:0;border-radius:0;outline:0;opacity:1;font:16px/1.3 system-ui,sans-serif;color:#000;background:#fff;resize:none;z-index:2147483647;pointer-events:auto;-webkit-user-select:text;user-select:text";
		// A field no text box is using is not rendered at all: it cannot take the focus or a touch, and assistive technology
		// does not list it (the native Android field leaves its layout when the keyboard hides)
		State.idleCss = "display:none";
		var Make = function(Tag, Id, Type) {
			var Element = document.createElement(Tag);
			Element.id = Id;
			if (Type) { Element.type = Type; }
			Element.tabIndex = -1;
			Element.autocomplete = "off";
			Element.spellcheck = false;
			Element.setAttribute("autocapitalize", "off");
			if (Tag === "textarea") { Element.rows = 2; }
			Element.style.cssText = State.idleCss;
			Element.addEventListener("input", function() {
				if (State.wanted && State.element === Element) { _WasmTextField_PageInput(State.session, stringToNewUTF8(Element.value)); }
			});
			document.body.appendChild(Element);
			return Element;
		};
		// A password box has a field of its own. Browsers remember that a field has held a password: Safari kept its Passwords
		// bar, and Chrome on Android its password keyboard, on a field that was a password input and became a text one again
		State.input = Make("input", "ue-text-field", "text");
		State.password = Make("input", "ue-text-password", "password");
		State.area = Make("textarea", "ue-text-area");
		State.fields = [State.input, State.password, State.area];
		// The keyboard is up when it takes more of the page than a browser bar does (80 CSS pixels)
		State.up = function() {
			var View = window.visualViewport;
			return !!View && window.innerHeight - View.height > 80;
		};
		// Safari opens the keyboard only for a focus made inside the tap's own event: the focus this function's caller makes
		// (from the game thread, outside the event) gives the field the focus there without a keyboard. So a tap that ends
		// while the keyboard is wanted and not up focuses the field again, from nothing
		window.addEventListener("touchend", function() {
			if (!State.wanted || (document.activeElement === State.element && State.up())) { return; }
			if (document.activeElement === State.element) { State.element.blur(); }
			State.element.focus({ preventScroll: true });
			State.tapFocus = performance.now();
		}, true);
		State.unpin = function() {
			if (State.unpinTimer) { clearTimeout(State.unpinTimer); State.unpinTimer = 0; }
			if (State.pinned) { State.pinned.style.height = State.pinnedHeight; State.pinned = null; }
		};
		State.pin = function(Canvas) {
			if (!Canvas || State.pinned || Canvas.clientHeight <= 0) { return; }
			State.pinned = Canvas;
			State.pinnedHeight = Canvas.style.height;
			State.pinnedWidth = window.innerWidth;
			Canvas.style.height = Canvas.clientHeight + "px";
		};
		// A rotation with the keyboard up: the browser lays the page out for the new orientation before the keyboard is back,
		// so the canvas takes the height it has there without the keyboard and keeps that one.
		// A resize that changes only the window's height leaves the pinned height alone, by design: on some browsers the
		// keyboard opening or closing is itself such a resize, and the page cannot tell it from the player resizing the
		// window (a split screen's divider). Following it would size and clear the canvas at each keyboard, the flash the
		// pin is there to stop; the cost is a canvas that is too tall or too short until the text box loses the keyboard
		window.addEventListener("resize", function() {
			var Canvas = State.pinned;
			if (!Canvas) { return; }
			if (!State.wanted) { State.unpin(); }
			else if (window.innerWidth !== State.pinnedWidth) { State.unpin(); State.pin(Canvas); }
		}, true);
		State.probe = document.createElement("div");
		State.probe.style.cssText = "position:fixed;left:0;top:0;width:0;height:0;visibility:hidden;pointer-events:none;padding-bottom:env(safe-area-inset-bottom)";
		document.body.appendChild(State.probe);
		// Chrome on Android ends the bottom safe-area inset (the gesture bar) while the keyboard is up but still counts that
		// strip in the visual viewport, so the keyboard's top edge is above the viewport's bottom by what the inset lost
		State.inset = function() { return parseFloat(getComputedStyle(State.probe).paddingBottom) || 0; };
		State.closedInset = 0;
		// Chrome on Android resizes the visual viewport when the keyboard starts to slide up, well before it lands, so a bar
		// shown at once hung over the game with no keyboard under it. The bar waits revealDelay after the keyboard is first
		// seen up, hidden and out of the way of touches, and then fades in over revealFade, as the native Android keyboard's
		// text field does. The page is not told how far the keyboard has come, so both are settings (this function's
		// RevealDelayMs and FadeInMs). A text box that takes over a keyboard already up gets its bar at once
		State.upSince = 0;
		State.bar = null;
		State.layout = function() {
			var View = window.visualViewport;
			var Up = State.up();
			var Now = performance.now();
			if (!Up) {
				State.closedInset = State.inset();
				State.upSince = 0;
			} else if (!State.upSince) {
				State.upSince = Now;
				setTimeout(State.layout, State.revealDelay + 5);
			}
			var Landed = Up && Now - State.upSince >= State.revealDelay;
			var Covered = Up ? Math.max(0, State.closedInset - State.inset()) : 0;
			State.fields.forEach(function(Element) {
				if (Landed && State.wanted && Element === State.element) {
					Element.style.cssText = State.barCss;
					Element.style.top = Math.max(0, Math.round(View.offsetTop + View.height - Covered - Element.offsetHeight)) + "px";
					if (State.bar !== Element) {
						State.bar = Element;
						if (State.revealFade > 0 && Element.animate) { Element.animate([{ opacity: 0 }, { opacity: 1 }], { duration: State.revealFade, easing: "linear" }); }
					}
				} else {
					if (State.bar === Element) { State.bar = null; }
					Element.style.cssText = (State.wanted && Element === State.element) ? State.hiddenCss : State.idleCss;
				}
			});
		};
		if (window.visualViewport) {
			window.visualViewport.addEventListener("resize", State.layout);
			window.visualViewport.addEventListener("scroll", State.layout);
		}
	}
	State.revealDelay = RevealDelayMs;
	State.revealFade = FadeInMs;
	if (State.unpinTimer) { clearTimeout(State.unpinTimer); State.unpinTimer = 0; }
	State.pin(Module["canvas"]);
	var Field = Multiline ? State.area : (Kind === 4 ? State.password : State.input);
	State.session = Session;
	State.wanted = true;
	State.element = Field;
	// Rendered before it takes the text and the focus: an idle field can do neither
	State.layout();
	Field.inputMode = ["text", "decimal", "url", "email", "text"][Kind] || "text";
	Field.setAttribute("autocorrect", Autocorrect ? "on" : "off");
	Field.setAttribute("enterkeyhint", Multiline ? "enter" : "done");
	if (!KeepText) {
		// wasm64: the pointer can arrive as a BigInt (UTF8ToString asserts on one)
		var Text = UTF8ToString(Number(TextAddress));
		if (Field.value !== Text) { Field.value = Text; }
		try { Field.setSelectionRange(Text.length, Text.length); } catch (e) {}
	}
	// A tap that just focused the field itself (the touchend listener) is left alone: a second focus would restart the keyboard
	if (!(document.activeElement === Field && performance.now() - (State.tapFocus || 0) < 500)) {
		if (document.activeElement === Field) { Field.blur(); }
		Field.focus({ preventScroll: true });
	}
	State.layout();
});

/** Main thread: the keyboard closes with the field's focus */
EM_JS(void, WasmTextField_Hide, (), {
	var State = typeof Module !== "undefined" ? Module["ueTextField"] : null;
	if (!State || !State.wanted) { return; }
	State.wanted = false;
	if (document.activeElement === State.element) { State.element.blur(); }
	// The text is the text box's; the page keeps no copy of it (a password least of all)
	State.fields.forEach(function(Element) { Element.value = ""; });
	if (State.pinned && !State.unpinTimer) { State.unpinTimer = setTimeout(State.unpin, 1000); }
	State.layout();
});

/** Main thread (the page field's input event): the field's whole text; Address is a UTF-8 string this frees */
extern "C" EMSCRIPTEN_KEEPALIVE void WasmTextField_PageInput(int Session, double Address)
{
	using namespace UE::Wasm::TextField;
	char* Utf8 = reinterpret_cast<char*>(UPTRINT(Address));
	if (!Utf8)
	{
		return;
	}
	FPageText* PageText = new FPageText{ Session, FString(UTF8_TO_TCHAR(Utf8)) };
	free(Utf8);
	// In order with the key events, which the main thread proxies to the game thread the same way
	if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), GGameThread.load(),
		[](void* Arg) { const TUniquePtr<FPageText> Owned(static_cast<FPageText*>(Arg)); ApplyPageText(*Owned); }, PageText))
	{
		delete PageText;
	}
}

FWasmPlatformTextField::~FWasmPlatformTextField()
{
	Hide();
}

void FWasmPlatformTextField::ShowVirtualKeyboard(bool bShow, int32 UserIndex, TSharedPtr<IVirtualKeyboardEntry> TextEntryWidget)
{
	using namespace UE::Wasm::TextField;
	if (!bShow || !TextEntryWidget.IsValid())
	{
		Hide();
		return;
	}

	// A show for the text box that already has the keyboard (a tap on it) whose text is still the field's: the field is the
	// editor, so it keeps its text, its caret and its session. Text it sent that is still on its way to this thread would
	// otherwise be dropped as an earlier text box's, and the field set back to the text from before it
	FString Text = TextEntryWidget->GetText().ToString();
	const bool bKeepText = bShown && GEntry.Pin() == TextEntryWidget && Text == GPageText;
	if (!bKeepText)
	{
		++GSession;
		GPageText = Text;
	}

	GGameThread = pthread_self();
	GEntry = TextEntryWidget;
	bShown = true;
	FPlatformApplicationMisc::SetPageTextField(TextEntryWidget->IsMultilineEntry() ? EWasmPageTextField::MultiLine : EWasmPageTextField::SingleLine);

	FShowRequest* Request = new FShowRequest();
	Request->Session = GSession;
	Request->bKeepText = bKeepText;
	Request->Kind = KindOf(TextEntryWidget->GetVirtualKeyboardType());
	Request->bMultiline = TextEntryWidget->IsMultilineEntry();
	Request->bAutocorrect = IPlatformTextField::ShouldUseVirtualKeyboardAutocorrect(TextEntryWidget);
	Request->RevealDelayMs = GetBarTiming().RevealDelayMs;
	Request->FadeInMs = GetBarTiming().FadeInMs;
	const FTCHARToUTF8 Converted(*Text);
	Request->Utf8Text.Append(Converted.Get(), Converted.Length());
	Request->Utf8Text.Add(0);

	// The text is not logged: it may be a password
	UE_LOGF(LogWasmTextField, Log, "Wasm text field: keyboard asked for text box %d (kind %d, %ls, %d characters)",
		Request->Session, int32(Request->Kind), Request->bMultiline ? TEXT("several lines") : TEXT("one line"), Converted.Length());

	const auto Show = [](void* Arg)
	{
		const TUniquePtr<FShowRequest> Owned(static_cast<FShowRequest*>(Arg));
		WasmTextField_Show(Owned->Session, double(UPTRINT(Owned->Utf8Text.GetData())), Owned->bKeepText ? 1 : 0, int(Owned->Kind), Owned->bMultiline ? 1 : 0, Owned->bAutocorrect ? 1 : 0,
			Owned->RevealDelayMs, Owned->FadeInMs);
	};
	if (emscripten_is_main_runtime_thread())
	{
		Show(Request);
	}
	// Async: Slate does not wait for the page, and the tap's touchend covers a show that arrives before the tap's activation
	else if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Show, Request))
	{
		delete Request;
	}
}

bool FWasmPlatformTextField::AllowMoveCursor()
{
	return !bShown;
}

void FWasmPlatformTextField::Hide()
{
	using namespace UE::Wasm::TextField;
	if (!bShown)
	{
		return;
	}
	bShown = false;
	GEntry.Reset();
	++GSession;
	// No copy of the text box's text outlives the keyboard (it may be a password)
	GPageText.Empty();
	FPlatformApplicationMisc::SetPageTextField(EWasmPageTextField::None);
	UE_LOGF(LogWasmTextField, Log, "Wasm text field: keyboard closed");
	if (emscripten_is_main_runtime_thread())
	{
		WasmTextField_Hide();
	}
	else
	{
		emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void*) { WasmTextField_Hide(); }, nullptr);
	}
}
