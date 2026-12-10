// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Input/WEKeyboard.h"
#include "Async/WEPostSlateTickRunner.h"
#include "Containers/Map.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/PlatformTime.h"
#include "Input/Events.h"
#include "Input/WEHeldInput.h"
#include "Input/WEInputCapture.h"
#include "InputCoreTypes.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "UObject/NameTypes.h"
#include "WECommon.h"
#include "WESubsystem.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetExecutor::Private
{
	/** A key with its modifiers, parsed from "Ctrl+Shift+Alt+Cmd+KeyName". */
	struct FKeyChord
	{
		FKey Key;
		FModifierKeysState Modifiers;
	};

	static TOptional<FKeyChord> ParseKeyChord(FStringView Text)
	{
		bool bShift = false;
		bool bControl = false;
		bool bAlt = false;
		bool bCommand = false;
		FKeyChord Chord;

		// Each prefix maps to the flag it sets. Control/Meta are accepted spellings of Ctrl/Cmd.
		const TPair<FStringView, bool*> Prefixes[] = {
			{ TEXTVIEW("Shift+"), &bShift },
			{ TEXTVIEW("Ctrl+"), &bControl },
			{ TEXTVIEW("Control+"), &bControl },
			{ TEXTVIEW("Alt+"), &bAlt },
			{ TEXTVIEW("Cmd+"), &bCommand },
			{ TEXTVIEW("Meta+"), &bCommand },
		};

		bool bMatchedPrefix = true;
		while (bMatchedPrefix)
		{
			bMatchedPrefix = false;
			for (const TPair<FStringView, bool*>& Prefix : Prefixes)
			{
				if (Text.StartsWith(Prefix.Key, ESearchCase::IgnoreCase))
				{
					*Prefix.Value = true;
					Text.RightChopInline(Prefix.Key.Len());
					bMatchedPrefix = true;
				}
			}
		}

		// Find, not Add: an unknown name is simply not a key, and agent text never grows the name table.
		Chord.Key = FKey(FName(Text, FNAME_Find));
		if (!Chord.Key.IsValid())
		{
			return {};
		}

		// Left keys only, as a user pressing them. Both sides at once would read as AltGr for Ctrl+Alt.
		Chord.Modifiers = FModifierKeysState(bShift, false, bControl, false, bAlt, false, bCommand, false, false);
		return Chord;
	}

	TValueOrError<FResolvedKey, FString> ResolveKey(FStringView KeySpec, int32 UserIndex)
	{
		const TOptional<FKeyChord> Chord = ParseKeyChord(KeySpec);
		if (!Chord.IsSet())
		{
			return MakeError(FString::Printf(
				TEXT("'%s' is not a known key; use FKey names such as Enter, Escape, A, F5, Gamepad_FaceButton_Bottom, with optional ")
					TEXT("Ctrl+/Shift+/Alt+/Cmd+ prefixes"),
				*FString(KeySpec)));
		}

		FResolvedKey Resolved;
		Resolved.Key = Chord->Key;
		Resolved.Modifiers = Chord->Modifiers;

		FSlateApplication& SlateApp = FSlateApplication::Get();
		const TSharedPtr<const FSlateUser> ExplicitUser = UserIndex >= 0 ? SlateApp.GetUser(UserIndex) : nullptr;
		if (UserIndex >= 0 && !ExplicitUser.IsValid())
		{
			return MakeError(FString::Printf(TEXT("there is no Slate user %d; pass -1 for the default user"), UserIndex));
		}

		if (!Resolved.Key.IsGamepadKey())
		{
			Resolved.DeviceId = SlateApp.GetInputDeviceIdForKeyboard();
			Resolved.SlateUserIndex = UserIndex >= 0 ? UserIndex : SlateApp.GetUserIndexForKeyboard();
			return MakeValue(MoveTemp(Resolved));
		}

		IPlatformInputDeviceMapper& DeviceMapper = IPlatformInputDeviceMapper::Get();
		if (!ExplicitUser.IsValid())
		{
			// With no Slate user mapped to the device, FSlateApplication::OnControllerButtonPressed drops the event too.
			Resolved.DeviceId = DeviceMapper.GetDefaultInputDevice();
			const TOptional<int32> MappedUserIndex = SlateApp.GetUserIndexForInputDevice(Resolved.DeviceId);
			if (!MappedUserIndex.IsSet())
			{
				return MakeError(FString(TEXT("no Slate user is mapped to the default input device, so a gamepad key has nowhere to go")));
			}
			Resolved.SlateUserIndex = MappedUserIndex.GetValue();
			return MakeValue(MoveTemp(Resolved));
		}

		// A local player without a controller still has a focus path, so their events carry the default device.
		Resolved.DeviceId = DeviceMapper.GetPrimaryInputDeviceForUser(ExplicitUser->GetPlatformUserId());
		if (!Resolved.DeviceId.IsValid())
		{
			Resolved.DeviceId = DeviceMapper.GetDefaultInputDevice();
		}
		Resolved.SlateUserIndex = UserIndex;
		return MakeValue(MoveTemp(Resolved));
	}

	bool SendKey(const FResolvedKey& Key, bool bDown, bool bRepeat)
	{
		// With the codes the platform would send, which some widgets read instead of the key (eg: an embedded browser).
		const uint32* KeyCode = nullptr;
		const uint32* CharacterCode = nullptr;
		FInputKeyManager::Get().GetCodesFromKey(Key.Key, KeyCode, CharacterCode);

		FSlateApplication& SlateApp = FSlateApplication::Get();
		const FKeyEvent KeyEvent(Key.Key, Key.Modifiers, Key.DeviceId, bRepeat, CharacterCode ? *CharacterCode : 0, KeyCode ? *KeyCode : 0,
			Key.SlateUserIndex);
		if (!bDown)
		{
			FScopedInputCapture Capture(EInputStep::KeyUp);
			const bool bReleaseHandled = SlateApp.ProcessKeyUpEvent(KeyEvent);
			Capture.SetProcessResult(bReleaseHandled);
			return bReleaseHandled;
		}

		bool bHandled = false;
		{
			FScopedInputCapture Capture(EInputStep::Key);
			bHandled = SlateApp.ProcessKeyDownEvent(KeyEvent);
			Capture.SetProcessResult(bHandled);
		}

		/**
		 * Bypassing the OS message loop skips its key-to-character translation, yet some keys act through OnKeyChar
		 * (eg: BackSpace in SEditableText). Ctrl/Alt/Cmd combos act through OnKeyDown only.
		 */
		if (!Key.Modifiers.IsControlDown() && !Key.Modifiers.IsAltDown() && !Key.Modifiers.IsCommandDown())
		{
			static const TMap<FKey, TCHAR> KeyToCharacter = {
				{ EKeys::BackSpace, TCHAR('\b') },
				{ EKeys::Tab, TCHAR('\t') },
				{ EKeys::Enter, TCHAR('\r') },
				{ EKeys::Escape, TCHAR('\x1b') },
			};

			if (const TCHAR* Character = KeyToCharacter.Find(Key.Key))
			{
				FScopedInputCapture Capture(EInputStep::Char);
				const bool bCharHandled = SlateApp.ProcessKeyCharEvent(FCharacterEvent(*Character, Key.Modifiers, Key.SlateUserIndex, bRepeat));
				Capture.SetProcessResult(bCharHandled);
				bHandled |= bCharHandled;
			}
		}
		return bHandled;
	}

	/** Why nothing handled a key press: where it went, and what to try instead. */
	static FString DescribeUnhandledKey(const FResolvedKey& Key, const FWidgetExecutorInputResponse& Response)
	{
		const FString Destination = Response.Target.Type == EWidgetExecutorInputRecipientType::Widget
			? FString::Printf(TEXT("it went to Slate user %d's focused widget %s (%s) and its ancestors"),
				Key.SlateUserIndex, *Response.Target.Description, *Response.Target.Value)
			: FString::Printf(TEXT("Slate user %d has no focused widget"), Key.SlateUserIndex);

		// Only BackSpace, Tab, Enter and Escape get a character, so a focused text box ignores a printable key.
		const uint32* KeyCode = nullptr;
		const uint32* CharCode = nullptr;
		FInputKeyManager::Get().GetCodesFromKey(Key.Key, KeyCode, CharCode);
		const bool bTypesCharacter = CharCode && !Key.HasModifiers();
		const TCHAR* Advice = bTypesCharacter
			? TEXT("no character is sent for this key, so use Type to enter text")
			: TEXT("pass the widget that should take the key as Ref, or Focus or Click it first");
		return FString::Printf(TEXT("nothing handled the press or release; %s -- %s. In PIE the game viewport may also have passed it to the game, ")
			TEXT("which did not consume it"),
			*Destination, Advice);
	}

	/** True when Widget or a descendant has the user's focus. A compound widget passes focus to a child (eg: a text box to its inner text). */
	static bool HasUserFocusInBranch(const SWidget& Widget, int32 UserIndex)
	{
		return Widget.HasUserFocus(UserIndex).IsSet() || Widget.HasUserFocusedDescendants(UserIndex);
	}

	TOptional<FString> FFocusedInputTarget::CheckStillFocused() const
	{
		if (!Widget.IsSet())
		{
			return {};
		}

		const TSharedPtr<SWidget> LiveWidget = Widget->Pin();
		if (!LiveWidget.IsValid())
		{
			return FString(TEXT("the widget was destroyed before the input was sent"));
		}
		if (!HasUserFocusInBranch(*LiveWidget, SlateUserIndex))
		{
			return FString::Printf(TEXT("%s lost the focus of Slate user %d before the input was sent, so nothing was sent"),
				*DescribeWidget(*LiveWidget), SlateUserIndex);
		}
		return {};
	}

	TValueOrError<FFocusedInputTarget, FString> FocusInputTarget(FName Ref, int32 SlateUserIndex)
	{
		FFocusedInputTarget Target;
		Target.SlateUserIndex = SlateUserIndex;
		if (Ref.IsNone())
		{
			return MakeValue(MoveTemp(Target));
		}

		FString Reason;
		const TSharedPtr<SWidget> Widget = ResolveRef(Ref, Reason);
		if (!Widget.IsValid())
		{
			return MakeError(MoveTemp(Reason));
		}

		/**
		 * Focusing the outer widget while a child holds focus would take it from the child, ending any edit that
		 * commits on focus loss, so focus is only set when the branch has none.
		 */
		if (!HasUserFocusInBranch(*Widget, SlateUserIndex))
		{
			FSlateApplication::Get().SetUserFocus(SlateUserIndex, Widget, EFocusCause::SetDirectly);
			if (!HasUserFocusInBranch(*Widget, SlateUserIndex))
			{
				return MakeError(FString::Printf(
					TEXT("%s did not take the focus of Slate user %d, so the input would go elsewhere and nothing was sent")
						TEXT(" -- it may be disabled or not focusable"), *DescribeWidget(*Widget), SlateUserIndex));
			}
		}
		Target.Widget = TWeakPtr<SWidget>(Widget);
		return MakeValue(MoveTemp(Target));
	}

	/** A PressKey call in flight: the press goes out on one frame and the release on a later one. */
	struct FKeyPress
	{
		FResolvedKey Key;

		/** The key with the modifiers held when it was pressed. */
		FResolvedKey Pressed;
		int32 RepeatCount = 0;
		double DurationSeconds = 0.0;
		double ReleaseTime = 0.0;
		FFocusedInputTarget Target;
		TWeakPtr<FHeldInput> HeldInput;

		/** What the press and the release did, collected over the frames they span. */
		FInputCaptureLog Log;
		bool bPressed = false;

		/**
		 * Sends the release, unless something already did: the key is tracked as held while it is down, so
		 * ReleaseHeldInput, KeyUp, the watchdog and the end of PIE release it too.
		 */
		void Release()
		{
			const TSharedPtr<FHeldInput> Held = HeldInput.Pin();
			const bool bSendRelease = bPressed && Held.IsValid() && FSlateApplication::IsInitialized();
			bPressed = false;
			if (bSendRelease && Held->ForgetKey(Key))
			{
				FScopedInputCaptureLog LogScope(Log);
				SendKey(Held->WithHeldModifiers(Key), /*bDown*/ false);
				Held->NoteActivity();
			}
		}

		/** Cancelling drops the press mid-way, which must still release the key. */
		~FKeyPress()
		{
			Release();
		}
	};

	/** Refusal reason when UserIndex names no Slate user, since Slate would otherwise fail without saying why. Unset when it does. */
	static TOptional<FString> CheckUserExists(int32 UserIndex)
	{
		if (UserIndex >= 0 && FSlateApplication::Get().GetUser(UserIndex).IsValid())
		{
			return {};
		}
		return FString::Printf(TEXT("there is no Slate user %d, UserIndex must name an existing user (0 is the keyboard and mouse user)"), UserIndex);
	}
}

