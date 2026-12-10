// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AIAssistantTestFlags.h"
#include "AIAssistantToolMenuPrompts.h"
#include "IEditorAIPromptProvider.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuEntry.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"

#define LOCTEXT_NAMESPACE "AIAssistantToolMenuPromptsTest"

BEGIN_DEFINE_SPEC(FAIAssistantToolMenuPromptsSpec, "AIAssistant.Assistant.ToolMenuPrompts", AIAssistantTest::Flags)

	static inline const FName TestMenuName = "AIAssistantToolMenuPromptsTestMenu";

	/** Registers the menu used by the test, removing any menu left over from an earlier case first */
	static UToolMenu* RegisterTestMenu()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();
		ToolMenus->RemoveMenu(TestMenuName);
		return ToolMenus->RegisterMenu(TestMenuName);
	}

	static TSharedRef<FEditorAIPromptEntry> MakeTestEntry(const FName InName)
	{
		TSharedRef<FEditorAIPromptEntry> Entry = MakeShared<FEditorAIPromptEntry>();
		Entry->Name = InName;
		Entry->Label = LOCTEXT("EntryLabel", "Test Entry");
		Entry->ToolTip = LOCTEXT("EntryToolTip", "Test Entry Tool Tip");
		Entry->Icon = FSlateIcon("TestStyleSet", "TestStyle");
		Entry->OnBuildRequest = [](const FToolMenuContext&)
		{
			return FEditorAIPromptRequest{ LOCTEXT("EntryPrompt", "Test prompt"), FString() };
		};
		return Entry;
	}

END_DEFINE_SPEC(FAIAssistantToolMenuPromptsSpec)


