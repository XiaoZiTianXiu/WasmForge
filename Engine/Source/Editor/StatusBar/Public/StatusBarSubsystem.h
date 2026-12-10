// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "Delegates/DelegateCombinations.h"
#include "EditorSubsystem.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GlobalStatusBarExtension.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "WidgetDrawerConfig.h"
#include "Styling/SlateColor.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "UObject/NameTypes.h"
#include "StatusBarSubsystem.generated.h"

#define UE_API STATUSBAR_API

class SStatusBar;
class SWindow;
class SWidget;
class SDockTab;
struct FSlateBrush;

struct FStatusBarMessageHandle
{
	friend class UStatusBarSubsystem;

	FStatusBarMessageHandle()
		: Id(INDEX_NONE)
	{}

	bool IsValid()
	{
		return Id != INDEX_NONE;
	}

	void Reset()
	{
		Id = INDEX_NONE;
	}

	bool operator==(const FStatusBarMessageHandle& OtherHandle) const
	{
		return Id == OtherHandle.Id;
	}
private:
	FStatusBarMessageHandle(int32 InId)
		: Id(InId)
	{}

	int32 Id;
};

namespace UE::Editor::Toolbars
{
	/** Options used to specify what parts (if any) of the status bar should be hidden. */
	enum class ECreateStatusBarOptions : uint8
	{
		Default = 0,
		HideContentBrowser = 1,
		HideOutputLog = 1 << 1,
		HideSourceControl = 1 << 2
	};
	ENUM_CLASS_FLAGS(ECreateStatusBarOptions);
}

struct FStatusBarData
{
	TWeakPtr<SStatusBar> StatusBarWidget;
	TSharedPtr<SWidget> ConsoleEditBox;
};

UCLASS(MinimalAPI)
class UStatusBarSubsystem : public UEditorSubsystem, public IProgressNotificationHandler
{
	GENERATED_BODY()

public:

	/**
	 *	Prepares for use
	 */
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override final;

	/**
	 *	Internal cleanup
	 */
	UE_API virtual void Deinitialize() override final;

	/**
	 * Connects the status bar system to the global tab manager so that top-level docking areas get a status bar.
	 */
	UE_API void ConnectToGlobalTabManager();

	/**
	 * Focuses the debug console or opens the output log drawer on the status bar for status bar residing in the passed in parent window 
	 *
	 * @param ParentWindow			The parent window of the status bar 
	 * @param bAlwaysToggleDrawer	If true, the output log drawer will be toggled without focusing the debug console first
	 * @return true if a status bar debug console was found and focused 
	 */
	UE_API bool ToggleDebugConsole(TSharedRef<SWindow> ParentWindow, bool bAlwaysToggleDrawer=false);

	/**
	 * Opens the output log drawer for a status bar residing in the active window
	 *
	 * @return true if the output log was opened
	 */
	UE_API bool OpenOutputLogDrawer();

	/**
	 * Opens the content browser drawer for a status bar residing in the active window 
	 * 
	 * @return true if the content browser was opened
	 */
	UE_API bool OpenContentBrowserDrawer();

	/**
	 * Opens or closes the content browser drawer for a status bar residing in the active window 
	 * 
	 * @return true if the content browser was toggled or false if no status bar in the active window was found
	 */
	UE_API bool ToggleContentBrowserDrawer();

	/**
	 * Closes the content browser drawer for a status bar residing in the active window 
	 * 
	 * @return true if the content browser was dismissed
	 */
	UE_API bool DismissContentBrowserDrawer();

	/**
	 * Tries to toggle the given drawer
	 */
	UE_API bool TryToggleDrawer(const FName DrawerId);

	/**
	 * Forces all drawers to dismiss. Usually it dismisses with focus. Only call this if there is some reason an open drawer would be invalid for the current state of the editor.
	 */
	UE_API bool ForceDismissDrawer();

