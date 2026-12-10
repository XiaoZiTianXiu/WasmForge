// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "CommonUIDebuggingTypes.h"
#include "CommonInputTypeEnum.h"
#include "CommonInputModeTypes.h"
#include "Input/CommonUIActionRouterBase.h"

#define UE_API COMMONUIDEBUGGING_API

class SWidget;
class UCommonActivatableWidget;
class UCommonInputSubsystem;
class UCommonUIActionRouterBase;
class UGameInstance;
class ULocalPlayer;
class UWidget;
class UWorld;

/** Which activation state a widget must be in for an addressing lookup to accept it. */
enum class ECommonUIActivationRequirement : uint8
{
	Any,
	MustBeInactive,
	MustBeActive
};

/**
 * Read-side of the debugger: resolves the PIE session, its players and their CommonUI routers,
 * and builds the snapshot/diagnosis structs the tools and tabs present.
 *
 * Functions taking an OutError report failure through it and return a default value rather than
 * raising a script error themselves, so a tool layer owns all AI-visible error reporting and
 * tests can assert on the message without an expected-error entry.
 */
namespace CommonUIQuery
{
	/**
	 * The PIE world to inspect, or nullptr outside PIE. Never raises; for background sweeps.
	 *
	 * A multi-client session has one world per client, and this returns only the first.
	 */
	UE_API UWorld* ResolvePIEWorld();

	/** The PIE GameInstance to inspect, or nullptr outside PIE. Never raises; for background sweeps. */
	UE_API UGameInstance* ResolvePIEGameInstance();

	/** As ResolvePIEGameInstance, with the "start PIE first" message for tool callers. */
	UE_API UGameInstance* ResolvePIEGameInstanceChecked(FString& OutError);

	/**
	 * Every PIE world, ordered by PIE instance.
	 *
	 * Sorted rather than taken in world-context order because the resulting player numbering is shown
	 * to the user and used to filter a running log, so it has to name the same player from one sweep
	 * to the next. Worlds without a game instance are skipped - they hold no local players.
	 */
	UE_API void GatherPIEWorlds(TArray<UWorld*>& OutWorlds);

	/**
	 * Every local player in the PIE session, in the order the debugger numbers them.
	 *
	 * PIE runs each client as its own world with its own game instance, so a two-client session
	 * holds two players that are both index 0 by the engine's per-instance numbering. Every query and
	 * the event log number players across the whole session instead, so an index names one
	 * player no matter how the session is laid out. A single-client split-screen session is
	 * unaffected: its players already number 0..N within the one instance.
	 */
	UE_API void GatherSessionLocalPlayers(TArray<ULocalPlayer*>& OutLocalPlayers);

	/** The local player a session-wide index addresses, or null when there is no such player. */
	UE_API ULocalPlayer* FindLocalPlayerByIndex(int32 PlayerIndex);

	/** Session-wide index of a local player, or INDEX_NONE when it is not in the PIE session. */
	UE_API int32 ResolvePlayerIndexForLocalPlayer(const ULocalPlayer* LocalPlayer);

	/** Stable id of a local player */
	UE_API FCommonUIPlayerId MakePlayerId(const ULocalPlayer* LocalPlayer);

	/** Stable id behind a session-wide index. */
	UE_API FCommonUIPlayerId ResolvePlayerIdForIndex(int32 PlayerIndex);

	/**
	 * Session-wide index currently addressing a player id, or INDEX_NONE when that player has left.
	 */
	UE_API int32 ResolvePlayerIndexForId(const FCommonUIPlayerId& PlayerId);

	/** Router for one local player index. Fails if there is no PIE session or no such player/router. */
	UE_API UCommonUIActionRouterBase* FindRouterForPlayer(int32 LocalPlayerIndex, FString& OutError);

	/**
	 * Expand a tool's LocalPlayerIndex parameter into the concrete indices to report on.
	 * INDEX_NONE means every local player that has a router; a specific index must resolve one.
	 */
	UE_API bool ResolvePlayerIndices(int32 LocalPlayerIndex, TArray<int32>& OutPlayerIndices, FString& OutError);

	/** Session-wide player index that owns a widget, or INDEX_NONE if it has no owning local player. */
	UE_API int32 ResolvePlayerIndexForWidget(const UWidget& Widget);