void FAIAssistantToolMenuPromptsSpec::Define()
{
	using namespace UE::AIAssistant;

	AfterEach([this]()
	{
		if (UToolMenus* ToolMenus = UToolMenus::TryGet())
		{
			ToolMenus->RemoveMenu(TestMenuName);
		}
	});

	Describe(TEXT("AddMenuEntry"), [this]()
	{
		It(TEXT("adds multiple named entries to the same AI Assistant section"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName FirstMenuEntryName = "FirstEntry";
			const FName SecondMenuEntryName = "SecondEntry";
			const TSharedRef<FEditorAIPromptEntry> FirstPromptEntry = MakeTestEntry(FirstMenuEntryName);
			const TSharedRef<FEditorAIPromptEntry> SecondPromptEntry = MakeTestEntry(SecondMenuEntryName);

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, FirstPromptEntry);
			Prompts.AddMenuEntry(*Menu, SecondPromptEntry);

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			TestEqual(TEXT("Entries in the section"), Section->Blocks.Num(), 2);

			FToolMenuEntry* FirstEntry = Section->FindEntry(FirstMenuEntryName);
			if (!TestNotNull(TEXT("First entry"), FirstEntry))
			{
				return;
			}

			TestNotNull(TEXT("Second entry"), Section->FindEntry(SecondMenuEntryName));

			const FToolMenuContext EmptyContext;
			TestTrue(TEXT("First entry label"),
				FirstEntry->Label.Get().EqualTo(FirstPromptEntry->GetLabel(EmptyContext)));
			TestTrue(TEXT("First entry tooltip"),
				FirstEntry->ToolTip.Get().EqualTo(FirstPromptEntry->GetToolTip(EmptyContext)));
			TestTrue(TEXT("First entry icon"),
				FirstEntry->Icon.Get() == FirstPromptEntry->GetIcon(EmptyContext));
		});

		It(TEXT("adds multiple unnamed entries to the same AI Assistant section"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, MakeTestEntry(NAME_None));
			Prompts.AddMenuEntry(*Menu, MakeTestEntry(NAME_None));

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			TestEqual(TEXT("Entries in the section"), Section->Blocks.Num(), 2);
		});

		It(TEXT("replaces an existing entry when a menu entry with the same name is added"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName MenuEntryName = "TestMenuEntryName";
			const TSharedRef<FEditorAIPromptEntry> FirstPromptEntry = MakeTestEntry(MenuEntryName);
			const TSharedRef<FEditorAIPromptEntry> SecondPromptEntry = MakeTestEntry(MenuEntryName);
			SecondPromptEntry->Label = LOCTEXT("SecondEntryLabel", "Second Test Entry");

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, FirstPromptEntry);
			Prompts.AddMenuEntry(*Menu, SecondPromptEntry);

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			TestEqual(TEXT("Entries in the section"), Section->Blocks.Num(), 1);

			FToolMenuEntry* MenuEntry = Section->FindEntry(MenuEntryName);
			if (!TestNotNull(TEXT("Entry"), MenuEntry))
			{
				return;
			}

			TestTrue(TEXT("Entry label"),
				MenuEntry->Label.Get().EqualTo(SecondPromptEntry->GetLabel(FToolMenuContext())));
		});

		It(TEXT("adds its own section when the menu already has one named after the entry"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName SharedName = "Analyze";
			Menu->AddSection(SharedName, LOCTEXT("CallerSectionLabel", "Caller Section"));
			const int32 SectionsBeforeAdd = Menu->Sections.Num();

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, MakeTestEntry(SharedName));

			TestEqual(TEXT("Sections in the menu"), Menu->Sections.Num(), SectionsBeforeAdd + 1);
			TestNotNull(TEXT("Caller section"), Menu->FindSection(SharedName));
			TestNotNull(TEXT("Dynamic section"), Menu->FindSection(FToolMenuPrompts::MakeDynamicSectionName(SharedName)));
		});

		It(TEXT("adds an entry that is disabled when the prompt cannot execute"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName MenuEntryName = "TestMenuEntryName";
			const TSharedRef<FEditorAIPromptEntry> Entry = MakeTestEntry(MenuEntryName);
			Entry->OnCanExecute = [](const FToolMenuContext&) { return false; };

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, Entry);

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			FToolMenuEntry* MenuEntry = Section->FindEntry(MenuEntryName);
			if (!TestNotNull(TEXT("Entry"), MenuEntry))
			{
				return;
			}

			TestFalse(TEXT("Entry can execute"), MenuEntry->TryExecuteToolUIAction(FToolMenuContext()));
		});

		It(TEXT("adds an entry that is disabled when the prompt has no build delegate"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName MenuEntryName = "TestMenuEntryName";
			const TSharedRef<FEditorAIPromptEntry> Entry = MakeTestEntry(MenuEntryName);
			Entry->OnBuildRequest = {};

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, Entry);

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			FToolMenuEntry* MenuEntry = Section->FindEntry(MenuEntryName);
			if (!TestNotNull(TEXT("Entry"), MenuEntry))
			{
				return;
			}

			TestFalse(TEXT("Entry can execute"), MenuEntry->TryExecuteToolUIAction(FToolMenuContext()));
		});

		It(TEXT("adds an entry that is enabled when the prompt can execute and has a build delegate"), [this]()
		{
			UToolMenu* Menu = RegisterTestMenu();
			if (!TestNotNull(TEXT("Registered menu"), Menu))
			{
				return;
			}

			const FName MenuEntryName = "TestMenuEntryName";
			const TSharedRef<FEditorAIPromptEntry> Entry = MakeTestEntry(MenuEntryName);

			// TryExecuteToolUIAction runs the action because the entry is enabled. We do not want the AI Assistant
			// to process a prompt here, so we leave the prompt blank which will avoid sending it.
			// The expected warning proves that it reached that point.
			Entry->OnBuildRequest = [](const FToolMenuContext&) { return FEditorAIPromptRequest(); };
			AddExpectedMessagePlain(TEXT("has no visible prompt"), ELogVerbosity::Warning);

			FToolMenuPrompts Prompts;
			Prompts.AddMenuEntry(*Menu, Entry);

			UToolMenu* Generated = UToolMenus::Get()->GenerateMenu(TestMenuName, FToolMenuContext());
			if (!TestNotNull(TEXT("Generated menu"), Generated))
			{
				return;
			}

			FToolMenuSection* Section = Generated->FindSection(FToolMenuPrompts::SectionName);
			if (!TestNotNull(TEXT("AI Assistant section"), Section))
			{
				return;
			}

			FToolMenuEntry* MenuEntry = Section->FindEntry(MenuEntryName);
			if (!TestNotNull(TEXT("Entry"), MenuEntry))
			{
				return;
			}

			TestTrue(TEXT("Entry can execute"), MenuEntry->TryExecuteToolUIAction(FToolMenuContext()));
		});
	});
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS
