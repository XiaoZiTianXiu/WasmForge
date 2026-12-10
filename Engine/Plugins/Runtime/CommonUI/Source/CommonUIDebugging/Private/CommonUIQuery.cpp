// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIQuery.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "CommonActivatableWidget.h"
#include "CommonInputSubsystem.h"
#include "Components/Widget.h"
#include "Editor.h" // GEditor
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/UIActionBinding.h"
#include "Input/UIActionBindingHandle.h"
#include "InputCoreTypes.h"
#include "Types/ReflectionMetadata.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/SWidget.h"

namespace CommonUIQuery
{
	static const TCHAR* NoPIESessionError = TEXT("No PIE session is running. Start PIE first.");

	UWorld* ResolvePIEWorld()
	{
		if (GEditor && GEditor->PlayWorld)
		{
			return GEditor->PlayWorld;
		}

		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::PIE && Context.World())
				{
					return Context.World();
				}
			}
		}
		return nullptr;
	}

	void GatherPIEWorlds(TArray<UWorld*>& OutWorlds)
	{
		if (!GEngine)
		{
			return;
		}

		TArray<TPair<int32, UWorld*>> WorldsByInstance;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.World() && Context.World()->GetGameInstance())
			{
				WorldsByInstance.Emplace(Context.PIEInstance, Context.World());
			}
		}

		WorldsByInstance.Sort([](const TPair<int32, UWorld*>& Lhs, const TPair<int32, UWorld*>& Rhs)
			{
				return Lhs.Key < Rhs.Key;
			});

		OutWorlds.Reserve(OutWorlds.Num() + WorldsByInstance.Num());
		for (const TPair<int32, UWorld*>& Pair : WorldsByInstance)
		{
			OutWorlds.Add(Pair.Value);
		}
	}

	void GatherSessionLocalPlayers(TArray<ULocalPlayer*>& OutLocalPlayers)
	{
		TArray<UWorld*> PIEWorlds;
		GatherPIEWorlds(PIEWorlds);

		for (const UWorld* PIEWorld : PIEWorlds)
		{
			for (ULocalPlayer* LocalPlayer : PIEWorld->GetGameInstance()->GetLocalPlayers())
			{
				if (LocalPlayer)
				{
					OutLocalPlayers.Add(LocalPlayer);
				}
			}
		}
	}

	ULocalPlayer* FindLocalPlayerByIndex(int32 PlayerIndex)
	{
		TArray<ULocalPlayer*> LocalPlayers;
		GatherSessionLocalPlayers(LocalPlayers);
		return LocalPlayers.IsValidIndex(PlayerIndex) ? LocalPlayers[PlayerIndex] : nullptr;
	}

	int32 ResolvePlayerIndexForLocalPlayer(const ULocalPlayer* LocalPlayer)
	{
		if (!LocalPlayer)
		{
			return INDEX_NONE;
		}

		TArray<ULocalPlayer*> LocalPlayers;
		GatherSessionLocalPlayers(LocalPlayers);
		return LocalPlayers.IndexOfByKey(LocalPlayer);
	}

	FCommonUIPlayerId MakePlayerId(const ULocalPlayer* LocalPlayer)
	{
		FCommonUIPlayerId PlayerId;
		if (!LocalPlayer)
		{
			return PlayerId;
		}

		PlayerId.PlatformUser = LocalPlayer->GetPlatformUserId();
		if (const UGameInstance* GameInstance = LocalPlayer->GetGameInstance())
		{
			if (const FWorldContext* Context = GameInstance->GetWorldContext())
			{
				PlayerId.PIEInstance = Context->PIEInstance;
			}
		}
		return PlayerId;
	}

	FCommonUIPlayerId ResolvePlayerIdForIndex(int32 PlayerIndex)
	{
		return MakePlayerId(FindLocalPlayerByIndex(PlayerIndex));
	}

	int32 ResolvePlayerIndexForId(const FCommonUIPlayerId& PlayerId)
	{
		if (!PlayerId.IsValid())
		{
			return INDEX_NONE;
		}

		TArray<ULocalPlayer*> LocalPlayers;
		GatherSessionLocalPlayers(LocalPlayers);
		return LocalPlayers.IndexOfByPredicate([&PlayerId](const ULocalPlayer* LocalPlayer)
			{
				return MakePlayerId(LocalPlayer) == PlayerId;
			});
	}

	// Prefer the PIE world's GameInstance over GWorld, which in the editor points at the editor world.
	UGameInstance* ResolvePIEGameInstance()
	{
		if (UWorld* PIEWorld = ResolvePIEWorld())
		{
			return PIEWorld->GetGameInstance();
		}
		return nullptr;
	}

	UGameInstance* ResolvePIEGameInstanceChecked(FString& OutError)
	{
		UGameInstance* GameInstance = ResolvePIEGameInstance();
		if (!GameInstance)
		{
			OutError = NoPIESessionError;
		}
		return GameInstance;
	}

	/** Every session-wide player index that currently has a CommonUI router, for errors and -1 expansion. */
	static TArray<int32> GatherRoutedPlayerIndices()
	{
		TArray<ULocalPlayer*> LocalPlayers;
		GatherSessionLocalPlayers(LocalPlayers);

		TArray<int32> Indices;
		for (int32 Index = 0; Index < LocalPlayers.Num(); ++Index)
		{
			if (LocalPlayers[Index]->GetSubsystem<UCommonUIActionRouterBase>())
			{
				Indices.Add(Index);
			}
		}
		return Indices;
	}

	static FString DescribeValidPlayerIndices()
	{
		const TArray<int32> Indices = GatherRoutedPlayerIndices();
		if (Indices.Num() == 0)
		{
			return TEXT("no local player currently has a CommonUI action router");
		}

		TArray<FString> Names;
		Names.Reserve(Indices.Num());
		for (int32 Index : Indices)
		{
			Names.Add(FString::FromInt(Index));
		}
		return FString::Printf(TEXT("valid indices: %s"), *FString::Join(Names, TEXT(", ")));
	}

	UCommonUIActionRouterBase* FindRouterForPlayer(int32 LocalPlayerIndex, FString& OutError)
	{
		if (!ResolvePIEGameInstanceChecked(OutError))
		{
			return nullptr;
		}

		if (ULocalPlayer* LocalPlayer = FindLocalPlayerByIndex(LocalPlayerIndex))
		{
			if (UCommonUIActionRouterBase* Router = LocalPlayer->GetSubsystem<UCommonUIActionRouterBase>())
			{
				return Router;
			}
		}

		OutError = FString::Printf(TEXT("No CommonUI action router for local player %d (%s)."),
			LocalPlayerIndex, *DescribeValidPlayerIndices());
		return nullptr;
	}

	UCommonInputSubsystem* FindInputSubsystemForPlayer(int32 LocalPlayerIndex, FString& OutError)
	{
		if (!ResolvePIEGameInstanceChecked(OutError))
		{
			return nullptr;
		}

		if (ULocalPlayer* LocalPlayer = FindLocalPlayerByIndex(LocalPlayerIndex))
		{
			if (UCommonInputSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UCommonInputSubsystem>())
			{
				return InputSubsystem;
			}
		}

		OutError = FString::Printf(TEXT("No CommonInput subsystem for local player %d (%s)."),
			LocalPlayerIndex, *DescribeValidPlayerIndices());
		return nullptr;
	}

	bool ResolvePlayerIndices(int32 LocalPlayerIndex, TArray<int32>& OutPlayerIndices, FString& OutError)
	{
		if (!ResolvePIEGameInstanceChecked(OutError))
		{
			return false;
		}

		if (LocalPlayerIndex == INDEX_NONE)
		{
			OutPlayerIndices = GatherRoutedPlayerIndices();
			if (OutPlayerIndices.Num() == 0)
			{
				OutError = TEXT("No local player in the PIE session has a CommonUI action router.");
				return false;
			}
			return true;
		}

		if (!FindRouterForPlayer(LocalPlayerIndex, OutError))
		{
			return false;
		}
		OutPlayerIndices.Add(LocalPlayerIndex);
		return true;
	}

	int32 ResolvePlayerIndexForWidget(const UWidget& Widget)
	{
		return ResolvePlayerIndexForLocalPlayer(Widget.GetOwningLocalPlayer());
	}

	FString InputModeToString(ECommonInputMode Mode)
	{
		switch (Mode)
		{
		case ECommonInputMode::Menu: return TEXT("Menu");
		case ECommonInputMode::Game: return TEXT("Game");
		case ECommonInputMode::All:  return TEXT("All");
		default: return TEXT("Unknown");
		}
	}

	const TCHAR* FocusRedirectReasonToString(ECommonUIFocusRedirectReason Reason)
	{
		switch (Reason)
		{
		case ECommonUIFocusRedirectReason::AutoRestore:            return TEXT("auto-restore");
		case ECommonUIFocusRedirectReason::DesiredFocusTarget:     return TEXT("desired focus target");
		case ECommonUIFocusRedirectReason::LeafmostWidgetFallback: return TEXT("no desired target - fell back to the panel");
		case ECommonUIFocusRedirectReason::GameViewportFallback:   return TEXT("no desired target - fell back to the viewport");
		case ECommonUIFocusRedirectReason::SelfSetFocusAccepted:   return TEXT("no desired target - kept the focus the panel set itself");
		default: return TEXT("Unknown");
		}
	}

	FString InputTypeToString(ECommonInputType Type)
	{
		switch (Type)
		{
		case ECommonInputType::MouseAndKeyboard: return TEXT("MouseAndKeyboard");
		case ECommonInputType::Gamepad:          return TEXT("Gamepad");
		case ECommonInputType::Touch:            return TEXT("Touch");
		default: return TEXT("Unknown");
		}
	}

	// Single source of truth for the accepted input type names: ParseInputType and AllInputTypeNames
	// read this table, so a name the error message advertises always parses.
	static const ECommonInputType AllInputTypes[] =
	{
		ECommonInputType::MouseAndKeyboard,
		ECommonInputType::Gamepad,
		ECommonInputType::Touch,
	};

	bool ParseInputType(const FString& Text, ECommonInputType& OutType)
	{
		for (ECommonInputType Type : AllInputTypes)
		{
			if (Text.Equals(InputTypeToString(Type), ESearchCase::IgnoreCase))
			{
				OutType = Type;
				return true;
			}
		}
		return false;
	}

	FString AllInputTypeNames()
	{
		TArray<FString> Names;
		Names.Reserve(UE_ARRAY_COUNT(AllInputTypes));
		for (ECommonInputType Type : AllInputTypes)
		{
			Names.Add(InputTypeToString(Type));
		}
		return FString::Join(Names, TEXT(", "));
	}

	static FString GetMouseCaptureModeName(EMouseCaptureMode Mode)
	{
		switch (Mode)
		{
		case EMouseCaptureMode::NoCapture:                                    return TEXT("NoCapture");
		case EMouseCaptureMode::CapturePermanently:                           return TEXT("CapturePermanently");
		case EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown:  return TEXT("CapturePermanently_IncludingInitialMouseDown");
		case EMouseCaptureMode::CaptureDuringMouseDown:                       return TEXT("CaptureDuringMouseDown");
		case EMouseCaptureMode::CaptureDuringRightMouseDown:                   return TEXT("CaptureDuringRightMouseDown");
		default: return TEXT("Unknown");
		}
	}

	static FString GetMouseLockModeName(EMouseLockMode Mode)
	{
		switch (Mode)
		{
		case EMouseLockMode::DoNotLock:        return TEXT("DoNotLock");
		case EMouseLockMode::LockOnCapture:    return TEXT("LockOnCapture");
		case EMouseLockMode::LockAlways:       return TEXT("LockAlways");
		case EMouseLockMode::LockInFullscreen: return TEXT("LockInFullscreen");
		default: return TEXT("Unknown");
		}
	}

	/**
	 * The Slate user index a router's focus goes through. FActivatableTreeNode passes
	 * GetLocalPlayerIndex() straight to FSlateApplication as the user id, so tools must use the
	 * same number rather than the controller id to read back what CommonUI focused.
	 */
	static int32 GetSlateUserIndex(const UCommonUIActionRouterBase& Router)
	{
		return Router.GetLocalPlayerIndex();
	}

	static TSharedPtr<SWidget> GetFocusedSlateWidget(const UCommonUIActionRouterBase& Router)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return nullptr;
		}
		return FSlateApplication::Get().GetUserFocusedWidget(GetSlateUserIndex(Router));
	}

	/**
	 * Find the UMG widget that produced a Slate widget, or null when nothing in the tree owns it.
	 *
	 * UMG keeps no Slate-to-UWidget reverse map, so the owning activatable's widget tree is walked and
	 * each entry's cached Slate widget compared by pointer. Only the owner's own tree is searched: a
	 * nested user widget's contents belong to that widget's tree, and stopping at the boundary is what
	 * makes the result name a variable the caller can actually find on the owner.
	 */
	static UWidget* FindUMGWidgetForSlateWidget(const UUserWidget& Owner, const TSharedPtr<SWidget>& Target)
	{
		if (!Target.IsValid() || !Owner.WidgetTree)
		{
			return nullptr;
		}

		UWidget* Match = nullptr;
		Owner.WidgetTree->ForEachWidget([&Match, &Target](UWidget* Widget)
		{
			if (!Match && Widget && Widget->GetCachedWidget() == Target)
			{
				Match = Widget;
			}
		});
		return Match;
	}

	FString GetFocusedWidgetDebugName(const TSharedPtr<SWidget>& Widget)
	{
		if (!Widget.IsValid())
		{
			return FString();
		}

		/* Slate's own reflection metadata rather than FindUMGWidgetForSlateWidget: that helper needs an
		   owning activatable to search, so it comes up empty in exactly the case worth naming - focus
		   sitting outside the CommonUI tree. This walks up to the nearest UMG ancestor instead, which
		   also covers focus landing on a plain SButton that carries no metadata of its own. */
		return FReflectionMetaData::GetWidgetDebugInfo(Widget.Get());
	}

	static FString GetLeafmostWidgetClassForRouter(const UCommonUIActionRouterBase* Router)
	{
		if (Router)
		{
			if (const UCommonActivatableWidget* Leafmost = Router->GetLeafmostActivatableWidget())
			{
				return Leafmost->GetClass()->GetName();
			}
		}
		return FString();
	}

	FString GetLeafmostWidgetClass(int32 LocalPlayerIndex)
	{
		FString UnusedError;
		return GetLeafmostWidgetClassForRouter(FindRouterForPlayer(LocalPlayerIndex, UnusedError));
	}

	FString GetLeafmostWidgetClass(const ULocalPlayer* LocalPlayer)
	{
		return GetLeafmostWidgetClassForRouter(LocalPlayer ? LocalPlayer->GetSubsystem<UCommonUIActionRouterBase>() : nullptr);
	}

	TSharedPtr<SWidget> FindFocusedSlateWidget(int32 LocalPlayerIndex)
	{
		FString UnusedError;
		if (const UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, UnusedError))
		{
			return GetFocusedSlateWidget(*Router);
		}
		return nullptr;
	}

	// Inactive nodes stay on: excluding one drops its whole subtree, which would hide live descendants.
	static FString BuildTreeDumpFor(const UCommonUIActionRouterBase& Router, bool bIncludeBindings)
	{
		return Router.BuildActivatableTreeDebugString(bIncludeBindings, /*bIncludeChildren=*/true, /*bIncludeInactive=*/true);
	}

	FString BuildActivatableTreeDump(int32 LocalPlayerIndex, bool bIncludeBindings)
	{
		FString UnusedError;
		const UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, UnusedError);
		return Router ? BuildTreeDumpFor(*Router, bIncludeBindings) : FString();
	}

	FCommonUITreeSnapshot BuildTreeSnapshot(int32 LocalPlayerIndex, bool bIncludeFullDump, FString& OutError)
	{
		FCommonUITreeSnapshot Snapshot;

		UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, OutError);
		if (!Router)
		{
			return Snapshot;
		}

		Snapshot.LocalPlayerIndex = LocalPlayerIndex;
		Snapshot.ActiveInputMode = InputModeToString(Router->GetActiveInputMode());

		if (const UCommonActivatableWidget* Leafmost = Router->GetLeafmostActivatableWidget())
		{
			Snapshot.LeafmostWidgetName = Leafmost->GetName();
			Snapshot.LeafmostWidgetClass = Leafmost->GetClass()->GetName();
		}

