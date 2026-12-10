// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "ITerminalSession.h"
#include "STerminal.h"
#include "TerminalBuffer.h"
#include "TerminalTextInputMethodContext.h"
#include "VTParser.h"

#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Input/HittestGrid.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Rendering/DrawElements.h"
#include "Types/PaintArgs.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS

// -- Helpers --

/** Feed a string as UTF-8 bytes into the parser. */
static void ParseTerminalString(FVTParser& Parser, const FString& Text)
{
	const FTCHARToUTF8 Utf8(*Text);
	Parser.Parse(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

/** Synthesize a keyboard event.
 *  Only the LEFT modifier side is set to avoid the AltGr pattern (LeftCtrl + RightAlt on Windows)
 *  being accidentally triggered when both bCtrl and bAlt are true. */
static FKeyEvent MakeKeyEvent(FKey Key, bool bShift = false, bool bCtrl = false, bool bAlt = false, bool bCmd = false)
{
	FModifierKeysState Modifiers(bShift, false, bCtrl, false, bAlt, false, bCmd, false, false);
	return FKeyEvent(Key, Modifiers, 0, false, 0, 0);
}

/** Synthesize a keyboard event with the platform's copy/paste modifier held (Cmd on macOS, Ctrl elsewhere). */
static FKeyEvent MakeCopyPasteKeyEvent(FKey Key)
{
#if PLATFORM_MAC
	return MakeKeyEvent(Key, /*bShift*/ false, /*bCtrl*/ false, /*bAlt*/ false, /*bCmd*/ true);
#else
	return MakeKeyEvent(Key, /*bShift*/ false, /*bCtrl*/ true);
#endif
}

/** Saves the host clipboard on construction and puts it back on destruction, so running this suite
 *  locally does not leave the developer's clipboard holding test fixtures. */
class FSTerminalScopedClipboard
{
public:
	FSTerminalScopedClipboard()
	{
		FPlatformApplicationMisc::ClipboardPaste(SavedClipboard);
	}

	~FSTerminalScopedClipboard()
	{
		FPlatformApplicationMisc::ClipboardCopy(*SavedClipboard);
	}

	FSTerminalScopedClipboard(const FSTerminalScopedClipboard&) = delete;
	FSTerminalScopedClipboard& operator=(const FSTerminalScopedClipboard&) = delete;

private:
	FString SavedClipboard;
};

/** Probe the OS clipboard with a unique marker. An automation host with no clipboard owner accepts
 *  a copy and returns nothing on the paste, which makes a round-trip assertion untestable rather
 *  than failing; callers gate on this so the absence of a clipboard is not reported as a defect in
 *  the widget. Call before the code under test writes its own value. */
static bool IsClipboardRoundTripAvailable()
{
	const FString Probe = FGuid::NewGuid().ToString();
	FPlatformApplicationMisc::ClipboardCopy(*Probe);

	FString Readback;
	FPlatformApplicationMisc::ClipboardPaste(Readback);

	return Readback == Probe;
}

/** Minimal recording ITerminalSession implementation for widget-level tests. */
class FFakeTerminalSession : public ITerminalSession
{
public:
	TArray<uint8> WrittenBytes;

	virtual bool Create(const FString&, const FString&, int32, int32) override { return true; }
	virtual void Shutdown() override {}
	virtual void WriteInput(TArrayView<const uint8> Data) override
	{
		WrittenBytes.Append(Data.GetData(), Data.Num());
	}
	virtual void Resize(int32, int32) override {}
	virtual TArray<uint8> ConsumeOutput() override { return {}; }
	virtual bool IsRunning() const override { return true; }
};

/** Records the change notifications the terminal sends to the IME. */
class FFakeTextInputMethodChangeNotifier : public ITextInputMethodChangeNotifier
{
public:
	int32 TextChangedCount = 0;
	uint32 LastBeginIndex = 0;
	uint32 LastOldLength = 0;
	uint32 LastNewLength = 0;
	int32 SelectionChangedCount = 0;

	virtual void NotifyLayoutChanged(const ELayoutChangeType) override {}
	virtual void NotifySelectionChanged() override { ++SelectionChangedCount; }
	virtual void NotifyTextChanged(const uint32 BeginIndex, const uint32 OldLength, const uint32 NewLength) override
	{
		++TextChangedCount;
		LastBeginIndex = BeginIndex;
		LastOldLength = OldLength;
		LastNewLength = NewLength;
	}
	virtual void CancelComposition() override {}
};

/** Shared empty button set for synthesized pointer events. Static to avoid dangling references  - FPointerEvent stores a const TSet<FKey>& internally. */
static const TSet<FKey> EmptyPressedButtons;

/** Synthesize a mouse button event at a local pixel position. */
static FPointerEvent MakeMouseEvent(const FVector2D& ScreenPositionD, FKey Button = EKeys::LeftMouseButton, bool bShift = false, bool bAlt = false)
{
	const FVector2f ScreenPosition(ScreenPositionD);
	FModifierKeysState Modifiers(bShift, bShift, false, false, bAlt, false, false, false, false);
	return FPointerEvent(
		0,
		ScreenPosition,
		ScreenPosition,
		EmptyPressedButtons,
		Button,
		0.0f,
		Modifiers);
}

/** Synthesize a mouse wheel event. */
static FPointerEvent MakeWheelEvent(float WheelDelta, bool bCtrl = false)
{
	FModifierKeysState Modifiers(false, false, bCtrl, bCtrl, false, false, false, false, false);
	return FPointerEvent(
		0,
		FVector2f::ZeroVector,
		FVector2f::ZeroVector,
		EmptyPressedButtons,
		EKeys::Invalid,
		WheelDelta,
		Modifiers);
}

// -- Spec --

BEGIN_DEFINE_SPEC(FSTerminalSpec, "Terminal.STerminal",
	EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)

	TSharedPtr<STerminal> Terminal;

	/** Recording session installed by the IME Composition tests. */
	TSharedPtr<FFakeTerminalSession> ImeSession;

	/** UTF-8 of U+D55C (Hangul syllable HAN), the committed form of the pre-edit the IME tests compose. */
	const TArray<uint8> HangulHanUtf8 = { 0xED, 0x95, 0x9C };

	/** HangulHanUtf8 followed by an Escape forwarded to the shell. */
	const TArray<uint8> HangulHanUtf8ThenEsc = { 0xED, 0x95, 0x9C, 0x1B };

	/** Compose U+D55C through the IME context and end the composition as a key press would. */
	void ComposeAndCommitHan()
	{
		Terminal->TextInputContext->BeginComposition();
		Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));
		Terminal->TextInputContext->EndComposition();
	}

	/** Initialize the terminal's internal buffer and state without spawning a real PTY session. */
	void InitializeMinimalTerminal(int32 Columns = 80, int32 Rows = 24, int32 ScrollbackLimit = 100)
	{
		Terminal->ViewportColumns = Columns;
		Terminal->ViewportRows = Rows;
		Terminal->Buffer.Initialize(Columns, Rows, ScrollbackLimit);
		Terminal->Parser.SetBuffer(&Terminal->Buffer);
		Terminal->bInitialized = true;
		Terminal->CellWidth = 8.0f;
		Terminal->CellHeight = 16.0f;
	}

	/** Write text into the terminal buffer via the parser. */
	void WriteText(const FString& Text)
	{
		ParseTerminalString(Terminal->Parser, Text);
	}

	/** Generate enough lines to fill the viewport and create scrollback. */
	void GenerateScrollback(int32 LineCount = 50)
	{
		for (int32 Index = 0; Index < LineCount; ++Index)
		{
			WriteText(FString::Printf(TEXT("Line %d\r\n"), Index));
		}
	}

	/** Create a geometry matching the terminal's viewport dimensions. */
	FGeometry MakeGeometry() const
	{
		const float Width = Terminal->ViewportColumns * Terminal->CellWidth;
		const float Height = Terminal->ViewportRows * Terminal->CellHeight;
		return FGeometry::MakeRoot(FVector2f(Width, Height), FSlateLayoutTransform(FVector2f::ZeroVector));
	}

	struct FCompositionPaint
	{
		TArray<FSlateBoxElement> Boxes;
		TArray<FSlateTextElement> Text;
		TArray<FSlateShapedTextElement> ShapedText;
	};

	FCompositionPaint PaintCompositionForTest(bool bShowCursor = false)
	{
		const FGeometry Geometry = MakeGeometry();
		Terminal->LastAllocatedSize = FVector2D(Geometry.GetLocalSize());
		Terminal->Parser.bCursorVisible = bShowCursor;
		Terminal->Buffer.Cursor.bBlinkOn = true;
		const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(Geometry.GetLocalSize());
		FSlateWindowElementList Elements(Window);
		FHittestGrid HittestGrid;
		const FPaintArgs PaintArgs(Terminal.Get(), HittestGrid, FVector2f::ZeroVector, FApp::GetCurrentTime(), FApp::GetDeltaTime());
		const int32 ForegroundLayer = Terminal->OnPaint(PaintArgs, Geometry, FSlateRect(FVector2f::ZeroVector, Geometry.GetLocalSize()), Elements, 0, FWidgetStyle(), true);
		const FSlateDrawElementMap& DrawElements = Elements.GetUncachedDrawElements();
		FCompositionPaint Result;
		for (const FSlateBoxElement& Element : DrawElements.Get<(uint8)EElementType::ET_Box>())
		{
			if (Element.GetLayer() == ForegroundLayer)
			{
				Result.Boxes.Add(Element);
			}
		}
		for (const FSlateTextElement& Element : DrawElements.Get<(uint8)EElementType::ET_Text>())
		{
			if (Element.GetLayer() == ForegroundLayer)
			{
				Result.Text.Add(Element);
			}
		}
		for (const FSlateShapedTextElement& Element : DrawElements.Get<(uint8)EElementType::ET_ShapedText>())
		{
			if (Element.GetLayer() == ForegroundLayer)
			{
				Result.ShapedText.Add(Element);
			}
		}
		return Result;
	}

	void SetCompositionTextForTest(const FString& Text)
	{
		Terminal->TextInputContext->BeginComposition();
		Terminal->TextInputContext->SetTextInRange(0, Terminal->CompositionText.Len(), Text);
	}

	void TestCompositionBoxes(const FCompositionPaint& Paint, int32 StartColumn, int32 Cells)
	{
		if (!TestEqual(TEXT("one background and one underline"), Paint.Boxes.Num(), 2))
		{
			return;
		}
		const float StartX = StartColumn * Terminal->CellWidth;
		const float RowY = Terminal->Buffer.Cursor.Row * Terminal->CellHeight;
		const float Width = Cells * Terminal->CellWidth;
		TestEqual(TEXT("background position"), FVector2D(Paint.Boxes[0].GetPosition()), FVector2D(StartX, RowY));
		TestEqual(TEXT("background span"), FVector2D(Paint.Boxes[0].GetLocalSize()), FVector2D(Width, Terminal->CellHeight));
		TestEqual(TEXT("background color"), Paint.Boxes[0].GetTint(), FLinearColor(Terminal->Buffer.DefaultCell.Background));
		TestEqual(TEXT("underline position"), FVector2D(Paint.Boxes[1].GetPosition()), FVector2D(StartX, RowY + Terminal->CellHeight - 1.0f));
		TestEqual(TEXT("underline span"), FVector2D(Paint.Boxes[1].GetLocalSize()), FVector2D(Width, 1.0f));
		TestEqual(TEXT("underline color"), Paint.Boxes[1].GetTint(), FLinearColor(Terminal->Buffer.DefaultCell.Foreground));
	}

	void TestNoCompositionElements(const FCompositionPaint& Paint)
	{
		TestEqual(TEXT("no composition boxes"), Paint.Boxes.Num(), 0);
		TestEqual(TEXT("no ASCII composition elements"), Paint.Text.Num(), 0);
		TestEqual(TEXT("no shaped composition elements"), Paint.ShapedText.Num(), 0);
	}

