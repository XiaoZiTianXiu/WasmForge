// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasDropPaths.h"

#include "AssetSelection.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Input/DragAndDrop.h"
#include "Input/HittestGrid.h"
#include "Layout/WidgetPath.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "SWebBrowser.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Styling/AppStyle.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasRemoteDrag.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace UnrealCanvasDropPathDefs
{
	/** A drag enters, then drops; the page asks right after its drop event.
	 *  Paths older than this belong to a drag that never dropped here. */
	constexpr double MaxAgeSeconds = 120.0;

	/** Window CustomEvents the page listens for (src/lib/unreal/assetDrop.ts, src/lib/unreal/dragOut.ts). */
	constexpr const TCHAR* AssetDropEvent = TEXT("ue:asset-drop");
	constexpr const TCHAR* DragOutMoveEvent = TEXT("ue:drag-out-move");
	constexpr const TCHAR* DragOutEndEvent = TEXT("ue:drag-out-end");

	/** The drag-out label sits below and right of the cursor, clear of what the cursor points at. */
	const FVector2f DecoratorOffset(16.0f, 16.0f);

	FString ToJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out));
		return Out;
	}

	/** Whether Panel shows at Point, in desktop pixels, now: its window is up and on top there, and that window's widgets
	 *  put the panel there, which they do not for a panel in a tab behind another. */
	bool IsPanelShownAt(const TSharedRef<const SWidget>& Panel, const FVector2f& Point)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSharedPtr<SWindow> Window = Slate.FindWidgetWindow(Panel);
		if (!Window.IsValid() || !Window->IsVisible() || Window->IsWindowMinimized() || !UE::UnrealCanvasBridge::IsOnOwnWindow(Point))
		{
			return false;
		}
#if PLATFORM_WINDOWS
		// Another window of this process can be on top of the panel's: the OS says whose window is at the point.
		if (!Slate.IsRenderingOffScreen())
		{
			const TSharedPtr<FGenericWindow> NativeWindow = Window->GetNativeWindow();
			const POINT ScreenPoint{ static_cast<LONG>(Point.X), static_cast<LONG>(Point.Y) };
			const HWND Top = ::WindowFromPoint(ScreenPoint);
			if (!NativeWindow.IsValid() || Top == nullptr || ::GetAncestor(Top, GA_ROOT) != static_cast<HWND>(NativeWindow->GetOSWindowHandle()))
			{
				return false;
			}
		}
#endif
		const FWidgetPath Path(Window->GetHittestGrid().GetBubblePath(Point, 0.0f, false, 0));
		return Path.ContainsWidget(&Panel.Get());
	}
}

/** Keeps where the left mouse button goes up to drop a drag out, in desktop pixels. */
class FUnrealCanvasDragOutRelease : public IInputProcessor
{
public:
	explicit FUnrealCanvasDragOutRelease(const TSharedRef<FDragDropOperation>& InOperation)
		: Operation(InOperation)
	{
	}

	TOptional<FVector2f> Released;

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
	{
	}

	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
	{
		// Only while the drag is still Slate's: Slate drops it on this button up, after the preprocessors. A release
		// after Escape ended it is no drop.
		const TSharedPtr<FDragDropOperation> Dragged = Operation.Pin();
		if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && !Released.IsSet() && Dragged.IsValid()
			&& SlateApp.GetDragDroppingContent() == Dragged)
		{
			Released = FVector2f(MouseEvent.GetScreenSpacePosition());
		}
		return false;
	}

	virtual const TCHAR* GetDebugName() const override
	{
		return TEXT("UnrealCanvasDragOutRelease");
	}

private:
	TWeakPtr<FDragDropOperation> Operation;
};

void UUnrealCanvasDropBinding::BeginDestroy()
{
	if (DragOutTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DragOutTicker);
		DragOutTicker.Reset();
	}
	if (DragOutRelease.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(DragOutRelease);
	}
	DragOutRelease.Reset();
	// Stops listening without deleting: assets are not deleted while the editor tears down.
	DragOutImports.Reset();
	if (DragOutDecorator.IsValid() && FSlateApplication::IsInitialized())
	{
		DragOutDecorator->RequestDestroyWindow();
	}
	DragOutDecorator.Reset();
	Super::BeginDestroy();
}

FString UUnrealCanvasDropBinding::TakeDroppedFiles()
{
	TArray<TSharedPtr<FJsonValue>> Values;
	if (FPlatformTime::Seconds() - CapturedAt <= UnrealCanvasDropPathDefs::MaxAgeSeconds)
	{
		for (const FString& File : Files)
		{
			Values.Add(MakeShared<FJsonValueString>(File));
		}
	}
	Files.Reset();

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Values, Writer);
	return Out;
}