#if !UE_BUILD_SHIPPING
		Snapshot.bActivatableTreeEnabled = Router->IsActivatableTreeEnabled();
		Snapshot.ActionDomainTableName = Router->GetActionDomainTableNameDebug();

		for (const UCommonUIActionRouterBase::FDebugRootNodeInfo& RootInfo : Router->GetRootNodesDebugInfo())
		{
			FCommonUIRootNodeInfo& Node = Snapshot.RootNodes.AddDefaulted_GetRef();
			Node.WidgetName = RootInfo.WidgetName;
			Node.ClassName = RootInfo.ClassName;
			Node.PaintLayer = RootInfo.PaintLayer;
			Node.bIsActivated = RootInfo.bIsActivated;
			Node.bIsActiveRoot = RootInfo.bIsActiveRoot;
		}

		for (const UCommonUIActionRouterBase::FDebugActionDomainRootInfo& DomainInfo : Router->GetActionDomainRootNodesDebugInfo())
		{
			FCommonUIDomainRootInfo& Domain = Snapshot.ActionDomainRoots.AddDefaulted_GetRef();
			Domain.DomainName = DomainInfo.DomainName;
			Domain.RootWidgetName = DomainInfo.RootWidgetName;
			Domain.RootClassName = DomainInfo.RootClassName;
			Domain.PaintLayer = DomainInfo.PaintLayer;
			Domain.bIsActivated = DomainInfo.bIsActivated;
			Domain.bIsActiveActionDomainRoot = DomainInfo.bIsActiveActionDomainRoot;
			Domain.LeafmostClassName = DomainInfo.LeafmostClassName;
			Domain.NumActionBindings = DomainInfo.NumActionBindings;
			Domain.ActionBindingNames = DomainInfo.ActionBindingNames;

			for (const UCommonUIActionRouterBase::FDebugChildNodeInfo& ChildInfo : DomainInfo.Children)
			{
				FCommonUIChildNodeInfo& Child = Domain.Children.AddDefaulted_GetRef();
				Child.WidgetName = ChildInfo.WidgetName;
				Child.ClassName = ChildInfo.ClassName;
				Child.bIsActivated = ChildInfo.bIsActivated;
				Child.bIsReceivingInput = ChildInfo.bIsReceivingInput;
				Child.NumActionBindings = ChildInfo.NumActionBindings;
				Child.ActionBindingNames = ChildInfo.ActionBindingNames;
			}
		}

		const UCommonUIActionRouterBase::FDebugActivatableTreeInfo TreeInfo = Router->GetActivatableTreeDebugInfo();
		Snapshot.TreeNodes.Reserve(TreeInfo.Nodes.Num());
		for (const UCommonUIActionRouterBase::FDebugTreeNodeInfo& NodeInfo : TreeInfo.Nodes)
		{
			FCommonUITreeNodeInfo& Node = Snapshot.TreeNodes.AddDefaulted_GetRef();
			Node.WidgetName = NodeInfo.WidgetName;
			Node.ClassName = NodeInfo.ClassName;
			Node.PaintLayer = NodeInfo.PaintLayer;
			Node.bIsActivated = NodeInfo.bIsActivated;
			Node.bSupportsActivationFocus = NodeInfo.bSupportsActivationFocus;
			Node.bIsReceivingInput = NodeInfo.bIsReceivingInput;
			Node.bIsInvalid = NodeInfo.bIsInvalid;
			Node.NumActionBindings = NodeInfo.NumActionBindings;
			Node.ParentIndex = NodeInfo.Parent;
			Node.Depth = NodeInfo.Depth;

			Node.Bindings.Reserve(NodeInfo.ActionBindings.Num());
			for (const UCommonUIActionRouterBase::FDebugTreeBindingInfo& BindingInfo : NodeInfo.ActionBindings)
			{
				FCommonUITreeBindingInfo& Binding = Node.Bindings.AddDefaulted_GetRef();
				Binding.ActionName = BindingInfo.ActionName.ToString();
				Binding.OwnerWidgetName = BindingInfo.OwnerWidgetName;
				Binding.InputMode = InputModeToString(BindingInfo.InputMode);
				Binding.bDisplayInActionBar = BindingInfo.bDisplayInActionBar;
				Binding.UserIndex = BindingInfo.UserIndex;
			}
		}

		Snapshot.TreeRoots.Reserve(TreeInfo.Roots.Num());
		for (const UCommonUIActionRouterBase::FDebugTreeRootInfo& RootInfo : TreeInfo.Roots)
		{
			FCommonUITreeRootInfo& Root = Snapshot.TreeRoots.AddDefaulted_GetRef();
			Root.NodeIndex = RootInfo.NodeIndex;
			Root.DomainName = RootInfo.DomainName;
			Root.bIsActiveRoot = RootInfo.bIsActiveRoot;
		}
