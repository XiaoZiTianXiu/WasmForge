// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CommonUIDebuggingTypes.h"
#include "CommonUITreeGraphModel.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "Math/Box2D.h"
#include "Math/MathFwd.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FActiveTimerHandle;
class FMenuBuilder;
class SCommonUITreeGraphCanvas;
class SSplitter;
class STextBlock;
class SVerticalBox;
enum class EActiveTimerReturnType : uint8;
struct FSlateIcon;

/**
 * Editor tab: one PIE player's CommonUI activatable tree as a node graph, with activation, focus
 * and active-root state and a details pane. Reads go through CommonUITreeGraphReader and derived
 * state through CommonUITreeGraphModel; this class owns only Slate, timers and the view.
 */
class SCommonUITreeGraphWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCommonUITreeGraphWindow) {}
	SLATE_END_ARGS()

	virtual ~SCommonUITreeGraphWindow() override;

	void Construct(const FArguments& InArgs);

	/** The tab's state as text, for the CommonUI.Debug.TreeGraph.Dump console command. */
	TArray<FString> GetDumpLines() const;

private:
	TSharedRef<SWidget> BuildToolbar();
	TSharedRef<SWidget> BuildStatusStrip();
	TSharedRef<SWidget> BuildGraphPanel();
	TSharedRef<SWidget> BuildDetailsPane();
	TSharedRef<SWidget> MakeChip(TSharedPtr<STextBlock>& OutText) const;
	TSharedRef<SWidget> MakeLegendItem(const FLinearColor& Color, const FText& Label) const;
	TSharedRef<SWidget> MakeSettingsMenu();
	TSharedRef<SWidget> MakePlayerMenu();

	void AddFloatSetting(FMenuBuilder& Menu, const FText& Label, float FCommonUITreeGraphPrefs::* Member, float Min, float Max, float Delta);
	void AddIntSetting(FMenuBuilder& Menu, const FText& Label, int32 FCommonUITreeGraphPrefs::* Member, int32 Min, int32 Max);
	void AddToggleSetting(FMenuBuilder& Menu, const FText& Label, const FText& ToolTip, bool FCommonUITreeGraphPrefs::* Member);

	/** Reads every player, then rebuilds the active one. */
	void ReadOnce();

	/** Rebuilds the graph for Prefs.ActivePlayer from the last read; bReadExtras re-reads routing and focus first. */
	void ApplyActiveSnapshot(bool bReadExtras);

	/** Recomputes everything derived from the graph and prefs. */
	void Rebuild();
	void PushCanvasState();
	void UpdateCountText();
	void UpdateChips();
	void UpdateEmptyState();
	void RefreshDetails();
	void AddDetailsHeader(const FText& Title);
	void AddDetailsRow(const FText& Label, const FText& Value);

	void RequestStart();
	void StopPolling();
	void RestartPollTimer();
	void OnTogglePolling();
	bool IsPolling() const;
	FText GetPollToggleLabel() const;
	FSlateIcon GetPollToggleIcon() const;
	EActiveTimerReturnType HandlePollTick(double InCurrentTime, float InDeltaTime);
	EActiveTimerReturnType HandlePulseTick(double InCurrentTime, float InDeltaTime);
	EActiveTimerReturnType HandleApplyDetailsWidth(double InCurrentTime, float InDeltaTime);
	void EnsurePulseTimer();
	void HandleEndPIE(bool bIsSimulating);

	/** Teardown when the PIE session vanishes: stops polling and tracing, drops the graph, shows the no-session state. bNotify raises the "PIE ended" notice. */
	void HandleSessionLost(bool bNotify);

	void OnRefresh();
	void OnFit();
	void OnJumpToLeafmost();
	void OnToggleTrace();
	bool IsTracing() const;
	FText GetTraceToggleLabel() const;
	void OnExpandAll();
	void OnCollapseAll();
	void OnFilterTextChanged(const FText& Text);

	bool HasPlayers() const;
	FText GetPlayerLabel() const;
	void SelectPlayer(int32 PlayerIndex);
	bool IsPlayerSelected(int32 PlayerIndex) const;

	void OnOrientationSelected(ECommonUITreeGraphOrientation Orientation);
	bool IsOrientationSelected(ECommonUITreeGraphOrientation Orientation) const;
	void OnFloatPrefChanged(float NewValue, float FCommonUITreeGraphPrefs::* Member);
	void OnIntPrefChanged(int32 NewValue, int32 FCommonUITreeGraphPrefs::* Member);
	void OnBoolPrefToggled(bool FCommonUITreeGraphPrefs::* Member);
	bool IsBoolPrefSet(bool FCommonUITreeGraphPrefs::* Member) const;
	void ApplyPrefsChange();
	void OnSplitterFinishedResizing();

	void OnNodeClicked(int32 Slot);
	void OnChevronClicked(int32 Slot);
	void OnBackgroundClicked();
	void OnZoom(const FVector2f& CursorLocal, float WheelDelta);
	void OnPanned(const FVector2f& DeltaLocal);

	/** Selects a node by index, INDEX_NONE for none, and refreshes the details pane and canvas. */
	void SetSelection(int32 NodeIndex);
	/** Records the selection without refreshing anything; SetSelection and the trace paths share it. */
	void SelectNode(int32 NodeIndex);
	/** Forgets everything tied to one player's tree: selection, trace latch, change stamps and extras. */
	void ResetPlayerState();

	/** Re-centers on the focus owner when it changed. */
	void FollowFocus();

	/** Opens every collapsed ancestor of the node; returns whether the node is visible afterwards. */
	bool RevealNode(int32 NodeIndex);
	void CenterOnVisibleNode(int32 NodeIndex);

	int32 FindNodeByKey(const FString& NodeKey) const;
	int32 FindLeafmostNode() const;
	int32 FindFocusOwnerNode() const;
	/** FocusedWidgetDebugName, or the Slate type when that is empty. */
	FString GetFocusedWidgetName() const;
	FVector2f GetCanvasSize() const;

	static double NowSeconds();
	static void Notify(const FText& Message);

	FCommonUITreeGraphPrefs Prefs;

	TSharedPtr<const FCommonUITreeGraph> Graph;
	TSharedPtr<const FCommonUITreeGraphVisible> Visible;
	/** Canvas subtitle per Visible entry. */
	TSharedPtr<const TArray<FString>> Subtitles;
	TSharedPtr<FCommonUITreeGraphChangeTracker> ChangeTracker;
	FCommonUITreeGraphView View;
	FBox2f LayoutBounds = FBox2f(ForceInit);
	TSet<FString> Collapsed;

	/** Node key of the selected node; empty for none. */
	FString SelectedKey;
	/** Widget name of the selected node, kept for the details pane once the node has left the tree. */
	FString SelectedName;
	/** Node key of the focus owner the view last centered on while tracing. */
	FString TracedKey;
	FString FilterText;
	/** What the details pane last printed; unchanged values skip the rebuild. */
	FString LastDetailsSignature;

	TArray<FCommonUITreeSnapshot> LastSnapshots;
	/** Players still in the session whose read failed on the last poll; the view holds on them. */
	TArray<int32> LastFailedPlayers;
	FString LastError;
	bool bLastNoPIE = false;
	/** Active snapshot fields the chips and dump report. */
	FString ActiveInputMode;
	FString LeafmostName;
	FCommonUIInputRoutingState Routing;
	FCommonUIFocusState Focus;

	/** Slate time the change tracker and canvas were last given: the last read, or the last pulse repaint while nodes fade. */
	double Now = 0.0;

	bool bPolling = false;
	bool bTracing = false;
	/** The interval changed mid-run; the timer adopts it after its next tick, so dragging the spin box never starves polling. */
	bool bPollIntervalDirty = false;
	/** Fit the view on the next rebuild that has both a graph and a laid-out canvas. */
	bool bPendingFit = true;

	TWeakPtr<FActiveTimerHandle> PollTimerHandle;
	TWeakPtr<FActiveTimerHandle> PulseTimerHandle;
	FDelegateHandle EndPIEHandle;

	TSharedPtr<SCommonUITreeGraphCanvas> Canvas;
	TSharedPtr<SSplitter> Splitter;
	TSharedPtr<STextBlock> CountText;
	TSharedPtr<STextBlock> EmptyStateText;
	TSharedPtr<SVerticalBox> DetailsBox;

	/** The state chips, hidden together when only the error chip applies. */
	TArray<TSharedPtr<SWidget>> StateChipBorders;
	TSharedPtr<STextBlock> InputModeChip;
	TSharedPtr<STextBlock> InputTypeChip;
	TSharedPtr<STextBlock> SlateFocusChip;
	TSharedPtr<STextBlock> LeafmostChip;
	TSharedPtr<STextBlock> FocusOwnerChip;
	TSharedPtr<SWidget> ErrorChipBorder;
	TSharedPtr<STextBlock> ErrorChip;
};
