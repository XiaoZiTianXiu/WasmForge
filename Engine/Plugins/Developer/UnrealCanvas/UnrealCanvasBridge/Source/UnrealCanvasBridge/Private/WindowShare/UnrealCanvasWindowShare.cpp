// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowShare/UnrealCanvasWindowShare.h"

#include "CoreGlobals.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Input/HittestGrid.h"
#include "InputCoreTypes.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Null/NullApplication.h"
#include "Null/NullWindow.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "Toolkits/ToolkitManager.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasSharedTextureOutput.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"
#include "WindowShare/UnrealCanvasWindowCapture.h"
#include "WindowShare/UnrealCanvasWindowShareApplication.h"
#include "WindowShare/UnrealCanvasWindowShareProtocol.h"
#include "WindowShare/UnrealCanvasWindowStreamer.h"

namespace UE::UnrealCanvasBridge::WindowShare
{
	static int32 GPort = 9890;
	static FAutoConsoleVariableRef CVarPort(TEXT("UnrealCanvas.WindowShare.Port"), GPort,
		TEXT("Port of the window stream, read when the first share opens; 0 takes any free port."));

	static int32 GInputRoute = 0;
	static FAutoConsoleVariableRef CVarInputRoute(TEXT("UnrealCanvas.WindowShare.InputRoute"), GInputRoute,
		TEXT("0: input goes through FSlateApplication::Process*, so Slate finds the window under the pointer. "
			 "1: through the shared window's (or its topmost popup's) hit-test grid and Route*, as the hole punch debug commands do."));

	static bool GAlwaysCapture = false;
	static FAutoConsoleVariableRef CVarAlwaysCapture(TEXT("UnrealCanvas.WindowShare.AlwaysCapture"), GAlwaysCapture,
		TEXT("Capture every share every frame, even with no client watching it."));

	static bool GActivateOnPress = true;
	static FAutoConsoleVariableRef CVarActivateOnPress(TEXT("UnrealCanvas.WindowShare.ActivateOnPress"), GActivateOnPress,
		TEXT("Activate the regular window under a press first, as an OS does for a click, so it comes to the front."));

	static bool GLogInput = false;
	static FAutoConsoleVariableRef CVarLogInput(TEXT("UnrealCanvas.WindowShare.LogInput"), GLogInput,
		TEXT("Log each press and key with the window and widget Slate finds under it."));

	static bool GWrapApplication = true;
	static FAutoConsoleVariableRef CVarWrapApplication(TEXT("UnrealCanvas.WindowShare.WrapApplication"), GWrapApplication,
		TEXT("While windows are shared, stand in for the null platform application, so popups are clamped to the shared window "
			 "they open in, the held modifier keys are reported, and the cursor shape reaches the stream. Read when the first share opens."));

	static bool GGpuComposite = true;
	static FAutoConsoleVariableRef CVarGpuComposite(TEXT("UnrealCanvas.WindowShare.GpuComposite"), GGpuComposite,
		TEXT("Composite a share on the GPU and publish it as a SharedMemoryMedia texture while a client asks for that (the stream's "
			 "Configure message), so a host that draws live punches shows the window with a GPU copy. Off, every client draws "
			 "the stream's pixels."));

	/** A share's output is kept this long after the last client that wanted it went, so a client that reconnects (a
	 *  server restart, a page reload) finds the same textures. */
	static constexpr double SharedTextureGraceSeconds = 2.0;

	/** At most this many shares at once: every window is painted every frame offscreen, watched or not. */
	static constexpr int32 MaxShares = 4;
	static constexpr int32 MinShareWidth = 320;
	static constexpr int32 MinShareHeight = 240;
	static constexpr int32 MaxShareExtent = 2048;
	static constexpr float MinDpiScale = 0.5f;
	static constexpr float MaxDpiScale = 4.0f;
	/** Modifier keys stay reported this long after the last input, then clear, so a client that went away holding
	 *  Ctrl does not leave it held. Each input sets them again before it is applied. */
	static constexpr double ModifierHoldSeconds = 1.0;
	static constexpr int32 SlotMargin = 64;
	/** Room to the right of the slots for the notification toasts, which stack at the work area's bottom right. */
	static constexpr int32 NotificationRoom = 512;

	/**
	 * Routes the next major tab opened while armed into the shared window.
	 *
	 * FProxyTabmanager::OpenUnmanagedTab itself does not fit: it lays the tab out in the main frame's initial-layout area
	 * holding the tab's type ("StandaloneToolkit"), a floating area that restores into a second window, and it swaps the
	 * tab in for whatever the restore spawned, which for a type with no spawner is nothing. Here the restore spawns the
	 * editor's own major tab into a fresh primary area.
	 */
	class FShareTabManager final : public FProxyTabmanager
	{
	public:
		explicit FShareTabManager(const TSharedRef<SWindow>& InHost)
			: FProxyTabmanager(InHost)
			, HostWindow(InHost)
		{
		}

		virtual void OpenUnmanagedTab(FName PlaceholderId, const FSearchPreference& SearchPreference, const TSharedRef<SDockTab>& UnmanagedTab) override
		{
			bArmed = false;
			const TSharedPtr<SWindow> Host = HostWindow.Pin();
			if (!Host.IsValid())
			{
				return;
			}
			const FTabId TabId = UnmanagedTab->GetLayoutIdentifier();
			RegisterTabSpawner(TabId.TabType, FOnSpawnTab::CreateLambda([WeakTab = TWeakPtr<SDockTab>(UnmanagedTab)](const FSpawnTabArgs&)
			{
				return WeakTab.Pin().ToSharedRef();
			}));
			// Title area content embedded, as in an asset editor's own window: the area then knows its window, which the
			// editor asks for (bringing it forward, parenting its dialogs), and draws the window's menu and buttons.
			const bool bEmbedTitleAreaContent = true;
			const TSharedPtr<SDockingArea> DockingArea = RestoreArea(NewPrimaryArea()->Split(NewStack()->AddTab(TabId, ETabState::OpenedTab)),
				Host, bEmbedTitleAreaContent);
			UnregisterTabSpawner(TabId.TabType);

			// SDockingArea is private to Slate, so it is handled as the SWidget it derives from (single inheritance all
			// the way down, so the pointer is the same), and checked by its type name before use.
			const TSharedPtr<SWidget> AreaWidget(DockingArea, reinterpret_cast<SWidget*>(DockingArea.Get()));
			const FString AreaType = AreaWidget.IsValid() ? AreaWidget->GetTypeAsString() : FString(TEXT("nothing"));
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] proxy routing tab %ls: restored %ls, tab's parent window %ls",
				*TabId.ToString(), *AreaType, UnmanagedTab->GetParentWindow().IsValid() ? TEXT("set") : TEXT("none"));
			if (AreaType != TEXT("SDockingArea"))
			{
				return;
			}
			Host->SetContent(AreaWidget.ToSharedRef());
			// Not made this manager's main tab, as FProxyTabmanager does: a main tab cannot close, and when the editor
			// closes itself (a script, its asset menu, the asset being deleted) the tab and its viewport would outlive
			// the toolkit and draw from it once it is gone. Closing the tab closes the area's window too.
			OpenedTab = UnmanagedTab;
			OnTabOpened.Broadcast(UnmanagedTab);
		}

		bool bArmed = false;
		/** Whether it was offered a tab that is already open somewhere, which it never takes. */
		bool bRefusedLiveTab = false;
		TWeakPtr<SDockTab> OpenedTab;

	private:
		TWeakPtr<SWindow> HostWindow;
	};

	struct FShare
	{
		uint32 Id = 0;
		int32 Slot = 0;
		FString AssetPath;
		FString Title;
		TWeakObjectPtr<UObject> Asset;
		TSharedPtr<SWindow> Host;
		TSharedPtr<FShareTabManager> TabManager;
		float DpiScale = 1.0f;
		/** The windows composited over the host in the last plan, bottom to top. */
		TArray<TWeakPtr<SWindow>> Popups;
		TSet<FKey> PressedButtons;
		FVector2D LastScreenPosition = FVector2D::ZeroVector;
		uint32 AppliedSeq = 0;
		double AppliedTime = 0.0;
		double LastInputTime = 0.0;
		bool bEditorClosed = false;
		bool bHostClosed = false;
		/** The editor asked to delete the asset; the user can still cancel. */
		bool bDeletePending = false;
		TArray<FString> PendingShots;
		uint32 ShotAfterFrameId = 0;
		/** GPU composites asked for and not yet back (UnrealCanvas.WindowShare.ShotGpu). */
		int32 PendingGpuShots = 0;
		/** When the host is next read back at the highest pixel rate the clients asked for (NextPixelsDueTime). */
		double NextReadbackTime = 0.0;
		/** Publishes the GPU composite while a client wants the shared texture; from FManager's pool. */
		TSharedPtr<FUnrealCanvasSharedTextureOutput, ESPMode::ThreadSafe> SharedOutput;
		/** When a client last wanted the shared texture, for SharedTextureGraceSeconds. */
		double SharedTextureWantedTime = 0.0;
	};

	static ECursorShape ToCursorShape(EMouseCursor::Type Type)
	{
		switch (Type)
		{
		case EMouseCursor::None:
			return ECursorShape::None;
		case EMouseCursor::TextEditBeam:
			return ECursorShape::TextEditBeam;
		case EMouseCursor::ResizeLeftRight:
			return ECursorShape::ResizeLeftRight;
		case EMouseCursor::ResizeUpDown:
			return ECursorShape::ResizeUpDown;
		case EMouseCursor::ResizeSouthEast:
			return ECursorShape::ResizeSouthEast;
		case EMouseCursor::ResizeSouthWest:
			return ECursorShape::ResizeSouthWest;
		case EMouseCursor::CardinalCross:
			return ECursorShape::CardinalCross;
		case EMouseCursor::Crosshairs:
			return ECursorShape::Crosshairs;
		case EMouseCursor::Hand:
			return ECursorShape::Hand;
		case EMouseCursor::GrabHand:
			return ECursorShape::GrabHand;
		case EMouseCursor::GrabHandClosed:
			return ECursorShape::GrabHandClosed;
		case EMouseCursor::SlashedCircle:
			return ECursorShape::SlashedCircle;
		case EMouseCursor::EyeDropper:
			return ECursorShape::EyeDropper;
		case EMouseCursor::Custom:
			return ECursorShape::Custom;
		default:
			return ECursorShape::Default;
		}
	}

	static const TCHAR* LexToString(EClosedReason Reason)
	{
		switch (Reason)
		{
		case EClosedReason::Requested:
			return TEXT("closed on request");
		case EClosedReason::EditorClosed:
			return TEXT("its editor closed");
		case EClosedReason::AssetDeleted:
			return TEXT("its asset was deleted");
		case EClosedReason::EditorQuitting:
			return TEXT("the editor is quitting");
		case EClosedReason::WindowClosed:
			return TEXT("its window closed");
		default:
			return TEXT("not shared");
		}
	}

	static FModifierKeysState ToModifierKeys(uint16 Bits)
	{
		auto Has = [Bits](EInputModifier Modifier)
		{
			return (Bits & static_cast<uint16>(Modifier)) != 0;
		};
		return FModifierKeysState(Has(EInputModifier::LeftShift), Has(EInputModifier::RightShift),
			Has(EInputModifier::LeftControl), Has(EInputModifier::RightControl),
			Has(EInputModifier::LeftAlt), Has(EInputModifier::RightAlt),
			Has(EInputModifier::LeftCommand), Has(EInputModifier::RightCommand),
			Has(EInputModifier::CapsLock));
	}

	static FKey ToMouseButton(uint8 Button)
	{
		switch (Button)
		{
		case 1:
			return EKeys::RightMouseButton;
		case 2:
			return EKeys::MiddleMouseButton;
		case 3:
			return EKeys::ThumbMouseButton;
		case 4:
			return EKeys::ThumbMouseButton2;
		default:
			return EKeys::LeftMouseButton;
		}
	}

	/** The key a browser's KeyboardEvent.code names, or the FKey of that name. */
	static FKey KeyFromCode(const FString& Code)
	{
		static const TMap<FString, FKey> Named = []()
		{
			TMap<FString, FKey> Map;
			Map.Add(TEXT("Enter"), EKeys::Enter);
			Map.Add(TEXT("NumpadEnter"), EKeys::Enter);
			Map.Add(TEXT("Escape"), EKeys::Escape);
			Map.Add(TEXT("Backspace"), EKeys::BackSpace);
			Map.Add(TEXT("Tab"), EKeys::Tab);
			Map.Add(TEXT("Space"), EKeys::SpaceBar);
			Map.Add(TEXT("Delete"), EKeys::Delete);
			Map.Add(TEXT("Insert"), EKeys::Insert);
			Map.Add(TEXT("Home"), EKeys::Home);
			Map.Add(TEXT("End"), EKeys::End);
			Map.Add(TEXT("PageUp"), EKeys::PageUp);
			Map.Add(TEXT("PageDown"), EKeys::PageDown);
			Map.Add(TEXT("ArrowUp"), EKeys::Up);
			Map.Add(TEXT("ArrowDown"), EKeys::Down);
			Map.Add(TEXT("ArrowLeft"), EKeys::Left);
			Map.Add(TEXT("ArrowRight"), EKeys::Right);
			Map.Add(TEXT("ShiftLeft"), EKeys::LeftShift);
			Map.Add(TEXT("ShiftRight"), EKeys::RightShift);
			Map.Add(TEXT("ControlLeft"), EKeys::LeftControl);
			Map.Add(TEXT("ControlRight"), EKeys::RightControl);
			Map.Add(TEXT("AltLeft"), EKeys::LeftAlt);
			Map.Add(TEXT("AltRight"), EKeys::RightAlt);
			Map.Add(TEXT("MetaLeft"), EKeys::LeftCommand);
			Map.Add(TEXT("MetaRight"), EKeys::RightCommand);
			Map.Add(TEXT("CapsLock"), EKeys::CapsLock);
			Map.Add(TEXT("Minus"), EKeys::Hyphen);
			Map.Add(TEXT("Equal"), EKeys::Equals);
			Map.Add(TEXT("BracketLeft"), EKeys::LeftBracket);
			Map.Add(TEXT("BracketRight"), EKeys::RightBracket);
			Map.Add(TEXT("Backslash"), EKeys::Backslash);
			Map.Add(TEXT("Semicolon"), EKeys::Semicolon);
			Map.Add(TEXT("Quote"), EKeys::Apostrophe);
			Map.Add(TEXT("Backquote"), EKeys::Tilde);
			Map.Add(TEXT("Comma"), EKeys::Comma);
			Map.Add(TEXT("Period"), EKeys::Period);
			Map.Add(TEXT("Slash"), EKeys::Slash);
			Map.Add(TEXT("NumpadAdd"), EKeys::Add);
			Map.Add(TEXT("NumpadSubtract"), EKeys::Subtract);
			Map.Add(TEXT("NumpadMultiply"), EKeys::Multiply);
			Map.Add(TEXT("NumpadDivide"), EKeys::Divide);
			Map.Add(TEXT("NumpadDecimal"), EKeys::Decimal);
			static const TCHAR* DigitNames[] = {TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"),
				TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine")};
			for (int32 Digit = 0; Digit < 10; ++Digit)
			{
				Map.Add(FString::Printf(TEXT("Digit%d"), Digit), FKey(DigitNames[Digit]));
				Map.Add(FString::Printf(TEXT("Numpad%d"), Digit), FKey(*FString::Printf(TEXT("NumPad%s"), DigitNames[Digit])));
			}
			for (TCHAR Letter = TEXT('A'); Letter <= TEXT('Z'); ++Letter)
			{
				Map.Add(FString::Printf(TEXT("Key%c"), Letter), FKey(*FString::Printf(TEXT("%c"), Letter)));
			}
			for (int32 Function = 1; Function <= 12; ++Function)
			{
				const FString Name = FString::Printf(TEXT("F%d"), Function);
				Map.Add(Name, FKey(*Name));
			}
			return Map;
		}();

		if (const FKey* Key = Named.Find(Code))
		{
			return *Key;
		}
		const FKey ByName(*Code);
		return ByName.IsValid() ? ByName : EKeys::Invalid;
	}

#if PLATFORM_WINDOWS || PLATFORM_LINUX
	/** Sets the null application's work area and tells Slate, which caches the virtual desktop it spans. */
	static void ApplyWorkArea(const FPlatformRect& WorkArea)
	{
		FNullApplication* NullApp = FNullApplication::CreateNullApplication();
		NullApp->SetWorkArea(WorkArea);
		FDisplayMetrics DisplayMetrics;
		FNullPlatformDisplayMetrics::RebuildDisplayMetrics(DisplayMetrics);
		NullApp->OnDisplayMetricsChanged().Broadcast(DisplayMetrics);
	}
#endif

	/**
	 * Closes every editor of the asset, each question one asks on the way answered by its default, as for an unattended
	 * script. A share opens before any card shows it and closes when its card goes (deleted, cut, its canvas closed), so a
	 * question then would wait on a modal no card shows, and with it the editor's tick and every tool call. An editor
	 * whose default answer keeps it open stays: the Material Editor's, for changes not applied yet that closing would
	 * lose. True when none is left open.
	 */
	static bool CloseEditorsUnasked(UAssetEditorSubsystem& Subsystem, UObject& Asset)
	{
		TGuardValue<bool> UnattendedWhileClosing(GIsRunningUnattendedScript, true);
		Subsystem.CloseAllEditorsForAsset(&Asset);
		// The subsystem forgets an editor only once its toolkit is destroyed, which can be a tick later; the toolkit
		// manager lets go of one that closed at once.
		return !FToolkitManager::Get().FindEditorForAsset(&Asset).IsValid();
	}

	static FString DescribePath(const FWidgetPath& Path)
	{
		if (!Path.IsValid())
		{
			return TEXT("nothing");
		}
		const TSharedRef<SWindow> Window = Path.GetWindow();
		return FString::Printf(TEXT("window '%s' (%s) leaf %s"), *Window->GetTitle().ToString(),
			Window->IsRegularWindow() ? TEXT("regular") : TEXT("popup"), *Path.GetLastWidget()->GetTypeAsString());
	}

	class FManager
	{
	public:
		static FManager& Get()
		{
			static FManager Manager;
			return Manager;
		}

		bool Open(const FString& AssetPath, int32 Width, int32 Height, float DpiScale, FShareInfo& OutShare, FString& OutError);
		bool Resize(uint32 ShareId, int32 Width, int32 Height, TOptional<float> DpiScale, FShareInfo& OutShare, FString& OutError);
		/** Closes one share, or every share for 0. */
		void Close(uint32 ShareId, EClosedReason Reason);
		/** Closes a share a client asked to close, unless its editor asks about changes before closing (bOutKept). */
		bool CloseOne(uint32 ShareId, bool& bOutUnsaved, bool& bOutKept);
		/** CloseOne for each of ShareIds; 0 is the newest share. */
		void CloseEach(TConstArrayView<uint32> ShareIds)
		{
			for (uint32 ShareId : ShareIds)
			{
				const FShare* Share = ShareId == 0 ? NewestShare() : FindShare(ShareId);
				bool bUnsaved = false;
				bool bKept = false;
				if (Share)
				{
					CloseOne(Share->Id, bUnsaved, bKept);
				}
			}
		}
		TArray<FShareInfo> List() const;
		int32 GetStreamPort() const
		{
			return Streamer.IsRunning() ? Streamer.GetPort() : 0;
		}
		FSimpleMulticastDelegate& OnStreamPortChanged()
		{
			return StreamPortChanged;
		}
		void LogStatus();
		void RequestShot(uint32 ShareId, const FString& Path);
		void RequestGpuShot(uint32 ShareId, const FString& Path);
		void SetHidden(uint32 ShareId, bool bHidden);

	private:
		FManager();
		void Shutdown();
		void CloseForQuit();
		void OnPreTick(float DeltaTime);
		void OnPostTick(float DeltaTime);
		/** Starts, keeps or stops the share's SharedMemoryMedia output for what the clients want, and ticks it. */
		void UpdateSharedOutput(FShare& Share, bool bWanted, double Now);
		/** Stops the share's output and puts it back in the pool. Flushes rendering if the output was started. */
		void ReleaseSharedOutput(FShare& Share);
		void EnsureRunning();
		/** Starts the window stream if it is not running, on GPort and else on any free port. */
		bool EnsureStream(FString& OutError);
		void EnsureWorkArea();
		void KeepSlotsClear(const FPlatformRect& Original);
		void InstallApplication();
		void UninstallApplication();
		bool FindShareWorkArea(const FPlatformRect& Rect, FPlatformRect& OutArea) const;
		ECursorShape GetCursorShape(const FShare& Share) const;
		void AdoptModal();
		/** The window's FUnrealCanvasWindowCapture::FLayer::Serial in the plan being built. */
		uint64 SerialOf(const TSharedRef<SWindow>& Window);
		void BuildPlans();
		void WriteShots();
		void CloseShare(FShare& Share, EClosedReason Reason);
		void ResizeHost(FShare& Share, int32 Width, int32 Height, TOptional<float> DpiScale);
		FShareInfo Describe(const FShare& Share) const;
		bool IsQuitting() const
		{
			return bQuitting || IsEngineExitRequested();
		}
		FShare* FindShare(uint32 ShareId);
		FShare* NewestShare();
		void ApplyInput(FShare& Share, const FWindowInput& Input);
		void ApplyPointer(FShare& Share, const FWindowInput& Input);
		void ApplyKey(FShare& Share, const FWindowInput& Input);
		FWidgetPath PathInShare(const FShare& Share, const FVector2D& Screen) const;
		void ActivateUnder(const FVector2D& Screen, const FWidgetPath& SlatePath);
		FVector2D SlotOrigin(int32 Slot) const;
		bool IsHost(const SWindow* Window) const;

		TArray<TSharedRef<FShare>> Shares;
		uint32 NextShareId = 1;
		struct FWindowSerial
		{
			/** Tells the window planned from one made at its address after it went. */
			TWeakPtr<SWindow> Window;
			uint64 Serial = 0;
			/** The last plan it was in, from PlanCount. */
			uint64 PlanCount = 0;
		};
		/** The serials of the windows in the last plan and the one being built, by address. */
		TMap<const SWindow*, FWindowSerial> WindowSerials;
		uint64 NextWindowSerial = 1;
		/** Plans built so far. */
		uint64 PlanCount = 0;
		FUnrealCanvasWindowStreamer Streamer;
		FUnrealCanvasWindowCapture Capture;
		TSharedPtr<FShareApplication> Application;
		/** Outputs no share uses now, kept for the next: a capture that is let go keeps its GPU resources until garbage
		 *  collection. At most MaxShares exist. Released at shutdown, while the capture objects can still be. */
		TArray<TSharedRef<FUnrealCanvasSharedTextureOutput, ESPMode::ThreadSafe>> IdleOutputs;
		FSimpleMulticastDelegate StreamPortChanged;
		FDelegateHandle PreTickHandle;
		FDelegateHandle PostTickHandle;
		/** GFrameCounter at the last Slate tick. A Slate tick that sees it again is nested in a modal loop or a slow task,
		 *  which ends no engine frame, so no capture can take a frame. */
		uint64 LastPreTickFrameCounter = ~uint64(0);
		bool bInNestedTick = false;
		/** Some plan asks for the GPU composite, so the post tick enqueues it. */
		bool bAnyGpuComposite = false;
		FDelegateHandle AssetClosedHandle;
		FDelegateHandle AssetsPreDeleteHandle;
		FDelegateHandle EditorPreExitHandle;
		TOptional<FPlatformRect> OriginalWorkArea;
		TWeakPtr<SWindow> AdoptedModal;
		/** The share the pointer is over: the last one pointer input went to. Slate has one cursor for all of them. */
		uint32 CursorShareId = 0;
		/** When any share last had input, for the modifier keys. */
		double LastAnyInputTime = 0.0;
		double LastModalLogTime = 0.0;
		/** The Slate tick's frame time, averaged as stat fps averages it. */
		double AverageFrameMs = 0.0;
		bool bQuitting = false;
		bool bShutdown = false;
	};

	FManager::FManager()
	{
		FCoreDelegates::OnEnginePreExit.AddRaw(this, &FManager::Shutdown);
	}

	void FManager::Shutdown()
	{
		if (bShutdown)
		{
			return;
		}
		bShutdown = true;
		bQuitting = true;
		// Past the last tick the worlds are cleaned up, and destroying an asset editor's window then crashes in its
		// viewport's teardown; the windows go with Slate's own, as any asset editor's do on quit. The shares are only
		// marked closed, and the closed frames go out before the clients are disconnected, so a card can tell a quit
		// from a crash.
		for (const TSharedRef<FShare>& Share : Shares)
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u (%ls): %ls", Share->Id, *Share->AssetPath, LexToString(EClosedReason::EditorQuitting));
			ReleaseSharedOutput(Share.Get());
			Streamer.MarkClosed(Share->Id, EClosedReason::EditorQuitting);
		}
		Shares.Reset();
		Capture.SetPlans({});
		Streamer.FlushClosedFrames(0.25);
		UninstallApplication();
		Capture.Stop();
		// After the capture's flush, which let go of the last plans that held them.
		IdleOutputs.Reset();
		Streamer.Stop();
		if (FSlateApplication::IsInitialized())
		{
			if (PreTickHandle.IsValid())
			{
				FSlateApplication::Get().OnPreTick().Remove(PreTickHandle);
			}
			if (PostTickHandle.IsValid())
			{
				FSlateApplication::Get().OnPostTick().Remove(PostTickHandle);
			}
		}
		PreTickHandle.Reset();
		PostTickHandle.Reset();
		if (AssetClosedHandle.IsValid() && GEditor)
		{
			if (UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				Subsystem->OnAssetClosedInEditor().Remove(AssetClosedHandle);
			}
		}
		AssetClosedHandle.Reset();
		FEditorDelegates::OnAssetsPreDelete.Remove(AssetsPreDeleteHandle);
		AssetsPreDeleteHandle.Reset();
		FEditorDelegates::OnEditorPreExit.Remove(EditorPreExitHandle);
		EditorPreExitHandle.Reset();
	}

	void FManager::InstallApplication()
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const TSharedPtr<GenericApplication> Current = Slate.GetPlatformApplication();
		if (Application.IsValid() || !GWrapApplication || !Current.IsValid() || !Current->Cursor.IsValid())
		{
			return;
		}