#else
		OutError = TEXT("The CommonUI action router debug API is compiled out in Shipping; tree structure is unavailable.");
#endif // !UE_BUILD_SHIPPING

		if (bIncludeFullDump)
		{
			Snapshot.FullTreeDump = BuildTreeDumpFor(*Router, /*bIncludeBindings=*/true);
		}

		return Snapshot;
	}

	FCommonUIInputRoutingState BuildInputRoutingState(int32 LocalPlayerIndex, FString& OutError)
	{
		FCommonUIInputRoutingState State;

		UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, OutError);
		if (!Router)
		{
			return State;
		}

		State.LocalPlayerIndex = LocalPlayerIndex;
		State.ActiveInputMode = InputModeToString(Router->GetActiveInputMode());
		State.bCanProcessNormalGameInput = Router->CanProcessNormalGameInput();

		if (const UCommonActivatableWidget* Leafmost = Router->GetLeafmostActivatableWidget())
		{
			State.LeafmostWidgetClass = Leafmost->GetClass()->GetName();
		}

		// The input config records what CommonUI asked for; these record what the viewport and
		// controller actually ended up doing. They diverge when something outside CommonUI - a
		// gameplay stasis, a cinematic, a viewport-level input block - also has a say, and that
		// divergence is the whole answer whenever the tree looks correct but input still dies.
		if (const ULocalPlayer* LocalPlayer = Router->GetLocalPlayer())
		{
			// IgnoreInput() is a non-const virtual on FViewportClient, so the client is held non-const.
			if (UGameViewportClient* ViewportClient = LocalPlayer->ViewportClient)
			{
				State.bViewportIgnoringInput = ViewportClient->IgnoreInput();
			}

			// The player's own world, not the session's first: in a multi-client session they differ,
			// and asking the wrong world for this player's controller yields null.
			if (const APlayerController* PlayerController = LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()))
			{
				State.bPlayerControllerInputEnabled = PlayerController->InputEnabled();
				State.bPlayerControllerMoveInputIgnored = PlayerController->IsMoveInputIgnored();
				State.bPlayerControllerLookInputIgnored = PlayerController->IsLookInputIgnored();
				State.bShowMouseCursor = PlayerController->bShowMouseCursor;
			}
		}

		const UCommonInputSubsystem& InputSubsystem = Router->GetInputSubsystem();
		State.CurrentInputType = InputTypeToString(InputSubsystem.GetCurrentInputType());
		State.bInputMethodThrashing = InputSubsystem.HadAnyChangeOfInputMethodInTheLastThrashingWindow();
		for (const TPair<FName, ECommonInputType>& Lock : InputSubsystem.GetCurrentInputLocks())
		{
			State.InputTypeLocks.Add(FString::Printf(TEXT("%s=%s"), *Lock.Key.ToString(), *InputTypeToString(Lock.Value)));
		}