int32 UWidgetExecutorSubsystem::StartType(const FWidgetExecutorTypeRequest& Request, FOnInputResolved OnResolved)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Type");
	OnResolved = CountElapsedFrames<FOnInputResolved, FWidgetExecutorInputResponse>(MoveTemp(OnResolved), PostSlateTickRunner);
	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, Reason));
		return INDEX_NONE;
	}

	if (const TOptional<FString> UserReason = CheckUserExists(Request.UserIndex))
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, UserReason.GetValue()));
		return INDEX_NONE;
	}

	if (Request.Text.IsEmpty() && !Request.bSubmit)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref,
			TEXT("Text is empty and bSubmit is false, so there is nothing to type")));
		return INDEX_NONE;
	}

	// All of the text is sent in one frame, so a runaway length would stall the game thread.
	constexpr int32 MaxTypedCharacters = 10000;
	if (Request.Text.Len() > MaxTypedCharacters)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, FString::Printf(
			TEXT("Text has %d characters, more than the %d allowed in one call"), Request.Text.Len(), MaxTypedCharacters)));
		return INDEX_NONE;
	}

	if (!PostSlateTickRunner.IsValid())
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, TEXT("the Widget Executor subsystem is not running")));
		return INDEX_NONE;
	}

	TValueOrError<FFocusedInputTarget, FString> Target = FocusInputTarget(Request.Ref, Request.UserIndex);
	if (Target.HasError())
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, Target.GetError()));
		return INDEX_NONE;
	}

	/**
	 * An idle editor lets Slate sleep, skipping the paint the text field needs. A pending timer keeps the next
	 * tick drawing. Registered on the window, which is always painted, so the timer cannot stay pending.
	 */
	if (const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef()))
	{
		Window->RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([](double, float) { return EActiveTimerReturnType::Stop; }));
	}

	return PostSlateTickRunner->Add(
		[WeakWidget = TWeakPtr<SWidget>(Widget), Target = Target.GetValue(), Request, OnResolved = MoveTemp(OnResolved)]
	{
		if (!FSlateApplication::IsInitialized())
		{
			OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, TEXT("Slate shut down before the text was sent")));
			return true;
		}

		const TSharedPtr<SWidget> LiveWidget = WeakWidget.Pin();
		const TOptional<FString> LostReason = Target.CheckStillFocused();
		if (!LiveWidget.IsValid() || LostReason.IsSet())
		{
			OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref,
				LostReason.Get(FString(TEXT("the widget was destroyed before the input was sent")))));
			return true;
		}

		FSlateApplication& Application = FSlateApplication::Get();
		const FModifierKeysState NoModifiers;
		FInputCaptureLog Log;
		int32 SentCount = 0;
		bool bSubmitSkipped = false;
		{
			FScopedInputCaptureLog LogScope(Log);
			for (const TCHAR Character : Request.Text)
			{
				// A handler of the text changing may move focus, and the rest would then be typed somewhere else.
				if (!HasUserFocusInBranch(*LiveWidget, Request.UserIndex))
				{
					break;
				}
				FScopedInputCapture Capture(EInputStep::Char);
				Capture.SetProcessResult(Application.ProcessKeyCharEvent(FCharacterEvent(Character, NoModifiers, Request.UserIndex,
					/*bIsRepeat*/ false)));
				++SentCount;
			}

			// The last character may have moved focus as well, and Enter would then act on whatever took it.
			bSubmitSkipped = Request.bSubmit && SentCount == Request.Text.Len() && !HasUserFocusInBranch(*LiveWidget, Request.UserIndex);
			if (Request.bSubmit && SentCount == Request.Text.Len() && !bSubmitSkipped)
			{
				{
					FScopedInputCapture Capture(EInputStep::Key);
					Capture.SetProcessResult(Application.ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, NoModifiers, Request.UserIndex,
						/*bIsRepeat*/ false, 0, 0)));
				}
				FScopedInputCapture Capture(EInputStep::KeyUp);
				Capture.SetProcessResult(Application.ProcessKeyUpEvent(FKeyEvent(EKeys::Enter, NoModifiers, Request.UserIndex, /*bIsRepeat*/ false, 0,
					0)));
			}
		}

		FWidgetExecutorInputResponse Response;
		Log.Fill(Response, Request.Text.IsEmpty() ? EInputStep::Key : EInputStep::Char);
		if (SentCount < Request.Text.Len())
		{
			Response.Result = EWidgetExecutorInputResult::Unhandled;
			Response.ErrorMessage = FText::AsCultureInvariant(FString::Printf(
				TEXT("%s lost keyboard focus after %d of %d characters, so the rest was not typed"), *DescribeWidget(*LiveWidget), SentCount,
					Request.Text.Len()));
		}
		else if (bSubmitSkipped)
		{
			Response.Result = EWidgetExecutorInputResult::Unhandled;
			Response.ErrorMessage = FText::AsCultureInvariant(FString::Printf(
				TEXT("%s lost keyboard focus once the text was typed, so Enter was not sent"), *DescribeWidget(*LiveWidget)));
		}
		OnResolved.ExecuteIfBound(Response);
		return true;
	});
}

int32 UWidgetExecutorSubsystem::StartPressKey(const FWidgetExecutorPressKeyRequest& Request, FOnInputResolved OnResolved)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("PressKey");
	OnResolved = CountElapsedFrames<FOnInputResolved, FWidgetExecutorInputResponse>(MoveTemp(OnResolved), PostSlateTickRunner);
	auto RefuseNow = [&Request, &OnResolved](const FString& Reason)
	{
		OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Request.Ref, Reason));
		return INDEX_NONE;
	};

	FString Reason;
	if (!IsSlateRunning(Reason))
	{
		return RefuseNow(Reason);
	}
	if (!HeldInput.IsValid() || !PostSlateTickRunner.IsValid())
	{
		return RefuseNow(TEXT("the Widget Executor subsystem is not running"));
	}

	constexpr int32 MaxRepeatCount = 1000;
	if (Request.RepeatCount < 0 || Request.RepeatCount > MaxRepeatCount)
	{
		return RefuseNow(FString::Printf(TEXT("RepeatCount %d is out of range; it must be 0..%d"), Request.RepeatCount, MaxRepeatCount));
	}

	if (const TOptional<FString> DurationReason = CheckSecondsInRange(TEXT("DurationSeconds"), Request.DurationSeconds))
	{
		return RefuseNow(DurationReason.GetValue());
	}

	TValueOrError<FResolvedKey, FString> Key = ResolveKey(Request.Key, Request.UserIndex);
	if (Key.HasError())
	{
		return RefuseNow(Key.GetError());
	}

	TValueOrError<FFocusedInputTarget, FString> Target = FocusInputTarget(Request.Ref, Key.GetValue().SlateUserIndex);
	if (Target.HasError())
	{
		return RefuseNow(Target.GetError());
	}

	const TSharedRef<FKeyPress> Press = MakeShared<FKeyPress>();
	Press->Key = Key.GetValue();
	Press->RepeatCount = Request.RepeatCount;
	Press->DurationSeconds = Request.DurationSeconds;
	Press->Target = Target.GetValue();
	Press->HeldInput = HeldInput;

	/**
	 * The press waits for the next frame, as Type does, so a widget that finishes taking focus on a later frame (eg:
	 * a spin box handing it to its text field) gets the key. The release waits for a frame after that, as on
	 * hardware, so whatever polls the key once a frame sees it down.
	 */
	return PostSlateTickRunner->Add([Press, Ref = Request.Ref, OnResolved = MoveTemp(OnResolved)]
	{
		const TSharedPtr<FHeldInput> Held = Press->HeldInput.Pin();
		if (!Held.IsValid() || !FSlateApplication::IsInitialized())
		{
			if (!Press->bPressed)
			{
				OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Ref, TEXT("Slate shut down before the key was pressed")));
				return true;
			}

			// The press was sent, so this is no refusal.
			FWidgetExecutorInputResponse Interrupted;
			Interrupted.Result = EWidgetExecutorInputResult::Unhandled;
			Interrupted.ErrorMessage = FText::AsCultureInvariant(TEXT("Slate shut down before the key was released"));
			OnResolved.ExecuteIfBound(Interrupted);
			return true;
		}

		if (!Press->bPressed && Press->ReleaseTime == 0.0)
		{
			if (const TOptional<FString> LostReason = Press->Target.CheckStillFocused())
			{
				OnResolved.ExecuteIfBound(Refuse<FWidgetExecutorInputResponse>(Tool, Ref, LostReason.GetValue()));
				return true;
			}

			/**
			 * Modifier keys KeyDown holds for the user are down for the press, as with "Ctrl+" prefixes. The key
			 * itself is recorded as held before routing, as KeyDown does, so a modifier's own press reports it down.
			 */
			if (FHeldInput::FindKey(Held->Keys, Press->Key) == INDEX_NONE)
			{
				Held->Keys.Add(Press->Key);
			}
			Press->Pressed = Held->WithHeldModifiers(Press->Key);
			Press->ReleaseTime = FPlatformTime::Seconds() + Press->DurationSeconds;
			Press->bPressed = true;
			Held->NoteActivity();

			FScopedInputCaptureLog LogScope(Press->Log);
			SendKey(Press->Pressed, /*bDown*/ true);
			for (int32 Repeat = 0; Repeat < Press->RepeatCount; ++Repeat)
			{
				SendKey(Press->Pressed, /*bDown*/ true, /*bRepeat*/ true);
			}
			return false;
		}

		// Ends early once something else released the key, eg: ReleaseHeldInput.
		const bool bStillHeld = FHeldInput::FindKey(Held->Keys, Press->Key) != INDEX_NONE;
		if (bStillHeld && FPlatformTime::Seconds() < Press->ReleaseTime)
		{
			return false;
		}

		// The release is sent even when nothing took the press, as with a real key, and a handler acting on it counts.
		Press->Release();

		FWidgetExecutorInputResponse Response;
		Press->Log.Fill(Response, EInputStep::Key);
		if (Response.Result == EWidgetExecutorInputResult::Unhandled)
		{
			Response.ErrorMessage = FText::AsCultureInvariant(DescribeUnhandledKey(Press->Pressed, Response));
		}
		OnResolved.ExecuteIfBound(Response);
		return true;
	});
}

FWidgetExecutorResponseBase UWidgetExecutorSubsystem::Focus(const FWidgetExecutorFocusRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	constexpr const TCHAR* Tool = TEXT("Focus");
	FString Reason;
	const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
	if (!Widget.IsValid())
	{
		return Refuse<FWidgetExecutorResponseBase>(Tool, Request.Ref, Reason);
	}

	if (const TOptional<FString> UserReason = CheckUserExists(Request.UserIndex))
	{
		return Refuse<FWidgetExecutorResponseBase>(Tool, Request.Ref, UserReason.GetValue());
	}

	// SetUserFocus also returns false when the widget already has focus, so the outcome is read back instead.
	FSlateApplication::Get().SetUserFocus(Request.UserIndex, Widget, EFocusCause::SetDirectly);
	if (!HasUserFocusInBranch(*Widget, Request.UserIndex))
	{
		return Refuse<FWidgetExecutorResponseBase>(Tool, Request.Ref, FString::Printf(
			TEXT("Slate did not give focus to %s for user %d -- the widget may be disabled or not focusable"),
			*DescribeWidget(*Widget), Request.UserIndex));
	}

	FWidgetExecutorResponseBase Response;
	Response.bSuccess = true;
	return Response;
}
