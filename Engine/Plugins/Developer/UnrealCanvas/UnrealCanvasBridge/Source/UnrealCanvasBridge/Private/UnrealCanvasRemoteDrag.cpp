// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRemoteDrag.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Input/DragAndDrop.h"
#include "Input/HittestGrid.h"
#include "JsonDomBuilder.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ModelContextProtocolToolResults.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasDragImports.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace UE::UnrealCanvasBridge::RemoteDrag
{
	/** A drag with no report for this long ends: the program carrying it quit, or lost it. */
	constexpr float IdleSeconds = 3.0f;

	bool IsRenderingOffscreen()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
	}

	/** Every window of this process, child windows included, front to back as Slate keeps them. */
	TArray<TSharedRef<SWindow>> AllWindows()
	{
		TArray<TSharedRef<SWindow>> Windows = FSlateApplication::Get().GetInteractiveTopLevelWindows();
		for (int32 Index = 0; Index < Windows.Num(); ++Index)
		{
			Windows.Append(Windows[Index]->GetChildWindows());
		}
		return Windows;
	}

	/** The widgets under Point, leaf last; empty where no window of this editor is on top. */
	FWidgetPath PathAt(const FVector2f& Point)
	{
		if (!IsOnOwnWindow(Point))
		{
			return FWidgetPath();
		}
		FSlateApplication& Slate = FSlateApplication::Get();
		FWidgetPath Path = Slate.LocateWindowUnderMouse(Point, Slate.GetInteractiveTopLevelWindows());
		if (Path.IsValid() || !IsRenderingOffscreen())
		{
			return Path;
		}
		// The OS says no offscreen window holds a point; their hit-test grids still do.
		for (const TSharedRef<SWindow>& Window : AllWindows())
		{
			if (Window->GetRectInScreen().ContainsPoint(Point))
			{
				return FWidgetPath(Window->GetHittestGrid().GetBubblePath(Point, Slate.GetCursorRadius(), false, 0));
			}
		}
		return FWidgetPath();
	}

	FString DescribeTarget(const FWidgetPath& Path)
	{
		if (!Path.IsValid())
		{
			return TEXT("none");
		}
		for (int32 Index = Path.Widgets.Num() - 1; Index >= 0; --Index)
		{
			const FName Type = Path.Widgets[Index].Widget->GetType();
			if (Type == FName("SContentBrowser"))
			{
				return TEXT("contentBrowser");
			}
			if (Type == FName("SLevelViewport"))
			{
				return TEXT("level");
			}
		}
		return TEXT("other");
	}

	struct FAnswer
	{
		FString Over;
		bool bAccepts = false;
		bool bDropped = false;
	};

	/** The drag in progress: the files, the imports the level viewport makes of them, and the widgets it is over. */
	class FSession
	{
	public:
		FSession(const TArray<FString>& InFiles, FString InFolder)
			: Operation(FExternalDragOperation::NewFiles(InFiles))
			, Imports(InFiles, MoveTemp(InFolder))
		{
		}

		bool IsOf(const TArray<FString>& InFiles, const FString& InFolder) const
		{
			return Imports.GetFiles() == InFiles && Imports.GetFolder() == InFolder;
		}

		FAnswer Over(const FVector2f& Point)
		{
			const FWidgetPath Path = PathAt(Point);
			const FDragDropEvent Event(PointerAt(Point), Operation);
			for (int32 Index = Hovered.Num() - 1; Index >= 0; --Index)
			{
				const TSharedPtr<SWidget> Widget = Hovered[Index].Pin();
				if (Widget.IsValid() && !Path.ContainsWidget(Widget.Get()))
				{
					Widget->OnDragLeave(Event);
				}
			}
			TArray<TWeakPtr<SWidget>> NowHovered;
			for (int32 Index = 0; Index < Path.Widgets.Num(); ++Index)
			{
				const FArrangedWidget& Arranged = Path.Widgets[Index];
				if (!WasHovered(Arranged.Widget))
				{
					Arranged.Widget->OnDragEnter(Arranged.Geometry, Event);
				}
				NowHovered.Add(Arranged.Widget);
			}
			Hovered = MoveTemp(NowHovered);

			// A widget that takes files may still refuse these: the Content Browser over a read-only folder says so
			// with the cursor it asks for.
			Operation->SetCursorOverride(TOptional<EMouseCursor::Type>());
			bool bHandled = false;
			for (int32 Index = Path.Widgets.Num() - 1; Index >= 0 && !bHandled; --Index)
			{
				bHandled = Path.Widgets[Index].Widget->OnDragOver(Path.Widgets[Index].Geometry, Event).IsEventHandled();
			}
			const FCursorReply Cursor = Operation->OnCursorQuery();
			FAnswer Answer;
			Answer.Over = DescribeTarget(Path);
			Answer.bAccepts = bHandled && !(Cursor.IsEventHandled() && Cursor.GetCursorType() == EMouseCursor::SlashedCircle);
			UE_LOGF(LogUnrealCanvasBridge, Verbose, "DragFilesAt over (%.0f, %.0f): %ls, window '%ls', leaf %ls, %ls",
				Point.X, Point.Y, *Answer.Over,
				Path.IsValid() ? *Path.GetWindow()->GetTitle().ToString() : TEXT("-"),
				Path.IsValid() ? *Path.GetLastWidget()->GetTypeAsString() : TEXT("-"),
				Answer.bAccepts ? TEXT("accepts") : TEXT("refuses"));
			LastPath = Path;
			return Answer;
		}

		FAnswer Drop(const FVector2f& Point)
		{
			FAnswer Answer = Over(Point);
			const FDragDropEvent Event(PointerAt(Point), Operation);
			for (int32 Index = LastPath.Widgets.Num() - 1; Index >= 0 && !Answer.bDropped; --Index)
			{
				Answer.bDropped = LastPath.Widgets[Index].Widget->OnDrop(LastPath.Widgets[Index].Geometry, Event).IsEventHandled();
			}
			End();
			return Answer;
		}

		/** Leaves every widget the drag is over and finishes the imports. */
		void End()
		{
			const FDragDropEvent Event(PointerAt(FSlateApplication::Get().GetCursorPos()), Operation);
			for (int32 Index = Hovered.Num() - 1; Index >= 0; --Index)
			{
				if (const TSharedPtr<SWidget> Widget = Hovered[Index].Pin())
				{
					Widget->OnDragLeave(Event);
				}
			}
			Hovered.Reset();
			LastPath = FWidgetPath();
			Imports.Finish();
		}

		double LastReport = 0.0;

	private:
		static FPointerEvent PointerAt(const FVector2f& Point)
		{
			return FPointerEvent(FSlateApplication::CursorPointerIndex, Point, Point, TSet<FKey>({ EKeys::LeftMouseButton }),
				EKeys::Invalid, 0.0f, FModifierKeysState());
		}

		bool WasHovered(const TSharedRef<SWidget>& Widget) const
		{
			return Hovered.ContainsByPredicate([&Widget](const TWeakPtr<SWidget>& Entry)
			{
				return Entry.Pin() == Widget;
			});
		}

		TSharedRef<FExternalDragOperation> Operation;
		FUnrealCanvasDragImports Imports;
		TArray<TWeakPtr<SWidget>> Hovered;
		FWidgetPath LastPath;
	};

	TUniquePtr<FSession> GSession;
	FTSTicker::FDelegateHandle GIdleTicker;

	void EndSession()
	{
		if (GSession.IsValid())
		{
			GSession->End();
			GSession.Reset();
		}
		if (GIdleTicker.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(GIdleTicker);
			GIdleTicker.Reset();
		}
	}

	void WatchIdle()
	{
		if (GIdleTicker.IsValid())
		{
			return;
		}
		GIdleTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) -> bool
		{
			if (GSession.IsValid() && FPlatformTime::Seconds() - GSession->LastReport < IdleSeconds)
			{
				return true;
			}
			// Returning false removes this ticker.
			GIdleTicker.Reset();
			if (GSession.IsValid())
			{
				GSession->End();
				GSession.Reset();
			}
			return false;
		}), 0.5f);
	}

	/** The request's files, folder and point, or the reason it cannot be one. */
	bool ParseRequest(const TSharedPtr<FJsonObject>& Params, FString& OutPhase, TArray<FString>& OutFiles, FString& OutFolder,
		FVector2f& OutPoint, FString& OutError)
	{
		double X = 0.0;
		double Y = 0.0;
		if (!Params.IsValid() || !Params->TryGetStringField(TEXT("phase"), OutPhase)
			|| (OutPhase != TEXT("over") && OutPhase != TEXT("drop") && OutPhase != TEXT("leave")))
		{
			OutError = TEXT("Say what the drag does: phase \"over\", \"drop\" or \"leave\".");
			return false;
		}
		if (OutPhase == TEXT("leave"))
		{
			return true;
		}
		if (!Params->TryGetStringArrayField(TEXT("files"), OutFiles) || OutFiles.IsEmpty()
			|| !Params->TryGetStringField(TEXT("folder"), OutFolder) || !FPackageName::IsValidLongPackageName(OutFolder))
		{
			OutError = TEXT("Name the files dragged (absolute paths) and the content folder an import into the level goes to.");
			return false;
		}
		for (const FString& File : OutFiles)
		{
			if (FPaths::IsRelative(File) || !IFileManager::Get().FileExists(*File))
			{
				OutError = FString::Printf(TEXT("There is no file at '%s' on this computer."), *File);
				return false;
			}
		}
		// Far beyond any desktop, and exact both as a float and as the Windows LONG the point becomes.
		constexpr double MaxCoordinate = 1.0e6;
		if (!Params->TryGetNumberField(TEXT("x"), X) || !Params->TryGetNumberField(TEXT("y"), Y) || !FMath::IsFinite(X) || !FMath::IsFinite(Y)
			|| FMath::Abs(X) > MaxCoordinate || FMath::Abs(Y) > MaxCoordinate)
		{
			OutError = TEXT("Say where the cursor is: x and y, in desktop pixels.");
			return false;
		}
		OutPoint = FVector2f(static_cast<float>(X), static_cast<float>(Y));
		return true;
	}

	FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params)
	{
		FString Phase;
		TArray<FString> Files;
		FString Folder;
		FVector2f Point = FVector2f::ZeroVector;
		FString Error;
		if (!FSlateApplication::IsInitialized())
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("This editor has no user interface to drag over."));
		}
		if (!ParseRequest(Params, Phase, Files, Folder, Point, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}

		FAnswer Answer;
		Answer.Over = TEXT("none");
		if (Phase == TEXT("leave"))
		{
			EndSession();
		}
		else
		{
			if (GSession.IsValid() && !GSession->IsOf(Files, Folder))
			{
				EndSession();
			}
			if (!GSession.IsValid())
			{
				GSession = MakeUnique<FSession>(Files, Folder);
			}
			GSession->LastReport = FPlatformTime::Seconds();
			if (Phase == TEXT("over"))
			{
				Answer = GSession->Over(Point);
				WatchIdle();
			}
			else
			{
				Answer = GSession->Drop(Point);
				GSession.Reset();
				EndSession();
			}
		}

		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("over"), Answer.Over);
		Result.Set(TEXT("accepts"), Answer.bAccepts);
		Result.Set(TEXT("dropped"), Answer.bDropped);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}
}