#if !UE_BUILD_SHIPPING
		State.bActivatableTreeEnabled = Router->IsActivatableTreeEnabled();

		if (const TOptional<FUIInputConfig>& InputConfig = Router->GetActiveInputConfigDebug())
		{
			State.bInputConfigSet = true;
			State.MouseCaptureMode = GetMouseCaptureModeName(InputConfig->GetMouseCaptureMode());
			State.MouseLockMode = GetMouseLockModeName(InputConfig->GetMouseLockMode());
			State.bHideCursorDuringViewportCapture = InputConfig->HideCursorDuringViewportCapture();
			State.bIgnoreMoveInput = InputConfig->bIgnoreMoveInput;
			State.bIgnoreLookInput = InputConfig->bIgnoreLookInput;
		}

		for (const FKey& HeldKey : Router->GetHeldKeysDebug())
		{
			State.HeldKeys.Add(HeldKey.ToString());
		}
#else
		OutError = TEXT("The CommonUI action router debug API is compiled out in Shipping; input config, held keys and tree state are unavailable.");
#endif // !UE_BUILD_SHIPPING

		if (const TSharedPtr<SWidget> FocusedWidget = GetFocusedSlateWidget(*Router))
		{
			State.FocusedSlateWidgetType = FocusedWidget->GetTypeAsString();
			State.FocusedWidgetDebugName = GetFocusedWidgetDebugName(FocusedWidget);
			State.FocusedSlateWidgetLocation = FocusedWidget->GetReadableLocation();
		}

		return State;
	}

	bool GatherActionBindings(int32 LocalPlayerIndex, TArray<FCommonUIActionBindingInfo>& OutBindings, FString& OutError)
	{
		const UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, OutError);
		if (!Router)
		{
			return false;
		}

		for (const FUIActionBindingHandle& Handle : Router->GatherActiveBindings())
		{
			const TSharedPtr<FUIActionBinding> Binding = FUIActionBinding::FindBinding(Handle);
			if (!Binding.IsValid())
			{
				continue;
			}

			FCommonUIActionBindingInfo& Info = OutBindings.AddDefaulted_GetRef();
			Info.LocalPlayerIndex = LocalPlayerIndex;
			Info.ActionName = Binding->ActionName.ToString();
			Info.InputMode = InputModeToString(Binding->InputMode);
			Info.bConsumesInput = Binding->bConsumesInput;
			Info.bIsPersistent = Binding->bIsPersistent;
			Info.bDisplayInActionBar = Binding->bDisplayInActionBar;
			Info.DebugString = Binding->ToDebugString();
			if (const UWidget* BoundWidget = Binding->BoundWidget.Get())
			{
				Info.BoundWidgetName = BoundWidget->GetName();
			}
		}
		return true;
	}

	FCommonUIFocusState BuildFocusState(int32 LocalPlayerIndex, FString& OutError)
	{
		FCommonUIFocusState FocusState;
		FocusState.LocalPlayerIndex = LocalPlayerIndex;

		UCommonUIActionRouterBase* Router = FindRouterForPlayer(LocalPlayerIndex, OutError);
		if (!Router)
		{
			return FocusState;
		}

		UCommonActivatableWidget* Leafmost = Router->GetLeafmostActivatableWidget();
		const TSharedPtr<SWidget> FocusedWidget = GetFocusedSlateWidget(*Router);
		UWidget* DesiredFocusTarget = Leafmost ? Leafmost->GetDesiredFocusTarget() : nullptr;
		UCommonActivatableWidget* FocusedOwningActivatable = nullptr;
		if (FocusedWidget.IsValid())
		{
			FocusedOwningActivatable = UCommonUIActionRouterBase::FindActivatable(FocusedWidget, Router->GetLocalPlayer());
		}

		FocusState.ActiveInputMode = InputModeToString(Router->GetActiveInputMode());
		FocusState.CurrentInputType = InputTypeToString(Router->GetInputSubsystem().GetCurrentInputType());
		if (Leafmost)
		{
			FocusState.LeafmostWidgetClass = Leafmost->GetClass()->GetName();
		}
		if (DesiredFocusTarget)
		{
			FocusState.DesiredFocusTargetName = DesiredFocusTarget->GetName();
		}
		if (FocusedWidget.IsValid())
		{
			FocusState.FocusedSlateWidgetType = FocusedWidget->GetTypeAsString();
			FocusState.FocusedWidgetDebugName = GetFocusedWidgetDebugName(FocusedWidget);
			FocusState.FocusedSlateWidgetLocation = FocusedWidget->GetReadableLocation();
		}
		if (FocusedOwningActivatable)
		{
			FocusState.FocusedOwningActivatableClass = FocusedOwningActivatable->GetClass()->GetName();
			FocusState.FocusedOwningActivatableName = FocusedOwningActivatable->GetName();

			/* The focused Slate widget usually belongs to the owning activatable's own tree, but a
			   focus target handed up from a nested user widget lives in that widget's tree instead, so
			   the leafmost is tried as well before giving up on a UMG identity. */
			UWidget* FocusedUMGWidget = FindUMGWidgetForSlateWidget(*FocusedOwningActivatable, FocusedWidget);
			if (!FocusedUMGWidget && Leafmost && Leafmost != FocusedOwningActivatable)
			{
				FocusedUMGWidget = FindUMGWidgetForSlateWidget(*Leafmost, FocusedWidget);
			}
			if (FocusedUMGWidget)
			{
				FocusState.FocusedUMGWidgetName = FocusedUMGWidget->GetName();
				FocusState.FocusedUMGWidgetClass = FocusedUMGWidget->GetClass()->GetName();
			}
			FocusState.bFocusedWidgetInActiveRoot = Router->IsWidgetInActiveRoot(FocusedOwningActivatable);
			FocusState.bFocusedWidgetInLeafmostHierarchy = Router->IsWidgetInLeafmostNodeHierarchy(*FocusedOwningActivatable);
		}

		return FocusState;
	}

	void GatherLiveActivatableWidgets(int32 LocalPlayerIndex, TArray<UCommonActivatableWidget*>& OutWidgets)
	{
		for (TObjectIterator<UCommonActivatableWidget> WidgetIterator; WidgetIterator; ++WidgetIterator)
		{
			UCommonActivatableWidget* Widget = *WidgetIterator;

			// Any PIE world rather than one of them, so a second client's widgets are reachable. The
			// player filter below still narrows to one client; without it every client is gathered,
			// which is what a caller asking for all players wants.
			const UWorld* WidgetWorld = IsValid(Widget) ? Widget->GetWorld() : nullptr;
			if (!WidgetWorld || !WidgetWorld->IsPlayInEditor())
			{
				continue;
			}
			if (LocalPlayerIndex != INDEX_NONE && ResolvePlayerIndexForWidget(*Widget) != LocalPlayerIndex)
			{
				continue;
			}
			OutWidgets.Add(Widget);
		}
	}

	static bool MeetsActivationRequirement(const UCommonActivatableWidget& Widget, ECommonUIActivationRequirement Requirement)
	{
		switch (Requirement)
		{
		case ECommonUIActivationRequirement::MustBeInactive: return !Widget.IsActivated();
		case ECommonUIActivationRequirement::MustBeActive:   return Widget.IsActivated();
		default: return true;
		}
	}

	static FString DescribeCandidates(const TArray<UCommonActivatableWidget*>& Candidates)
	{
		TArray<FString> Descriptions;
		Descriptions.Reserve(Candidates.Num());
		for (const UCommonActivatableWidget* Candidate : Candidates)
		{
			Descriptions.Add(FString::Printf(TEXT("%s (%s) [Player%d, %s]"),
				*Candidate->GetName(),
				*Candidate->GetClass()->GetName(),
				ResolvePlayerIndexForWidget(*Candidate),
				Candidate->IsActivated() ? TEXT("Active") : TEXT("Inactive")));
		}
		return FString::Join(Descriptions, TEXT(", "));
	}

	UCommonActivatableWidget* SelectActivatableWidgetByName(const TArray<UCommonActivatableWidget*>& Candidates, const FString& WidgetName, int32 LocalPlayerIndex, ECommonUIActivationRequirement Requirement, FString& OutError)
	{
		if (WidgetName.IsEmpty())
		{
			OutError = TEXT("WidgetName is empty. Pass part of the widget's object or class name.");
			return nullptr;
		}

		TArray<UCommonActivatableWidget*> ExactMatches;
		TArray<UCommonActivatableWidget*> SubstringMatches;
		for (UCommonActivatableWidget* Widget : Candidates)
		{
			if (!MeetsActivationRequirement(*Widget, Requirement))
			{
				continue;
			}

			const FString ObjectName = Widget->GetName();
			const FString ClassName = Widget->GetClass()->GetName();
			if (WidgetName.Equals(ObjectName, ESearchCase::IgnoreCase) || WidgetName.Equals(ClassName, ESearchCase::IgnoreCase))
			{
				ExactMatches.Add(Widget);
			}
			else if (ObjectName.Contains(WidgetName, ESearchCase::IgnoreCase) || ClassName.Contains(WidgetName, ESearchCase::IgnoreCase))
			{
				SubstringMatches.Add(Widget);
			}
		}

		const TArray<UCommonActivatableWidget*>& Matches = ExactMatches.Num() > 0 ? ExactMatches : SubstringMatches;
		if (Matches.Num() == 1)
		{
			return Matches[0];
		}

		const FString PlayerScope = LocalPlayerIndex == INDEX_NONE
			? FString()
			: FString::Printf(TEXT(" for local player %d"), LocalPlayerIndex);

		if (Matches.Num() == 0)
		{
			const TCHAR* RequirementText = TEXT("");
			switch (Requirement)
			{
			case ECommonUIActivationRequirement::MustBeInactive: RequirementText = TEXT(" inactive"); break;
			case ECommonUIActivationRequirement::MustBeActive:   RequirementText = TEXT(" active"); break;
			default: break;
			}

			OutError = FString::Printf(TEXT("No live%s activatable widget matching '%s'%s. %d live activatable widgets exist: %s"),
				RequirementText, *WidgetName, *PlayerScope, Candidates.Num(), *DescribeCandidates(Candidates));
			return nullptr;
		}

		OutError = FString::Printf(TEXT("Ambiguous widget name '%s'%s - %d matches: %s. Use a longer or exact name."),
			*WidgetName, *PlayerScope, Matches.Num(), *DescribeCandidates(Matches));
		return nullptr;
	}

	UCommonActivatableWidget* FindLiveActivatableWidget(const FString& WidgetName, int32 LocalPlayerIndex, ECommonUIActivationRequirement Requirement, FString& OutError)
	{
		if (!ResolvePIEGameInstanceChecked(OutError))
		{
			return nullptr;
		}

		TArray<UCommonActivatableWidget*> LiveWidgets;
		GatherLiveActivatableWidgets(LocalPlayerIndex, LiveWidgets);

		return SelectActivatableWidgetByName(LiveWidgets, WidgetName, LocalPlayerIndex, Requirement, OutError);
	}
}
