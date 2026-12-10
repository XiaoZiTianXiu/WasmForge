// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9: tests for the Markdown agent skill loader. 5.9-only file.

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/FileManager.h"
#include "ToolsetRegistry/AgentSkill.h"
#include "ToolsetRegistry/MarkdownAgentSkills.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkdownAgentSkillsParseTest, "AIAssistant.ToolsetRegistry.MarkdownSkills.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkdownAgentSkillsParseTest::RunTest(const FString& Parameters)
{
	using namespace UE::ToolsetRegistry::MarkdownSkills;
	FString Name, Description, Body;
	ParseSkillText(TEXT("---\nname: my-skill\ndescription: \"Does a thing.\"\n---\n# Title\n\nBody line.\n"), Name, Description, Body);
	TestEqual(TEXT("name from frontmatter"), Name, FString(TEXT("my-skill")));
	TestEqual(TEXT("quoted description"), Description, FString(TEXT("Does a thing.")));
	TestTrue(TEXT("body keeps the text"), Body.Contains(TEXT("Body line.")));
	TestFalse(TEXT("body drops the frontmatter"), Body.Contains(TEXT("name:")));

	ParseSkillText(TEXT("# Title\n\nFirst prose line.\nMore.\n"), Name, Description, Body);
	TestEqual(TEXT("description falls back to the first prose line"), Description, FString(TEXT("First prose line.")));

	const FString Resolved = ResolveRelativeLinks(TEXT("See [setup](setup.md), [up](../x/y.md#part), [web](https://e.com) and [here](#a)."), TEXT("C:/S/k"));
	TestTrue(TEXT("relative link resolved"), Resolved.Contains(TEXT("(C:/S/k/setup.md)")));
	TestTrue(TEXT("parent link collapsed, anchor kept"), Resolved.Contains(TEXT("(C:/S/x/y.md#part)")));
	TestTrue(TEXT("URL untouched"), Resolved.Contains(TEXT("(https://e.com)")));
	TestTrue(TEXT("anchor untouched"), Resolved.Contains(TEXT("(#a)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkdownAgentSkillsToolsetTest, "AIAssistant.ToolsetRegistry.MarkdownSkills.Toolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkdownAgentSkillsToolsetTest::RunTest(const FString& Parameters)
{
	using namespace UE::ToolsetRegistry::MarkdownSkills;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("MarkdownSkills")));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	ON_SCOPE_EXIT
	{
		RemoveSearchRoot(Root);
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	FFileHelper::SaveStringToFile(TEXT("---\nname: top\ndescription: Top skill.\n---\nRead [the page](page.md).\n"), *FPaths::Combine(Root, TEXT("SKILL.md")));
	FFileHelper::SaveStringToFile(TEXT("---\nname: sub\ndescription: Sub skill.\n---\nSub body.\n"), *FPaths::Combine(Root, TEXT("sub"), TEXT("SKILL.md")));
	AddSearchRoot(Root, TEXT("UE59Test"));

	const TMap<FString, FString> Listed = UAgentSkillToolset::ListSkills();
	TestEqual(TEXT("top skill listed"), Listed.FindRef(TEXT("/Skills/UE59Test")), FString(TEXT("Top skill.")));
	TestEqual(TEXT("sub skill listed"), Listed.FindRef(TEXT("/Skills/UE59Test/sub")), FString(TEXT("Sub skill.")));

	const TMap<FString, FAgentSkillDetails> Details = UAgentSkillToolset::GetSkills({ TEXT("/Skills/UE59Test"), TEXT("/Skills/UE59Test/missing") });
	const FAgentSkillDetails* Top = Details.Find(TEXT("/Skills/UE59Test"));
	if (TestNotNull(TEXT("top skill details"), Top))
	{
		FString PagePath = FPaths::Combine(Root, TEXT("page.md"));
		FPaths::NormalizeFilename(PagePath);
		TestTrue(TEXT("link resolved to the page on disk"), Top->Instructions.Contains(PagePath));
		TestFalse(TEXT("frontmatter not in the instructions"), Top->Instructions.Contains(TEXT("description:")));
	}
	TestFalse(TEXT("unknown skill not returned"), Details.Contains(TEXT("/Skills/UE59Test/missing")));
	return true;
}

#endif