namespace UE::UnrealCanvasBridge
{
	bool IsOnOwnWindow(const FVector2f& ScreenPoint)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		if (RemoteDrag::IsRenderingOffscreen())
		{
			return RemoteDrag::AllWindows().ContainsByPredicate([&ScreenPoint](const TSharedRef<SWindow>& Window)
			{
				return Window->GetRectInScreen().ContainsPoint(ScreenPoint);
			});
		}
#if PLATFORM_WINDOWS
		// Slate knows its own windows' stacking, not other programs': the OS says whose window is on top at the point.
		const POINT Point{ static_cast<LONG>(ScreenPoint.X), static_cast<LONG>(ScreenPoint.Y) };
		const HWND Window = ::WindowFromPoint(Point);
		DWORD ProcessId = 0;
		if (Window != nullptr)
		{
			::GetWindowThreadProcessId(Window, &ProcessId);
		}
		return Window != nullptr && ProcessId == ::GetCurrentProcessId();
#else
		return FSlateApplication::Get().LocateWindowUnderMouse(ScreenPoint, FSlateApplication::Get().GetInteractiveTopLevelWindows()).IsValid();
#endif
	}

	void AddRemoteDragTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.LevelTools.Add(MakeShared<FUnrealCanvasDragFilesAtTool>());
	}
}

