// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/MarkingMenuTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "Editor/Transactor.h"
#include "Framework/Commands/InputChord.h"
#include "GenericPlatform/GenericApplication.h"
#include "IMarkingMenusModule.h"
#include "MarkingMenuSettings.h"
#include "Styling/AppStyle.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuOwner.h"
#include "ToolMenus.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "MarkingMenusTest"

namespace UE::MarkingMenus::Tests
{
	FMarkingMenuTestCommands::FMarkingMenuTestCommands()
		: TCommands<FMarkingMenuTestCommands>(TEXT("MarkingMenusTest"), LOCTEXT("MarkingMenusTestContext", "Marking Menus Test"), NAME_None, FAppStyle::GetAppStyleSetName())
	{
	}

	void FMarkingMenuTestCommands::RegisterCommands()
	{
		UI_COMMAND(Trigger, "Test Trigger", "Test trigger command", EUserInterfaceActionType::Button, FInputChord(EKeys::SpaceBar));
		UI_COMMAND(AltTrigger, "Test Alt Trigger", "Alternate test trigger command", EUserInterfaceActionType::Button, FInputChord(EKeys::F8));
		UI_COMMAND(MouseTrigger, "Test Mouse Trigger", "Test key+mouse trigger command", EUserInterfaceActionType::Button, FInputChord(EKeys::F9));
		UI_COMMAND(EntryCommand, "Test Entry", "Test menu entry command", EUserInterfaceActionType::Button, FInputChord());
	}

	FScopedTestCommands::FScopedTestCommands()
	{
		if (!FMarkingMenuTestCommands::IsRegistered())
		{
			FMarkingMenuTestCommands::Register();
			bDidRegister = true;
		}
	}

	FScopedTestCommands::~FScopedTestCommands()
	{
		if (bDidRegister)
		{
			FMarkingMenuTestCommands::Unregister();
		}
	}

	int32 FTestContextProvider::Match(const FMarkingMenuInvocation& InInvocation) const
	{
		return MatchIndex;
	}

	void FTestContextProvider::PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const
	{
		if (CommandList.IsValid())
		{
			OutContext.AppendCommandList(CommandList);
		}
	}

	bool FTestContextProvider::PopulatePreviewContext(FToolMenuContext& OutContext) const
	{
		if (bHasPreviewContext && CommandList.IsValid())
		{
			OutContext.AppendCommandList(CommandList);
		}
		return bHasPreviewContext;
	}

	FScopedMarkingMenuSettingsSandbox::FScopedMarkingMenuSettingsSandbox()
	{
		ConfigRestore.Emplace(GetMutableDefault<UMarkingMenuUserSettings>());
		if (GEditor == nullptr)
		{
			return;
		}

		UndoBuffer.Reset(NewObject<UTransBuffer>(GetTransientPackage()));
		if (!UndoBuffer.IsValid())
		{
			return;
		}
		UndoBuffer->Initialize(16 * 1024 * 1024);

		PreviousTransactor.Reset(GEditor->Trans.Get());
		GEditor->Trans = UndoBuffer.Get();
	}

	FScopedMarkingMenuSettingsSandbox::~FScopedMarkingMenuSettingsSandbox()
	{
		// The editor gets its own buffer back before the config restore, whose property notifications must not record into the private one.
		if (UndoBuffer.IsValid() && GEditor != nullptr)
		{
			GEditor->Trans = PreviousTransactor.Get();
		}
	}

	bool FScopedMarkingMenuSettingsSandbox::IsValid() const
	{
		return UndoBuffer.IsValid() && GEditor != nullptr;
	}

	int32 FScopedMarkingMenuSettingsSandbox::GetUndoCount() const
	{
		return UndoBuffer.IsValid() ? UndoBuffer->GetQueueLength() : 0;
	}

	FScopedTestMenu::FScopedTestMenu(FName InMenuName, TFunctionRef<void(UToolMenu&)> InPopulate)
		: MenuName(InMenuName)
	{
		if (UToolMenu* Menu = UToolMenus::Get()->RegisterMenu(MenuName))
		{
			InPopulate(*Menu);
		}
	}

	FScopedTestMenu::~FScopedTestMenu()
	{
		UToolMenus::Get()->RemoveMenu(MenuName);
	}

	UToolMenu* FScopedTestMenu::Generate(const FToolMenuContext& InContext) const
	{
		return UToolMenus::Get()->GenerateMenu(MenuName, InContext);
	}