END_DEFINE_SPEC(FSTerminalSpec)

void FSTerminalSpec::Define()
{
	BeforeEach([this]()
	{
		Terminal = SNew(STerminal);
		InitializeMinimalTerminal();
	});

	AfterEach([this]()
	{
		Terminal.Reset();
	});

	// ===============================================================
	// Foundational: coordinate mapping and buffer math
	// ===============================================================

	Describe("Buffer Coordinate Mapping", [this]()
	{
		It("should map viewport rows correctly with scrollback", [this]()
		{
			GenerateScrollback();
			TestTrue(TEXT("has scrollback"), Terminal->Buffer.GetScrollbackLength() > 0);

			const int32 TopRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
			const int32 BottomRow = Terminal->Buffer.GetAbsoluteRow(Terminal->ViewportRows - 1, 0);
			TestEqual(TEXT("viewport spans ViewportRows"), BottomRow - TopRow, Terminal->ViewportRows - 1);
		});

		It("should shift rows with scroll offset", [this]()
		{
			GenerateScrollback();
			const int32 RowAtOffset0 = Terminal->Buffer.GetAbsoluteRow(0, 0);
			const int32 RowAtOffset5 = Terminal->Buffer.GetAbsoluteRow(0, 5);
			TestEqual(TEXT("offset shifts by 5"), RowAtOffset0 - RowAtOffset5, 5);
		});

		It("should compute correct scrollback length", [this]()
		{
			TestEqual(TEXT("no scrollback initially"), Terminal->Buffer.GetScrollbackLength(), 0);

			GenerateScrollback();
			const int32 ExpectedScrollback = Terminal->Buffer.GetTotalRows() - Terminal->ViewportRows;
			TestEqual(TEXT("scrollback = total - viewport"), Terminal->Buffer.GetScrollbackLength(), ExpectedScrollback);
		});
	});

	Describe("PixelToCell", [this]()
	{
		It("should map top-left pixel to cell (0, topRow)", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(0.0f, 0.0f));
			TestEqual(TEXT("column"), Cell.X, 0);
			TestEqual(TEXT("row"), Cell.Y, Terminal->Buffer.GetAbsoluteRow(0, Terminal->ScrollOffset));
		});

		It("should map bottom-right pixel to last cell", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const float MaxX = (Terminal->ViewportColumns - 1) * Terminal->CellWidth + 1.0f;
			const float MaxY = (Terminal->ViewportRows - 1) * Terminal->CellHeight + 1.0f;
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(MaxX, MaxY));
			TestEqual(TEXT("column"), Cell.X, Terminal->ViewportColumns - 1);
			TestEqual(TEXT("row"), Cell.Y, Terminal->Buffer.GetAbsoluteRow(Terminal->ViewportRows - 1, Terminal->ScrollOffset));
		});

		It("should clamp negative coordinates to (0, topRow)", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(-100.0f, -100.0f));
			TestEqual(TEXT("column"), Cell.X, 0);
			TestEqual(TEXT("row"), Cell.Y, Terminal->Buffer.GetAbsoluteRow(0, Terminal->ScrollOffset));
		});

		It("should clamp overflow coordinates to last cell", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(9999.0f, 9999.0f));
			TestEqual(TEXT("column"), Cell.X, Terminal->ViewportColumns - 1);
			TestEqual(TEXT("row"), Cell.Y, Terminal->Buffer.GetAbsoluteRow(Terminal->ViewportRows - 1, Terminal->ScrollOffset));
		});

		It("should map mid-cell pixel to correct column", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const float MidX = 3.0f * Terminal->CellWidth + Terminal->CellWidth * 0.5f;
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(MidX, 0.0f));
			TestEqual(TEXT("column"), Cell.X, 3);
		});

		It("should account for scroll offset", [this]()
		{
			GenerateScrollback();
			Terminal->ScrollOffset = 5;
			const FGeometry Geometry = MakeGeometry();
			const FIntPoint Cell = Terminal->PixelToCell(Geometry, FVector2D(0.0f, 0.0f));
			TestEqual(TEXT("scrolled row"), Cell.Y, Terminal->Buffer.GetAbsoluteRow(0, 5));
		});
	});

	// ===============================================================
	// Selection state: querying, text extraction, clearing
	// ===============================================================

	Describe("IsCellSelected", [this]()
	{
		It("should return false when no selection exists", [this]()
		{
			TestFalse(TEXT("no selection"), Terminal->IsCellSelected(0, 0));
		});

		It("should detect single-row selection", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(2, 0);
			Terminal->SelectionActive = FIntPoint(5, 0);
			Terminal->bHasSelection = true;

			TestFalse(TEXT("before start"), Terminal->IsCellSelected(0, 1));
			TestTrue(TEXT("at start"), Terminal->IsCellSelected(0, 2));
			TestTrue(TEXT("middle"), Terminal->IsCellSelected(0, 3));
			TestTrue(TEXT("at end"), Terminal->IsCellSelected(0, 5));
			TestFalse(TEXT("after end"), Terminal->IsCellSelected(0, 6));
		});

		It("should detect multi-row selection", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(5, 1);
			Terminal->SelectionActive = FIntPoint(3, 3);
			Terminal->bHasSelection = true;

			TestFalse(TEXT("row 0"), Terminal->IsCellSelected(0, 5));
			TestFalse(TEXT("row 1, col 4"), Terminal->IsCellSelected(1, 4));
			TestTrue(TEXT("row 1, col 5"), Terminal->IsCellSelected(1, 5));
			TestTrue(TEXT("row 1, col 79"), Terminal->IsCellSelected(1, 79));
			TestTrue(TEXT("row 2, col 0"), Terminal->IsCellSelected(2, 0));
			TestTrue(TEXT("row 2, col 79"), Terminal->IsCellSelected(2, 79));
			TestTrue(TEXT("row 3, col 0"), Terminal->IsCellSelected(3, 0));
			TestTrue(TEXT("row 3, col 3"), Terminal->IsCellSelected(3, 3));
			TestFalse(TEXT("row 3, col 4"), Terminal->IsCellSelected(3, 4));
			TestFalse(TEXT("row 4"), Terminal->IsCellSelected(4, 0));
		});

		It("should handle reverse selection (anchor after active)", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(5, 2);
			Terminal->SelectionActive = FIntPoint(2, 0);
			Terminal->bHasSelection = true;

			TestTrue(TEXT("start of reverse"), Terminal->IsCellSelected(0, 2));
			TestTrue(TEXT("middle row"), Terminal->IsCellSelected(1, 0));
			TestTrue(TEXT("end of reverse"), Terminal->IsCellSelected(2, 5));
			TestFalse(TEXT("outside"), Terminal->IsCellSelected(2, 6));
		});

		It("should handle degenerate single-cell selection", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(3, 2);
			Terminal->SelectionActive = FIntPoint(3, 2);
			Terminal->bHasSelection = true;

			TestTrue(TEXT("exact cell"), Terminal->IsCellSelected(2, 3));
			TestFalse(TEXT("adjacent cell"), Terminal->IsCellSelected(2, 4));
		});

		It("should work during active drag (bSelecting)", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(0, 0);
			Terminal->SelectionActive = FIntPoint(10, 0);
			Terminal->bSelecting = true;
			Terminal->bHasSelection = false;

			TestTrue(TEXT("cell within drag"), Terminal->IsCellSelected(0, 5));
		});
	});

	Describe("GetSelectedText", [this]()
	{
		It("should return empty when no selection", [this]()
		{
			TestEqual(TEXT("empty"), Terminal->GetSelectedText(), FString());
		});

		It("should return selected text from a single row", [this]()
		{
			WriteText(TEXT("Hello World"));
			const int32 AbsoluteRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
			Terminal->SelectionAnchor = FIntPoint(0, AbsoluteRow);
			Terminal->SelectionActive = FIntPoint(4, AbsoluteRow);
			Terminal->bHasSelection = true;

			TestEqual(TEXT("selected text"), Terminal->GetSelectedText(), TEXT("Hello"));
		});

		It("should return text across multiple rows", [this]()
		{
			WriteText(TEXT("AAAA\r\nBBBB\r\nCCCC"));
			const int32 Row0 = Terminal->Buffer.GetAbsoluteRow(0, 0);
			const int32 Row1 = Terminal->Buffer.GetAbsoluteRow(1, 0);
			Terminal->SelectionAnchor = FIntPoint(2, Row0);
			Terminal->SelectionActive = FIntPoint(1, Row1);
			Terminal->bHasSelection = true;

			const FString Selected = Terminal->GetSelectedText();
			TestTrue(TEXT("starts with AA"), Selected.StartsWith(TEXT("AA")));
			TestTrue(TEXT("ends with BB"), Selected.EndsWith(TEXT("BB")));
		});

		It("should return text from scrollback", [this]()
		{
			GenerateScrollback();
			const int32 ScrollbackRow = Terminal->Buffer.GetAbsoluteRow(0, 10);
			Terminal->SelectionAnchor = FIntPoint(0, ScrollbackRow);
			Terminal->SelectionActive = FIntPoint(3, ScrollbackRow);
			Terminal->bHasSelection = true;

			TestTrue(TEXT("non-empty from scrollback"), Terminal->GetSelectedText().Len() > 0);
		});
	});

	Describe("Rectangular Selection", [this]()
	{
		It("should select the same column range on each row", [this]()
		{
			WriteText(TEXT("ABCDE\r\nFGHIJ\r\nKLMNO"));
			Terminal->SelectionAnchor = FIntPoint(1, 0);
			Terminal->SelectionActive = FIntPoint(3, 2);
			Terminal->bHasSelection = true;
			Terminal->bRectangularSelection = true;

			TestFalse(TEXT("cell before rectangle"), Terminal->IsCellSelected(1, 0));
			TestTrue(TEXT("cell in rectangle"), Terminal->IsCellSelected(1, 2));
			TestFalse(TEXT("cell after rectangle"), Terminal->IsCellSelected(1, 4));
			TestEqual(TEXT("selected text"), Terminal->GetSelectedText(), FString(TEXT("BCD\nGHI\nLMN")));
		});

		It("should normalize a reverse drag", [this]()
		{
			WriteText(TEXT("ABCDE\r\nFGHIJ\r\nKLMNO"));
			Terminal->SelectionAnchor = FIntPoint(3, 2);
			Terminal->SelectionActive = FIntPoint(1, 0);
			Terminal->bHasSelection = true;
			Terminal->bRectangularSelection = true;

			TestEqual(TEXT("selected text"), Terminal->GetSelectedText(), FString(TEXT("BCD\nGHI\nLMN")));
		});

		It("should clear rectangular mode after Alt+click", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));

			TestFalse(TEXT("rectangular selection"), Terminal->bRectangularSelection);
		});

		It("should suppress mouse tracking for Alt+double-click", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));

			TestEqual(TEXT("no mouse tracking bytes"), FakeSession->WrittenBytes.Num(), 0);
		});

		It("should preserve mouse tracking for Alt+right-click", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::RightMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position, EKeys::RightMouseButton, false, true));

			const TArray<uint8> Expected = { 0x1B, '[', 'M', 34, 33, 33, 0x1B, '[', 'M', 35, 33, 33 };
			TestEqual(TEXT("mouse tracking bytes"), FakeSession->WrittenBytes, Expected);
		});

		It("should keep local selection active after a tracked right-click", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D StartPosition(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);
			const FVector2D EndPosition(2.5f * Terminal->CellWidth, 1.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(StartPosition, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(EndPosition, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(EndPosition, EKeys::RightMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition, EKeys::RightMouseButton, false, true));

			TestTrue(TEXT("selection remains active"), Terminal->bSelecting);
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition, EKeys::LeftMouseButton, false, true));
			TestFalse(TEXT("selection completes on left release"), Terminal->bSelecting);
		});

		It("should complete local selection when mouse tracking starts during the drag", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D StartPosition(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);
			const FVector2D EndPosition(2.5f * Terminal->CellWidth, 1.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(StartPosition));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(EndPosition));
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition));

			TestFalse(TEXT("selection completes"), Terminal->bSelecting);
			TestTrue(TEXT("selection remains available"), Terminal->bHasSelection);
			TestEqual(TEXT("no mouse tracking bytes"), FakeSession->WrittenBytes.Num(), 0);
		});

		It("should suppress a tracked release after focus loss", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnFocusLost(FFocusEvent());
			TestTrue(TEXT("local mouse ownership retained"), Terminal->bLocalSelectionOwnsMouse);
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));

			TestEqual(TEXT("no mouse tracking bytes"), FakeSession->WrittenBytes.Num(), 0);
			TestFalse(TEXT("local mouse ownership cleared"), Terminal->bLocalSelectionOwnsMouse);
		});

		It("should restore mouse tracking after capture loss", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(0.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseCaptureLost(FCaptureLostEvent());
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(Position));

			TestFalse(TEXT("local mouse ownership cleared"), Terminal->bLocalSelectionOwnsMouse);
			TestFalse(TEXT("selection cancelled"), Terminal->bSelecting);
			TestTrue(TEXT("mouse tracking resumed"), FakeSession->WrittenBytes.Num() > 0);
		});
	});

	Describe("ClearSelection", [this]()
	{
		It("should reset all selection state", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(1, 2);
			Terminal->SelectionActive = FIntPoint(3, 4);
			Terminal->bHasSelection = true;
			Terminal->bSelecting = true;
			Terminal->bRectangularSelection = true;
			Terminal->SelectionAutoScrollDirection = 3;

			Terminal->ClearSelection();

			TestFalse(TEXT("bHasSelection"), Terminal->bHasSelection);
			TestFalse(TEXT("bSelecting"), Terminal->bSelecting);
			TestFalse(TEXT("bRectangularSelection"), Terminal->bRectangularSelection);
			TestEqual(TEXT("auto-scroll cleared"), Terminal->SelectionAutoScrollDirection, 0);
			TestEqual(TEXT("anchor reset"), Terminal->SelectionAnchor, FIntPoint(-1, -1));
			TestEqual(TEXT("active reset"), Terminal->SelectionActive, FIntPoint(-1, -1));
		});
	});

	// ===============================================================
	// Click selection: single, double (word), triple (line)
	// ===============================================================

	Describe("Single Click", [this]()
	{
		It("should clear existing selection on single click", [this]()
		{
			Terminal->SelectionAnchor = FIntPoint(0, 0);
			Terminal->SelectionActive = FIntPoint(10, 0);
			Terminal->bHasSelection = true;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(50.0f, 50.0f)));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(FVector2D(50.0f, 50.0f)));

			TestFalse(TEXT("selection cleared"), Terminal->bHasSelection);
		});

		It("should degenerate to no selection when start equals end", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const FVector2D Position(10.0f, 10.0f);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(Position));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(Position));

			TestFalse(TEXT("no selection"), Terminal->bHasSelection);
		});
	});

	Describe("Double-Click Word Selection", [this]()
	{
		It("should select a word on double-click", [this]()
		{
			WriteText(TEXT("Hello World"));
			const FGeometry Geometry = MakeGeometry();

			// Position over 'W' in "World" (column 6).
			const FVector2D ClickPosition(6.0f * Terminal->CellWidth + 1.0f, 1.0f);

			// First click.
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(ClickPosition));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(ClickPosition));

			// Second click (double-click).
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(ClickPosition));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestEqual(TEXT("anchor col"), Terminal->SelectionAnchor.X, 6);
			TestEqual(TEXT("active col"), Terminal->SelectionActive.X, 10);
		});
	});

	Describe("Triple-Click Line Selection", [this]()
	{
		It("should select entire row on triple-click", [this]()
		{
			WriteText(TEXT("Hello World"));
			const FGeometry Geometry = MakeGeometry();
			const FVector2D ClickPosition(10.0f, 1.0f);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(ClickPosition));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(ClickPosition));
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(ClickPosition));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(ClickPosition));
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(ClickPosition));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestEqual(TEXT("anchor col 0"), Terminal->SelectionAnchor.X, 0);
			TestEqual(TEXT("active col last"), Terminal->SelectionActive.X, Terminal->ViewportColumns - 1);
		});
	});

	// ===============================================================
	// Drag selection
	// ===============================================================

	Describe("Drag Selection", [this]()
	{
		It("should create selection when dragging across cells", [this]()
		{
			WriteText(TEXT("Hello World"));
			const FGeometry Geometry = MakeGeometry();

			const FVector2D StartPosition(0.0f, 1.0f);
			const FVector2D EndPosition(4.0f * Terminal->CellWidth + 1.0f, 1.0f);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(StartPosition));
			TestTrue(TEXT("selecting"), Terminal->bSelecting);

			Terminal->OnMouseMove(Geometry, MakeMouseEvent(EndPosition));
			TestNotEqual(TEXT("active moved"), Terminal->SelectionActive.X, Terminal->SelectionAnchor.X);

			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition));
			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestFalse(TEXT("no longer selecting"), Terminal->bSelecting);
		});

		It("should create multi-row selection when dragging vertically", [this]()
		{
			WriteText(TEXT("Line 0\r\nLine 1\r\nLine 2\r\n"));
			const FGeometry Geometry = MakeGeometry();

			const FVector2D StartPosition(2.0f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);
			const FVector2D EndPosition(5.0f * Terminal->CellWidth, 2.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(StartPosition));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(EndPosition));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestTrue(TEXT("spans multiple rows"), Terminal->SelectionAnchor.Y != Terminal->SelectionActive.Y);
		});

		It("should start rectangular selection with Alt+drag", [this]()
		{
			WriteText(TEXT("ABCDE\r\nFGHIJ\r\nKLMNO"));
			Terminal->Parser.MouseTrackingMode = FVTParser::EMouseTrackingMode::Any;
			const FGeometry Geometry = MakeGeometry();
			const FVector2D StartPosition(1.5f * Terminal->CellWidth, 0.5f * Terminal->CellHeight);
			const FVector2D EndPosition(3.5f * Terminal->CellWidth, 2.5f * Terminal->CellHeight);

			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(StartPosition, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(EndPosition, EKeys::LeftMouseButton, false, true));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(EndPosition, EKeys::LeftMouseButton, false, true));

			TestTrue(TEXT("rectangular selection"), Terminal->bRectangularSelection);
			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestEqual(TEXT("selected text"), Terminal->GetSelectedText(), FString(TEXT("BCD\nGHI\nLMN")));
		});
	});

	// ===============================================================
	// Drag auto-scroll (dragging above/below viewport)
	// ===============================================================

	Describe("Drag Auto-Scroll", [this]()
	{
		BeforeEach([this]()
		{
			GenerateScrollback();
		});

		It("should set positive auto-scroll when dragging above viewport", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -20.0f)));

			TestTrue(TEXT("auto-scroll direction > 0"), Terminal->SelectionAutoScrollDirection > 0);
			TestTrue(TEXT("scroll offset increased"), Terminal->ScrollOffset > 0);
		});

		It("should set negative auto-scroll when dragging below viewport", [this]()
		{
			Terminal->ScrollOffset = 10;
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));

			const float BelowY = Terminal->ViewportRows * Terminal->CellHeight + 20.0f;
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, BelowY)));

			TestTrue(TEXT("auto-scroll direction < 0"), Terminal->SelectionAutoScrollDirection < 0);
			TestTrue(TEXT("scroll offset decreased"), Terminal->ScrollOffset < 10);
		});

		It("should set SelectionActive to top viewport row when dragging above", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -20.0f)));

			const int32 TopVisibleRow = Terminal->Buffer.GetAbsoluteRow(0, Terminal->ScrollOffset);
			TestEqual(TEXT("active at top of viewport"), Terminal->SelectionActive.Y, TopVisibleRow);
		});

		It("should set SelectionActive to bottom viewport row when dragging below", [this]()
		{
			Terminal->ScrollOffset = 10;
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));

			const float BelowY = Terminal->ViewportRows * Terminal->CellHeight + 20.0f;
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, BelowY)));

			const int32 BottomVisibleRow = Terminal->Buffer.GetAbsoluteRow(Terminal->ViewportRows - 1, Terminal->ScrollOffset);
			TestEqual(TEXT("active at bottom of viewport"), Terminal->SelectionActive.Y, BottomVisibleRow);
		});

		It("should preserve column during auto-scroll", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			const float TargetColumnX = 10.0f * Terminal->CellWidth + 1.0f;
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(TargetColumnX, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(TargetColumnX, -20.0f)));

			TestEqual(TEXT("column preserved"), Terminal->SelectionActive.X, 10);
		});

		It("should scale scroll speed with distance outside viewport", [this]()
		{
			const FGeometry Geometry = MakeGeometry();

			// Slightly outside: -5px = less than one cell height above.
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -5.0f)));
			const int32 SmallDirection = Terminal->SelectionAutoScrollDirection;

			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(FVector2D(10.0f, -5.0f)));

			// Far outside: -80px = multiple cell heights above.
			// Use a different click position to avoid double-click detection.
			Terminal->ScrollOffset = 0;
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(200.0f, 100.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -80.0f)));
			const int32 LargeDirection = Terminal->SelectionAutoScrollDirection;

			TestTrue(TEXT("far outside scrolls faster"), LargeDirection >= SmallDirection);
		});

		It("should clear auto-scroll when mouse returns inside viewport", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -20.0f)));
			TestNotEqual(TEXT("auto-scroll set"), Terminal->SelectionAutoScrollDirection, 0);

			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			TestEqual(TEXT("auto-scroll cleared"), Terminal->SelectionAutoScrollDirection, 0);
		});

		It("should clear auto-scroll on mouse button up", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -20.0f)));
			Terminal->OnMouseButtonUp(Geometry, MakeMouseEvent(FVector2D(10.0f, -20.0f)));

			TestEqual(TEXT("auto-scroll cleared"), Terminal->SelectionAutoScrollDirection, 0);
		});

		It("should clamp scroll offset when no scrollback available", [this]()
		{
			Terminal.Reset();
			Terminal = SNew(STerminal);
			InitializeMinimalTerminal();

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseButtonDown(Geometry, MakeMouseEvent(FVector2D(10.0f, 10.0f)));
			Terminal->OnMouseMove(Geometry, MakeMouseEvent(FVector2D(10.0f, -50.0f)));

			TestEqual(TEXT("offset stays 0"), Terminal->ScrollOffset, 0);
		});
	});

	// ===============================================================
	// Keyboard selection (Shift+Arrow)
	// ===============================================================

	Describe("Shift+Arrow Keyboard Selection", [this]()
	{
		BeforeEach([this]()
		{
			WriteText(TEXT("Line 0\r\nLine 1\r\nLine 2\r\nLine 3\r\n"));
			Terminal->Buffer.Cursor.Row = 2;
			Terminal->Buffer.Cursor.Column = 3;
		});

		// Vertical movement.

		It("should start selection at cursor on first Shift+Up", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Up, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			const int32 CursorAbsoluteRow = Terminal->Buffer.GetAbsoluteRow(2, 0);
			TestEqual(TEXT("anchor row"), Terminal->SelectionAnchor.Y, CursorAbsoluteRow);
			TestEqual(TEXT("anchor col"), Terminal->SelectionAnchor.X, 3);
			TestEqual(TEXT("active row moved up"), Terminal->SelectionActive.Y, CursorAbsoluteRow - 1);
		});

		It("should start selection at cursor on first Shift+Down", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Down, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			const int32 CursorAbsoluteRow = Terminal->Buffer.GetAbsoluteRow(2, 0);
			TestEqual(TEXT("active row moved down"), Terminal->SelectionActive.Y, CursorAbsoluteRow + 1);
		});

		It("should extend selection with multiple Shift+Up presses", [this]()
		{
			// Cursor at row 2  - press Shift+Up twice to reach row 0.
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Up, true));
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Up, true));

			const int32 CursorAbsoluteRow = Terminal->Buffer.GetAbsoluteRow(2, 0);
			TestEqual(TEXT("active moved 2 rows up"), Terminal->SelectionActive.Y, CursorAbsoluteRow - 2);
			TestEqual(TEXT("anchor unchanged"), Terminal->SelectionAnchor.Y, CursorAbsoluteRow);
		});

		It("should not extend selection past last row with Shift+Down", [this]()
		{
			Terminal->Buffer.Cursor.Row = 3;
			Terminal->Buffer.Cursor.Column = 0;
			const int32 LastRow = Terminal->Buffer.GetTotalRows() - 1;

			const FGeometry Geometry = MakeGeometry();
			for (int32 Index = 0; Index < 30; ++Index)
			{
				Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Down, true));
			}

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestTrue(TEXT("active at or before last row"), Terminal->SelectionActive.Y <= LastRow);
		});

		// Horizontal movement.

		It("should move Shift+Left within a row", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Left, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestEqual(TEXT("active col"), Terminal->SelectionActive.X, 2);
			TestEqual(TEXT("same row"), Terminal->SelectionActive.Y, Terminal->SelectionAnchor.Y);
		});

		It("should move Shift+Right within a row", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Right, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			TestEqual(TEXT("active col"), Terminal->SelectionActive.X, 4);
			TestEqual(TEXT("same row"), Terminal->SelectionActive.Y, Terminal->SelectionAnchor.Y);
		});

		// Line wrapping.

		It("should handle Shift+Left wrapping to previous row", [this]()
		{
			Terminal->Buffer.Cursor.Column = 0;
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Left, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			const int32 CursorAbsoluteRow = Terminal->Buffer.GetAbsoluteRow(2, 0);
			TestEqual(TEXT("active row wrapped up"), Terminal->SelectionActive.Y, CursorAbsoluteRow - 1);
			TestEqual(TEXT("active col at end"), Terminal->SelectionActive.X, Terminal->ViewportColumns - 1);
		});

		It("should handle Shift+Right wrapping to next row", [this]()
		{
			Terminal->Buffer.Cursor.Column = Terminal->ViewportColumns - 1;
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Right, true));

			TestTrue(TEXT("has selection"), Terminal->bHasSelection);
			const int32 CursorAbsoluteRow = Terminal->Buffer.GetAbsoluteRow(2, 0);
			TestEqual(TEXT("active row wrapped down"), Terminal->SelectionActive.Y, CursorAbsoluteRow + 1);
			TestEqual(TEXT("active col at start"), Terminal->SelectionActive.X, 0);
		});

		// Viewport scrolling.

		It("should scroll viewport when selection extends above visible area", [this]()
		{
			Terminal.Reset();
			Terminal = SNew(STerminal);
			InitializeMinimalTerminal(80, 5, 100);
			for (int32 Index = 0; Index < 20; ++Index)
			{
				WriteText(FString::Printf(TEXT("Line %d\r\n"), Index));
			}
			Terminal->ScrollOffset = 0;
			Terminal->Buffer.Cursor.Row = 0;
			Terminal->Buffer.Cursor.Column = 0;

			const FGeometry Geometry = FGeometry::MakeRoot(
				FVector2f(Terminal->ViewportColumns * Terminal->CellWidth, Terminal->ViewportRows * Terminal->CellHeight),
				FSlateLayoutTransform(FVector2f::ZeroVector));

			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Up, true));
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Up, true));

			TestTrue(TEXT("viewport scrolled"), Terminal->ScrollOffset > 0);
		});
	});

	// ===============================================================
	// Mouse wheel scrolling
	// ===============================================================

	Describe("Mouse Wheel Scrolling", [this]()
	{
		It("should scroll up on positive wheel delta", [this]()
		{
			GenerateScrollback();
			TestEqual(TEXT("initial scroll offset"), Terminal->ScrollOffset, 0);

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(1.0f));

			TestTrue(TEXT("scrolled up"), Terminal->ScrollOffset > 0);
		});

		It("should not scroll below zero", [this]()
		{
			Terminal->ScrollOffset = 0;
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(-1.0f));

			TestEqual(TEXT("clamped to zero"), Terminal->ScrollOffset, 0);
		});

		It("should not scroll above max scrollback", [this]()
		{
			GenerateScrollback();
			const int32 MaxScrollback = Terminal->Buffer.GetScrollbackLength();
			Terminal->ScrollOffset = MaxScrollback;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(100.0f));

			TestEqual(TEXT("clamped to max"), Terminal->ScrollOffset, MaxScrollback);
		});

		It("should preserve selection when scrolling", [this]()
		{
			GenerateScrollback();
			const int32 AbsoluteRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
			Terminal->SelectionAnchor = FIntPoint(0, AbsoluteRow);
			Terminal->SelectionActive = FIntPoint(5, AbsoluteRow);
			Terminal->bHasSelection = true;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(3.0f));

			TestTrue(TEXT("selection preserved"), Terminal->bHasSelection);
			TestEqual(TEXT("anchor unchanged"), Terminal->SelectionAnchor, FIntPoint(0, AbsoluteRow));
			TestEqual(TEXT("active unchanged"), Terminal->SelectionActive, FIntPoint(5, AbsoluteRow));
		});
	});

	// ===============================================================
	// Widget lifecycle: focus
	// ===============================================================

	Describe("Focus", [this]()
	{
		It("should set focus flag on focus received", [this]()
		{
			const FGeometry Geometry = MakeGeometry();
			Terminal->OnFocusReceived(Geometry, FFocusEvent());

			TestTrue(TEXT("has focus"), Terminal->bHasFocus);
		});

		It("should clear drag state on focus lost", [this]()
		{
			Terminal->bSelecting = true;
			Terminal->SelectionAutoScrollDirection = 3;

			Terminal->OnFocusLost(FFocusEvent());

			TestFalse(TEXT("selecting cleared"), Terminal->bSelecting);
			TestEqual(TEXT("auto-scroll cleared"), Terminal->SelectionAutoScrollDirection, 0);
			TestFalse(TEXT("focus flag"), Terminal->bHasFocus);
		});
	});

	// ===============================================================
	// Alternate buffer scrolling
	// ===============================================================

	Describe("Alternate Buffer Scrolling", [this]()
	{
		It("should not scroll in alternate screen buffer", [this]()
		{
			GenerateScrollback();
			WriteText(TEXT("\x1B[?1049h")); // Activate alternate buffer
			Terminal->ScrollOffset = 0;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(3.0f));

			TestEqual(TEXT("scroll offset stays 0"), Terminal->ScrollOffset, 0);
		});

		It("should scroll normally after leaving alternate buffer", [this]()
		{
			WriteText(TEXT("\x1B[?1049h")); // Activate
			WriteText(TEXT("\x1B[?1049l")); // Deactivate
			GenerateScrollback();

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(1.0f));

			TestTrue(TEXT("scrolled up"), Terminal->ScrollOffset > 0);
		});
	});

	// ===============================================================
	// Mouse tracking
	// ===============================================================

	Describe("Mouse Tracking", [this]()
	{
		It("should not adjust ScrollOffset when mouse tracking is active", [this]()
		{
			GenerateScrollback();
			WriteText(TEXT("\x1B[?1000h")); // Enable normal mouse tracking
			Terminal->ScrollOffset = 0;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(3.0f));

			TestEqual(TEXT("scroll offset stays 0"), Terminal->ScrollOffset, 0);
		});

		It("should resume normal scrolling when mouse tracking is disabled", [this]()
		{
			GenerateScrollback();
			WriteText(TEXT("\x1B[?1000h")); // Enable
			WriteText(TEXT("\x1B[?1000l")); // Disable

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnMouseWheel(Geometry, MakeWheelEvent(1.0f));

			TestTrue(TEXT("scrolled up"), Terminal->ScrollOffset > 0);
		});
	});

	Describe("Keyboard Input", [this]()
	{
		It("should copy the selection on the platform copy shortcut instead of sending ETX", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			WriteText(TEXT("Hello"));
			const int32 AbsoluteRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
			Terminal->SelectionAnchor = FIntPoint(0, AbsoluteRow);
			Terminal->SelectionActive = FIntPoint(4, AbsoluteRow);
			Terminal->bHasSelection = true;

			const FSTerminalScopedClipboard ScopedClipboard;
			const bool bClipboardAvailable = IsClipboardRoundTripAvailable();

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeCopyPasteKeyEvent(EKeys::C));

			TestFalse(TEXT("selection cleared"), Terminal->bHasSelection);
			TestEqual(TEXT("no bytes sent to the shell"), FakeSession->WrittenBytes.Num(), 0);

			if (bClipboardAvailable)
			{
				FString ClipboardText;
				FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
				TestEqual(TEXT("clipboard roundtrip"), ClipboardText, FString(TEXT("Hello")));
			}
			else
			{
				AddWarning(TEXT("This host has no clipboard round-trip; the copy assertion was not evaluated."));
			}
		});

		It("should send ETX on Ctrl+C when there is no selection", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::C, /*bShift*/ false, /*bCtrl*/ true));

			TestEqual(TEXT("byte count"), FakeSession->WrittenBytes.Num(), 1);
			if (FakeSession->WrittenBytes.Num() == 1)
			{
				TestEqual(TEXT("ETX"), FakeSession->WrittenBytes[0], static_cast<uint8>(0x03));
			}
		});

