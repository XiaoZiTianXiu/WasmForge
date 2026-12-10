// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_CEF3

#include "CEF/CEFWebBrowserWindow.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "IWebBrowserSingleton.h"
#include "IWebBrowserWindow.h"
#include "Math/IntPoint.h"
#include "Misc/DateTime.h"
#include "Misc/Timespan.h"
#include "Templates/SharedPointer.h"
#include "UObject/Package.h"
#include "WebBrowserModule.h"
#include "WebBrowserSingleton.h"

namespace UE::WebBrowser::Private::JSBindingsTest
{
	/** Lower case, so the page finds it whether or not the window lowers binding names. */
	const TCHAR* const ProbeBindingName = TEXT("webbrowserbindingprobe");

	/** Served through the window's own request interception; the reserved TLD never reaches the network. */
	const TCHAR* const ProbeURL = TEXT("http://webbrowser-tests.invalid/jsbindings");

	const TCHAR* const RefusedCallWarning = TEXT("Refused UE::ExecuteUObjectMethod from a frame that is not the main frame");

	const FIntPoint ProbeViewportSize(640, 480);

	/**
	 * Adds a same-origin and a sandboxed iframe and reports what each frame sees ("types:..."). RunCalls() then calls
	 * ExecuteUbergraph (a no-op on a package) on each frame's binding and reports "done:..." with resolved, rejected, threw,
	 * timeout or none per frame. The same-origin frame's binding is called from main-frame script, so the binding's frame
	 * decides, not the caller's. The iframes poll because an out-of-process frame gets its bindings late.
	 */
	const TCHAR* const ProbePage = TEXT(R"html(<!DOCTYPE html>
<html><head><title>pending</title></head><body><script>
var Results = { main: null, same: null, sandboxed: null, mainCall: null, sameCall: null, sandboxedCall: null };
var SameOrigin = null;
var Sandboxed = null;
function ProbeOf(Global) { return Global.ue && Global.ue.webbrowserbindingprobe; }
function CallProbe(Global, Done) {
	var Probe = ProbeOf(Global);
	if (!Probe) { Done('none'); return; }
	var Settled = false;
	function Finish(Outcome) { if (!Settled) { Settled = true; Done(Outcome); } }
	setTimeout(function () { Finish('timeout'); }, 5000);
	try { (Probe.executeubergraph || Probe.ExecuteUbergraph).call(Probe, 0).then(function () { Finish('resolved'); }, function () { Finish('rejected'); }); }
	catch (Error) { Finish('threw'); }
}
function Report(Prefix, Keys) {
	document.title = Prefix + Keys.map(function (Key) { return Key + '=' + Results[Key]; }).join(';');
}
function ReportTypesIfReady() {
	if (Results.same !== null && Results.sandboxed !== null) { Report('types:', ['main', 'same', 'sandboxed']); }
}
function ReportCallsIfDone() {
	if (Results.mainCall !== null && Results.sameCall !== null && Results.sandboxedCall !== null) {
		Report('done:', ['main', 'mainCall', 'same', 'sameCall', 'sandboxed', 'sandboxedCall']);
	}
}
window.addEventListener('message', function (Event) {
	if (!Event.data) { return; }
	if (Event.data.probe === 'sandboxed') { Results.sandboxed = Event.data.type; ReportTypesIfReady(); }
	if (Event.data.probe === 'sandboxedCall') { Results.sandboxedCall = Event.data.outcome; ReportCallsIfDone(); }
});
function RunCalls() {
	CallProbe(window, function (Outcome) { Results.mainCall = Outcome; ReportCallsIfDone(); });
	CallProbe(SameOrigin.contentWindow, function (Outcome) { Results.sameCall = Outcome; ReportCallsIfDone(); });
	Sandboxed.contentWindow.postMessage({ command: 'call' }, '*');
}
function PollSameOrigin(TriesLeft) {
	var Type = typeof ProbeOf(SameOrigin.contentWindow);
	if (Type === 'object' || TriesLeft <= 0) { Results.same = Type; ReportTypesIfReady(); }
	else { setTimeout(function () { PollSameOrigin(TriesLeft - 1); }, 100); }
}
function AddFrames() {
	Results.main = typeof ProbeOf(window);
	SameOrigin = document.createElement('iframe');
	SameOrigin.onload = function () { PollSameOrigin(30); };
	SameOrigin.srcdoc = '<p>same origin</p>';
	document.body.appendChild(SameOrigin);
	Sandboxed = document.createElement('iframe');
	Sandboxed.setAttribute('sandbox', 'allow-scripts');
	Sandboxed.srcdoc = '<script>'
		+ 'function ProbeOf() { return window.ue && window.ue.webbrowserbindingprobe; }'
		+ 'window.addEventListener("message", function (Event) {'
		+ '  if (!Event.data || Event.data.command !== "call") { return; }'
		+ '  var Probe = ProbeOf(); var Sent = false;'
		+ '  function Send(Outcome) { if (!Sent) { Sent = true; parent.postMessage({ probe: "sandboxedCall", outcome: Outcome }, "*"); } }'
		+ '  if (!Probe) { Send("none"); return; }'
		+ '  setTimeout(function () { Send("timeout"); }, 5000);'
		+ '  try { (Probe.executeubergraph || Probe.ExecuteUbergraph).call(Probe, 0).then(function () { Send("resolved"); }, function () { Send("rejected"); }); }'
		+ '  catch (Error) { Send("threw"); }'
		+ '});'
		+ 'var TriesLeft = 30; (function Poll() {'
		+ '  var Type = typeof ProbeOf();'
		+ '  if (Type === "object" || --TriesLeft <= 0) { parent.postMessage({ probe: "sandboxed", type: Type }, "*"); }'
		+ '  else { setTimeout(Poll, 100); } })();'
		+ '<\/script>';
	document.body.appendChild(Sandboxed);
}
(function WaitForMainFrame(TriesLeft) {
	if (typeof ProbeOf(window) === 'object' || TriesLeft <= 0) { AddFrames(); }
	else { setTimeout(function () { WaitForMainFrame(TriesLeft - 1); }, 100); }
})(100);
</script></body></html>)html");