#if PLATFORM_WINDOWS || PLATFORM_LINUX
		// Only over the null application itself: over another stand-in (Pixel Streaming's) the two could not be taken
		// out again in the right order.
		if (Current.Get() != static_cast<GenericApplication*>(FNullApplication::CreateNullApplication()))
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[WindowShare] the platform application is not the null application; popups are not clamped to shared windows and no cursor shape is sent");
			return;
		}
#endif
		Application = MakeShared<FShareApplication>(Current.ToSharedRef(), [this](const FPlatformRect& Rect, FPlatformRect& OutArea)
		{
			return FindShareWorkArea(Rect, OutArea);
		});
		Slate.OverridePlatformApplication(Application);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] standing in for the platform application while windows are shared");
	}

	void FManager::UninstallApplication()
	{
		if (!Application.IsValid())
		{
			return;
		}
		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPlatformApplication().Get() == Application.Get())
		{
			FSlateApplication::Get().OverridePlatformApplication(Application->GetWrapped());
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] the platform application is the null application again");
		}
		Application.Reset();
	}

	bool FManager::FindShareWorkArea(const FPlatformRect& Rect, FPlatformRect& OutArea) const
	{
		const FVector2D Corner(Rect.Left, Rect.Top);
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (!Share->Host.IsValid())
			{
				continue;
			}
			const FSlateRect HostRect = Share->Host->GetRectInScreen();
			if (Corner.X >= HostRect.Left && Corner.X < HostRect.Right && Corner.Y >= HostRect.Top && Corner.Y < HostRect.Bottom)
			{
				OutArea = FPlatformRect(FMath::FloorToInt32(HostRect.Left), FMath::FloorToInt32(HostRect.Top),
					FMath::CeilToInt32(HostRect.Right), FMath::CeilToInt32(HostRect.Bottom));
				return true;
			}
		}
		return false;
	}

	ECursorShape FManager::GetCursorShape(const FShare& Share) const
	{
		if (!Application.IsValid() || Share.Id != CursorShareId)
		{
			return ECursorShape::Default;
		}
		return ToCursorShape(Application->GetCursorType());
	}

	FVector2D FManager::SlotOrigin(int32 Slot) const
	{
		const FPlatformRect Area = OriginalWorkArea.Get(FPlatformRect(0, 0, 0, 0));
		return FVector2D(Area.Left + SlotMargin + Slot * (MaxShareExtent + SlotMargin), Area.Bottom + SlotMargin);
	}

	void FManager::EnsureWorkArea()
	{
#if PLATFORM_WINDOWS || PLATFORM_LINUX
		FNullApplication* NullApp = FNullApplication::CreateNullApplication();
		const FPlatformRect Current = NullApp->GetWorkArea(FPlatformRect(0, 0, 0, 0));
		if (!OriginalWorkArea.IsSet())
		{
			OriginalWorkArea = Current;
		}
		if (Shares.Num() == 0)
		{
			return;
		}
		// Popups (menus, tooltips) are clamped into the work area, so the slots must lie inside it. Something that sets
		// r.SetRes resets it, hence every tick.
		const FPlatformRect& Original = OriginalWorkArea.GetValue();
		const FVector2D LastSlot = SlotOrigin(MaxShares - 1);
		FPlatformRect Wanted = Current;
		Wanted.Left = FMath::Min(Current.Left, Original.Left);
		Wanted.Top = FMath::Min(Current.Top, Original.Top);
		Wanted.Right = FMath::Max(Current.Right, static_cast<int32>(LastSlot.X) + MaxShareExtent + NotificationRoom);
		Wanted.Bottom = FMath::Max(Current.Bottom, static_cast<int32>(LastSlot.Y) + MaxShareExtent + SlotMargin);
		if (Wanted.Right != Current.Right || Wanted.Bottom != Current.Bottom || Wanted.Left != Current.Left || Wanted.Top != Current.Top)
		{
			ApplyWorkArea(Wanted);
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] work area (%d,%d)-(%d,%d) -> (%d,%d)-(%d,%d)",
				Current.Left, Current.Top, Current.Right, Current.Bottom, Wanted.Left, Wanted.Top, Wanted.Right, Wanted.Bottom);
		}
		KeepSlotsClear(Original);
