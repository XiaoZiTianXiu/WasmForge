// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "CommonUIDebuggingTypes.generated.h"

#define UE_API COMMONUIDEBUGGING_API

UENUM()
enum class ECommonUIDebuggingEventType : uint8
{
	/** UCommonActivatableWidget activated (UCommonActivatableWidget::OnAnyActivationChanged). */
	Activated,
	/** UCommonActivatableWidget deactivated. */
	Deactivated,
	/** UCommonActivatableWidget::OnRebuilding. */
	WidgetRebuilt,
	/** Router OnActiveInputModeChanged (payload: new ECommonInputMode). */
	InputModeChanged,
	/** Router OnActiveInputConfigChanged (payload: input config summary). */
	InputConfigChanged,
	/** UCommonInputSubsystem::OnInputMethodChangedNative (payload: new input type). */
	InputMethodChanged,
	/** Container OnDisplayedWidgetChanged (payload: new displayed widget). */
	DisplayedWidgetChanged,
	/** Container OnTransitioningChanged (payload: "true"/"false"). */
	TransitioningChanged,
	/**
	 * CommonUI moved focus on an activatable's behalf
	 * (UCommonUIActionRouterBase::OnAnyFocusRedirected; payload: "<from> -> <to> (<reason>)").
	 */
	FocusRedirected
};

/**
 * Identifies a local player in a way that survives other players joining and leaving.
 */
USTRUCT(BlueprintType)
struct FCommonUIPlayerId
{
	GENERATED_BODY()

	// PIE instance owning the player, INDEX_NONE outside PIE.
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 PIEInstance = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FPlatformUserId PlatformUser;

	bool IsValid() const
	{
		return PlatformUser.IsValid();
	}

	/** "PIE0:User1", or "User1" outside PIE. For menu entries and log rows naming a player that has left. */
	UE_API FString ToString() const;

	friend bool operator==(const FCommonUIPlayerId& Lhs, const FCommonUIPlayerId& Rhs)
	{
		return Lhs.PIEInstance == Rhs.PIEInstance && Lhs.PlatformUser == Rhs.PlatformUser;
	}

	friend bool operator!=(const FCommonUIPlayerId& Lhs, const FCommonUIPlayerId& Rhs)
	{
		return !(Lhs == Rhs);
	}

	friend uint32 GetTypeHash(const FCommonUIPlayerId& PlayerId)
	{
		return HashCombine(::GetTypeHash(PlayerId.PIEInstance), GetTypeHash(PlayerId.PlatformUser));
	}
};

/** One root node of a player's activatable tree (mirror of UCommonUIActionRouterBase::FDebugRootNodeInfo). */
USTRUCT(BlueprintType)
struct FCommonUIRootNodeInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString WidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ClassName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 PaintLayer = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActivated = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActiveRoot = false;
};

/** A direct child node under an action-domain root (mirror of FDebugChildNodeInfo). */
USTRUCT(BlueprintType)
struct FCommonUIChildNodeInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString WidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ClassName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActivated = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsReceivingInput = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 NumActionBindings = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FString> ActionBindingNames;
};

/** An action-domain root node with one level of children (mirror of FDebugActionDomainRootInfo). */
USTRUCT(BlueprintType)
struct FCommonUIDomainRootInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString DomainName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString RootWidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString RootClassName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 PaintLayer = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActivated = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActiveActionDomainRoot = false;

	/** Class name of the leafmost active widget within this root; empty if none or root not active. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostClassName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 NumActionBindings = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FString> ActionBindingNames;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUIChildNodeInfo> Children;
};

/** One action binding on a node of the activatable tree (mirror of FDebugTreeBindingInfo). */
USTRUCT(BlueprintType)
struct FCommonUITreeBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActionName;

	/** Name of the widget the binding was registered against; empty once that widget is gone. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString OwnerWidgetName;

	/** Game, Menu or All. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString InputMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bDisplayInActionBar = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 UserIndex = INDEX_NONE;
};

/**
 * One node of the full activatable tree (mirror of FDebugTreeNodeInfo). ParentIndex indexes
 * FCommonUITreeSnapshot::TreeNodes and is always lower than the node's own index, so a single
 * forward pass reconstructs the tree.
 */