	UE_API FString InputModeToString(ECommonInputMode Mode);
	UE_API FString InputTypeToString(ECommonInputType Type);

	/** Which CommonUI mechanism moved focus, as shown in the FocusRedirected log payload. */
	UE_API const TCHAR* FocusRedirectReasonToString(ECommonUIFocusRedirectReason Reason);

	/** Parse an input type name (case-insensitive). Returns false if it names no input type. */
	UE_API bool ParseInputType(const FString& Text, ECommonInputType& OutType);

	/** Comma-separated list of every accepted input type name, for error messages. */
	UE_API FString AllInputTypeNames();

	/**
	 * Widget named the way the Widget Reflector names it: "WBP_Asset [WidgetName]" when Slate's
	 * reflection metadata can reach a UMG owner, falling back to the Slate description when it cannot.
	 * Empty for an invalid widget.
	 */
	UE_API FString GetFocusedWidgetDebugName(const TSharedPtr<SWidget>& Widget);

	/** Class name of the leafmost activatable widget for a player, empty if there is none. */
	UE_API FString GetLeafmostWidgetClass(int32 LocalPlayerIndex);

	/** As above, reaching the router straight off the player rather than through the session index. */
	UE_API FString GetLeafmostWidgetClass(const ULocalPlayer* LocalPlayer);

	/** Live activatable widgets in the PIE world; LocalPlayerIndex other than INDEX_NONE filters by owning player. */
	UE_API void GatherLiveActivatableWidgets(int32 LocalPlayerIndex, TArray<UCommonActivatableWidget*>& OutWidgets);

	/** The Slate widget holding focus for a player, or null outside PIE / with no router / no focus. */
	UE_API TSharedPtr<SWidget> FindFocusedSlateWidget(int32 LocalPlayerIndex);

	/**
	 * Text of the full-depth activatable tree for one player, empty if the player has no router.
	 *
	 * The structured debug API stops one level below each root and the node type holding the rest
	 * lives in CommonUI's Private folder, so the text form is the only full-depth view. It is built
	 * rather than scraped from the log so repeated sampling stays silent.
	 */
	UE_API FString BuildActivatableTreeDump(int32 LocalPlayerIndex, bool bIncludeBindings);

	UE_API FCommonUITreeSnapshot BuildTreeSnapshot(int32 LocalPlayerIndex, bool bIncludeFullDump, FString& OutError);
	UE_API FCommonUIInputRoutingState BuildInputRoutingState(int32 LocalPlayerIndex, FString& OutError);
	UE_API FCommonUIFocusState BuildFocusState(int32 LocalPlayerIndex, FString& OutError);
	UE_API bool GatherActionBindings(int32 LocalPlayerIndex, TArray<FCommonUIActionBindingInfo>& OutBindings, FString& OutError);

	/**
	 * Pick the one widget a WidgetName parameter addresses out of already-gathered candidates.
	 * Matching is a case-insensitive substring of the object or class name; an exact match on either
	 * wins outright, so a specific name is never ambiguous with the widgets it is a prefix of.
	 * Ambiguous input fails with the candidate list so the caller can retry with a longer name.
	 *
	 * Split out of FindLiveActivatableWidget so the matching rules can be exercised against a
	 * hand-built candidate list, which a test without a PIE session cannot obtain any other way.
	 */
	UE_API UCommonActivatableWidget* SelectActivatableWidgetByName(const TArray<UCommonActivatableWidget*>& Candidates, const FString& WidgetName, int32 LocalPlayerIndex, ECommonUIActivationRequirement Requirement, FString& OutError);

	/** As SelectActivatableWidgetByName, over every live activatable widget in the PIE world. */
	UE_API UCommonActivatableWidget* FindLiveActivatableWidget(const FString& WidgetName, int32 LocalPlayerIndex, ECommonUIActivationRequirement Requirement, FString& OutError);

	/** Input subsystem for one local player. Fails if there is no PIE session or no such player. */
	UE_API UCommonInputSubsystem* FindInputSubsystemForPlayer(int32 LocalPlayerIndex, FString& OutError);
}

#undef UE_API
