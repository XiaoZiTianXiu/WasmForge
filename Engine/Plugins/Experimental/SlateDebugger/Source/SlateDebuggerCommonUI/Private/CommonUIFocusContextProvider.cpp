// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIFocusContextProvider.h"
#include "Input/CommonUIActionRouterBase.h"
#include "CommonInputModeTypes.h"
#include "CommonActivatableWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Editor.h" // GEditor

namespace UE::SlateDebugger::CommonUI::Private
{
	// Resolve the GameInstance to inspect. This is a PIE-only tool, so prefer the PIE world's
	// GameInstance rather than GWorld (which in the editor points at the editor world). Falls
	// back to GWorld's GameInstance if no PIE world is available.
	static UGameInstance* ResolvePIEGameInstance()
	{
		if (GEditor && GEditor->PlayWorld)
		{
			if (UGameInstance* GI = GEditor->PlayWorld->GetGameInstance())
			{
				return GI;
			}
		}

		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.WorldType == EWorldType::PIE && Context.OwningGameInstance)
				{
					return Context.OwningGameInstance;
				}
			}
		}

		if (GWorld)
		{
			return GWorld->GetGameInstance();
		}
		return nullptr;
	}

	static UCommonUIActionRouterBase* FindRouterForUser(int32 UserIndex)
	{
		UGameInstance* GI = ResolvePIEGameInstance();
		if (!GI) { return nullptr; }
		for (ULocalPlayer* LP : GI->GetLocalPlayers())
		{
			if (!LP) { continue; }
			if (UCommonUIActionRouterBase* Router = LP->GetSubsystem<UCommonUIActionRouterBase>())
			{
				if (Router->GetLocalPlayerIndex() == UserIndex)
				{
					return Router;
				}
			}
		}
		return nullptr;
	}

	static FString InputModeToString(ECommonInputMode Mode)
	{
		switch (Mode)
		{
		case ECommonInputMode::Menu: return TEXT("Menu");
		case ECommonInputMode::Game: return TEXT("Game");
		case ECommonInputMode::All:  return TEXT("All");
		default: return TEXT("Unknown");
		}
	}

	static void AddEntry(TArray<FNavLogContextEntry>& OutContext, const TCHAR* Key, const FString& Value)
	{
		if (!Value.IsEmpty())
		{
			FNavLogContextEntry& Entry = OutContext.AddDefaulted_GetRef();
			Entry.Source = TEXT("CommonUI");
			Entry.Key = Key;
			Entry.Value = Value;
		}
	}
}

void FCommonUIFocusContextProvider::GatherFocusContext(int32 UserIndex, TArray<FNavLogContextEntry>& OutContext) const
{
	using namespace UE::SlateDebugger::CommonUI::Private;

	UCommonUIActionRouterBase* Router = FindRouterForUser(UserIndex);
	if (!Router) { return; }

	AddEntry(OutContext, TEXT("ActiveInputMode"), InputModeToString(Router->GetActiveInputMode()));

#if !UE_BUILD_SHIPPING
	for (const UCommonUIActionRouterBase::FDebugActionDomainRootInfo& Root
		 : Router->GetActionDomainRootNodesDebugInfo())
	{
		if (Root.bIsActiveActionDomainRoot)
		{
			AddEntry(OutContext, TEXT("ActiveRootWidget"), Root.RootWidgetName.IsEmpty() ? Root.RootClassName : Root.RootWidgetName);
			AddEntry(OutContext, TEXT("ActionDomain"), Root.DomainName);
			break;
		}
	}
#endif

	if (const UCommonActivatableWidget* Leaf = Router->GetLeafmostActivatableWidget())
	{
		AddEntry(OutContext, TEXT("LeafmostWidget"), Leaf->GetClass()->GetName());
	}
}