	UE_EXPERIMENTAL(5.9, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	typedef TPair<FName, FText> FTabIdAndButtonLabel;

	/**
	 * Describes one tab summon button on a status bar: a label, an optional widget drawn before
	 * it, a background tint, and where the drawer chevron goes.
	 *
	 * Build a new IconWidget for each status bar, since a widget can live in only one. The
	 * button resizes with the widget and moves the status bar widgets to its left, so keep the
	 * widget's size fixed while it is visible. It may collapse to drop out of the button.
	 * Status bars outlive unregistration and poll attributes every frame, so bind any attribute
	 * inside the widget weakly.
	 */
	struct UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.") FPanelDrawerSummonButton
	{
		/** Id of the tab the button summons into the panel drawer. */
		FName TabId;
		/** Label displayed on the button. */
		FText Label;
		/** Widget drawn before the label, such as an icon with badges. Null for a label-only button. */
		TSharedPtr<SWidget> IconWidget;
		/** Tint applied to the button's background. White leaves it as styled. */
		TAttribute<FSlateColor> ButtonColorAndOpacity = FSlateColor(FLinearColor::White);
		/**
		 * Draws the drawer chevron after the label instead of before it, so a leading IconWidget
		 * is the first thing on the button. Only applies when the button is the sole summon button.
		 */
		bool bChevronAfterLabel = false;
	};

	/**
	 * Creates a new status bar widget under an app-level StatusBarName. An app may own several bars
	 * under the same name (e.g. its main window plus torn-off floating windows); each call adds another.
	 *
	 * @param StatusBarName       The name of the status bar, used to address it later. It must be unique per application
	 *                            or editor instance that hosts a status bar. Note that one editor
	 *                            may own several status bars, one per subwindow, and they all use this same name.
	 *                            Sharing a name across instances would make their messages and drawers bleed into each
	 *                            other, and unregistering one would drop the others' registrations.
	 * @param InParentTab         Parent tab of the status bar.
	 * @param InPanelDrawer       Hooks that drive/reflect the host window's panel drawer. Pass a default-constructed value for a bar with no panel drawer.
	 * @param InSummonableTabs    Tabs offered by the bar's panel-drawer summon button; empty for none.
	 * @param CreateStatusBarOptions Sections to hide.
	 */
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_EXPERIMENTAL(5.9, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	UE_API TSharedRef<SWidget> MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Slate::FStatusBarPanelDrawerArgs&& InPanelDrawer, TArray<FTabIdAndButtonLabel>&& InSummonableTabs, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions = UE::Editor::Toolbars::ECreateStatusBarOptions::Default);

	/** As above, with summon buttons that may carry an icon widget and a tint (UE6 59331564). */
	UE_EXPERIMENTAL(5.9, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	UE_API TSharedRef<SWidget> MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Slate::FStatusBarPanelDrawerArgs&& InPanelDrawer, TArray<FPanelDrawerSummonButton>&& InSummonButtons, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions = UE::Editor::Toolbars::ECreateStatusBarOptions::Default);
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	/**
	 * Creates a status bar with no panel-drawer controls, equivalent to passing a default-constructed FStatusBarPanelDrawerArgs.
	 * The bar simply won't show a panel-drawer summon button. Prefer the overload above when panel-drawer control is needed.
	 */
	UE_API TSharedRef<SWidget> MakeStatusBarWidget(FName StatusBarName, const TSharedRef<SDockTab>& InParentTab, UE::Editor::Toolbars::ECreateStatusBarOptions CreateStatusBarOptions = UE::Editor::Toolbars::ECreateStatusBarOptions::Default);

	/**
	 * @return true if a status bar was found for the active window
	 */
	UE_API bool ActiveWindowHasStatusBar() const;

	/**
	 * @return true if a status bar was found for the active window immediately behind a Notification Window
	*/
	UE_API bool ActiveWindowBehindNotificationHasStatusBar();

	/**
	 * Registers a drawer against the app as a whole. It is applied to every status bar under
	 * StatusBarName, including bars created after this call.
	 */
	UE_API void RegisterDrawer(FName StatusBarName, FWidgetDrawerConfig&& Drawer, int32 SlotIndex = INDEX_NONE);

	/** Removes the drawer from every status bar under StatusBarName. */
	UE_API void UnregisterDrawer(FName StatusBarName, FName DrawerId);

	/** 
	 * Drops all status bar bookkeeping for an app-level StatusBarName: its retained drawer registrations
	 * and any sub-area status bar entries. Call this when the owning host is torn down — the name is unique per
	 * host instance and never reused, so otherwise its registrations linger for the whole session.
	 */
	UE_API void UnregisterStatusBar(FName StatusBarName);

	/**
	 * Pushes a new status bar message to every status bar under StatusBarName. The returned handle
	 * identifies the message across all of them for a later Pop/Clear.
	 *
	 * Messages apply to the bars that exist when they are pushed; unlike drawer registrations they are not replayed, so
	 * a bar created while a message is up (a window torn off mid-operation) does not show it.
	 */
	UE_API FStatusBarMessageHandle PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText);
	UE_API FStatusBarMessageHandle PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage);

	/**
	 * Pushes a new status bar message with a custom icon brush and color to every status bar under StatusBarName.
	 */
	UE_API FStatusBarMessageHandle PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText,
		const TAttribute<const FSlateBrush*>& InIconBrush, const TAttribute<FSlateColor>& InIconColor);

	/**
	 * Pushes a new status bar message that runs an action when clicked.
	 * The message is displayed as a hyperlink, and its text is shown as-is rather than parsed as markup.
	 *
	 * @param StatusBarName The name of the status bar to push messages to
	 * @param InMessage The message to display
	 * @param InHintText Optional hint text. Highlighted to stand out
	 * @param InIconBrush Custom icon brush. Pass nullptr to use the default help icon
	 * @param InIconColor Color/opacity for the icon, supports dynamic attributes for pulsing effects
	 * @param InOnMessageClicked The action to run when the message is clicked
	 * @return A handle to the message for clearing it later
	 */
	UE_API FStatusBarMessageHandle PushStatusBarMessage(FName StatusBarName, const TAttribute<FText>& InMessage, const TAttribute<FText>& InHintText, const TAttribute<const FSlateBrush*>& InIconBrush, const TAttribute<FSlateColor>& InIconColor, const FSimpleDelegate& InOnMessageClicked);

	/**
	 * Removes a message from every status bar under StatusBarName. Each bar keeps its own message stack, so
	 * when a message is removed that bar's previous message (if any) is displayed again.
	 *
	 * @param StatusBarName	The name of the status bar to remove from
	 * @param InHandle		Handle to the status bar message to remove
	 */
	UE_API void PopStatusBarMessage(FName StatusBarName, FStatusBarMessageHandle InHandle);

	/** Removes all messages from every status bar under StatusBarName. */
	UE_API void ClearStatusBarMessages(FName StatusBarName);

	/**
	 * Registers a new global status bar extension.
	 *
	 * @param Extension The extension to register
	 * @return A reference to the extension interface, which can be later used to unregister the extension
	 */
	UE_API IGlobalStatusBarExtension& RegisterGlobalStatusBarExtension(TUniquePtr<IGlobalStatusBarExtension>&& Extension);

	/**
	 * Unregisters an existing status bar extension.
	 *
	 * @param Extension Reference returned by RegisterGlobalStatusBarExtension containing the extension to unregister
	 * @return An owned instance of the extension that was registered, or null if the extension was not found
	 */
	UE_API TUniquePtr<IGlobalStatusBarExtension> UnregisterGlobalStatusBarExtension(IGlobalStatusBarExtension* Extension);


PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	DECLARE_MULTICAST_DELEGATE_TwoParams(FRegisterPanelDrawerSummonDelegate, TArray<FTabIdAndButtonLabel>& /*OutTabIdsAndLabels*/, const TSharedRef<SDockTab>& /*InParentTab*/);

	UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	DECLARE_MULTICAST_DELEGATE_TwoParams(FRegisterPanelDrawerSummonButtonsDelegate, TArray<FPanelDrawerSummonButton>& /*OutSummonButtons*/, const TSharedRef<SDockTab>& /*InParentTab*/);

	/**
	 * Registers a callback that adds label-only summon buttons to newly created status bars.
	 * Prefer the FPanelDrawerSummonButton overload; these buttons are listed before its.
	 *
	 * @param InRegistrationCallback Invoked for each status bar created afterwards; append to
	 *     the array rather than assigning it.
	 * @return A handle to pass to UnregisterPanelDrawerSummon.
	 */
	UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	UE_API FDelegateHandle RegisterPanelDrawerSummon(FRegisterPanelDrawerSummonDelegate::FDelegate&& InRegistrationCallback);

	/**
	 * Registers a callback that adds summon buttons to newly created status bars.
	 *
	 * @param InRegistrationCallback Invoked for each status bar created afterwards; append to
	 *     the array rather than assigning it.
	 * @return A handle to pass to UnregisterPanelDrawerSummon.
	 */
	UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	UE_API FDelegateHandle RegisterPanelDrawerSummon(FRegisterPanelDrawerSummonButtonsDelegate::FDelegate&& InRegistrationCallback);
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	/**
	 * Unregisters a callback registered through either RegisterPanelDrawerSummon overload.
	 * Existing status bars keep their buttons and keep polling their attributes.
	 *
	 * @param RegistrationHandle The handle returned by RegisterPanelDrawerSummon.
	 */
	UE_EXPERIMENTAL(5.7, "The panel drawer is still in development and might be removed. The api, implementation details and its form may change in near releases.")
	UE_API void UnregisterPanelDrawerSummon(FDelegateHandle RegistrationHandle);