#endif
	}

	void FManager::KeepSlotsClear(const FPlatformRect& Original)
	{
		// The slots work only while nothing covers them: Slate gives a press to the topmost window under it, and a modal
		// raises its parent (the main frame) above every share. A window maximized while the work area is grown (the
		// app maximizes a small offscreen main frame) or centred on it would cover them, so every other top-level
		// window is kept in the work area as it was before any share.
		const FVector2D AreaMin(Original.Left, Original.Top);
		const FVector2D AreaSize(Original.Right - Original.Left, Original.Bottom - Original.Top);
		for (const TSharedRef<SWindow>& Window : FSlateApplication::Get().GetTopLevelWindows())
		{
			if (IsHost(&Window.Get()) || !Window->IsRegularWindow() || Window->IsModalWindow() || !Window->GetNativeWindow().IsValid())
			{
				continue;
			}
			const FSlateRect Rect = Window->GetRectInScreen();
			const bool bCoversAShare = Shares.ContainsByPredicate([&Rect](const TSharedRef<FShare>& Share)
			{
				return Share->Host.IsValid() && FSlateRect::DoRectanglesIntersect(Rect, Share->Host->GetRectInScreen());
			});
			if (!bCoversAShare)
			{
				continue;
			}
			const FVector2D Size = FVector2D(Rect.GetSize()).ComponentMin(AreaSize);
			const FVector2D Position = FVector2D(Rect.GetTopLeft()).ComponentMax(AreaMin).ComponentMin(AreaMin + AreaSize - Size);
			Window->ReshapeWindow(FVector2f(Position), FVector2f(Size));
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] window '%ls' at (%.0f,%.0f) %.0fx%.0f covered a share; moved to (%.0f,%.0f) %.0fx%.0f",
				*Window->GetTitle().ToString(), Rect.Left, Rect.Top, Rect.GetSize().X, Rect.GetSize().Y, Position.X, Position.Y, Size.X, Size.Y);
		}
	}

	bool FManager::EnsureStream(FString& OutError)
	{
		if (Streamer.IsRunning())
		{
			return true;
		}
		if (!Streamer.Start(GPort, OutError) && GPort != 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] %ls; taking any free port", *OutError);
			Streamer.Start(0, OutError);
		}
		if (!Streamer.IsRunning())
		{
			return false;
		}
		StreamPortChanged.Broadcast();
		return true;
	}

	void FManager::EnsureRunning()
	{
		FString Error;
		EnsureStream(Error);
		InstallApplication();
		if (!Capture.IsRunning())
		{
			Capture.Start([this](const TSharedRef<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe>& Frame)
			{
				Streamer.Publish(Frame);
			});
		}
		if (!PreTickHandle.IsValid())
		{
			PreTickHandle = FSlateApplication::Get().OnPreTick().AddRaw(this, &FManager::OnPreTick);
		}
		if (!PostTickHandle.IsValid())
		{
			// Slate draws every window of a tick in one render command before the post tick, so a command queued here
			// runs after every window's back buffer callback of the tick, and before the engine frame ends.
			PostTickHandle = FSlateApplication::Get().OnPostTick().AddRaw(this, &FManager::OnPostTick);
		}
		if (!AssetClosedHandle.IsValid())
		{
			UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			AssetClosedHandle = Subsystem->OnAssetClosedInEditor().AddLambda([this](UObject* Asset, IAssetEditorInstance*)
			{
				for (const TSharedRef<FShare>& Share : Shares)
				{
					if (Share->Asset.Get() == Asset)
					{
						Share->bEditorClosed = true;
					}
				}
			});
		}
		if (!AssetsPreDeleteHandle.IsValid())
		{
			AssetsPreDeleteHandle = FEditorDelegates::OnAssetsPreDelete.AddLambda([this](const TArray<UObject*>& Objects)
			{
				for (const TSharedRef<FShare>& Share : Shares)
				{
					if (Objects.Contains(Share->Asset.Get()))
					{
						Share->bDeletePending = true;
					}
				}
			});
		}
		// A multicast delegate calls its newest binding first. Bound again after every open, so this runs before the
		// FEditorModeTools::Shutdown that the shared editor's mode tools bound while it opened: a Persona editor closed
		// after its mode tools shut down crashes in its destructor.
		FEditorDelegates::OnEditorPreExit.Remove(EditorPreExitHandle);
		EditorPreExitHandle = FEditorDelegates::OnEditorPreExit.AddLambda([this]()
		{
			CloseForQuit();
		});
	}

	void FManager::CloseForQuit()
	{
		bQuitting = true;
		if (Shares.Num() == 0 || !FSlateApplication::IsInitialized())
		{
			return;
		}
		// Closed while the editor is still whole, as in any tick. Slate destroys a closed editor's window on its next
		// tick and there is none after this; left to the engine's own teardown, a Persona editor's window is destroyed
		// after the last garbage collection and crashes (it does so for an asset editor opened the usual way too).
		Close(0, EClosedReason::EditorQuitting);
		FSlateApplication::Get().DestroyWindowsImmediately();
		Streamer.FlushClosedFrames(0.25);
	}

	bool FManager::IsHost(const SWindow* Window) const
	{
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (Share->Host.Get() == Window)
			{
				return true;
			}
		}
		return false;
	}

	FShare* FManager::FindShare(uint32 ShareId)
	{
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (Share->Id == ShareId)
			{
				return &Share.Get();
			}
		}
		return nullptr;
	}

	FShareInfo FManager::Describe(const FShare& Share) const
	{
		FShareInfo Info;
		Info.WindowId = Share.Id;
		Info.AssetPath = Share.AssetPath;
		Info.Title = Share.Title;
		Info.DpiScale = Share.DpiScale;
		if (Share.Host.IsValid())
		{
			const FVector2D Size = FVector2D(Share.Host->GetSizeInScreen());
			Info.Width = FMath::RoundToInt32(Size.X);
			Info.Height = FMath::RoundToInt32(Size.Y);
		}
		return Info;
	}

	TArray<FShareInfo> FManager::List() const
	{
		TArray<FShareInfo> Infos;
		for (const TSharedRef<FShare>& Share : Shares)
		{
			Infos.Add(Describe(Share.Get()));
		}
		return Infos;
	}

	void FManager::ResizeHost(FShare& Share, int32 Width, int32 Height, TOptional<float> DpiScale)
	{
		const FIntPoint Size(FMath::Clamp(Width, MinShareWidth, MaxShareExtent), FMath::Clamp(Height, MinShareHeight, MaxShareExtent));
		const FVector2D Current = FVector2D(Share.Host->GetSizeInScreen());
		if (FMath::RoundToInt32(Current.X) != Size.X || FMath::RoundToInt32(Current.Y) != Size.Y)
		{
			// The null window tells Slate, which makes the window's back buffer anew at that size for the next frame;
			// the capture takes each frame's size from the back buffer, so its copies follow.
			Share.Host->ReshapeWindow(Share.Host->GetPositionInScreen(), FVector2f(Size));
			// An open menu stays where it opened while what it hangs from moves with the new layout; close it, as
			// resizing a window under an open menu does on a desktop.
			for (const TWeakPtr<SWindow>& WeakPopup : Share.Popups)
			{
				const TSharedPtr<SWindow> Popup = WeakPopup.Pin();
				if (Popup.IsValid() && Popup->GetType() == EWindowType::Menu)
				{
					FSlateApplication::Get().DismissMenuByWidget(Popup->GetContent());
				}
			}
		}
		if (DpiScale.IsSet())
		{
			const float Scale = FMath::Clamp(DpiScale.GetValue(), MinDpiScale, MaxDpiScale);
			if (!FMath::IsNearlyEqual(Scale, Share.DpiScale))
			{
				Share.Host->SetDPIScaleFactor(Scale);
				Share.DpiScale = Scale;
			}
		}
		const FVector2D After = FVector2D(Share.Host->GetSizeInScreen());
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u resized from %.0fx%.0f to %.0fx%.0f (asked %dx%d), DPI %.2f",
			Share.Id, Current.X, Current.Y, After.X, After.Y, Width, Height, Share.Host->GetDPIScaleFactor());
	}

	bool FManager::Resize(uint32 ShareId, int32 Width, int32 Height, TOptional<float> DpiScale, FShareInfo& OutShare, FString& OutError)
	{
		FShare* Share = FindShare(ShareId);
		if (!Share || !Share->Host.IsValid())
		{
			OutError = FString::Printf(TEXT("No asset editor is open in a card as window %u; it may have closed."), ShareId);
			return false;
		}
		ResizeHost(*Share, Width, Height, DpiScale);
		OutShare = Describe(*Share);
		return true;
	}

	FShare* FManager::NewestShare()
	{
		return Shares.Num() > 0 ? &Shares.Last().Get() : nullptr;
	}

	bool FManager::Open(const FString& AssetPath, int32 Width, int32 Height, float DpiScale, FShareInfo& OutShare, FString& OutError)
	{
		if (bShutdown || IsQuitting() || !GEditor || !FSlateApplication::IsInitialized())
		{
			OutError = TEXT("Unreal Editor is not ready to open asset editors.");
			return false;
		}
		if (!FSlateApplication::Get().IsRenderingOffScreen())
		{
			OutError = TEXT("This Unreal Editor is on screen, so its asset editors open in its own windows, not in a card.");
			return false;
		}
		Width = FMath::Clamp(Width, MinShareWidth, MaxShareExtent);
		Height = FMath::Clamp(Height, MinShareHeight, MaxShareExtent);
		DpiScale = FMath::Clamp(FMath::IsFinite(DpiScale) ? DpiScale : 1.0f, MinDpiScale, MaxDpiScale);

		FString ObjectPath = AssetPath.TrimStartAndEnd();
		if (ObjectPath.IsEmpty())
		{
			OutError = TEXT("No asset was named to open.");
			return false;
		}
		if (!ObjectPath.Contains(TEXT(".")))
		{
			ObjectPath += TEXT(".") + FPackageName::GetShortName(ObjectPath);
		}
		UObject* Asset = FPackageName::IsValidObjectPath(ObjectPath) ? FSoftObjectPath(ObjectPath).TryLoad() : nullptr;
		if (!Asset)
		{
			OutError = FString::Printf(TEXT("No asset at %s in this project."), *AssetPath.TrimStartAndEnd());
			return false;
		}

		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (Share->Asset.Get() == Asset && Share->Host.IsValid())
			{
				ResizeHost(Share.Get(), Width, Height, DpiScale);
				OutShare = Describe(Share.Get());
				return true;
			}
		}
		if (Shares.Num() >= MaxShares)
		{
			OutError = FString::Printf(TEXT("%d asset editors are open in cards already. Close one to open %s."), MaxShares, *Asset->GetName());
			return false;
		}
		// A card reaches the window only through the stream, so a share it cannot reach is not opened. Once listening,
		// the stream runs until the editor quits, as it does after the last share closes, even if this open fails below.
		FString StreamError;
		if (!EnsureStream(StreamError))
		{
			OutError = FString::Printf(TEXT("Could not open %s in a card: the window stream could not listen on a port (%s)."),
				*Asset->GetName(), *StreamError);
			return false;
		}
		// An editor open elsewhere (the main window, a window of its own) is reopened in the shared window.
		if (Subsystem->FindEditorForAsset(Asset, false) && !CloseEditorsUnasked(*Subsystem, *Asset))
		{
			OutError = FString::Printf(TEXT("%s is open in another Unreal Editor window with changes that editor asks about before it "
				"closes, so it stays there and can't open in a card."), *Asset->GetName());
			return false;
		}

		int32 Slot = 0;
		while (Shares.ContainsByPredicate([Slot](const TSharedRef<FShare>& Share) { return Share->Slot == Slot; }))
		{
			++Slot;
		}

		EnsureWorkArea();
		TSharedRef<FShare> Share = MakeShared<FShare>();
		Share->Id = NextShareId++;
		Share->Slot = Slot;
		Share->AssetPath = ObjectPath;
		Share->Asset = Asset;
		Shares.Add(Share);
		EnsureWorkArea();

		const FVector2D Origin = SlotOrigin(Slot);
		TSharedRef<SWindow> Host = SNew(SWindow)
			.Type(EWindowType::Normal)
			.Title(FText::FromString(FString::Printf(TEXT("Shared: %s"), *Asset->GetName())))
			.ScreenPosition(FVector2f(Origin))
			.ClientSize(FVector2f(static_cast<float>(Width), static_cast<float>(Height)))
			.AutoCenter(EAutoCenter::None)
			.CreateTitleBar(false)
			.SizingRule(ESizingRule::FixedSize)
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.HasCloseButton(false)
			.SaneWindowPlacement(false)
			.AdjustInitialSizeAndPositionForDPIScale(false)
			.LayoutBorder(FMargin(0.0f))
			.UserResizeBorder(FMargin(0.0f))
			.bManualManageDPI(true);
		FSlateApplication::Get().AddWindow(Host);
		// Width x Height stay device pixels; the UI inside is laid out at that size divided by the scale. The scale
		// lives on the native window, which exists only once the window is added.
		Host->SetDPIScaleFactor(DpiScale);
		Share->DpiScale = DpiScale;
		Share->Host = Host;
		Host->GetOnWindowClosedEvent().AddLambda([WeakShare = TWeakPtr<FShare>(Share)](const TSharedRef<SWindow>&)
		{
			if (const TSharedPtr<FShare> Pinned = WeakShare.Pin())
			{
				Pinned->bHostClosed = true;
			}
		});

		Share->TabManager = MakeShared<FShareTabManager>(Host);
		Share->TabManager->OnIsTabSupported.AddLambda([WeakTabManager = TWeakPtr<FShareTabManager>(Share->TabManager)](FTabId TabId, bool& bOutIsSupported)
		{
			// Only a tab being opened: the global tab manager also asks while drawing attention to a live tab (opening a
			// level sequence asks for "LevelEditor", where Sequencer opens), and taking that would move the level editor.
			const TSharedPtr<FShareTabManager> Pinned = WeakTabManager.Pin();
			const bool bLive = FGlobalTabmanager::Get()->FindExistingLiveTab(TabId).IsValid();
			bOutIsSupported = Pinned.IsValid() && Pinned->bArmed && !bLive;
			if (Pinned.IsValid() && Pinned->bArmed && bLive)
			{
				Pinned->bRefusedLiveTab = true;
			}
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] proxy asked about tab %ls: %ls", *TabId.ToString(),
				bOutIsSupported ? TEXT("taken") : bLive ? TEXT("refused, a live tab") : TEXT("refused"));
		});

		// The proxy is a single global slot, held only for this synchronous call so nothing else can open into it.
		Share->TabManager->bArmed = true;
		FGlobalTabmanager::Get()->SetProxyTabManager(Share->TabManager);
		const double OpenStart = FPlatformTime::Seconds();
		bool bOpened = false;
		{
			// A modal an editor raises while it opens (the Material Editor's warning on a default material) comes before
			// any card can show it, and would hold this call and the editor's tick until someone answers. Slate cancels a
			// modal raised from an unattended script; one raised once the share is up goes to its card (AdoptModal).
			TGuardValue<bool> UnattendedWhileOpening(GIsRunningUnattendedScript, true);
			bOpened = Subsystem->OpenEditorForAsset(Asset, EToolkitMode::Standalone, nullptr, false);
		}
		FGlobalTabmanager::Get()->SetProxyTabManager(nullptr);
		Share->TabManager->bArmed = false;
		const double OpenSeconds = FPlatformTime::Seconds() - OpenStart;

		const TSharedPtr<SDockTab> MajorTab = Share->TabManager->OpenedTab.Pin();
		const TSharedPtr<SWindow> TabWindow = MajorTab.IsValid() ? MajorTab->GetParentWindow() : nullptr;
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[WindowShare] share %u: OpenEditorForAsset(%ls) returned %ls in %.2f s; proxy took a tab: %ls; tab in the shared window: %ls",
			Share->Id, *ObjectPath, bOpened ? TEXT("true") : TEXT("false"), OpenSeconds,
			MajorTab.IsValid() ? TEXT("yes") : TEXT("no"), TabWindow == Host ? TEXT("yes") : TEXT("no"));

		if (!bOpened || TabWindow != Host)
		{
			if (!bOpened)
			{
				OutError = FString::Printf(TEXT("Unreal Editor could not open an editor for %s."), *Asset->GetName());
			}
			else if (Share->TabManager->bRefusedLiveTab)
			{
				OutError = FString::Printf(TEXT("%s opens inside the level editor, which a card cannot show."), *Asset->GetName());
			}
			else
			{
				OutError = FString::Printf(TEXT("The editor for %s opened in a way a card cannot show."), *Asset->GetName());
			}
			Close(Share->Id, EClosedReason::Requested);
			return false;
		}

		Share->Title = MajorTab->GetTabLabel().ToString();
		if (Share->Title.IsEmpty())
		{
			Share->Title = Asset->GetName();
		}
		// Before the first plan: a frame of a share the streamer does not know as open is dropped.
		Streamer.OpenShare(Share->Id);
		EnsureRunning();
		Streamer.SetDefaultShare(Share->Id);
		OutShare = Describe(Share.Get());

		const FVector2D Position = FVector2D(Host->GetPositionInScreen());
		const FVector2D Size = FVector2D(Host->GetSizeInScreen());
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u: %ls in a window at (%.0f,%.0f) size %.0fx%.0f (asked %dx%d), DPI %.2f, stream port %d",
			Share->Id, *Asset->GetName(), Position.X, Position.Y, Size.X, Size.Y, Width, Height, Host->GetDPIScaleFactor(), Streamer.GetPort());
		return true;
	}

	void FManager::CloseShare(FShare& Share, EClosedReason Reason)
	{
		if (!Share.bEditorClosed && GEditor)
		{
			if (UObject* Asset = Share.Asset.Get())
			{
				if (UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
				{
					// The share goes whatever the editor answers (quitting, its window closed, an open that failed). A close a
					// client asks for that the editor declines does not get here (CloseOne).
					CloseEditorsUnasked(*Subsystem, *Asset);
				}
			}
		}
		if (Share.Host.IsValid() && !Share.bHostClosed)
		{
			Share.Host->RequestDestroyWindow();
		}
		Share.Host.Reset();
		Share.TabManager.Reset();
		// Before the closed frame: a client that reads it no longer finds the name published.
		ReleaseSharedOutput(Share);
		Streamer.MarkClosed(Share.Id, Reason);
	}

	void FManager::UpdateSharedOutput(FShare& Share, bool bWanted, double Now)
	{
		if (bWanted)
		{
			Share.SharedTextureWantedTime = Now;
		}
		const bool bCanPublish = GGpuComposite && FUnrealCanvasSharedTextureOutput::IsSupported() && !Capture.IsGpuCompositeUnsupported(Share.Id);
		const bool bInGrace = Share.SharedOutput.IsValid() && Now - Share.SharedTextureWantedTime < SharedTextureGraceSeconds;
		if (!bCanPublish || (!bWanted && !bInGrace))
		{
			ReleaseSharedOutput(Share);
			return;
		}
		if (!Share.SharedOutput.IsValid())
		{
			Share.SharedOutput = IdleOutputs.Num() > 0 ? IdleOutputs.Pop(EAllowShrinking::No) : MakeShared<FUnrealCanvasSharedTextureOutput, ESPMode::ThreadSafe>();
			// One name for the share's whole life, resizes included; share ids are never reused in a session.
			Share.SharedOutput->Start(FString::Printf(TEXT("%s.%u"), *FUnrealCanvasSharedTextureOutput::MakeProcessUniqueName(TEXT("UnrealCanvasWindow")), Share.Id));
		}
		Share.SharedOutput->Tick();
	}

	void FManager::ReleaseSharedOutput(FShare& Share)
	{
		if (!Share.SharedOutput.IsValid())
		{
			return;
		}
		Share.SharedOutput->Stop();
		IdleOutputs.Add(Share.SharedOutput.ToSharedRef());
		Share.SharedOutput.Reset();
	}

	void FManager::Close(uint32 ShareId, EClosedReason Reason)
	{
		TArray<TSharedRef<FShare>> ToClose;
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (ShareId == 0 || Share->Id == ShareId)
			{
				ToClose.Add(Share);
			}
		}
		for (const TSharedRef<FShare>& Share : ToClose)
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] closing share %u (%ls): %ls", Share->Id, *Share->AssetPath, LexToString(Reason));
			Shares.Remove(Share);
			CloseShare(Share.Get(), Reason);
		}
		Streamer.SetDefaultShare(Shares.Num() > 0 ? Shares.Last()->Id : 0);
		if (Shares.Num() == 0)
		{
			Capture.SetPlans({});
			UninstallApplication();
			CursorShareId = 0;
#if PLATFORM_WINDOWS || PLATFORM_LINUX
			if (OriginalWorkArea.IsSet() && FSlateApplication::IsInitialized() && FSlateApplication::Get().IsRenderingOffScreen())
			{
				ApplyWorkArea(OriginalWorkArea.GetValue());
			}
#endif
		}
	}

	bool FManager::CloseOne(uint32 ShareId, bool& bOutUnsaved, bool& bOutKept)
	{
		bOutUnsaved = false;
		bOutKept = false;
		FShare* Share = FindShare(ShareId);
		if (!Share)
		{
			return false;
		}
		UObject* Asset = Share->Asset.Get();
		bOutUnsaved = Asset && Asset->GetOutermost()->IsDirty();
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (Asset && Subsystem && !Share->bEditorClosed)
		{
			CloseEditorsUnasked(*Subsystem, *Asset);
			// This share's editor, not another editor of the asset: its major tab leaves the share's window as it closes.
			const TSharedPtr<SDockTab> EditorTab = Share->TabManager.IsValid() ? Share->TabManager->OpenedTab.Pin() : nullptr;
			if (EditorTab.IsValid() && Share->Host.IsValid() && EditorTab->GetParentWindow() == Share->Host)
			{
				// The window stays shared with the editor in it, so opening the asset in a card again shows those changes.
				// Taking the window down would take the editor and the changes with it.
				UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u (%ls) stays open: its editor asks about changes before it closes",
					ShareId, *Share->AssetPath);
				bOutKept = true;
				return false;
			}
			// The subsystem still lists the toolkit until it is destroyed; it is not asked to close twice.
			Share->bEditorClosed = true;
		}
		Close(ShareId, EClosedReason::Requested);
		return true;
	}

	void FManager::LogStatus()
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] stream %ls on port %d, %d client(s), %d share(s), input route %ls",
			Streamer.IsRunning() ? TEXT("running") : TEXT("stopped"), Streamer.GetPort(), Streamer.GetClientCount(), Shares.Num(),
			GInputRoute == 0 ? TEXT("Slate (Process*)") : TEXT("hit-test grid"));
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] platform application %ls; cursor over share %u, shape %d",
			Application.IsValid() ? TEXT("stood in for") : TEXT("not stood in for"), CursorShareId,
			Application.IsValid() ? static_cast<int32>(Application->GetCursorType()) : -1);
		const FUnrealCanvasWindowCapture::FStats Stats = Capture.GetStats();
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[WindowShare] editor frame %.1f ms avg; copies %llu (%.3f ms each on the render thread), conversions %llu (%.2f ms each), composites %llu (%.2f ms each), skipped %llu, stalled-copy submits %llu",
			AverageFrameMs, Stats.Copies, Stats.Copies ? Stats.CopyMs / Stats.Copies : 0.0, Stats.Conversions,
			Stats.Conversions ? Stats.ConvertMs / Stats.Conversions : 0.0, Stats.Composites,
			Stats.Composites ? Stats.CompositeMs / Stats.Composites : 0.0, Stats.Skipped, Stats.StallSubmits);
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] GPU path %ls (shared textures %ls): layer copies %llu, composites %llu, published %llu%ls",
			GGpuComposite ? TEXT("on") : TEXT("off"), FUnrealCanvasSharedTextureOutput::IsSupported() ? TEXT("supported") : TEXT("not supported by this RHI"),
			Stats.GpuCopies, Stats.GpuComposites, Stats.GpuPublishes, bInNestedTick ? TEXT("; in a nested Slate tick, publishing paused") : TEXT(""));
		for (const TSharedRef<FShare>& Share : Shares)
		{
			uint32 FrameId = 0;
			const TSharedPtr<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Frame = Streamer.GetLatestFrame(Share->Id, FrameId);
			const FVector2D Position = Share->Host.IsValid() ? FVector2D(Share->Host->GetPositionInScreen()) : FVector2D::ZeroVector;
			const FVector2D Size = Share->Host.IsValid() ? FVector2D(Share->Host->GetSizeInScreen()) : FVector2D::ZeroVector;
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare]   share %u: %ls, window (%.0f,%.0f) %.0fx%.0f active %ls, frame %u (%dx%d, %d layers), popups %d, applied seq %u",
				Share->Id, *Share->AssetPath, Position.X, Position.Y, Size.X, Size.Y,
				Share->Host.IsValid() && Share->Host->IsActive() ? TEXT("yes") : TEXT("no"),
				FrameId, Frame.IsValid() ? Frame->Width : 0, Frame.IsValid() ? Frame->Height : 0, Frame.IsValid() ? Frame->Layers : 0,
				Share->Popups.Num(), Share->AppliedSeq);
			FUnrealCanvasWindowShareDemand Demand;
			const bool bWanted = Streamer.GetShareDemand(Share->Id, Demand);
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare]     clients %ls, pixel rate %d, shared texture %ls; output %ls%ls",
				bWanted ? TEXT("watching") : TEXT("none"), Demand.MaxPixelFps, Demand.bSharedTexture ? TEXT("wanted") : TEXT("not wanted"),
				Share->SharedOutput.IsValid() ? *Share->SharedOutput->Describe() : TEXT("none"),
				Capture.IsGpuCompositeUnsupported(Share->Id) ? TEXT(" (a window's back buffer is float: the GPU path cannot composite it)") : TEXT(""));
		}
		TArray<TSharedRef<SWindow>> Ordered;
		FSlateApplication::Get().GetAllVisibleWindowsOrdered(Ordered);
		for (const TSharedRef<SWindow>& Window : Ordered)
		{
			const FVector2D Position = FVector2D(Window->GetPositionInScreen());
			const FVector2D Size = FVector2D(Window->GetSizeInScreen());
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare]   window '%ls' type %d at (%.0f,%.0f) %.0fx%.0f active %ls modal %ls opacity %.2f",
				*Window->GetTitle().ToString(), static_cast<int32>(Window->GetType()), Position.X, Position.Y, Size.X, Size.Y,
				Window->IsActive() ? TEXT("yes") : TEXT("no"), Window->IsModalWindow() ? TEXT("yes") : TEXT("no"), Window->GetOpacity());
		}
	}

	void FManager::RequestShot(uint32 ShareId, const FString& Path)
	{
		FShare* Share = ShareId == 0 ? NewestShare() : FindShare(ShareId);
		if (!Share)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] no share %u", ShareId);
			return;
		}
		Streamer.GetLatestFrame(Share->Id, Share->ShotAfterFrameId);
		Share->PendingShots.Add(Path);
	}

	void FManager::RequestGpuShot(uint32 ShareId, const FString& Path)
	{
		FShare* Share = ShareId == 0 ? NewestShare() : FindShare(ShareId);
		if (!Share)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] no share %u", ShareId);
			return;
		}
		++Share->PendingGpuShots;
		Capture.RequestGpuShot(Share->Id, Path);
	}

	void FManager::SetHidden(uint32 ShareId, bool bHidden)
	{
		FShare* Share = ShareId == 0 ? NewestShare() : FindShare(ShareId);
		if (!Share || !Share->Host.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] no share %u", ShareId);
			return;
		}
		if (bHidden)
		{
			Share->Host->HideWindow();
		}
		else
		{
			Share->Host->ShowWindow();
		}
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u window %ls; IsVisible %ls", Share->Id, bHidden ? TEXT("hidden") : TEXT("shown"),
			Share->Host->IsVisible() ? TEXT("yes") : TEXT("no"));
	}

	void FManager::WriteShots()
	{
		for (const FUnrealCanvasWindowCapture::FGpuShot& Shot : Capture.TakeGpuShots())
		{
			if (FShare* Share = FindShare(Shot.ShareId))
			{
				Share->PendingGpuShots = FMath::Max(0, Share->PendingGpuShots - 1);
			}
			IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			const TSharedPtr<IImageWrapper> Png = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
			const bool bSaved = Shot.Pixels.Num() > 0 && Png.IsValid()
				&& Png->SetRaw(Shot.Pixels.GetData(), Shot.Pixels.Num() * sizeof(FColor), Shot.Size.X, Shot.Size.Y, ERGBFormat::BGRA, 8)
				&& FFileHelper::SaveArrayToFile(Png->GetCompressed(), *Shot.Path);
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u GPU composite (%dx%d) %ls %ls", Shot.ShareId, Shot.Size.X, Shot.Size.Y,
				bSaved ? TEXT("written to") : TEXT("NOT written to"), *Shot.Path);
		}

		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (Share->PendingShots.Num() == 0)
			{
				continue;
			}
			uint32 FrameId = 0;
			const TSharedPtr<FUnrealCanvasWindowFrame, ESPMode::ThreadSafe> Frame = Streamer.GetLatestFrame(Share->Id, FrameId);
			// The next frame, so a shot asked for after an input shows it; a still window publishes none, so a shot
			// also takes the current frame after a second.
			if (!Frame.IsValid() || (FrameId == Share->ShotAfterFrameId && FPlatformTime::Seconds() - Frame->PublishTime < 1.0))
			{
				continue;
			}
			IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			const TSharedPtr<IImageWrapper> Png = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
			if (Png.IsValid() && Png->SetRaw(Frame->Rgba.GetData(), Frame->Rgba.Num(), Frame->Width, Frame->Height, ERGBFormat::RGBA, 8))
			{
				const TArray64<uint8> Data = Png->GetCompressed();
				for (const FString& Path : Share->PendingShots)
				{
					const bool bSaved = FFileHelper::SaveArrayToFile(Data, *Path);
					UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u frame %u (%dx%d, %d layers) %ls %ls",
						Share->Id, FrameId, Frame->Width, Frame->Height, Frame->Layers, bSaved ? TEXT("written to") : TEXT("NOT written to"), *Path);
				}
			}
			Share->PendingShots.Reset();
		}
	}

	FWidgetPath FManager::PathInShare(const FShare& Share, const FVector2D& Screen) const
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		TSharedPtr<SWindow> Target = Share.Host;
		for (int32 Index = Share.Popups.Num() - 1; Index >= 0; --Index)
		{
			const TSharedPtr<SWindow> Popup = Share.Popups[Index].Pin();
			if (Popup.IsValid() && Popup->GetRectInScreen().ContainsPoint(FVector2f(Screen)) && Popup->AcceptsInput())
			{
				Target = Popup;
				break;
			}
		}
		if (!Target.IsValid())
		{
			return FWidgetPath();
		}
		return FWidgetPath(Target->GetHittestGrid().GetBubblePath(FVector2f(Screen),Slate.GetCursorRadius(), false, Slate.GetUserIndexForMouse()));
	}

	void FManager::ActivateUnder(const FVector2D& Screen, const FWidgetPath& SlatePath)
	{
#if PLATFORM_WINDOWS || PLATFORM_LINUX
		if (!GActivateOnPress || !SlatePath.IsValid())
		{
			return;
		}
		// The top-level window, as an OS activates the frame a click lands in, not the child window.
		TSharedPtr<SWindow> Window = SlatePath.GetWindow();
		if (!Window->IsRegularWindow() || Window->IsActive())
		{
			return;
		}
		FNullApplication* NullApp = FNullApplication::CreateNullApplication();
		if (const TSharedPtr<FNullWindow> NullWindow = NullApp->FindWindowByPtr(Window->GetNativeWindow().Get()))
		{
			NullApp->ActivateWindow(NullWindow);
			if (GLogInput)
			{
				UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] activated '%ls' for a press at (%.0f,%.0f)", *Window->GetTitle().ToString(), Screen.X, Screen.Y);
			}
		}
