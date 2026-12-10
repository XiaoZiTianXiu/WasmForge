// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TerminalTextInputMethodContext.h"

#include "STerminal.h"

#include "Containers/StringView.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "Widgets/SWindow.h"

namespace UE::Terminal::Private
{
	// Defined and documented in STerminal.cpp.
	int32 CountCells(FStringView Text);
	int32 CountFittingCells(FStringView Text, int32 MaxCells);
}

FTerminalTextInputMethodContext::FTerminalTextInputMethodContext(STerminal* InOwner)
	: Owner(InOwner)
{
}

void FTerminalTextInputMethodContext::KillContext()
{
	Owner = nullptr;
}

void FTerminalTextInputMethodContext::CacheWindow()
{
	if (Owner)
	{
		const TSharedRef<SWidget> OwnerWidget = Owner->AsShared();
		FSlateApplication& SlateApplication = FSlateApplication::Get();
		CachedParentWindow = SlateApplication.FindWidgetWindow(OwnerWidget);
	}
}

bool FTerminalTextInputMethodContext::UpdateCachedGeometry(const FGeometry& InGeometry)
{
	if (CachedGeometry != InGeometry)
	{
		CachedGeometry = InGeometry;
		return true;
	}
	return false;
}

void FTerminalTextInputMethodContext::FlushCommittedText(ITextInputMethodChangeNotifier* Notifier)
{
	if (CommittedText.IsEmpty() || (Owner && Owner->bIsComposingText))
	{
		return;
	}
	const uint32 OldLength = static_cast<uint32>(CommittedText.Len());
	CommittedText.Reset();
	if (Notifier)
	{
		Notifier->NotifyTextChanged(0, OldLength, 0);
		Notifier->NotifySelectionChanged();
	}
}

bool FTerminalTextInputMethodContext::IsComposing()
{
	return Owner && Owner->bIsComposingText;
}

bool FTerminalTextInputMethodContext::IsReadOnly()
{
	return Owner == nullptr;
}

uint32 FTerminalTextInputMethodContext::GetTextLength()
{
	if (!Owner)
	{
		return 0;
	}
	return static_cast<uint32>(CommittedText.Len() + Owner->CompositionText.Len());
}

void FTerminalTextInputMethodContext::GetSelectionRange(uint32& OutBegin, uint32& OutLength, ECaretPosition& OutCaret)
{
	OutCaret = ECaretPosition::Ending;
	if (!Owner)
	{
		OutBegin = 0;
		OutLength = 0;
		return;
	}
	OutBegin = static_cast<uint32>(CommittedText.Len()) + Owner->CompositionSelectionBegin;
	OutLength = Owner->CompositionSelectionLength;
}

void FTerminalTextInputMethodContext::SetSelectionRange(const uint32 InBegin, const uint32 InLength, const ECaretPosition /*InCaret*/)
{
	if (!Owner)
	{
		return;
	}
	// Map both ends from document positions into the composition; the part inside CommittedText is dropped.
	const int64 CommittedLength = CommittedText.Len();
	const int64 TextLen = Owner->CompositionText.Len();
	const int64 DocumentEnd = static_cast<int64>(InBegin) + static_cast<int64>(InLength);
	const int64 CompositionBegin = FMath::Clamp(static_cast<int64>(InBegin) - CommittedLength, int64(0), TextLen);
	const int64 CompositionEnd = FMath::Clamp(DocumentEnd - CommittedLength, CompositionBegin, TextLen);
	Owner->CompositionSelectionBegin = static_cast<uint32>(CompositionBegin);
	Owner->CompositionSelectionLength = static_cast<uint32>(CompositionEnd - CompositionBegin);
}

void FTerminalTextInputMethodContext::GetTextInRange(const uint32 InBegin, const uint32 InLength, FString& OutString)
{
	OutString.Reset();
	if (Owner)
	{
		const FString Document = CommittedText + Owner->CompositionText;
		OutString = Document.Mid(static_cast<int32>(InBegin), static_cast<int32>(InLength));
	}
}

void FTerminalTextInputMethodContext::SetTextInRange(const uint32 InBegin, const uint32 InLength, const FString& InString)
{
	if (!Owner)
	{
		return;
	}

	if (!Owner->bIsComposingText)
	{
		// Text set outside a composition session is an immediate commit; send it straight to the shell.
		Owner->SendTextToSession(InString);
		return;
	}
	FString& Text = Owner->CompositionText;
	const int32 TextLength = Text.Len();
	// Document positions: CommittedText (already sent, cannot be edited) followed by the composition.
	const int32 CommittedLength = CommittedText.Len();
	const int32 DocumentBegin = static_cast<int32>(InBegin);
	const int32 DocumentEnd = DocumentBegin + static_cast<int32>(InLength);
	const int32 Begin = FMath::Clamp(DocumentBegin - CommittedLength, 0, TextLength);
	const int32 Count = FMath::Clamp(DocumentEnd - CommittedLength - Begin, 0, TextLength - Begin);
	const FString Prefix = Text.Left(Begin);
	const FString Suffix = Text.Mid(Begin + Count);
	Text = Prefix + InString + Suffix;
	Owner->CompositionCellCount = UE::Terminal::Private::CountCells(Text);
	Owner->CompositionSelectionBegin = static_cast<uint32>(Begin + InString.Len());
	Owner->CompositionSelectionLength = 0;
	Owner->Invalidate(EInvalidateWidgetReason::Paint);
}