private:
	/**
	 * Creates a status bar widget for a top-level docking area. Bound to FGlobalTabmanager::OnCreateDockAreaStatusBar.
	 *
	 * The docking side supplies the panel-drawer control hooks (already bound to its window and tab manager) along with
	 * the host's creation options; this resolves the editor-owned summonable tabs and builds the widget.
	 *
	 * @param InStatusBarCreationOptions The host's options, carried opaquely through Slate; cast back to ECreateStatusBarOptions here.
	 */
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_API TSharedRef<SWidget> CreateDockAreaStatusBar(FName StatusBarName, const TSharedRef<SDockTab>& InMajorTab, UE::Slate::FStatusBarPanelDrawerArgs InPanelDrawer, UE::Slate::StatusBarCreationOptions InStatusBarCreationOptions);
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	/**
	 * IProgressNotificationHandler interface.
	 *
	 * Progress is shown on a single bar rather than broadcast the way messages and drawers are: Start picks the bar
	 * whose tab is foreground in the active window, so the progress appears where the user is actually working, and
	 * Update/Cancel then resolve to whichever bar owns the handle so it stays on that same bar for its lifetime.
	 */
	UE_API virtual void StartProgressNotification(FProgressNotificationHandle Handle, FText DisplayText, int32 TotalWorkToDo) override;
	UE_API virtual void UpdateProgressNotification(FProgressNotificationHandle Handle, int32 TotalWorkDone, int32 UpdatedTotalWorkToDo, FText UpdatedDisplayText) override;
	UE_API virtual void CancelProgressNotification(FProgressNotificationHandle Handle) override;

	enum class EDrawerTriggerMode : uint8
	{
		None = 0,

		Open = 1 << 0,
		Dismiss = 1 << 1,

		Toggle = Open | Dismiss
	};
	FRIEND_ENUM_CLASS_FLAGS(EDrawerTriggerMode);

	UE_API bool TriggerContentBrowser(EDrawerTriggerMode DrawerTriggerMode);

	UE_API void OnDebugConsoleClosed(TWeakPtr<SStatusBar> OwningStatusBar);
	UE_API void CreateContentBrowserIfNeeded();
	UE_API void CreateAndShowNewUserTipIfNeeded(TSharedPtr<SWindow> ParentWindow, bool bIsRunningStartupDialog);
	UE_API const FString GetNewUserTipState() const;
	UE_API void CreateAndShowOneTimeIndustryQueryIfNeeded(TSharedPtr<SWindow> ParentWindow, bool bIsRunningStartupDialog);
	static UE_API const FString GetOneTimeStateWithFallback(const FString StoreId, const FString SectionName, const FString KeyName, const FString FallbackIniLocation, const FString FallbackIniKey);
	static UE_API void SetOneTimeStateWithFallback(const FString StoreId, const FString SectionName, const FString KeyName, const FString FallbackIniLocation, const FString FallbackIniKey);

	/**
	 * Visits every status bar registered under StatusBarName. Func receives each bar and returns true to stop
	 * iterating early. An entry whose widget has already been destroyed is skipped - see the StatusBars member.
	 * @return true if Func stopped the iteration early.
	 */
	UE_API bool ForEachStatusBar(FName StatusBarName, TFunctionRef<bool(const TSharedRef<SStatusBar>&)> Func) const;

	/**
	 * Visits every status bar across all app names. Func receives each bar's data and the bar itself, and returns
	 * true to stop iterating early. An entry whose widget has already been destroyed is skipped.
	 * @return true if Func stopped the iteration early.
	 */
	UE_API bool ForEachStatusBar(TFunctionRef<bool(const FStatusBarData&, const TSharedRef<SStatusBar>&)> Func) const;
	UE_API TSharedRef<SWidget> OnGetContentBrowser();
	/** StatusBarWithDrawerName is required by FOnStatusBarDrawerOpened but unused: bars of one editor share a name, so the opener is identified by OpenerBar's widget instance instead. */
	UE_API void OnContentBrowserOpened(FName StatusBarWithDrawerName, TWeakPtr<SStatusBar> OpenerBar);
	UE_API void OnContentBrowserDismissed(const TSharedPtr<SWidget>& NewlyFocusedWidget);
	UE_API void HandleDeferredOpenContentBrowser(TSharedPtr<SWindow> ParentWindow);

	UE_API TSharedRef<SWidget> OnGetOutputLog();
	/** StatusBarWithDrawerName is required by FOnStatusBarDrawerOpened but unused: bars of one editor share a name, so the opener is identified by OpenerBar's widget instance instead. */
	UE_API void OnOutputLogOpened(FName StatusBarWithDrawerName, TWeakPtr<SStatusBar> OpenerBar);
	UE_API void OnOutputLogDismised(const TSharedPtr<SWidget>& NewlyFocusedWidget);

	UE_API void OnDebugConsoleDrawerClosed();