bool UUnrealCanvasDropBinding::BeginDragOut(const FString& Request)
{
	if (!FSlateApplication::IsInitialized() || DragOutTicker.IsValid())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "BeginDragOut: refused, a drag out is already in progress.");
		return false;
	}
	FSlateApplication& Slate = FSlateApplication::Get();
	const TSharedPtr<SUnrealCanvasDropPathTap> PanelWidget = Panel.Pin();
	if (!PanelWidget.IsValid() || Slate.IsDragDropping() || !Slate.GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "BeginDragOut: refused (panel %ls, another drag %ls, left button %ls).",
			PanelWidget.IsValid() ? TEXT("shown") : TEXT("gone"),
			Slate.IsDragDropping() ? TEXT("in progress") : TEXT("none"),
			Slate.GetPressedMouseButtons().Contains(EKeys::LeftMouseButton) ? TEXT("down") : TEXT("up"));
		return false;
	}

	TSharedPtr<FJsonObject> Parsed;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Request), Parsed) || !Parsed.IsValid())
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "BeginDragOut: the request is not a JSON object.");
		return false;
	}
	TArray<FString> RequestFiles;
	FString Folder;
	FString Label;
	Parsed->TryGetStringArrayField(TEXT("files"), RequestFiles);
	Parsed->TryGetStringField(TEXT("folder"), Folder);
	Parsed->TryGetStringField(TEXT("label"), Label);
	if (RequestFiles.IsEmpty() || !FPackageName::IsValidLongPackageName(Folder))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "BeginDragOut: the request needs files and a content folder (folder '%ls').", *Folder);
		return false;
	}
	for (const FString& File : RequestFiles)
	{
		if (FPaths::IsRelative(File) || !IFileManager::Get().FileExists(*File))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "BeginDragOut: no file at '%ls'.", *File);
			return false;
		}
	}

	FWidgetPath FoundPath;
	if (!Slate.FindPathToWidget(PanelWidget.ToSharedRef(), FoundPath))
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "BeginDragOut: refused, the panel is not on screen.");
		return false;
	}
	// Starting a drag routes events along this path, which reads a pointer position per widget, and a found path
	// holds none: one is made of the same widgets with an empty position each, as a hit test makes.
	TArray<FWidgetAndPointer> PanelWidgets;
	for (int32 Index = 0; Index < FoundPath.Widgets.Num(); ++Index)
	{
		PanelWidgets.Emplace(FoundPath.Widgets[Index]);
	}
	const FWidgetPath PanelPath(PanelWidgets);
	const FVector2f Cursor = Slate.GetCursorPos();
	FWidgetPath UnderCursor = Slate.LocateWindowUnderMouse(Cursor, Slate.GetInteractiveTopLevelWindows());
	if (!UnderCursor.IsValid())
	{
		// Over no editor window: the drag starts from the panel and enters whatever the cursor reaches next.
		UnderCursor = PanelPath;
	}

	const TSharedRef<FExternalDragOperation> Operation = FExternalDragOperation::NewFiles(RequestFiles);
	const int32 UserIndex = Slate.GetUserIndexForMouse();
	const FPointerEvent Pointer(
		FSlateApplication::CursorPointerIndex,
		Cursor,
		Slate.GetLastCursorPos(),
		Slate.GetPressedMouseButtons(),
		EKeys::Invalid,
		0.0f,
		Slate.GetModifierKeys());
	Slate.ProcessReply(PanelPath, FReply::Handled().BeginDragDrop(Operation), &UnderCursor, &Pointer, UserIndex);
	if (Slate.GetDragDroppingContent().Get() != &Operation.Get())
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "BeginDragOut: Slate did not start the drag.");
		return false;
	}

	DragOut = Operation;
	DragOutImports = MakeUnique<FUnrealCanvasDragImports>(MoveTemp(RequestFiles), MoveTemp(Folder));
	DragOutCursor = Cursor;
	DragOutRelease = MakeShared<FUnrealCanvasDragOutRelease>(Operation);
	Slate.RegisterInputPreProcessor(DragOutRelease);

	// A drag of files draws nothing at the cursor. Without a label the drag looks like nothing is held.
	if (!Label.IsEmpty())
	{
		DragOutDecorator = SWindow::MakeCursorDecorator();
		DragOutDecorator->SetContent(
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Menu.Background"))
			.Padding(FMargin(8.0f, 4.0f))
			[
				SAssignNew(DragOutLabel, STextBlock)
				.Text(FText::FromString(Label))
			]);
		Slate.AddWindow(DragOutDecorator.ToSharedRef(), /*bShowImmediately*/ true);
		DragOutDecorator->MoveWindowTo(Cursor + UnrealCanvasDropPathDefs::DecoratorOffset);
	}

	DragOutTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UUnrealCanvasDropBinding::TickDragOut));
	return true;
}