#if PLATFORM_MAC
		It("should send ETX on Ctrl+C even with a selection (copy is Cmd+C on macOS)", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			WriteText(TEXT("Hello"));
			const int32 AbsoluteRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
			Terminal->SelectionAnchor = FIntPoint(0, AbsoluteRow);
			Terminal->SelectionActive = FIntPoint(4, AbsoluteRow);
			Terminal->bHasSelection = true;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::C, /*bShift*/ false, /*bCtrl*/ true));

			TestEqual(TEXT("byte count"), FakeSession->WrittenBytes.Num(), 1);
			if (FakeSession->WrittenBytes.Num() == 1)
			{
				TestEqual(TEXT("ETX"), FakeSession->WrittenBytes[0], static_cast<uint8>(0x03));
			}
			TestTrue(TEXT("selection preserved"), Terminal->bHasSelection);
		});
#endif

		It("should send 0x0F to the shell when Ctrl+O is pressed", [this]()
		{
			// This is the originally reported regression: Ctrl+O (nano's Write Out) must reach the PTY.
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::O, false, true));

			TestEqual(TEXT("byte count"), FakeSession->WrittenBytes.Num(), 1);
			if (FakeSession->WrittenBytes.Num() == 1)
			{
				TestEqual(TEXT("SI (Ctrl+O)"), FakeSession->WrittenBytes[0], static_cast<uint8>(0x0F));
			}
		});

		It("should send Shift+Enter through compatible and Win32 input modes", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Enter, true));
			const TArray<uint8> CompatibleExpected = { 0x1B, 0x0D };
			TestEqual(TEXT("compatible byte sequence"), FakeSession->WrittenBytes, CompatibleExpected);

			FakeSession->WrittenBytes.Reset();
			Terminal->Parser.bWin32InputMode = true;
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Enter, true));
			const TArray<uint8> Expected = { 0x1B, '[', '1', '3', ';', '2', '8', ';', '1', '3', ';', '1', ';', '1', '6', ';', '1', '_' };
			TestEqual(TEXT("Win32 byte sequence"), FakeSession->WrittenBytes, Expected);

			const TArray<uint8> KittyExpected = { 0x1B, '[', '1', '3', ';', '2', 'u' };
			FakeSession->WrittenBytes.Reset();
			const TSharedRef<STerminal> KittyTerminal = SNew(STerminal).EnableKittyKeyboardDisambiguation(true);
			KittyTerminal->Session = FakeSession;
			KittyTerminal->Buffer.Initialize(80, 24, 100);
			KittyTerminal->Parser.SetBuffer(&KittyTerminal->Buffer);
			KittyTerminal->Parser.bWin32InputMode = true;
			ParseTerminalString(KittyTerminal->Parser, TEXT("\x1B[>1u"));
			TestEqual(TEXT("Kitty flags enabled"), KittyTerminal->Parser.KittyKeyboardFlags, static_cast<uint8>(1));
			KittyTerminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Enter, true));
			TestEqual(TEXT("Kitty byte sequence"), FakeSession->WrittenBytes, KittyExpected);

			FakeSession->WrittenBytes.Reset();
			KittyTerminal->Parser.Reset();
			KittyTerminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Enter, true));
			TestEqual(TEXT("Kitty override after parser reset"), FakeSession->WrittenBytes, KittyExpected);
		});

		It("should send Escape through compatible and Win32 input modes", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Escape));
			const TArray<uint8> CompatibleExpected = { 0x1B };
			TestEqual(TEXT("compatible byte sequence"), FakeSession->WrittenBytes, CompatibleExpected);

			FakeSession->WrittenBytes.Reset();
			Terminal->Parser.bWin32InputMode = true;
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Escape));
			const TArray<uint8> Expected = { 0x1B, '[', '2', '7', ';', '1', ';', '2', '7', ';', '1', ';', '0', ';', '1', '_' };
			TestEqual(TEXT("Win32 byte sequence"), FakeSession->WrittenBytes, Expected);

			FakeSession->WrittenBytes.Reset();
			const TSharedRef<STerminal> KittyTerminal = SNew(STerminal).EnableKittyKeyboardDisambiguation(true);
			KittyTerminal->Session = FakeSession;
			KittyTerminal->Parser.bWin32InputMode = true;
			KittyTerminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Escape));
			const TArray<uint8> KittyExpected = { 0x1B, '[', '2', '7', 'u' };
			TestEqual(TEXT("Kitty byte sequence"), FakeSession->WrittenBytes, KittyExpected);
		});

		It("should prefer negotiated Kitty input while Win32 input remains active", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;
			Terminal->Parser.bWin32InputMode = true;
			ParseTerminalString(Terminal->Parser, TEXT("\x1B[?u\x1B[>1u"));

			const FGeometry Geometry = MakeGeometry();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::D, false, true));

			const TArray<uint8> Expected = { 0x1B, '[', '1', '0', '0', ';', '5', 'u' };
			TestEqual(TEXT("Ctrl+D byte sequence"), FakeSession->WrittenBytes, Expected);

			FakeSession->WrittenBytes.Reset();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Escape));
			const TArray<uint8> EscapeExpected = { 0x1B, '[', '2', '7', 'u' };
			TestEqual(TEXT("Escape byte sequence"), FakeSession->WrittenBytes, EscapeExpected);

			FakeSession->WrittenBytes.Reset();
			Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Enter, true));
			const TArray<uint8> ShiftEnterExpected = { 0x1B, '[', '1', '3', ';', '2', 'u' };
			TestEqual(TEXT("Shift+Enter byte sequence"), FakeSession->WrittenBytes, ShiftEnterExpected);

			const TArray<uint8> QueryResponse = { 0x1B, '[', '?', '0', 'u' };
			TestEqual(TEXT("Kitty query response"), Terminal->Parser.ResponseBuffer, QueryResponse);
			TestEqual(TEXT("Kitty flags enabled"), Terminal->Parser.KittyKeyboardFlags, static_cast<uint8>(1));
		});

		It("should consume unmapped modified keys without writing to the session", [this]()
		{
			const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = FakeSession;

			const FGeometry Geometry = MakeGeometry();
			const FReply Reply = Terminal->OnKeyDown(Geometry, MakeKeyEvent(EKeys::Gamepad_FaceButton_Bottom, false, true));

			TestTrue(TEXT("reply is handled"), Reply.IsEventHandled());
			TestEqual(TEXT("no bytes written"), FakeSession->WrittenBytes.Num(), 0);
		});
	});

	Describe("Shortcut Handlers", [this]()
	{
		Describe("HandleShiftArrowSelection", [this]()
		{
			It("should handle Shift+Up by starting a selection at the cursor", [this]()
			{
				TestFalse(TEXT("no selection initially"), Terminal->bHasSelection);

				const TOptional<FReply> Reply = Terminal->HandleShiftArrowSelection(MakeKeyEvent(EKeys::Up, /*bShift*/ true));

				TestTrue(TEXT("reply set"), Reply.IsSet());
				TestTrue(TEXT("selection started"), Terminal->bHasSelection);
			});

			It("should decline non-arrow keys", [this]()
			{
				const TOptional<FReply> Reply = Terminal->HandleShiftArrowSelection(MakeKeyEvent(EKeys::A, /*bShift*/ true));
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});

			It("should decline when Ctrl is also held", [this]()
			{
				const TOptional<FReply> Reply = Terminal->HandleShiftArrowSelection(MakeKeyEvent(EKeys::Up, /*bShift*/ true, /*bCtrl*/ true));
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});
		});

		Describe("HandleCopyShortcut", [this]()
		{
			It("should copy the selection and clear it when the copy modifier is held", [this]()
			{
				WriteText(TEXT("World"));
				const int32 AbsoluteRow = Terminal->Buffer.GetAbsoluteRow(0, 0);
				Terminal->SelectionAnchor = FIntPoint(0, AbsoluteRow);
				Terminal->SelectionActive = FIntPoint(4, AbsoluteRow);
				Terminal->bHasSelection = true;

				const FSTerminalScopedClipboard ScopedClipboard;
				const bool bClipboardAvailable = IsClipboardRoundTripAvailable();

				const TOptional<FReply> Reply = Terminal->HandleCopyShortcut(MakeKeyEvent(EKeys::C), /*bCopyPasteModifier*/ true);

				TestTrue(TEXT("reply set"), Reply.IsSet());
				TestFalse(TEXT("selection cleared"), Terminal->bHasSelection);

				if (bClipboardAvailable)
				{
					FString ClipboardText;
					FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
					TestEqual(TEXT("clipboard roundtrip"), ClipboardText, FString(TEXT("World")));
				}
				else
				{
					AddWarning(TEXT("This host has no clipboard round-trip; the copy assertion was not evaluated."));
				}
			});

			It("should decline without a selection so the translator can send ETX", [this]()
			{
				TestFalse(TEXT("no selection"), Terminal->bHasSelection);

				const TOptional<FReply> Reply = Terminal->HandleCopyShortcut(MakeKeyEvent(EKeys::C), /*bCopyPasteModifier*/ true);
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});

			It("should decline when the copy modifier is not held", [this]()
			{
				Terminal->bHasSelection = true;
				const TOptional<FReply> Reply = Terminal->HandleCopyShortcut(MakeKeyEvent(EKeys::C), /*bCopyPasteModifier*/ false);
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});

			It("should decline for keys other than C", [this]()
			{
				Terminal->bHasSelection = true;
				const TOptional<FReply> Reply = Terminal->HandleCopyShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ true);
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});
		});

		Describe("HandlePasteShortcut", [this]()
		{
			It("should handle the paste shortcut without a session", [this]()
			{
				Terminal->Session.Reset();
				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ true);
				TestTrue(TEXT("reply set"), Reply.IsSet());
			});

			It("should write clipboard contents to the session when the paste modifier is held", [this]()
			{
				const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
				Terminal->Session = FakeSession;

				const FSTerminalScopedClipboard ScopedClipboard;
				const bool bClipboardAvailable = IsClipboardRoundTripAvailable();

				FPlatformApplicationMisc::ClipboardCopy(TEXT("paste me"));

				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ true);

				TestTrue(TEXT("reply set"), Reply.IsSet());
				if (bClipboardAvailable)
				{
					TestTrue(TEXT("some bytes written"), FakeSession->WrittenBytes.Num() > 0);
				}
				else
				{
					AddWarning(TEXT("This host has no clipboard round-trip; there was nothing for the paste to read."));
				}
			});

			It("should preserve multiline clipboard contents", [this]()
			{
				const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
				Terminal->Session = FakeSession;

				const FSTerminalScopedClipboard ScopedClipboard;
				const bool bClipboardAvailable = IsClipboardRoundTripAvailable();
				FPlatformApplicationMisc::ClipboardCopy(TEXT("first\r\nsecond"));
				FString ClipboardReadback;
				FPlatformApplicationMisc::ClipboardPaste(ClipboardReadback);
				const bool bMultilineClipboardAvailable = bClipboardAvailable && (ClipboardReadback.Contains(TEXT("\r")) || ClipboardReadback.Contains(TEXT("\n")));

				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ true);
				TestTrue(TEXT("reply set"), Reply.IsSet());
				if (bMultilineClipboardAvailable)
				{
					ClipboardReadback.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
					ClipboardReadback.ReplaceInline(TEXT("\r"), TEXT("\n"));
					const FTCHARToUTF8 ClipboardUtf8(*ClipboardReadback);
					TArray<uint8> Expected;
					Expected.Append(reinterpret_cast<const uint8*>(ClipboardUtf8.Get()), ClipboardUtf8.Length());
					TestEqual(TEXT("byte sequence"), FakeSession->WrittenBytes, Expected);
				}
				else
				{
					AddWarning(TEXT("This host did not preserve multiline clipboard content; the multiline paste assertion was not evaluated."));
				}
			});

			It("should wrap the paste in bracketed-paste markers when enabled", [this]()
			{
				const TSharedRef<FFakeTerminalSession> FakeSession = MakeShared<FFakeTerminalSession>();
				Terminal->Session = FakeSession;
				Terminal->Parser.bBracketedPaste = true;

				const FSTerminalScopedClipboard ScopedClipboard;
				const bool bClipboardAvailable = IsClipboardRoundTripAvailable();

				FPlatformApplicationMisc::ClipboardCopy(TEXT("x"));

				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ true);

				TestTrue(TEXT("reply set"), Reply.IsSet());
				if (bClipboardAvailable)
				{
					const TArray<uint8> Expected = { 0x1B, '[', '2', '0', '0', '~', 'x', 0x1B, '[', '2', '0', '1', '~' };
					TestEqual(TEXT("byte sequence"), FakeSession->WrittenBytes, Expected);
				}
				else
				{
					AddWarning(TEXT("This host has no clipboard round-trip; there was nothing for the paste to wrap."));
				}
			});

			It("should decline when the paste modifier is not held", [this]()
			{
				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::V), /*bCopyPasteModifier*/ false);
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});

			It("should decline for keys other than V", [this]()
			{
				const TOptional<FReply> Reply = Terminal->HandlePasteShortcut(MakeKeyEvent(EKeys::C), /*bCopyPasteModifier*/ true);
				TestFalse(TEXT("reply unset"), Reply.IsSet());
			});
		});
	});

	// ===============================================================
	// IME composition.
	// ===============================================================

	Describe("IME Composition", [this]() -> void
	{
		BeforeEach([this]() -> void
		{
			ImeSession = MakeShared<FFakeTerminalSession>();
			Terminal->Session = ImeSession;
		});

		It("should swallow keys and characters while composing", [this]() -> void
		{
			const FGeometry Geometry = MakeGeometry();
			const FKeyEvent EnterKeyEvent = MakeKeyEvent(EKeys::Enter);
			const FCharacterEvent CharacterEvent(TEXT('a'), FModifierKeysState(), /*UserIndex*/ 0, /*bIsRepeat*/ false);
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));

			const FReply KeyReply = Terminal->OnKeyDown(Geometry, EnterKeyEvent);
			const FReply CharReply = Terminal->OnKeyChar(Geometry, CharacterEvent);

			TestTrue(TEXT("key handled"), KeyReply.IsEventHandled());
			TestTrue(TEXT("character handled"), CharReply.IsEventHandled());
			TestTrue(TEXT("no bytes sent while composing"), ImeSession->WrittenBytes.IsEmpty());
		});

		It("should commit the pre-edit as UTF-8 once when the composition ends", [this]() -> void
		{
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));
			TestTrue(TEXT("nothing sent before the end"), ImeSession->WrittenBytes.IsEmpty());

			Terminal->TextInputContext->EndComposition();

			TestEqual(TEXT("committed bytes"), ImeSession->WrittenBytes, HangulHanUtf8);
			TestFalse(TEXT("composition ended"), Terminal->bIsComposingText);
			TestTrue(TEXT("pre-edit cleared"), Terminal->CompositionText.IsEmpty());
			TestEqual(TEXT("cell count reset"), Terminal->GetCompositionCellCount(), 0);
		});

		It("should discard a cancelled pre-edit instead of committing it", [this]() -> void
		{
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));
			Terminal->bCompositionCancelled = true;

			Terminal->TextInputContext->EndComposition();

			TestTrue(TEXT("nothing sent"), ImeSession->WrittenBytes.IsEmpty());
			TestFalse(TEXT("composition ended"), Terminal->bIsComposingText);
			TestFalse(TEXT("no key swallow armed by a cancelled composition"), Terminal->bPendingCompositionEndKey);
		});

		It("should keep a committed syllable before the caret for a composition started in the same edit", [this]() -> void
		{
			// Korean IME on U+D56B (HAT) + U+3154 (E): shrink to U+D558 (HA), commit it, then compose U+C138 (SE)
			// right after it, reading the document to find the committed syllable before the caret.
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD56B"));
			Terminal->TextInputContext->SetTextInRange(0, 1, TEXT("\xD558"));
			Terminal->TextInputContext->EndComposition();

			Terminal->TextInputContext->BeginComposition();
			TestEqual(TEXT("document still holds the committed syllable"), Terminal->TextInputContext->GetTextLength(), 1u);
			uint32 SelectionBegin = 0;
			uint32 SelectionLength = 0;
			ITextInputMethodContext::ECaretPosition Caret;
			Terminal->TextInputContext->GetSelectionRange(SelectionBegin, SelectionLength, Caret);
			TestEqual(TEXT("caret after the committed syllable"), SelectionBegin, 1u);
			FString CommittedPrefix;
			Terminal->TextInputContext->GetTextInRange(0, 1, CommittedPrefix);
			TestEqual(TEXT("committed syllable readable"), CommittedPrefix, FString(TEXT("\xD558")));

			Terminal->TextInputContext->SetTextInRange(1, 0, TEXT("\x3145"));
			Terminal->TextInputContext->SetTextInRange(1, 1, TEXT("\xC138"));
			TestEqual(TEXT("pre-edit excludes committed text"), Terminal->CompositionText, FString(TEXT("\xC138")));
			Terminal->TextInputContext->EndComposition();

			const TArray<uint8> HaSeUtf8 = { 0xED, 0x95, 0x98, 0xEC, 0x84, 0xB8 };
			TestEqual(TEXT("each syllable sent once"), ImeSession->WrittenBytes, HaSeUtf8);
		});

		It("should drop committed text from the document and notify the IME outside a composition", [this]() -> void
		{
			FFakeTextInputMethodChangeNotifier Notifier;
			ComposeAndCommitHan();

			Terminal->TextInputContext->FlushCommittedText(&Notifier);

			TestEqual(TEXT("document empty"), Terminal->TextInputContext->GetTextLength(), 0u);
			TestEqual(TEXT("one text change"), Notifier.TextChangedCount, 1);
			TestEqual(TEXT("change starts at 0"), Notifier.LastBeginIndex, 0u);
			TestEqual(TEXT("one committed character removed"), Notifier.LastOldLength, 1u);
			TestEqual(TEXT("nothing left"), Notifier.LastNewLength, 0u);
			TestEqual(TEXT("selection change sent"), Notifier.SelectionChangedCount, 1);

			Terminal->TextInputContext->FlushCommittedText(&Notifier);
			TestEqual(TEXT("no notification when nothing is committed"), Notifier.TextChangedCount, 1);
		});

		It("should map selections that start in committed text onto the composition only", [this]() -> void
		{
			ComposeAndCommitHan();
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(1, 0, TEXT("BC"));
			uint32 SelectionBegin = 0;
			uint32 SelectionLength = 0;
			ITextInputMethodContext::ECaretPosition Caret;

			// Document is U+D55C + "BC"; selecting only the committed syllable selects nothing in the composition.
			Terminal->TextInputContext->SetSelectionRange(0, 1, ITextInputMethodContext::ECaretPosition::Ending);
			Terminal->TextInputContext->GetSelectionRange(SelectionBegin, SelectionLength, Caret);
			TestEqual(TEXT("committed-only selection begins at the composition"), SelectionBegin, 1u);
			TestEqual(TEXT("committed-only selection is empty"), SelectionLength, 0u);

			// Selecting the committed syllable and "B" keeps only "B".
			Terminal->TextInputContext->SetSelectionRange(0, 2, ITextInputMethodContext::ECaretPosition::Ending);
			Terminal->TextInputContext->GetSelectionRange(SelectionBegin, SelectionLength, Caret);
			TestEqual(TEXT("crossing selection begins at the composition"), SelectionBegin, 1u);
			TestEqual(TEXT("crossing selection keeps one composed character"), SelectionLength, 1u);
		});

		It("should keep committed text while a composition is active", [this]() -> void
		{
			FFakeTextInputMethodChangeNotifier Notifier;
			ComposeAndCommitHan();
			Terminal->TextInputContext->BeginComposition();

			Terminal->TextInputContext->FlushCommittedText(&Notifier);

			TestEqual(TEXT("committed text kept"), Terminal->TextInputContext->GetTextLength(), 1u);
			TestEqual(TEXT("IME not notified mid-composition"), Notifier.TextChangedCount, 0);
		});

		It("should end a composition on focus loss when the IME never sends EndComposition", [this]() -> void
		{
			// Mirrors IMM, where the deferred WM_IME_ENDCOMPOSITION is dropped after DeactivateContext.
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));

			Terminal->OnFocusLost(FFocusEvent());

			TestFalse(TEXT("composition ended"), Terminal->bIsComposingText);
			TestTrue(TEXT("pre-edit cleared"), Terminal->CompositionText.IsEmpty());
			TestEqual(TEXT("cell count reset"), Terminal->GetCompositionCellCount(), 0);
			TestTrue(TEXT("half-composed text not sent"), ImeSession->WrittenBytes.IsEmpty());
			TestFalse(TEXT("no key swallow armed by focus loss"), Terminal->bPendingCompositionEndKey);
		});

		It("should swallow the Escape that ended the composition and forward the next one", [this]() -> void
		{
			const FGeometry Geometry = MakeGeometry();
			const FKeyEvent EscapeKeyEvent = MakeKeyEvent(EKeys::Escape);
			ComposeAndCommitHan();

			const FReply EndingEscape = Terminal->OnKeyDown(Geometry, EscapeKeyEvent);
			TestTrue(TEXT("ending Escape handled"), EndingEscape.IsEventHandled());
			TestEqual(TEXT("ending Escape not forwarded"), ImeSession->WrittenBytes, HangulHanUtf8);

			Terminal->OnKeyDown(Geometry, EscapeKeyEvent);
			TestEqual(TEXT("next Escape forwarded"), ImeSession->WrittenBytes, HangulHanUtf8ThenEsc);
		});

		It("should forward the ending Escape when the alternate buffer is active", [this]() -> void
		{
			const FGeometry Geometry = MakeGeometry();
			const FKeyEvent EscapeKeyEvent = MakeKeyEvent(EKeys::Escape);
			WriteText(TEXT("\x1B[?1049h"));
			ComposeAndCommitHan();

			Terminal->OnKeyDown(Geometry, EscapeKeyEvent);

			TestEqual(TEXT("Escape forwarded to the full-screen app"), ImeSession->WrittenBytes, HangulHanUtf8ThenEsc);
		});

		It("should forward an Escape pressed in a later frame than the composition end", [this]() -> void
		{
			const FGeometry Geometry = MakeGeometry();
			const FKeyEvent EscapeKeyEvent = MakeKeyEvent(EKeys::Escape);
			ComposeAndCommitHan();
			Terminal->LastCompositionEndFrame = GFrameCounter + 1;

			Terminal->OnKeyDown(Geometry, EscapeKeyEvent);

			TestEqual(TEXT("Escape forwarded"), ImeSession->WrittenBytes, HangulHanUtf8ThenEsc);
		});

		It("should forward the ending Escape when focus returned after the composition end", [this]() -> void
		{
			const FGeometry Geometry = MakeGeometry();
			const FKeyEvent EscapeKeyEvent = MakeKeyEvent(EKeys::Escape);
			ComposeAndCommitHan();
			Terminal->OnFocusReceived(Geometry, FFocusEvent());

			Terminal->OnKeyDown(Geometry, EscapeKeyEvent);

			TestEqual(TEXT("Escape forwarded"), ImeSession->WrittenBytes, HangulHanUtf8ThenEsc);
		});

		It("should count pre-edit cells with wide characters as two", [this]() -> void
		{
			Terminal->TextInputContext->BeginComposition();

			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("ab"));
			TestEqual(TEXT("ASCII cells"), Terminal->GetCompositionCellCount(), 2);

			Terminal->TextInputContext->SetTextInRange(2, 0, TEXT("\xD55C\xAE00"));
			TestEqual(TEXT("ASCII + two Hangul syllables"), Terminal->GetCompositionCellCount(), 6);

			Terminal->TextInputContext->SetTextInRange(0, 4, TEXT("\xD83D\xDE00"));
			TestEqual(TEXT("one surrogate-pair emoji"), Terminal->GetCompositionCellCount(), 2);
		});

		It("should report zero pre-edit cells when not composing", [this]() -> void
		{
			TestEqual(TEXT("idle cell count"), Terminal->GetCompositionCellCount(), 0);
		});

		It("should count zero-width codepoints as no cells", [this]() -> void
		{
			Terminal->TextInputContext->BeginComposition();

			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("e\x0301"));
			TestEqual(TEXT("letter + combining acute"), Terminal->GetCompositionCellCount(), 1);

			Terminal->TextInputContext->SetTextInRange(0, 2, TEXT("\xD55C\xFE0F"));
			TestEqual(TEXT("Hangul syllable + variation selector"), Terminal->GetCompositionCellCount(), 2);

			Terminal->TextInputContext->SetTextInRange(0, 2, TEXT("\xD83D\xDE00\xFE0F"));
			TestEqual(TEXT("emoji + variation selector"), Terminal->GetCompositionCellCount(), 2);
		});

		It("should snap the viewport to the bottom when a composition starts", [this]() -> void
		{
			GenerateScrollback();
			Terminal->ScrollOffset = 5;

			Terminal->TextInputContext->BeginComposition();

			TestEqual(TEXT("scrolled to the bottom"), Terminal->ScrollOffset, 0);
		});

		It("should anchor the candidate window at the pre-edit", [this]() -> void
		{
			// CachedGeometry is never updated here, so the context maps local cells to screen space 1:1.
			WriteText(TEXT("abc"));
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("\xD55C"));

			FVector2D Position;
			FVector2D Size;
			Terminal->TextInputContext->GetTextBounds(0, 0, Position, Size);

			TestEqual(TEXT("anchored at the cursor"), Position, FVector2D(3 * Terminal->CellWidth, 0.0f));
			TestEqual(TEXT("covers the two-cell pre-edit"), Size, FVector2D(2 * Terminal->CellWidth, Terminal->CellHeight));
		});

		It("should pull the candidate anchor left when the pre-edit overflows the row", [this]() -> void
		{
			WriteText(FString::ChrN(78, TEXT('x')));
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("abcd"));

			FVector2D Position;
			FVector2D Size;
			Terminal->TextInputContext->GetTextBounds(0, 0, Position, Size);

			TestEqual(TEXT("anchored where the pre-edit starts"), Position, FVector2D(76 * Terminal->CellWidth, 0.0f));
			TestEqual(TEXT("covers the four-cell pre-edit"), Size, FVector2D(4 * Terminal->CellWidth, Terminal->CellHeight));
		});

		It("should limit the candidate bounds to the visible pre-edit when it is wider than the row", [this]() -> void
		{
			InitializeMinimalTerminal(5);
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("abcdefgh"));

			FVector2D Position;
			FVector2D Size;
			Terminal->TextInputContext->GetTextBounds(0, 0, Position, Size);

			TestEqual(TEXT("anchored at the row start"), Position, FVector2D::ZeroVector);
			TestEqual(TEXT("covers only the five painted cells"), Size, FVector2D(5 * Terminal->CellWidth, Terminal->CellHeight));
		});

		It("should leave a wide character that does not fit out of the candidate bounds", [this]() -> void
		{
			// "AB" + two Hangul syllables is six cells; the second syllable would straddle the five-column row.
			InitializeMinimalTerminal(5);
			Terminal->TextInputContext->BeginComposition();
			Terminal->TextInputContext->SetTextInRange(0, 0, TEXT("AB\xD55C\xD55C"));

			FVector2D Position;
			FVector2D Size;
			Terminal->TextInputContext->GetTextBounds(0, 0, Position, Size);

			TestEqual(TEXT("anchored at the row start"), Position, FVector2D::ZeroVector);
			TestEqual(TEXT("covers the four painted cells"), Size, FVector2D(4 * Terminal->CellWidth, Terminal->CellHeight));
		});
	});

	Describe("IME Composition Rendering", [this]()
	{
		It("should batch contiguous ASCII into one text element at every length", [this]()
		{
			for (const int32 Length : { 1, 20, 80, 120 })
			{
				const FString Text = FString::ChrN(Length, TEXT('a'));
				SetCompositionTextForTest(Text);
				const FCompositionPaint Paint = PaintCompositionForTest();
				const int32 PaintedCells = FMath::Min(Length, 80);
				TestCompositionBoxes(Paint, 0, PaintedCells);
				TestEqual(TEXT("no shaped ASCII elements"), Paint.ShapedText.Num(), 0);
				if (TestEqual(TEXT("one ASCII run"), Paint.Text.Num(), 1))
				{
					TestEqual(TEXT("painted ASCII prefix"), FString(Paint.Text[0].GetText()), Text.Left(PaintedCells));
					TestEqual(TEXT("ASCII run span"), FVector2D(Paint.Text[0].GetLocalSize()), FVector2D(PaintedCells * 8.0f, 16.0f));
				}
				TestEqual(TEXT("painting retains the full cell count"), Terminal->GetCompositionCellCount(), Length);
			}
		});

		It("should use two uniform boxes for twenty wide characters", [this]()
		{
			SetCompositionTextForTest(FString::ChrN(20, TEXT('\x4E2D')));
			const FCompositionPaint Paint = PaintCompositionForTest();
			TestCompositionBoxes(Paint, 0, 40);
			TestEqual(TEXT("no ASCII runs"), Paint.Text.Num(), 0);
			if (TestEqual(TEXT("one shaped element for each wide character"), Paint.ShapedText.Num(), 20))
			{
				for (int32 Index = 0; Index < Paint.ShapedText.Num(); ++Index)
				{
					TestEqual(TEXT("wide character position"), FVector2D(Paint.ShapedText[Index].GetPosition()), FVector2D(Index * 16.0f, 0.0f));
					TestEqual(TEXT("wide character span"), FVector2D(Paint.ShapedText[Index].GetLocalSize()), FVector2D(16.0f, 16.0f));
				}
			}
		});

		It("should keep mixed ASCII Hangul and emoji on the cell grid", [this]()
		{
			Terminal->Buffer.Cursor.Column = 3;
			Terminal->Buffer.Cursor.Row = 2;
			SetCompositionTextForTest(TEXT("AB\xD55C") TEXT("CD\xD83D\xDE00") TEXT("EF"));
			const FCompositionPaint Paint = PaintCompositionForTest();
			TestCompositionBoxes(Paint, 3, 10);
			if (TestEqual(TEXT("three ASCII runs"), Paint.Text.Num(), 3))
			{
				const FString ExpectedText[] = { TEXT("AB"), TEXT("CD"), TEXT("EF") };
				for (int32 Index = 0; Index < Paint.Text.Num(); ++Index)
				{
					TestEqual(TEXT("ASCII run text"), FString(Paint.Text[Index].GetText()), ExpectedText[Index]);
					TestEqual(TEXT("ASCII run position"), FVector2D(Paint.Text[Index].GetPosition()), FVector2D((3 + Index * 4) * 8.0f, 32.0f));
					TestEqual(TEXT("ASCII run span"), FVector2D(Paint.Text[Index].GetLocalSize()), FVector2D(16.0f, 16.0f));
				}
			}
			if (TestEqual(TEXT("one Hangul element and one emoji element"), Paint.ShapedText.Num(), 2))
			{
				for (int32 Index = 0; Index < Paint.ShapedText.Num(); ++Index)
				{
					TestEqual(TEXT("shaped character position"), FVector2D(Paint.ShapedText[Index].GetPosition()), FVector2D((5 + Index * 4) * 8.0f, 32.0f));
					TestEqual(TEXT("shaped character span"), FVector2D(Paint.ShapedText[Index].GetLocalSize()), FVector2D(16.0f, 16.0f));
				}
				const FShapedGlyphSequencePtr& Emoji = Paint.ShapedText[1].GetShapedGlyphSequence();
				if (TestTrue(TEXT("emoji has a shaped sequence"), Emoji.IsValid()))
				{
					TestTrue(TEXT("emoji sequence covers both surrogate code units"), Emoji->GetMeasuredWidth(5, 7).IsSet());
				}
			}
		});

		It("should paint only the ASCII prefix that fits the row", [this]()
		{
			InitializeMinimalTerminal(5);
			SetCompositionTextForTest(TEXT("abcdefgh"));
			const FCompositionPaint Paint = PaintCompositionForTest();
			TestCompositionBoxes(Paint, 0, 5);
			TestEqual(TEXT("no shaped characters"), Paint.ShapedText.Num(), 0);
			if (TestEqual(TEXT("one clipped ASCII run"), Paint.Text.Num(), 1))
			{
				TestEqual(TEXT("fitting ASCII prefix"), FString(Paint.Text[0].GetText()), FString(TEXT("abcde")));
			}
			TestEqual(TEXT("full composition count survives clipping"), Terminal->GetCompositionCellCount(), 8);
		});

		It("should stop at the first wide character that does not fit", [this]()
		{
			InitializeMinimalTerminal(5);
			SetCompositionTextForTest(TEXT("AB\xD55C\xD55C") TEXT("Z"));
			const FCompositionPaint Paint = PaintCompositionForTest();
			TestCompositionBoxes(Paint, 0, 4);
			TestEqual(TEXT("only the fitting wide character is shaped"), Paint.ShapedText.Num(), 1);
			if (TestEqual(TEXT("only the initial ASCII run is painted"), Paint.Text.Num(), 1))
			{
				TestEqual(TEXT("later ASCII is not painted"), FString(Paint.Text[0].GetText()), FString(TEXT("AB")));
			}
		});

		It("should paint nothing when the first wide character has only one cell", [this]()
		{
			InitializeMinimalTerminal(1);
			SetCompositionTextForTest(TEXT("\xD55C") TEXT("A"));
			TestNoCompositionElements(PaintCompositionForTest());
		});

		It("should keep surrogate pairs intact at the clipping boundary", [this]()
		{
			for (const int32 Columns : { 1, 2, 3 })
			{
				InitializeMinimalTerminal(Columns);
				SetCompositionTextForTest(TEXT("\xD83D\xDE00") TEXT("A"));
				const FCompositionPaint Paint = PaintCompositionForTest();
				if (Columns == 1)
				{
					TestNoCompositionElements(Paint);
					continue;
				}
				TestCompositionBoxes(Paint, 0, Columns);
				if (TestEqual(TEXT("surrogate pair produces one shaped element"), Paint.ShapedText.Num(), 1))
				{
					TestEqual(TEXT("emoji occupies two cells"), FVector2D(Paint.ShapedText[0].GetLocalSize()), FVector2D(16.0f, 16.0f));
					const FShapedGlyphSequencePtr& Emoji = Paint.ShapedText[0].GetShapedGlyphSequence();
					if (TestTrue(TEXT("emoji has a shaped sequence"), Emoji.IsValid()))
					{
						TestTrue(TEXT("both surrogate code units reach shaping"), Emoji->GetMeasuredWidth(0, 2).IsSet());
					}
				}
				if (TestEqual(TEXT("ASCII is painted only when its cell fits"), Paint.Text.Num(), Columns - 2) && Columns == 3)
				{
					TestEqual(TEXT("following ASCII text"), FString(Paint.Text[0].GetText()), FString(TEXT("A")));
					TestEqual(TEXT("following ASCII position"), FVector2D(Paint.Text[0].GetPosition()), FVector2D(16.0f, 0.0f));
				}
			}
		});

		It("should move fitting composition text left at the right edge", [this]()
		{
			InitializeMinimalTerminal(8);
			SetCompositionTextForTest(TEXT("AB\xD55C"));
			for (const int32 CursorColumn : { 7, 8 })
			{
				Terminal->Buffer.Cursor.Column = CursorColumn;
				const FCompositionPaint Paint = PaintCompositionForTest();
				TestCompositionBoxes(Paint, 4, 4);
				if (TestEqual(TEXT("one ASCII run"), Paint.Text.Num(), 1))
				{
					TestEqual(TEXT("ASCII starts at the shifted column"), FVector2D(Paint.Text[0].GetPosition()), FVector2D(32.0f, 0.0f));
				}
				if (TestEqual(TEXT("one wide character"), Paint.ShapedText.Num(), 1))
				{
					TestEqual(TEXT("wide character ends at the row edge"), FVector2D(Paint.ShapedText[0].GetPosition()), FVector2D(48.0f, 0.0f));
				}
			}
		});

		It("should paint no composition elements while idle", [this]()
		{
			TestNoCompositionElements(PaintCompositionForTest());
		});

		It("should paint no composition elements for an empty pre-edit", [this]()
		{
			SetCompositionTextForTest(FString());
			TestNoCompositionElements(PaintCompositionForTest());
		});

		It("should hide composition elements while viewing scrollback", [this]()
		{
			SetCompositionTextForTest(TEXT("AB\xD55C"));
			Terminal->ScrollOffset = 1;
			TestNoCompositionElements(PaintCompositionForTest());
			Terminal->ScrollOffset = 0;
			TestCompositionBoxes(PaintCompositionForTest(), 0, 4);
		});

		It("should refresh the cached cell count and painted span after range edits", [this]()
		{
			InitializeMinimalTerminal(8);
			Terminal->Buffer.Cursor.Column = 7;
			SetCompositionTextForTest(TEXT("abcdefgh"));
			TestEqual(TEXT("initial cell count"), Terminal->GetCompositionCellCount(), 8);
			TestCompositionBoxes(PaintCompositionForTest(), 0, 8);
			Terminal->TextInputContext->SetTextInRange(0, 8, TEXT("\xD55C"));
			TestEqual(TEXT("replacement cell count"), Terminal->GetCompositionCellCount(), 2);
			TestCompositionBoxes(PaintCompositionForTest(), 6, 2);
			Terminal->TextInputContext->SetTextInRange(1, 0, TEXT("\xD83D\xDE00"));
			TestEqual(TEXT("insertion cell count"), Terminal->GetCompositionCellCount(), 4);
			TestCompositionBoxes(PaintCompositionForTest(), 4, 4);
			Terminal->TextInputContext->SetTextInRange(0, 1, FString());
			TestEqual(TEXT("deletion cell count"), Terminal->GetCompositionCellCount(), 2);
			TestCompositionBoxes(PaintCompositionForTest(), 6, 2);
			Terminal->TextInputContext->SetTextInRange(0, 2, FString());
			TestEqual(TEXT("empty cell count"), Terminal->GetCompositionCellCount(), 0);
			TestNoCompositionElements(PaintCompositionForTest());
		});

		It("should not draw zero-width codepoints", [this]()
		{
			SetCompositionTextForTest(TEXT("\xD55C\x0301"));
			const FCompositionPaint Paint = PaintCompositionForTest();
			TestCompositionBoxes(Paint, 0, 2);
			TestEqual(TEXT("only the Hangul syllable is shaped"), Paint.ShapedText.Num(), 1);
		});

		It("should draw the cursor after the pre-edit", [this]()
		{
			SetCompositionTextForTest(TEXT("ab"));
			const FCompositionPaint Paint = PaintCompositionForTest(/*bShowCursor*/ true);
			if (TestEqual(TEXT("background, underline and cursor"), Paint.Boxes.Num(), 3))
			{
				TestEqual(TEXT("cursor after the pre-edit"), FVector2D(Paint.Boxes[2].GetPosition()), FVector2D(2 * Terminal->CellWidth, 0.0f));
			}
		});

		It("should keep the cursor on the last column when the pre-edit fills the row", [this]()
		{
			SetCompositionTextForTest(FString::ChrN(80, TEXT('a')));
			const FCompositionPaint Paint = PaintCompositionForTest(/*bShowCursor*/ true);
			if (TestEqual(TEXT("background, underline and cursor"), Paint.Boxes.Num(), 3))
			{
				TestEqual(TEXT("cursor on the last column"), FVector2D(Paint.Boxes[2].GetPosition()), FVector2D(79 * Terminal->CellWidth, 0.0f));
			}
		});
	});

	// ===============================================================
	// Instance registry: drives FTerminalModule::HandleCanCloseEditor.
	// ===============================================================

	Describe("Instance Registry", [this]()
	{
		It("should include the constructed terminal", [this]()
		{
			const TArray<TSharedRef<STerminal>> Instances = STerminal::GetAllInstances();
			TestTrue(TEXT("registry contains the BeforeEach-constructed terminal"), Instances.ContainsByPredicate(
				[this](const TSharedRef<STerminal>& Entry) { return &Entry.Get() == Terminal.Get(); }));
		});

		It("should drop entries for destroyed terminals", [this]()
		{
			TSharedPtr<STerminal> Extra = SNew(STerminal);
			STerminal* ExtraRaw = Extra.Get();

			TArray<TSharedRef<STerminal>> Instances = STerminal::GetAllInstances();
			TestTrue(TEXT("extra terminal registered"), Instances.ContainsByPredicate(
				[ExtraRaw](const TSharedRef<STerminal>& Entry) { return &Entry.Get() == ExtraRaw; }));

			// Instances holds a strong reference to the extra terminal; release it so the widget is actually destroyed.
			Instances.Reset();
			Extra.Reset();

			Instances = STerminal::GetAllInstances();
			TestFalse(TEXT("extra terminal pruned after destruction"), Instances.ContainsByPredicate(
				[ExtraRaw](const TSharedRef<STerminal>& Entry) { return &Entry.Get() == ExtraRaw; }));
		});

		It("should report fresh output as recent activity", [this]()
		{
			InitializeMinimalTerminal();
			const double Now = FApp::GetCurrentTime();
			Terminal->LastOutputTime = Now;

			constexpr double Window = 5.0;
			const double LastOutputTime = Terminal->GetLastOutputTime();
			const bool bActive = LastOutputTime > 0.0 && (Now - LastOutputTime) < Window;
			TestTrue(TEXT("zero-silence terminal counts as active"), bActive);
		});

		It("should report stale output as idle", [this]()
		{
			InitializeMinimalTerminal();
			const double Now = FApp::GetCurrentTime();
			constexpr double Window = 5.0;
			Terminal->LastOutputTime = Now - (Window + 1.0);

			const double LastOutputTime = Terminal->GetLastOutputTime();
			const bool bActive = LastOutputTime > 0.0 && (Now - LastOutputTime) < Window;
			TestFalse(TEXT("terminal silent past the window is idle"), bActive);
		});

		It("should report a terminal that has never produced output as idle", [this]()
		{
			InitializeMinimalTerminal();
			Terminal->LastOutputTime = 0.0;

			const double Now = FApp::GetCurrentTime();
			constexpr double Window = 5.0;
			const double LastOutputTime = Terminal->GetLastOutputTime();
			const bool bActive = LastOutputTime > 0.0 && (Now - LastOutputTime) < Window;
			TestFalse(TEXT("zero LastOutputTime never counts as active"), bActive);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