private:
	/**
	 * Storage keyed by the app-level StatusBarName. An app may own several bars under one name (its main window plus
	 * torn-off floating windows).
	 *
	 * An entry can outlive its bar: FStatusBarData holds the widget weakly, and the docking system silently replaces a
	 * tab's bar when the resolved name or host area changes. Entries whose widget has gone are dropped the next time a
	 * bar is created (under any name), so the map can hold entries pointing at nothing in between - which is why the
	 * iteration helpers skip them rather than assuming every entry is usable.
	 */
	TMap<FName, TArray<FStatusBarData>> StatusBars;

	/** An app-level drawer registration retained so it can be replayed onto status bars created after RegisterDrawer was called. */
	struct FRegisteredDrawer
	{
		FWidgetDrawerConfig Config;
		int32 SlotIndex = INDEX_NONE;
	};

	/** Drawers registered against an app-level StatusBarName, kept in registration order. Replayed onto every status bar created under that name; entries are removed by UnregisterDrawer. */
	TMap<FName, TArray<FRegisteredDrawer>> RegisteredDrawersByName;

	TWeakPtr<SWidget> PreviousKeyboardFocusedWidget;
	/** The floating content browser that is opened via the content browser button in the status bar */
	TSharedPtr<SWidget> StatusBarContentBrowser;
	TSharedPtr<SWidget> StatusBarOutputLog;
	static UE_API int32 MessageHandleCounter;
	TArray<TUniquePtr<IGlobalStatusBarExtension>> GlobalStatusBarExtensions;

PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	FRegisterPanelDrawerSummonDelegate RegisteredPanelDrawerSummons;
	FRegisterPanelDrawerSummonButtonsDelegate RegisteredPanelDrawerSummonButtons;
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
};

#undef UE_API