void UUnrealCanvasDropBinding::SetDragOutLabel(const FString& Label)
{
	if (DragOutLabel.IsValid())
	{
		DragOutLabel->SetText(FText::FromString(Label));
	}
}

int32 UUnrealCanvasDropBinding::ProcessId() const
{
	return static_cast<int32>(FPlatformProcess::GetCurrentProcessId());
}

FString UUnrealCanvasDropBinding::PanelPointAt(float X, float Y) const
{
	const FVector2f Point(X, Y);
	FVector2D Fraction(0.5, 0.5);
	bool bInside = false;
	const TSharedPtr<SUnrealCanvasDropPathTap> PanelWidget = Panel.Pin();
	if (PanelWidget.IsValid() && PanelWidget->GetVisibility().IsVisible() && FSlateApplication::IsInitialized())
	{
		// The panel as it is now, not at the drop: the page asks the moment the editor tells it of the drop, a tick or
		// two later, and the panel's window has just come to the front without moving. Absolute space is desktop
		// pixels, as the point is.
		const FGeometry& Geometry = PanelWidget->GetTickSpaceGeometry();
		const FVector2D Local = FVector2D(Geometry.AbsoluteToLocal(Point));
		const FVector2D Size = FVector2D(Geometry.GetLocalSize());
		if (Size.X > 0.0 && Size.Y > 0.0)
		{
			Fraction = Local / Size;
			bInside = Fraction.X >= 0.0 && Fraction.X < 1.0 && Fraction.Y >= 0.0 && Fraction.Y < 1.0
				&& UnrealCanvasDropPathDefs::IsPanelShownAt(PanelWidget.ToSharedRef(), Point);
		}
	}
	const TSharedRef<FJsonObject> Detail = MakeShared<FJsonObject>();
	Detail->SetNumberField(TEXT("u"), Fraction.X);
	Detail->SetNumberField(TEXT("v"), Fraction.Y);
	Detail->SetBoolField(TEXT("inside"), bInside);
	return UnrealCanvasDropPathDefs::ToJson(Detail);
}

FString UUnrealCanvasDropBinding::CursorDetail(const FVector2f& Point) const
{
	const TSharedRef<FJsonObject> Detail = MakeShared<FJsonObject>();
	Detail->SetNumberField(TEXT("x"), Point.X);
	Detail->SetNumberField(TEXT("y"), Point.Y);
	Detail->SetBoolField(TEXT("outside"), !UE::UnrealCanvasBridge::IsOnOwnWindow(Point));
	return UnrealCanvasDropPathDefs::ToJson(Detail);
}

bool UUnrealCanvasDropBinding::TickDragOut(float DeltaTime)
{
	const TSharedPtr<FDragDropOperation> Operation = DragOut.Pin();
	if (Operation.IsValid() && FSlateApplication::IsInitialized() && FSlateApplication::Get().GetDragDroppingContent() == Operation)
	{
		const FVector2f Cursor = FSlateApplication::Get().GetCursorPos();
		if (DragOutDecorator.IsValid())
		{
			DragOutDecorator->MoveWindowTo(Cursor + UnrealCanvasDropPathDefs::DecoratorOffset);
		}
		if (Cursor != DragOutCursor)
		{
			DragOutCursor = Cursor;
			if (const TSharedPtr<SUnrealCanvasDropPathTap> PanelWidget = Panel.Pin())
			{
				PanelWidget->DispatchPageEvent(UnrealCanvasDropPathDefs::DragOutMoveEvent, CursorDetail(Cursor));
			}
		}
		return true;
	}

	// Returning false removes this ticker.
	DragOutTicker.Reset();
	EndDragOut();
	return false;
}

void UUnrealCanvasDropBinding::EndDragOut()
{
	if (DragOutDecorator.IsValid())
	{
		DragOutDecorator->RequestDestroyWindow();
		DragOutDecorator.Reset();
	}
	DragOutLabel.Reset();
	if (DragOutImports.IsValid())
	{
		DragOutImports->Finish();
		DragOutImports.Reset();
	}
	DragOut.Reset();
	TOptional<FVector2f> Released;
	if (DragOutRelease.IsValid())
	{
		Released = DragOutRelease->Released;
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().UnregisterInputPreProcessor(DragOutRelease);
		}
		DragOutRelease.Reset();
	}

	// Where the drag ended: a drop off this process's windows is one the page may hand to another program. A drag ended
	// another way, such as by Escape, is reported where the cursor is.
	if (const TSharedPtr<SUnrealCanvasDropPathTap> PanelWidget = Panel.Pin())
	{
		FString Detail = TEXT("{}");
		if (FSlateApplication::IsInitialized())
		{
			Detail = CursorDetail(Released.IsSet() ? Released.GetValue() : FVector2f(FSlateApplication::Get().GetCursorPos()));
		}
		PanelWidget->DispatchPageEvent(UnrealCanvasDropPathDefs::DragOutEndEvent, Detail);
	}
}