	struct FProbeRun
	{
		TSharedPtr<IWebBrowserWindow> BrowserWindow;
		FDelegateHandle TitleChangedHandle;
		FString Title;
		FDateTime Deadline;
		bool bCallsStarted = false;
	};

	/** Parses "key=value;key=value" after the report's prefix. */
	TMap<FString, FString> ParseReport(const FString& Report)
	{
		TMap<FString, FString> Values;
		FString Body;
		Report.Split(TEXT(":"), nullptr, &Body);
		TArray<FString> Pairs;
		Body.ParseIntoArray(Pairs, TEXT(";"));
		for (const FString& Pair : Pairs)
		{
			FString Key;
			FString Value;
			if (Pair.Split(TEXT("="), &Key, &Value))
			{
				Values.Add(Key, Value);
			}
		}
		return Values;
	}

	/**
	 * Loads the probe page with bJSBindingsInMainFrameOnly set or not, optionally flips the browser process's side before
	 * the calls, and checks each reported value. Returns false when nothing runs: CEF is off (a skip) or made no window (an error).
	 */
	bool RunBindingProbe(FAutomationTestBase& Test, bool bMainFrameOnlyAtCreation, bool bMainFrameOnlyForCalls,
		const TMap<FString, TArray<FString>>& AllowedOutcomes)
	{
		IWebBrowserModule& WebBrowserModule = IWebBrowserModule::Get();
		if (!WebBrowserModule.IsWebModuleAvailable() || WebBrowserModule.GetSingleton() == nullptr)
		{
			Test.AddInfo(TEXT("The embedded browser is not available in this process; nothing to test."));
			return false;
		}

		// The module and the singleton exist even when CEF is switched off or never started, and then no window is made.
		if (!static_cast<FWebBrowserSingleton*>(WebBrowserModule.GetSingleton())->IsCEFInitialized())
		{
			Test.AddInfo(TEXT("CEF is off or did not start in this process; nothing to test."));
			return false;
		}

		TSharedRef<FProbeRun> Run = MakeShared<FProbeRun>();

		FCreateBrowserWindowSettings Settings;
		Settings.InitialURL = ProbeURL;
		Settings.ContentsToLoad = FString(ProbePage);
		Settings.bShowErrorMessage = false;
		Settings.bJSBindingsInMainFrameOnly = bMainFrameOnlyAtCreation;
		Run->BrowserWindow = WebBrowserModule.GetSingleton()->CreateBrowserWindow(Settings);
		if (!Run->BrowserWindow.IsValid())
		{
			Test.AddError(TEXT("CEF is running but created no browser window."));
			return false;
		}

		Run->BrowserWindow->SetViewportSize(ProbeViewportSize);
		Run->BrowserWindow->BindUObject(ProbeBindingName, GetTransientPackage(), true);
		Run->TitleChangedHandle = Run->BrowserWindow->OnTitleChanged().AddLambda([WeakRun = TWeakPtr<FProbeRun>(Run)](FString NewTitle)
		{
			if (TSharedPtr<FProbeRun> PinnedRun = WeakRun.Pin())
			{
				PinnedRun->Title = MoveTemp(NewTitle);
			}
		});
		Run->Deadline = FDateTime::UtcNow() + FTimespan::FromSeconds(60.0);

		FAutomationTestBase* TestPtr = &Test;
		Test.AddCommand(new FFunctionLatentCommand([TestPtr, Run, bMainFrameOnlyAtCreation, bMainFrameOnlyForCalls, AllowedOutcomes]() -> bool
		{
			// Stands in for a visible view's tick; Chromium runs a hidden page's timers only once a second.
			Run->BrowserWindow->SetViewportSize(ProbeViewportSize);

			const bool bTimedOut = FDateTime::UtcNow() >= Run->Deadline;
			if (!Run->bCallsStarted && Run->Title.StartsWith(TEXT("types:")))
			{
				if (bMainFrameOnlyForCalls != bMainFrameOnlyAtCreation)
				{
					StaticCastSharedPtr<FCEFWebBrowserWindow>(Run->BrowserWindow)->SetJSBindingsInMainFrameOnlyForTests(bMainFrameOnlyForCalls);
				}
				Run->BrowserWindow->ExecuteJavascript(TEXT("RunCalls();"));
				Run->bCallsStarted = true;
				return false;
			}
			if (!Run->Title.StartsWith(TEXT("done:")) && !bTimedOut)
			{
				return false;
			}

			if (bTimedOut)
			{
				TestPtr->AddError(FString::Printf(TEXT("The probe page did not finish within 60 seconds; last title '%s'."), *Run->Title));
			}
			else
			{
				const TMap<FString, FString> Reported = ParseReport(Run->Title);
				for (const TPair<FString, TArray<FString>>& Expected : AllowedOutcomes)
				{
					const FString* Value = Reported.Find(Expected.Key);
					if (!Value || !Expected.Value.Contains(*Value))
					{
						TestPtr->AddError(FString::Printf(TEXT("%s is '%s', expected one of [%s]. Report: %s"), *Expected.Key,
							Value ? **Value : TEXT("missing"), *FString::Join(Expected.Value, TEXT(", ")), *Run->Title));
					}
				}
			}

			Run->BrowserWindow->OnTitleChanged().Remove(Run->TitleChangedHandle);
			Run->BrowserWindow->UnbindUObject(ProbeBindingName, GetTransientPackage(), true);
			Run->BrowserWindow->CloseBrowser(true);
			Run->BrowserWindow.Reset();
			return true;
		}));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWebBrowserJSBindingsSubframesByDefaultTest, "System.Engine.WebBrowser.JSBindings.SubframesByDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FWebBrowserJSBindingsSubframesByDefaultTest::RunTest(const FString& Parameters)
{
	// A sandboxed frame usually gets its own renderer process, where calls throw; if it shares the page's, they go through.
	UE::WebBrowser::Private::JSBindingsTest::RunBindingProbe(*this, false, false, {
		{ TEXT("main"), { TEXT("object") } },
		{ TEXT("mainCall"), { TEXT("resolved") } },
		{ TEXT("same"), { TEXT("object") } },
		{ TEXT("sameCall"), { TEXT("resolved") } },
		{ TEXT("sandboxed"), { TEXT("object") } },
		{ TEXT("sandboxedCall"), { TEXT("threw"), TEXT("resolved") } },
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWebBrowserJSBindingsMainFrameOnlyWhenSetTest, "System.Engine.WebBrowser.JSBindings.MainFrameOnlyWhenSet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FWebBrowserJSBindingsMainFrameOnlyWhenSetTest::RunTest(const FString& Parameters)
{
	UE::WebBrowser::Private::JSBindingsTest::RunBindingProbe(*this, true, true, {
		{ TEXT("main"), { TEXT("object") } },
		{ TEXT("mainCall"), { TEXT("resolved") } },
		{ TEXT("same"), { TEXT("undefined") } },
		{ TEXT("sameCall"), { TEXT("none") } },
		{ TEXT("sandboxed"), { TEXT("undefined") } },
		{ TEXT("sandboxedCall"), { TEXT("none") } },
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWebBrowserJSBindingsRefusesSubframeCallsTest, "System.Engine.WebBrowser.JSBindings.RefusesSubframeCalls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FWebBrowserJSBindingsRefusesSubframeCallsTest::RunTest(const FString& Parameters)
{
	// The renderer gives subframes the bindings, so only the browser process refuses their calls. It must reject the
	// promise rather than leave it hanging.
	const bool bProbeStarted = UE::WebBrowser::Private::JSBindingsTest::RunBindingProbe(*this, false, true, {
		{ TEXT("main"), { TEXT("object") } },
		{ TEXT("mainCall"), { TEXT("resolved") } },
		{ TEXT("same"), { TEXT("object") } },
		{ TEXT("sameCall"), { TEXT("rejected") } },
		{ TEXT("sandboxed"), { TEXT("object") } },
		{ TEXT("sandboxedCall"), { TEXT("threw"), TEXT("rejected") } },
	});
	if (bProbeStarted)
	{
		// Once for the same-origin frame, and again if the sandboxed frame shares the page's process.
		AddExpectedMessagePlain(UE::WebBrowser::Private::JSBindingsTest::RefusedCallWarning, ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 0);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_CEF3