USTRUCT(BlueprintType)
struct FCommonUITreeNodeInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString WidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ClassName;

	/** Slate layer id of the widget's cached Slate widget; INDEX_NONE when it has none. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 PaintLayer = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActivated = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bSupportsActivationFocus = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsReceivingInput = false;

	/** The node outlived the widget it represents; every field but NumActionBindings is empty. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsInvalid = false;

	/** Bindings held by the node, including any whose handle no longer resolves; Bindings can be shorter. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 NumActionBindings = 0;

	/** INDEX_NONE for a root. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 ParentIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 Depth = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUITreeBindingInfo> Bindings;
};

/** One root of the full activatable tree (mirror of FDebugTreeRootInfo). */
USTRUCT(BlueprintType)
struct FCommonUITreeRootInfo
{
	GENERATED_BODY()

	/** Index into FCommonUITreeSnapshot::TreeNodes. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 NodeIndex = INDEX_NONE;

	/** Empty for a root outside every action domain. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString DomainName;

	/** The root the router currently routes input through. At most one root carries this. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsActiveRoot = false;
};

/** Full snapshot of one player's activatable tree. */
USTRUCT(BlueprintType)
struct FCommonUITreeSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 LocalPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bActivatableTreeEnabled = true;

	/** Game, Menu or All. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActiveInputMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostWidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActionDomainTableName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUIRootNodeInfo> RootNodes;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUIDomainRootInfo> ActionDomainRoots;

	/**
	 * Every node of every root, full depth, pre-order. RootNodes and ActionDomainRoots describe only the
	 * top of the tree; this is the whole of it, and the one source to build a tree view from.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUITreeNodeInfo> TreeNodes;

	/** The roots of TreeNodes, active root first and action-domain roots last. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FCommonUITreeRootInfo> TreeRoots;

	/**
	 * Full-depth indented tree text captured from CommonUI.DumpActivatableTree; empty when
	 * bIncludeFullDump=false. For reading by a person: its shape is not a contract, so anything that
	 * needs the tree should read TreeNodes and TreeRoots rather than parse this.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FullTreeDump;
};

/** Live input-routing state for one player: everything that governs whether input reaches game vs UI. */
USTRUCT(BlueprintType)
struct FCommonUIInputRoutingState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 LocalPlayerIndex = INDEX_NONE;

	/** Game, Menu or All. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActiveInputMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bCanProcessNormalGameInput = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bActivatableTreeEnabled = true;

	/** False when the router has never applied an input config; the config fields below are then defaults. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bInputConfigSet = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString MouseCaptureMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString MouseLockMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bHideCursorDuringViewportCapture = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIgnoreMoveInput = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIgnoreLookInput = false;

	/** True when the viewport client drops all input before it reaches the player controller,
	 *  which no amount of CommonUI state can compensate for. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bViewportIgnoringInput = false;

	/** APlayerController::InputEnabled(); false means the controller consumes nothing regardless of routing. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bPlayerControllerInputEnabled = true;

	/** The controller's actual accumulated ignore-move state. Diverges from bIgnoreMoveInput when
	 *  something other than the active input config (stasis, a gameplay system) also pushed an ignore. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bPlayerControllerMoveInputIgnored = false;

	/** The controller's actual accumulated ignore-look state; see bPlayerControllerMoveInputIgnored. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bPlayerControllerLookInputIgnored = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bShowMouseCursor = false;

	/** MouseAndKeyboard, Gamepad or Touch. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString CurrentInputType;

	/** Active input type locks as "Reason=Type" strings (from UCommonInputSubsystem::GetCurrentInputLocks). */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FString> InputTypeLocks;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bInputMethodThrashing = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FString> HeldKeys;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedSlateWidgetType;