int32 FTerminalTextInputMethodContext::GetCharacterIndexFromPoint(const FVector2D& /*Point*/)
{
	return INDEX_NONE;
}

bool FTerminalTextInputMethodContext::GetTextBounds(const uint32 /*InBegin*/, const uint32 /*InLength*/, FVector2D& OutPosition, FVector2D& OutSize)
{
	if (!Owner)
	{
		OutPosition = FVector2D::ZeroVector;
		OutSize = FVector2D::ZeroVector;
		return false;
	}
	// Cursor.Row is viewport-local at ScrollOffset 0; add ScrollOffset to match the paint transform.
	const int32 CursorScreenRow = Owner->Buffer.Cursor.Row + Owner->ScrollOffset;
	const int32 AnchorColumn = Owner->GetCompositionStartColumn();
	const FVector2f AnchorLocal(AnchorColumn * Owner->CellWidth, CursorScreenRow * Owner->CellHeight);
	OutPosition = FVector2D(CachedGeometry.LocalToAbsolute(AnchorLocal));
	// Cover the visible inline pre-edit so the candidate window does not overlap it; same fit as PaintComposition,
	// which clips at the row edge and drops a wide codepoint that would straddle it.
	const int32 AvailableCells = Owner->Buffer.GetColumns() - AnchorColumn;
	int32 VisibleCells = 0;
	if (Owner->bIsComposingText)
	{
		VisibleCells = UE::Terminal::Private::CountFittingCells(Owner->CompositionText, AvailableCells);
	}
	const int32 AnchorCells = FMath::Max(VisibleCells, 1);
	OutSize = FVector2D(Owner->CellWidth * AnchorCells, Owner->CellHeight) * CachedGeometry.Scale;
	return false; // Not clipped.
}

void FTerminalTextInputMethodContext::GetScreenBounds(FVector2D& OutPosition, FVector2D& OutSize)
{
	OutPosition = FVector2D(CachedGeometry.GetAbsolutePosition());
	OutSize = FVector2D(CachedGeometry.GetDrawSize());
}

TSharedPtr<FGenericWindow> FTerminalTextInputMethodContext::GetWindow()
{
	const TSharedPtr<SWindow> Window = CachedParentWindow.Pin();
	if (!Window.IsValid())
	{
		return nullptr;
	}
	return Window->GetNativeWindow();
}

void FTerminalTextInputMethodContext::BeginComposition()
{
	if (!Owner || Owner->bIsComposingText)
	{
		return;
	}
	Owner->bIsComposingText = true;
	Owner->bCompositionCancelled = false;
	Owner->CompositionText.Reset();
	Owner->CompositionCellCount = 0;
	Owner->CompositionSelectionBegin = 0;
	Owner->CompositionSelectionLength = 0;
	// Snap to the bottom like any other typing so the inline pre-edit at the cursor is on screen.
	Owner->ScrollOffset = 0;
	Owner->UpdateScrollBar();
	Owner->Invalidate(EInvalidateWidgetReason::Paint);
}

void FTerminalTextInputMethodContext::UpdateCompositionRange(const int32 /*InBegin*/, const uint32 /*InLength*/)
{
	if (Owner)
	{
		Owner->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

void FTerminalTextInputMethodContext::EndComposition()
{
	if (!Owner || !Owner->bIsComposingText)
	{
		return;
	}

	// A cancelled composition discards the pre-edit (see bCompositionCancelled).
	if (!Owner->bCompositionCancelled && !Owner->CompositionText.IsEmpty())
	{
		Owner->SendTextToSession(Owner->CompositionText);
	}
	if (!Owner->bCompositionCancelled)
	{
		CommittedText += Owner->CompositionText;
	}
	// A cancelled composition (focus loss) was not ended by a key press, so no key-down may be swallowed.
	const bool bEndedByInput = !Owner->bCompositionCancelled;
	Owner->bCompositionCancelled = false;
	Owner->CompositionText.Reset();
	Owner->CompositionCellCount = 0;
	Owner->CompositionSelectionBegin = 0;
	Owner->CompositionSelectionLength = 0;
	Owner->bIsComposingText = false;
	Owner->bPendingCompositionEndKey = bEndedByInput;
	Owner->LastCompositionEndFrame = GFrameCounter;
	Owner->Invalidate(EInvalidateWidgetReason::Paint);
}