FString FUnrealCanvasDragFilesAtTool::GetDescription() const
{
	return TEXT(
		"Carries a drag of files over this editor for another program on this computer that cannot start a drag in it "
		"(Unreal Canvas App). phase \"over\": the cursor is at x, y (desktop pixels) with these files; \"drop\": let go "
		"there; \"leave\": the drag is over without a drop here. files are absolute paths; folder is the content "
		"folder a drop on the level viewport imports into (the Content Browser imports into the folder dropped on). "
		"Answers {over: \"contentBrowser\" | \"level\" | \"other\" | \"none\", accepts, dropped}.");
}

TSharedPtr<FJsonObject> FUnrealCanvasDragFilesAtTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Phase;
	Phase.Set(TEXT("type"), TEXT("string"));
	Phase.Set(TEXT("enum"), FJsonDomBuilder::FArray().Add(TEXT("over"), TEXT("drop"), TEXT("leave")));

	FJsonDomBuilder::FObject FileItem;
	FileItem.Set(TEXT("type"), TEXT("string"));
	FJsonDomBuilder::FObject FilesSchema;
	FilesSchema.Set(TEXT("type"), TEXT("array"));
	FilesSchema.Set(TEXT("items"), FileItem);

	FJsonDomBuilder::FObject Text;
	Text.Set(TEXT("type"), TEXT("string"));
	FJsonDomBuilder::FObject Number;
	Number.Set(TEXT("type"), TEXT("number"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("phase"), Phase);
	Properties.Set(TEXT("files"), FilesSchema);
	Properties.Set(TEXT("folder"), Text);
	Properties.Set(TEXT("x"), Number);
	Properties.Set(TEXT("y"), Number);

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), FJsonDomBuilder::FArray().Add(TEXT("phase")));
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasDragFilesAtTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	// Slate lives on the game thread; tool calls arrive on the MCP server's.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Params, OnComplete](float) -> bool
	{
		OnComplete(UE::UnrealCanvasBridge::RemoteDrag::Run(Params));
		return false;
	}));
}