void UUnrealCanvasDropBinding::SetDraggedFiles(const TArray<FString>& InFiles)
{
	Files = InFiles;
	CapturedAt = FPlatformTime::Seconds();
}

void UUnrealCanvasDropBinding::SetPanel(const TSharedRef<SUnrealCanvasDropPathTap>& InPanel)
{
	Panel = InPanel;
}

void SUnrealCanvasDropPathTap::Construct(const FArguments& InArgs)
{
	Binding = InArgs._Binding;
	Browser = InArgs._Browser;
	ChildSlot
	[
		InArgs._Content.Widget
	];
	if (UUnrealCanvasDropBinding* B = Binding.Get())
	{
		B->SetPanel(SharedThis(this));
	}
}

void SUnrealCanvasDropPathTap::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	// Every drag that enters replaces the list, so the paths of a file drag that
	// was cancelled do not outlive it. There is no reliable leave to clear on:
	// Slate can send drag-leave after the drop, before the page asks. What is
	// left, a stale list read by a later file drop, cannot misfire either, since
	// the page only takes a path whose file name matches a file it received.
	const TSharedPtr<FExternalDragOperation> External = DragDropEvent.GetOperationAs<FExternalDragOperation>();
	if (UUnrealCanvasDropBinding* B = Binding.Get())
	{
		B->SetDraggedFiles(External.IsValid() && External->HasFiles() ? External->GetFiles() : TArray<FString>());
	}
	SCompoundWidget::OnDragEnter(MyGeometry, DragDropEvent);
}

FReply SUnrealCanvasDropPathTap::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const TSharedPtr<FDragDropOperation> Operation = DragDropEvent.GetOperation();
	if (Operation.IsValid() && !Operation->IsExternalOperation() && Browser.IsValid()
		&& !AssetUtil::ExtractAssetDataFromDrag(Operation).IsEmpty())
	{
		return FReply::Handled();
	}
	return SCompoundWidget::OnDragOver(MyGeometry, DragDropEvent);
}

FReply SUnrealCanvasDropPathTap::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	const TSharedPtr<FDragDropOperation> Operation = DragDropEvent.GetOperation();
	if (!Operation.IsValid() || Operation->IsExternalOperation() || !Browser.IsValid())
	{
		return SCompoundWidget::OnDrop(MyGeometry, DragDropEvent);
	}
	const TArray<FAssetData> Assets = AssetUtil::ExtractAssetDataFromDrag(Operation);
	if (Assets.IsEmpty())
	{
		return SCompoundWidget::OnDrop(MyGeometry, DragDropEvent);
	}

	TArray<TSharedPtr<FJsonValue>> Entries;
	for (const FAssetData& Asset : Assets)
	{
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("objectPath"), Asset.GetSoftObjectPath().ToString());
		Entry->SetStringField(TEXT("classPath"), Asset.AssetClassPath.ToString());
		Entry->SetStringField(TEXT("name"), Asset.AssetName.ToString());
		Entries.Add(MakeShared<FJsonValueObject>(Entry));
	}

	// The drop point as a fraction of the panel: the page scales it by its own size, which is in CSS pixels.
	const FVector2D Local = FVector2D(MyGeometry.AbsoluteToLocal(DragDropEvent.GetScreenSpacePosition()));
	const FVector2D Size = FVector2D(MyGeometry.GetLocalSize());
	const TSharedRef<FJsonObject> Detail = MakeShared<FJsonObject>();
	Detail->SetArrayField(TEXT("assets"), Entries);
	Detail->SetNumberField(TEXT("u"), Size.X > 0.0 ? Local.X / Size.X : 0.5);
	Detail->SetNumberField(TEXT("v"), Size.Y > 0.0 ? Local.Y / Size.Y : 0.5);
	DispatchPageEvent(UnrealCanvasDropPathDefs::AssetDropEvent, UnrealCanvasDropPathDefs::ToJson(Detail));
	return FReply::Handled();
}

void SUnrealCanvasDropPathTap::DispatchPageEvent(const TCHAR* EventName, const FString& Detail) const
{
	if (const TSharedPtr<SWebBrowser> Page = Browser.Pin())
	{
		Page->ExecuteJavascript(FString::Printf(TEXT("window.dispatchEvent(new CustomEvent('%s',{detail:%s}));"), EventName, *Detail));
	}
}