	FScopedTestTriggers::FScopedTestTriggers(TConstArrayView<FMarkingMenuTrigger> InTriggers)
	{
		IMarkingMenusModule& Module = IMarkingMenusModule::Get();
		for (const FMarkingMenuTrigger& Trigger : InTriggers)
		{
			Module.RegisterTrigger(Trigger, FToolMenuOwner(FName("MarkingMenusTest.Triggers")));
		}
	}

	FScopedTestTriggers::~FScopedTestTriggers()
	{
		if (IMarkingMenusModule::IsAvailable())
		{
			IMarkingMenusModule::Get().UnregisterOwner(FToolMenuOwner(FName("MarkingMenusTest.Triggers")));
		}
	}

	FMarkingMenuTrigger MakeTestMenuTrigger(FName InName, FName InMenuName, const FText& InDisplayName)
	{
		FMarkingMenuTrigger Trigger;
		Trigger.Name = InName;
		Trigger.MenuName = InMenuName;
		Trigger.DisplayName = InDisplayName;
		return Trigger;
	}

	FFakeInputHost::FFakeInputHost()
		: Window(SNew(SWindow))
	{
	}

	double FFakeInputHost::GetCurrentTime() const
	{
		return CurrentTime;
	}

	bool FFakeInputHost::IsMarkingMenuEnabled() const
	{
		return bEnabled;
	}

	FMarkingMenuInputSettings FFakeInputHost::GetInputSettings() const
	{
		return Settings;
	}

	const FMarkingMenuCustomization* FFakeInputHost::FindMenuCustomization(FName InMenuName) const
	{
		return MenuCustomizations.FindByPredicate([InMenuName](const FMarkingMenuCustomization& InCustomization)
		{
			return InCustomization.MenuName == InMenuName;
		});
	}

	const FMarkingMenuTriggerOverride* FFakeInputHost::FindTriggerOverride(FName InTriggerName) const
	{
		return TriggerOverrides.FindByPredicate([InTriggerName](const FMarkingMenuTriggerOverride& InOverride)
		{
			return InOverride.TriggerName == InTriggerName;
		});
	}

	bool FFakeInputHost::IsCustomMenu(FName InMenuName) const
	{
		return CustomMenuNames.Contains(InMenuName);
	}

	bool FFakeInputHost::IsTextEntryFocused() const
	{
		return bTextEntryFocused;
	}

	bool FFakeInputHost::IsModalOrMenuOpen() const
	{
		return bModalOrMenuOpen;
	}

	bool FFakeInputHost::IsMouseBusy(const FKey& InIgnoredButton) const
	{
		LastIgnoredButton = InIgnoredButton;
		return bMouseBusy;
	}

	bool FFakeInputHost::IsApplicationActive() const
	{
		return bApplicationActive;
	}

	FVector2f FFakeInputHost::GetCursorScreenPosition() const
	{
		return CursorPosition;
	}

	FMarkingMenuInvocation FFakeInputHost::MakeInvocation(const FVector2f& InScreenPosition) const
	{
		FMarkingMenuInvocation Invocation;
		Invocation.ScreenPosition = InScreenPosition;
		Invocation.DPIScale = DPIScale;
		Invocation.Window = Window;
		return Invocation;
	}

	void FFakeInputHost::ReplayKeyDown(const FKeyEvent& InKeyEvent)
	{
		ReplayedDowns.Add(InKeyEvent);
		if (OnReplay)
		{
			OnReplay();
		}
	}

	void FFakeInputHost::ShowMenuOverlay(const TSharedRef<SWindow>& InWindow, const TSharedRef<const FMarkingMenuViewState>& InViewState)
	{
		// InWindow is deliberately not stored: holding it would keep a closed window alive.
		++ShowCount;
		ShownViewState = InViewState;
	}

	void FFakeInputHost::HideMenuOverlay()
	{
		++HideCount;
	}

	FKeyEvent MakeKeyEvent(FKey InKey, bool bInIsRepeat, const FModifierKeysState& InModifiers)
	{
		return FKeyEvent(InKey, InModifiers, 0u, bInIsRepeat, 0u, 0u);
	}

	FPointerEvent MakeMouseMove(const FVector2f& InScreenPosition)
	{
		return FPointerEvent(0u, InScreenPosition, InScreenPosition, TSet<FKey>(), EKeys::Invalid, 0.0f, FModifierKeysState());
	}

	FPointerEvent MakeMouseButton(FKey InButton, const FVector2f& InScreenPosition)
	{
		TSet<FKey> PressedButtons;
		PressedButtons.Add(InButton);
		return FPointerEvent(0u, InScreenPosition, InScreenPosition, PressedButtons, InButton, 0.0f, FModifierKeysState());
	}
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