#endif
	}

	void FManager::ApplyPointer(FShare& Share, const FWindowInput& Input)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const FVector2D Screen = FVector2D(Share.Host->GetPositionInScreen()) + FVector2D(Input.X, Input.Y);
		const FVector2D Last = Share.LastScreenPosition.IsZero() ? Screen : Share.LastScreenPosition;
		const FVector2f ScreenF(Screen);
		const FVector2f LastF(Last);
		const FModifierKeysState Modifiers = ToModifierKeys(Input.Modifiers);
		const uint32 User = Slate.GetUserIndexForMouse();
		const uint32 Pointer = FSlateApplication::CursorPointerIndex;
		const FKey Button = ToMouseButton(Input.Button);
		const bool bSlateRoute = GInputRoute == 0;

		Slate.SetCursorPos(Screen);
		Share.LastScreenPosition = Screen;

		switch (Input.Kind)
		{
		case EInputKind::MouseMove:
		{
			const FPointerEvent Event(User, Pointer, ScreenF, LastF, Share.PressedButtons, EKeys::Invalid, 0.0f, Modifiers);
			if (bSlateRoute || Slate.HasAnyMouseCaptor())
			{
				Slate.ProcessMouseMoveEvent(Event);
			}
			else
			{
				Slate.RoutePointerMoveEvent(PathInShare(Share, Screen), Event, false);
			}
			break;
		}
		case EInputKind::MouseDown:
		case EInputKind::MouseDoubleClick:
		{
			Share.PressedButtons.Add(Button);
			const FPointerEvent Event(User, Pointer, ScreenF, LastF, Share.PressedButtons, Button, 0.0f, Modifiers);
			const FWidgetPath SlatePath = Slate.LocateWindowUnderMouse(ScreenF,Slate.GetInteractiveTopLevelWindows(), false, User);
			const FWidgetPath GridPath = PathInShare(Share, Screen);
			if (GLogInput)
			{
				UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u %ls %ls at (%.0f,%.0f) frame (%.0f,%.0f): Slate finds %ls; the grid finds %ls",
					Share.Id, *Button.ToString(), Input.Kind == EInputKind::MouseDown ? TEXT("down") : TEXT("double click"),
					Screen.X, Screen.Y, Input.X, Input.Y, *DescribePath(SlatePath), *DescribePath(GridPath));
			}
			ActivateUnder(Screen, SlatePath);
			if (bSlateRoute)
			{
				const TSharedPtr<FGenericWindow> NativeWindow = Share.Host->GetNativeWindow();
				if (Input.Kind == EInputKind::MouseDown)
				{
					Slate.ProcessMouseButtonDownEvent(NativeWindow, Event);
				}
				else
				{
					Slate.ProcessMouseButtonDoubleClickEvent(NativeWindow, Event);
				}
			}
			else if (Input.Kind == EInputKind::MouseDown)
			{
				Slate.RoutePointerDownEvent(PathInShare(Share, Screen), Event);
			}
			else
			{
				Slate.RoutePointerDoubleClickEvent(PathInShare(Share, Screen), Event);
			}
			break;
		}
		case EInputKind::MouseUp:
		{
			Share.PressedButtons.Remove(Button);
			const FPointerEvent Event(User, Pointer, ScreenF, LastF, Share.PressedButtons, Button, 0.0f, Modifiers);
			if (bSlateRoute || Slate.HasAnyMouseCaptor())
			{
				Slate.ProcessMouseButtonUpEvent(Event);
			}
			else
			{
				Slate.RoutePointerUpEvent(PathInShare(Share, Screen), Event);
			}
			break;
		}
		case EInputKind::MouseWheel:
		{
			const FPointerEvent Event(User, Pointer, ScreenF, ScreenF, Share.PressedButtons, EKeys::Invalid, Input.WheelDelta, Modifiers);
			if (bSlateRoute)
			{
				Slate.ProcessMouseWheelOrGestureEvent(Event, nullptr);
			}
			else
			{
				Slate.RouteMouseWheelOrGestureEvent(PathInShare(Share, Screen), Event, nullptr);
			}
			break;
		}
		default:
			break;
		}

		// An OS asks for the cursor shape whenever the pointer moves (WM_SETCURSOR); the null application never does, so
		// Slate would only ask while something has mouse capture. Slate answers on its next tick.
		CursorShareId = Share.Id;
		Slate.OnCursorSet();
	}

	void FManager::ApplyKey(FShare& Share, const FWindowInput& Input)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const FModifierKeysState Modifiers = ToModifierKeys(Input.Modifiers);
		const uint32 User = Slate.GetUserIndexForKeyboard();
		if (Input.Kind == EInputKind::Char)
		{
			Slate.ProcessKeyCharEvent(FCharacterEvent(static_cast<TCHAR>(Input.Character), Modifiers, User, false));
			return;
		}
		const FKey Key = KeyFromCode(Input.Code);
		if (!Key.IsValid())
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] no key for code '%ls'", *Input.Code);
			return;
		}
		const uint32* KeyCode = nullptr;
		const uint32* CharCode = nullptr;
		FInputKeyManager::Get().GetCodesFromKey(Key, KeyCode, CharCode);
		const FKeyEvent Event(Key, Modifiers, User, Input.bRepeat, CharCode ? *CharCode : 0, KeyCode ? *KeyCode : 0);
		const bool bHandled = Input.Kind == EInputKind::KeyDown ? Slate.ProcessKeyDownEvent(Event) : Slate.ProcessKeyUpEvent(Event);
		if (GLogInput && Input.Kind == EInputKind::KeyDown)
		{
			const TSharedPtr<SWidget> Focused = Slate.GetKeyboardFocusedWidget();
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u key %ls (%ls%ls%ls) %ls; keyboard focus %ls", Share.Id, *Key.ToString(),
				Modifiers.IsControlDown() ? TEXT("ctrl ") : TEXT(""), Modifiers.IsShiftDown() ? TEXT("shift ") : TEXT(""),
				Modifiers.IsAltDown() ? TEXT("alt") : TEXT(""), bHandled ? TEXT("handled") : TEXT("not handled"),
				Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("none"));
		}
	}

	void FManager::ApplyInput(FShare& Share, const FWindowInput& Input)
	{
		if (!Share.Host.IsValid())
		{
			return;
		}
		// Recorded before Slate gets it: an input that opens a modal returns only when the modal closes, and the frames
		// drawn meanwhile (by the modal's own loop) already show it.
		Share.AppliedSeq = Input.Seq;
		Share.AppliedTime = FPlatformTime::Seconds();
		Share.LastInputTime = Share.AppliedTime;
		LastAnyInputTime = Share.AppliedTime;
		if (Application.IsValid())
		{
			Application->SetModifierKeys(ToModifierKeys(Input.Modifiers));
		}
		switch (Input.Kind)
		{
		case EInputKind::KeyDown:
		case EInputKind::KeyUp:
		case EInputKind::Char:
			ApplyKey(Share, Input);
			break;
		default:
			ApplyPointer(Share, Input);
			break;
		}
	}

	void FManager::AdoptModal()
	{
		// A modal opens centred on whatever window parents it, often the main frame, out of every shared window's
		// picture. The one the user is working in (its last input) gets it, centred on its window.
		const TSharedPtr<SWindow> Modal = FSlateApplication::Get().GetActiveModalWindow();
		if (!Modal.IsValid() || Modal == AdoptedModal.Pin())
		{
			return;
		}
		FShare* Target = nullptr;
		for (const TSharedRef<FShare>& Share : Shares)
		{
			if (Share->Host.IsValid() && (!Target || Share->LastInputTime > Target->LastInputTime))
			{
				Target = &Share.Get();
			}
		}
		if (!Target || FPlatformTime::Seconds() - Target->LastInputTime > 10.0)
		{
			return;
		}
		AdoptedModal = Modal;
		const FVector2D HostPosition = FVector2D(Target->Host->GetPositionInScreen());
		const FVector2D HostSize = FVector2D(Target->Host->GetSizeInScreen());
		const FVector2D ModalSize = FVector2D(Modal->GetSizeInScreen());
		const FVector2D Position = HostPosition + ((HostSize - ModalSize) * 0.5).ComponentMax(FVector2D::ZeroVector);
		const FVector2D Before = FVector2D(Modal->GetPositionInScreen());
		Modal->MoveWindowTo(FVector2f(Position));
		UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] modal '%ls' %.0fx%.0f moved from (%.0f,%.0f) to (%.0f,%.0f) over share %u",
			*Modal->GetTitle().ToString(), ModalSize.X, ModalSize.Y, Before.X, Before.Y, Position.X, Position.Y, Target->Id);
	}

	uint64 FManager::SerialOf(const TSharedRef<SWindow>& Window)
	{
		FWindowSerial& Entry = WindowSerials.FindOrAdd(&Window.Get());
		// A window made at the address of one that went is another window.
		if (Entry.Serial == 0 || !Entry.Window.HasSameObject(&Window.Get()))
		{
			Entry.Window = Window;
			Entry.Serial = NextWindowSerial++;
		}
		Entry.PlanCount = PlanCount;
		return Entry.Serial;
	}

	void FManager::BuildPlans()
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		// A window left out of the last plan (gone, or hidden, as a tooltip window is between tooltips) gets a new serial
		// when it is planned again, so no copy of it from before reaches a frame.
		++PlanCount;
		for (auto It = WindowSerials.CreateIterator(); It; ++It)
		{
			if (It.Value().PlanCount + 1 < PlanCount)
			{
				It.RemoveCurrent();
			}
		}
		TArray<TSharedRef<SWindow>> Ordered;
		Slate.GetAllVisibleWindowsOrdered(Ordered);

		// Slate's window order is not the stacking a screen shows for two kinds of window: a modal is drawn over
		// everything though it is a child of whatever window parented it (often the main frame, below the shared window
		// in that order), and tooltips stay topmost. Both go on top, in that order.
		TSet<const SWindow*> OnTop;
		TArray<TSharedRef<SWindow>> TopWindows;
		if (const TSharedPtr<SWindow> Modal = Slate.GetActiveModalWindow())
		{
			TArray<TSharedRef<SWindow>> Pending = {Modal.ToSharedRef()};
			while (Pending.Num() > 0)
			{
				const TSharedRef<SWindow> Window = Pending.Pop(EAllowShrinking::No);
				if (Window->IsVisible())
				{
					TopWindows.Add(Window);
					Pending.Append(Window->GetChildWindows());
				}
			}
		}
		for (const TSharedRef<SWindow>& Window : Ordered)
		{
			if (Window->GetType() == EWindowType::ToolTip && !TopWindows.Contains(Window))
			{
				TopWindows.Add(Window);
			}
		}
		for (const TSharedRef<SWindow>& Window : TopWindows)
		{
			OnTop.Add(&Window.Get());
		}

		// The engine frame cannot end inside a modal loop or a slow task, so no capture takes a frame until it does.
		const bool bPublishPaused = bInNestedTick || Slate.GetActiveModalWindow().IsValid();
		const double Now = FPlatformTime::Seconds();
		bAnyGpuComposite = false;

		TArray<FUnrealCanvasWindowCapture::FPlan> Plans;
		for (const TSharedRef<FShare>& Share : Shares)
		{
			Share->Popups.Reset();
			if (!Share->Host.IsValid())
			{
				continue;
			}

			FUnrealCanvasWindowShareDemand Demand;
			const bool bWanted = Streamer.GetShareDemand(Share->Id, Demand);
			UpdateSharedOutput(Share.Get(), bWanted && Demand.bSharedTexture, Now);
			const FVector2D HostSize = FVector2D(Share->Host->GetSizeInScreen());
			FUnrealCanvasWindowShareState State;
			State.Width = FMath::RoundToInt32(HostSize.X);
			State.Height = FMath::RoundToInt32(HostSize.Y);
			State.DpiScale = Share->DpiScale;
			State.Cursor = GetCursorShape(Share.Get());
			if (Share->SharedOutput.IsValid() && Share->SharedOutput->IsPublishing())
			{
				State.SharedTextureName = Share->SharedOutput->GetUniqueName();
				State.bSharedTexturePaused = bPublishPaused;
			}
			Streamer.SetShareState(Share->Id, State);

			const int32 HostIndex = Ordered.IndexOfByKey(Share->Host.ToSharedRef());
			if (HostIndex == INDEX_NONE)
			{
				continue;
			}
			const FVector2D HostPosition = FVector2D(Share->Host->GetPositionInScreen());
			const FSlateRect HostRect = Share->Host->GetRectInScreen();
			FUnrealCanvasWindowCapture::FPlan Plan;
			Plan.ShareId = Share->Id;
			Plan.Seq = PlanCount;
			Plan.AppliedSeq = Share->AppliedSeq;
			Plan.AppliedTime = Share->AppliedTime;
			Plan.Cursor = State.Cursor;
			Plan.Layers.Add({Share->Host.Get(), FIntPoint::ZeroValue, 1.0f, SerialOf(Share->Host.ToSharedRef())});
			auto AddLayer = [&Plan, &Share, &HostRect, &HostPosition, this](const TSharedRef<SWindow>& Window)
			{
				if (IsHost(&Window.Get()) || !FSlateRect::DoRectanglesIntersect(HostRect, Window->GetRectInScreen()))
				{
					return;
				}
				const FVector2D Offset = FVector2D(Window->GetPositionInScreen()) - HostPosition;
				Plan.Layers.Add({&Window.Get(), FIntPoint(FMath::RoundToInt32(Offset.X), FMath::RoundToInt32(Offset.Y)), Window->GetOpacity(),
					SerialOf(Window)});
				Share->Popups.Add(Window);
			};
			for (int32 Index = HostIndex + 1; Index < Ordered.Num(); ++Index)
			{
				if (!OnTop.Contains(&Ordered[Index].Get()))
				{
					AddLayer(Ordered[Index]);
				}
			}
			for (const TSharedRef<SWindow>& Window : TopWindows)
			{
				AddLayer(Window);
			}
			const bool bShotPending = Share->PendingShots.Num() > 0;
			Plan.bActive = GAlwaysCapture || bShotPending || Share->PendingGpuShots > 0 || bWanted;
			// A client that never sent Configure wants every frame, so the readback is paced only when every client
			// watching asked for less.
			const bool bPaced = Demand.MaxPixelFps > 0 && Demand.MaxPixelFps < EveryFramePixelFps;
			const bool bPacedDue = bPaced && Now >= Share->NextReadbackTime;
			Plan.bReadback = GAlwaysCapture || bShotPending || Demand.MaxPixelFps == EveryFramePixelFps || bPacedDue;
			if (bPacedDue)
			{
				Share->NextReadbackTime = NextPixelsDueTime(Share->NextReadbackTime, Now, Demand.MaxPixelFps);
			}
			Plan.SharedOutput = Share->SharedOutput;
			Plan.bGpuComposite = Share->SharedOutput.IsValid() || Share->PendingGpuShots > 0;
			Plan.bPublishPaused = bPublishPaused;
			bAnyGpuComposite |= Plan.bActive && Plan.bGpuComposite;
			Plans.Add(MoveTemp(Plan));
		}
		Capture.SetPlans(MoveTemp(Plans));
	}

	void FManager::OnPreTick(float DeltaTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::WindowSharePreTick);
		const double FrameMs = DeltaTime * 1000.0;
		AverageFrameMs = AverageFrameMs > 0.0 ? AverageFrameMs * 0.9 + FrameMs * 0.1 : FrameMs;
		bInNestedTick = GFrameCounter == LastPreTickFrameCounter;
		LastPreTickFrameCounter = GFrameCounter;
		EnsureWorkArea();

		TArray<FWindowInput> Inputs;
		Streamer.DrainInput(Inputs);
		for (const FWindowInput& Input : Inputs)
		{
			if (FShare* Share = FindShare(Input.ShareId))
			{
				ApplyInput(*Share, Input);
			}
		}

		if (Application.IsValid() && LastAnyInputTime > 0.0 && FPlatformTime::Seconds() - LastAnyInputTime > ModifierHoldSeconds)
		{
			Application->SetModifierKeys(FModifierKeysState());
		}

		TArray<TPair<uint32, EClosedReason>> Ended;
		for (const TSharedRef<FShare>& Share : Shares)
		{
			const bool bAssetGone = !Share->Asset.IsValid();
			if (!Share->bEditorClosed && !Share->bHostClosed && !bAssetGone)
			{
				continue;
			}
			EClosedReason Reason = EClosedReason::WindowClosed;
			if (IsQuitting())
			{
				Reason = EClosedReason::EditorQuitting;
			}
			else if (bAssetGone || Share->bDeletePending)
			{
				Reason = EClosedReason::AssetDeleted;
			}
			else if (Share->bEditorClosed)
			{
				Reason = EClosedReason::EditorClosed;
			}
			Ended.Emplace(Share->Id, Reason);
		}
		for (const TPair<uint32, EClosedReason>& End : Ended)
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] share %u ended: %ls", End.Key, LexToString(End.Value));
			Close(End.Key, End.Value);
		}
		// A delete the user cancelled leaves its flag; the delete confirmation is itself a modal, so not while one is up.
		if (!FSlateApplication::Get().GetActiveModalWindow().IsValid())
		{
			for (const TSharedRef<FShare>& Share : Shares)
			{
				Share->bDeletePending = false;
			}
		}

		AdoptModal();
		BuildPlans();
		WriteShots();

		// While a modal runs, tools that wait for the engine tick (MCP calls, console commands) cannot ask.
		if (GLogInput && FSlateApplication::Get().GetActiveModalWindow().IsValid() && FPlatformTime::Seconds() - LastModalLogTime > 1.0)
		{
			LastModalLogTime = FPlatformTime::Seconds();
			const FUnrealCanvasWindowCapture::FStats Stats = Capture.GetStats();
			FString Layers;
			for (const TSharedRef<FShare>& Share : Shares)
			{
				Layers += FString::Printf(TEXT(" share %u:"), Share->Id);
				for (const TWeakPtr<SWindow>& Popup : Share->Popups)
				{
					const TSharedPtr<SWindow> Pinned = Popup.Pin();
					Layers += FString::Printf(TEXT(" '%s'"), Pinned.IsValid() ? *Pinned->GetTitle().ToString() : TEXT("gone"));
				}
				Layers += Streamer.IsShareWanted(Share->Id) ? TEXT(" (wanted)") : TEXT(" (not wanted)");
			}
			UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] in a modal: copies %llu, conversions %llu, composites %llu, skipped %llu;%ls; last composite %ls",
				Stats.Copies, Stats.Conversions, Stats.Composites, Stats.Skipped, *Layers, *Capture.GetLastLayerReport());
		}
	}

	void FManager::OnPostTick(float DeltaTime)
	{
		if (bAnyGpuComposite)
		{
			Capture.CompositeGpu();
		}
	}

	bool OpenShare(const FString& AssetPath, int32 Width, int32 Height, float DpiScale, FShareInfo& OutShare, FString& OutError)
	{
		return FManager::Get().Open(AssetPath, Width, Height, DpiScale, OutShare, OutError);
	}

	bool ResizeShare(uint32 WindowId, int32 Width, int32 Height, TOptional<float> DpiScale, FShareInfo& OutShare, FString& OutError)
	{
		return FManager::Get().Resize(WindowId, Width, Height, DpiScale, OutShare, OutError);
	}

	bool CloseShare(uint32 WindowId, bool& bOutUnsaved, bool& bOutKept)
	{
		return FManager::Get().CloseOne(WindowId, bOutUnsaved, bOutKept);
	}

	TArray<FShareInfo> ListShares()
	{
		return FManager::Get().List();
	}

	int32 GetStreamPort()
	{
		return FManager::Get().GetStreamPort();
	}

	FSimpleMulticastDelegate& OnStreamPortChanged()
	{
		return FManager::Get().OnStreamPortChanged();
	}

	static FAutoConsoleCommand GOpenCommand(
		TEXT("UnrealCanvas.WindowShare.Open"),
		TEXT("Opens an asset's editor in a window of its own, streamed with its popups on UnrealCanvas.WindowShare.Port. "
			 "Arguments: <AssetPath> <Width> <Height> [DpiScale]. Offscreen editors (-RenderOffscreen) only."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() < 1)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "usage: UnrealCanvas.WindowShare.Open <AssetPath> [Width] [Height] [DpiScale]");
				return;
			}
			const int32 Width = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1280;
			const int32 Height = Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 800;
			const float DpiScale = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 1.0f;
			FShareInfo Share;
			FString Error;
			if (OpenShare(Args[0], Width, Height, DpiScale, Share, Error))
			{
				UE_LOGF(LogUnrealCanvasBridge, Log, "[WindowShare] opened share %u (%ls, %dx%d) on port %d", Share.WindowId, *Share.Title,
					Share.Width, Share.Height, GetStreamPort());
			}
			else
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] could not share %ls: %ls", *Args[0], *Error);
			}
		}));

	static FAutoConsoleCommand GResizeCommand(
		TEXT("UnrealCanvas.WindowShare.Resize"),
		TEXT("Resizes a shared window. Arguments: <ShareId (0: the newest)> <Width> <Height> [DpiScale]."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() < 3)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "usage: UnrealCanvas.WindowShare.Resize <ShareId> <Width> <Height> [DpiScale]");
				return;
			}
			uint32 WindowId = static_cast<uint32>(FCString::Atoi(*Args[0]));
			if (WindowId == 0)
			{
				const TArray<FShareInfo> Shares = ListShares();
				WindowId = Shares.Num() > 0 ? Shares.Last().WindowId : 0;
			}
			TOptional<float> DpiScale;
			if (Args.Num() > 3)
			{
				DpiScale = FCString::Atof(*Args[3]);
			}
			FShareInfo Share;
			FString Error;
			if (!ResizeShare(WindowId, FCString::Atoi(*Args[1]), FCString::Atoi(*Args[2]), DpiScale, Share, Error))
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[WindowShare] could not resize share %u: %ls", WindowId, *Error);
			}
		}));

	static FAutoConsoleCommand GCloseCommand(
		TEXT("UnrealCanvas.WindowShare.Close"),
		TEXT("Closes a shared window and its editor, as CloseSharedWindow does: one that asks about changes before closing stays "
			 "open. Argument: the share id, or all; the newest share without one."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			FManager& Manager = FManager::Get();
			if (Args.Num() > 0 && Args[0] == TEXT("all"))
			{
				TArray<uint32> ShareIds;
				for (const FShareInfo& Share : Manager.List())
				{
					ShareIds.Add(Share.WindowId);
				}
				Manager.CloseEach(ShareIds);
				return;
			}
			if (Args.Num() > 0)
			{
				const uint32 ShareId = static_cast<uint32>(FCString::Atoi(*Args[0]));
				if (ShareId != 0)
				{
					Manager.CloseEach({ShareId});
				}
				return;
			}
			Manager.CloseEach({0u});
		}));

	static FAutoConsoleCommand GStatusCommand(
		TEXT("UnrealCanvas.WindowShare.Status"),
		TEXT("Logs the window stream's port, the shares and every visible window."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			FManager::Get().LogStatus();
		}));

	static FAutoConsoleCommand GHideCommand(
		TEXT("UnrealCanvas.WindowShare.Hide"),
		TEXT("Hides or shows a share's window, to see whether a hidden window still costs a paint offscreen. "
			 "Arguments: <ShareId (0: the newest)> <1 hide | 0 show>."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			FManager::Get().SetHidden(Args.Num() > 0 ? static_cast<uint32>(FCString::Atoi(*Args[0])) : 0,
				Args.Num() < 2 || FCString::Atoi(*Args[1]) != 0);
		}));

	static FAutoConsoleCommand GShotCommand(
		TEXT("UnrealCanvas.WindowShare.Shot"),
		TEXT("Writes a share's next frame to a PNG. Arguments: <ShareId (0: the newest)> <File.png>."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() < 2)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "usage: UnrealCanvas.WindowShare.Shot <ShareId> <File.png>");
				return;
			}
			FManager::Get().RequestShot(static_cast<uint32>(FCString::Atoi(*Args[0])), Args[1]);
		}));

	static FAutoConsoleCommand GShotGpuCommand(
		TEXT("UnrealCanvas.WindowShare.ShotGpu"),
		TEXT("Writes a share's next GPU composite, what its SharedMemoryMedia output publishes, to a PNG, to compare with Shot. "
			 "Arguments: <ShareId (0: the newest)> <File.png>."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() < 2)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "usage: UnrealCanvas.WindowShare.ShotGpu <ShareId> <File.png>");
				return;
			}
			FManager::Get().RequestGpuShot(static_cast<uint32>(FCString::Atoi(*Args[0])), Args[1]);
		}));
}
