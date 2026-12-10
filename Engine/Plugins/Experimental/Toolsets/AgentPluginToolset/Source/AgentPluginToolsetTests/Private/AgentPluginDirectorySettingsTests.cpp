// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SAgentPluginDirectorySettings.h"

#include "Async/TaskGraphInterfaces.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AgentPluginToolset::Tests
{
	const auto DirectorySettingsTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

BEGIN_DEFINE_SPEC(FAgentPluginDirectorySettingsSpec, "AIAssistant.Toolsets.AgentPluginToolset.DirectorySettings", DirectorySettingsTestFlags)
	FString TemporaryDirectory;
	TSharedPtr<SEditableTextBox> FindPathEditor(const TSharedRef<SWidget>& Widget);
END_DEFINE_SPEC(FAgentPluginDirectorySettingsSpec)

TSharedPtr<SEditableTextBox> FAgentPluginDirectorySettingsSpec::FindPathEditor(const TSharedRef<SWidget>& Widget)
{
	if (Widget->GetType() == FName(TEXT("SEditableTextBox")))
	{
		return StaticCastSharedRef<SEditableTextBox>(Widget);
	}
	FChildren* Children = Widget->GetChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (TSharedPtr<SEditableTextBox> Editor = FindPathEditor(Children->GetChildAt(Index)))
		{
			return Editor;
		}
	}
	return nullptr;
}

