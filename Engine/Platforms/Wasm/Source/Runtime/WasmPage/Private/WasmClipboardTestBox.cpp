// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Wasm.ClipboardTestBox [text|off]: a Slate text box over the game viewport, focused, for checking the web clipboard (UE-411653)
// with real key presses in a game that has no text field of its own (Lyra, the templates). Logs its text when it changes and on
// "Wasm.ClipboardTestBox print". "Wasm.ClipboardTestBox stall <ms>" blocks the game thread that long, so key presses made meanwhile
// reach one message pump together (two paste keys in one frame). Not in Shipping builds.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"

DEFINE_LOG_CATEGORY_STATIC(LogWasmClipboardTestBox, Log, All);

namespace
{
	TSharedPtr<SWidget> GTestBoxRoot;
	TSharedPtr<SEditableTextBox> GTestBox;

	void RemoveTestBox()
	{
		if (GTestBoxRoot.IsValid() && GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(GTestBoxRoot.ToSharedRef());
		}
		GTestBoxRoot.Reset();
		GTestBox.Reset();
	}

	void LogText(const TCHAR* Why)
	{
		if (GTestBox.IsValid())
		{
			const FString Text = GTestBox->GetText().ToString();
			UE_LOG(LogWasmClipboardTestBox, Display, TEXT("Wasm clipboard test box: %s: [%s] (%d UTF-16 units, focused %d)"), Why, *Text, Text.Len(),
				(GTestBox->HasKeyboardFocus() || GTestBox->HasFocusedDescendants()) ? 1 : 0);
		}
	}

	FAutoConsoleCommand GTestBoxCommand(TEXT("Wasm.ClipboardTestBox"),
		TEXT("Wasm.ClipboardTestBox [text]: shows a focused Slate text box with the text over the game viewport (UE-411653 checks); ")
		TEXT("'print' logs its text, 'focus' focuses it again, 'off' removes it, 'stall <ms>' blocks the game thread. Not in Shipping"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const FString First = Args.Num() > 0 ? Args[0] : FString();
			if (First == TEXT("off"))
			{
				RemoveTestBox();
				return;
			}
			if (First == TEXT("stall"))
			{
				const float Ms = FMath::Clamp(Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1000.0f, 0.0f, 60000.0f);
				UE_LOG(LogWasmClipboardTestBox, Display, TEXT("Wasm clipboard test box: stalling the game thread %.0f ms"), Ms);
				FPlatformProcess::Sleep(Ms / 1000.0f);
				UE_LOG(LogWasmClipboardTestBox, Display, TEXT("Wasm clipboard test box: stall done"));
				return;
			}
			if (First == TEXT("print"))
			{
				LogText(TEXT("print"));
				return;
			}
			if (First != TEXT("focus"))
			{
				if (!GEngine || !GEngine->GameViewport || !FSlateApplication::IsInitialized())
				{
					UE_LOG(LogWasmClipboardTestBox, Warning, TEXT("Wasm clipboard test box: no game viewport"));
					return;
				}
				RemoveTestBox();
				GTestBoxRoot = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(900.0f)
					[
						SAssignNew(GTestBox, SEditableTextBox)
						.Text(FText::FromString(FString::Join(Args, TEXT(" "))))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 28))
						.OnTextChanged_Lambda([](const FText&) { LogText(TEXT("changed")); })
					]
				];
				GEngine->GameViewport->AddViewportWidgetContent(GTestBoxRoot.ToSharedRef(), 1000);
			}
			if (GTestBox.IsValid())
			{
				// on the next tick: the single-line console, which ran this command, restores its previous focus when it closes
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
				{
					if (GTestBox.IsValid())
					{
						FSlateApplication::Get().SetAllUserFocus(GTestBox, EFocusCause::SetDirectly);
						LogText(TEXT("shown"));
					}
					return false;
				}));
			}
		}));
}

#endif // !UE_BUILD_SHIPPING