	/**
	 * Focused widget as the Widget Reflector names it ("WBP_Asset [WidgetName]"), empty when nothing
	 * is focused. The Slate type alone rarely identifies anything: a screen full of SButtons all
	 * report "SButton", so this is what a reader can actually search for in an asset.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedWidgetDebugName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedSlateWidgetLocation;
};

/** One action binding currently active for a player. */
USTRUCT(BlueprintType)
struct FCommonUIActionBindingInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 LocalPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActionName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString BoundWidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString InputMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bConsumesInput = true;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bIsPersistent = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bDisplayInActionBar = false;

	/** FUIActionBinding::ToDebugString() - includes key mappings and hold state. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString DebugString;
};

/** Where Slate focus is for a player, and where CommonUI intends it to be. */
USTRUCT(BlueprintType)
struct FCommonUIFocusState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 LocalPlayerIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedSlateWidgetType;

	/**
	 * Focused widget as the Widget Reflector names it ("WBP_Asset [WidgetName]"), empty when nothing
	 * is focused.
	 *
	 * Unlike FocusedUMGWidgetName this needs no owning activatable, so it still identifies focus that
	 * has landed outside the CommonUI tree - which is where naming the widget matters most, since
	 * nothing else in this struct can then place it.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedWidgetDebugName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedSlateWidgetLocation;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedOwningActivatableClass;

	/**
	 * Object name of the activatable that owns focus, which is what the tree dump keys nodes by.
	 *
	 * The class name alone cannot identify a node: a designer-renamed widget reports an object name
	 * unrelated to its class ("MyLoadouts_Categories" for a WBP_LoadoutScrollingList_C), so anything
	 * correlating focus against the tree needs this rather than guessing from the class.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedOwningActivatableName;

	/**
	 * Variable name of the UMG widget backing the focused Slate widget, empty when there is none.
	 *
	 * Only widgets built from a UWidget have one: focus can land on a bare Slate widget created in
	 * C++, in which case FocusedSlateWidgetType is the only identification available.
	 */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedUMGWidgetName;

	/** Class of the UMG widget named by FocusedUMGWidgetName, empty under the same conditions. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString FocusedUMGWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString DesiredFocusTargetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString ActiveInputMode;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString CurrentInputType;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bFocusedWidgetInActiveRoot = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bFocusedWidgetInLeafmostHierarchy = false;
};

/** One logged activation/routing event. */
USTRUCT(BlueprintType)
struct FCommonUIEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int64 Seq = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int64 FrameCounter = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	double TimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FCommonUIPlayerId PlayerId;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	ECommonUIDebuggingEventType EventType = ECommonUIDebuggingEventType::Activated;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString WidgetName;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString WidgetClass;

	/** Event-specific detail: new input mode/type, input config string, displayed widget, etc. */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString Payload;

	/** Leafmost activatable class at the time of the event (routing context). */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	FString LeafmostWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	TArray<FString> Callstack;

	// Raw return addresses captured cheaply at log time; symbolicated lazily at query
	// time. Intentionally NOT a UPROPERTY (not reflected/serialized/exposed to MCP) but
	// copies with the struct through the ring buffer. (Same pattern as FNavLogRecord.)
	TArray<uint64> CallstackAddrs;
};

/** Event logger status. */
USTRUCT(BlueprintType)
struct FCommonUIEventLoggerStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	bool bLogging = false;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 EventCount = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 DroppedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	double FirstTimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	double LastTimeSeconds = 0.0;

	/** Routers currently subscribed (one per local player with a router). */
	UPROPERTY(BlueprintReadOnly, Category="CommonUIDebugging")
	int32 SubscribedPlayerCount = 0;
};

namespace CommonUIDebuggingTypes
{
	/** Stable wire name for an event type; also the value accepted by the EventTypeFilter params. */
	UE_API const TCHAR* EventTypeName(ECommonUIDebuggingEventType Type);

	/** Parse an EventTypeFilter string (case-insensitive). Returns false if it names no event type. */
	UE_API bool ParseEventType(const FString& Text, ECommonUIDebuggingEventType& OutType);

	/** Comma-separated list of every accepted EventTypeFilter value, for error messages. */
	UE_API FString AllEventTypeNames();

	static const int32 DefaultEventBufferSize = 8192;

	static const uint32 MaxEventBufferSize = 1048576;
}

#undef UE_API