void FAgentPluginDirectorySettingsSpec::Define()
{
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString()));
		FPaths::NormalizeDirectoryName(TemporaryDirectory);
		TestTrue(TEXT("Temporary directory created"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
	});

	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
		TemporaryDirectory.Reset();
	});

	It("Returns normalized directory settings.", [this]()
	{
		const FString Directory = FPaths::Combine(TemporaryDirectory, TEXT("Normalized"));
		IFileManager::Get().MakeDirectory(*Directory, true);
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ FString(TEXT("  ")) + Directory + TEXT("/  ") });
		const TArray<FString> Directories = Settings->GetAgentPluginDirectories();
		TestEqual(TEXT("One normalized directory"), Directories.Num(), 1);
		TestEqual(TEXT("Normalized directory"), Directories[0], Directory);
	});

	It("Keeps unavailable directories without a synchronous availability check.", [this]()
	{
		const FString MissingDirectory = FPaths::Combine(TemporaryDirectory, TEXT("NotCreated"));
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ MissingDirectory });
		TestEqual(TEXT("Unavailable directory retained"), Settings->GetAgentPluginDirectories(), TArray<FString>{ MissingDirectory });
	});

	It("Cancels the preview when settings are destroyed.", [this]()
	{
		TSharedPtr<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ TemporaryDirectory });
		const TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> Cancellation = Settings->DirectoryPreviewCancellation;
		if (!TestTrue(TEXT("Preview has cancellation state"), Cancellation.IsValid()))
		{
			return;
		}
		TestFalse(TEXT("Preview starts uncanceled"), Cancellation->load());
		Settings.Reset();
		TestTrue(TEXT("Destruction cancels preview"), Cancellation->load());
	});

	It("Cancels the preview when no directory remains selected.", [this]()
	{
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ TemporaryDirectory });
		const TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> Cancellation = Settings->DirectoryPreviewCancellation;
		if (!TestTrue(TEXT("Preview has cancellation state"), Cancellation.IsValid()))
		{
			return;
		}
		Settings->SetAgentPluginDirectories({});
		TestTrue(TEXT("Clearing directories cancels preview"), Cancellation->load());
		TestFalse(TEXT("No preview remains active"), Settings->DirectoryPreviewCancellation.IsValid());
	});

	It("Cancels the previous preview when the directory changes.", [this]()
	{
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ TemporaryDirectory });
		const TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> Cancellation = Settings->DirectoryPreviewCancellation;
		if (!TestTrue(TEXT("Preview has cancellation state"), Cancellation.IsValid()))
		{
			return;
		}
		Settings->SetAgentPluginDirectories({ FPaths::Combine(TemporaryDirectory, TEXT("Other")) });
		TestTrue(TEXT("Changing directories cancels preview"), Cancellation->load());
		TestTrue(TEXT("Replacement preview has independent cancellation"), Settings->DirectoryPreviewCancellation.IsValid() && Settings->DirectoryPreviewCancellation != Cancellation && !Settings->DirectoryPreviewCancellation->load());
	});

	It("Preserves the path editor and uncommitted text when the preview completes.", [this]()
	{
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ TemporaryDirectory });
		const TSharedPtr<SEditableTextBox> Editor = FindPathEditor(Settings);
		if (!TestTrue(TEXT("Path editor exists"), Editor.IsValid()))
		{
			return;
		}
		const TSharedPtr<SWidget> Parent = Editor->GetParentWidget();
		const FString PendingPath = FPaths::Combine(TemporaryDirectory, TEXT("Uncommitted"));
		Editor->SetText(FText::FromString(PendingPath));
		TestFalse(TEXT("Preview starts pending"), Settings->DirectoryPreview.IsSet());
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!Settings->DirectoryPreview.IsSet() && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		TestTrue(TEXT("Preview completed"), Settings->DirectoryPreview.IsSet());
		TestTrue(TEXT("Path editor remains in the widget tree"), FindPathEditor(Settings) == Editor);
		TestTrue(TEXT("Path editor keeps its parent"), Editor->GetParentWidget() == Parent);
		TestEqual(TEXT("Uncommitted text remains"), Editor->GetText().ToString(), PendingPath);
		TestEqual(TEXT("Preview completion does not commit the edit"), Settings->GetAgentPluginDirectories(), TArray<FString>{ TemporaryDirectory });
	});

	It("Shows capability counts first and expands skill and agent descriptions independently.", [this]()
	{
		const FString SkillsDirectory = FPaths::Combine(TemporaryDirectory, TEXT("skills/example"));
		const FString AgentsDirectory = FPaths::Combine(TemporaryDirectory, TEXT("agents"));
		TestTrue(TEXT("Skill directory created"), IFileManager::Get().MakeDirectory(*SkillsDirectory, true));
		TestTrue(TEXT("Agent directory created"), IFileManager::Get().MakeDirectory(*AgentsDirectory, true));
		const FString SkillDescription = TEXT("A complete skill description that remains available when the row is expanded.");
		const FString AgentDescription = TEXT("A complete agent description that remains available when the row is expanded.");
		TestTrue(TEXT("Skill written"), FFileHelper::SaveStringToFile(FString::Printf(TEXT("---\nname: example\ndescription: %s\n---\nSkill instructions.\n"), *SkillDescription), *FPaths::Combine(SkillsDirectory, TEXT("SKILL.md"))));
		TestTrue(TEXT("Agent written"), FFileHelper::SaveStringToFile(FString::Printf(TEXT("---\ndescription: %s\n---\nAgent instructions.\n"), *AgentDescription), *FPaths::Combine(AgentsDirectory, TEXT("example.md"))));
		TSharedRef<SAgentPluginDirectorySettings> Settings = SNew(SAgentPluginDirectorySettings).AgentPluginDirectories(TArray<FString>{ TemporaryDirectory });
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!Settings->DirectoryPreview.IsSet() && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		if (!TestTrue(TEXT("Preview completed"), Settings->DirectoryPreview.IsSet()))
		{
			return;
		}
		TestEqual(TEXT("One skill found"), Settings->DirectoryPreview->Skills.Num(), 1);
		TestEqual(TEXT("One agent found"), Settings->DirectoryPreview->Agents.Num(), 1);
		const TSharedRef<SWidget> FirstPreviewWidget = Settings->DirectoryPreviewDetails->GetChildren()->GetChildAt(0);
		if (TestEqual(TEXT("Counts use a text heading"), FirstPreviewWidget->GetType(), FName(TEXT("STextBlock"))))
		{
			TestEqual(TEXT("Counts precede metadata"), StaticCastSharedRef<STextBlock>(FirstPreviewWidget)->GetText().ToString(), TEXT("Skills: 1 | Agents: 1 | Skipped: 0"));
		}
		TArray<TSharedRef<SExpandableArea>> Descriptions;
		TArray<FString> PreviewText;
		TFunction<void(const TSharedRef<SWidget>&)> VisitWidget = [&VisitWidget, &Descriptions, &PreviewText](const TSharedRef<SWidget>& Widget)
		{
			if (Widget->GetType() == FName(TEXT("SExpandableArea")))
			{
				Descriptions.Add(StaticCastSharedRef<SExpandableArea>(Widget));
			}
			if (Widget->GetType() == FName(TEXT("STextBlock")))
			{
				PreviewText.Add(StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString());
			}
			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Index < Children->Num(); ++Index)
			{
				VisitWidget(Children->GetChildAt(Index));
			}
		};
		VisitWidget(Settings->DirectoryPreviewDetails.ToSharedRef());
		TestTrue(TEXT("Full skill description retained"), PreviewText.Contains(SkillDescription));
		TestTrue(TEXT("Full agent description retained"), PreviewText.Contains(AgentDescription));
		if (TestEqual(TEXT("Both capabilities have expandable descriptions"), Descriptions.Num(), 2))
		{
			TestFalse(TEXT("Skill starts collapsed"), Descriptions[0]->IsExpanded());
			TestFalse(TEXT("Agent starts collapsed"), Descriptions[1]->IsExpanded());
			Descriptions[0]->SetExpanded(true);
			TestTrue(TEXT("Skill expands"), Descriptions[0]->IsExpanded());
			TestFalse(TEXT("Agent stays collapsed"), Descriptions[1]->IsExpanded());
			Descriptions[0]->SetExpanded(false);
			Descriptions[1]->SetExpanded(true);
			TestFalse(TEXT("Skill collapses again"), Descriptions[0]->IsExpanded());
			TestTrue(TEXT("Agent expands"), Descriptions[1]->IsExpanded());
		}
		const TSharedPtr<SEditableTextBox> PathEditor = FindPathEditor(Settings);
		if (!TestTrue(TEXT("Path editor exists"), PathEditor.IsValid()))
		{
			return;
		}
		for (TSharedPtr<SWidget> Parent = PathEditor->GetParentWidget(); Parent.IsValid(); Parent = Parent->GetParentWidget())
		{
			TestNotEqual(TEXT("Path editor stays outside the preview scroll box"), Parent->GetType(), FName(TEXT("SScrollBox")));
		}
	});
}
}

#endif
