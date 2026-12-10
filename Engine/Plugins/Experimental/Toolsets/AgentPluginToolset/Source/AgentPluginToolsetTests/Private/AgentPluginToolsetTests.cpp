// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AgentPluginToolset.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Tasks/Task.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"

#if PLATFORM_UNIX || PLATFORM_MAC
#include <unistd.h>
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AgentPluginToolset::Tests
{
	const auto AgentPluginTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

	constexpr TCHAR AgentPluginToolsetName[] = TEXT("AgentPluginToolset.AgentPluginToolset");
	constexpr TCHAR ListCapabilitiesToolName[] = TEXT("AgentPluginToolset.AgentPluginToolset.ListCapabilities");
	constexpr TCHAR GetCapabilitiesToolName[] = TEXT("AgentPluginToolset.AgentPluginToolset.GetCapabilities");

	struct FTestToolExecutionSettings
	{
		FString WorkingDirectory;
		TOptional<TArray<FString>> AgentPluginDirectories;
	};

	bool CreateDirectoryLink(const FString& Target, const FString& Link)
	{
#if PLATFORM_WINDOWS
		int32 ReturnCode = 0;
		FString StandardOutput;
		FString StandardError;
		const FString Arguments = FString::Printf(TEXT("/c mklink /J \"%s\" \"%s\""), *Link, *Target);
		return FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *Arguments, &ReturnCode, &StandardOutput, &StandardError) && ReturnCode == 0;
#elif PLATFORM_UNIX || PLATFORM_MAC
		return symlink(TCHAR_TO_UTF8(*Target), TCHAR_TO_UTF8(*Link)) == 0;
#else
		return false;
#endif
	}

	bool RemoveDirectoryLink(const FString& Link)
	{
#if PLATFORM_WINDOWS
		return IFileManager::Get().DeleteDirectory(*Link, false, false);
#elif PLATFORM_UNIX || PLATFORM_MAC
		return unlink(TCHAR_TO_UTF8(*Link)) == 0;
#else
		return false;
#endif
	}

#if PLATFORM_UNIX || PLATFORM_MAC
	bool CreateFileLink(const FString& Target, const FString& Link)
	{
		return symlink(TCHAR_TO_UTF8(*Target), TCHAR_TO_UTF8(*Link)) == 0;
	}
#endif

BEGIN_DEFINE_SPEC(FAgentPluginToolsetSpec, "AIAssistant.Toolsets.AgentPluginToolset", AgentPluginTestFlags)
	FString TemporaryDirectory;
	TArray<FString> PreviousApplicationAgentPluginDirectories;
	TUniquePtr<UE::AgentPluginToolset::FScopedExecutionSettings> TestScopedSettings;

	/// Isolated registries created by MakeToolExecutionRegistry.
	TArray<TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>> ToolExecutionRegistries;
	TMap<UE::ToolsetRegistry::FToolsetRegistry*, FTestToolExecutionSettings> ToolExecutionSettings;

	/// Writes a file and creates its parent directories.
	void WriteTestFile(const FString& Path, const FString& Contents);

	/// Writes '<PluginRoot>/.claude-plugin/plugin.json'.
	void WriteClaudeManifest(const FString& PluginRoot, const FString& PluginName);

	/// Writes '<PluginRoot>/.codex-plugin/plugin.json'. Empty paths omit the matching field.
	void WriteCodexManifest(const FString& PluginRoot, const FString& PluginName, const FString& SkillsPath, const FString& AgentsPath);

	/// Writes '<SkillDirectory>/SKILL.md' with plain 'name' and 'description' fields and the given body.
	void WriteSkill(const FString& SkillDirectory, const FString& SkillName, const FString& SkillDescription, const FString& Body);

	/// Writes '<AgentsDirectory>/<FileStem>.md' with a 'description' field and no 'name' field.
	void WriteAgent(const FString& AgentsDirectory, const FString& FileStem, const FString& AgentDescription, const FString& Body);

	/// Finds one capability in a ListCapabilities result, or null.
	const FAgentPluginCapability* FindCapability(const TArray<FAgentPluginCapability>& Capabilities, const FString& Id);
	bool WaitForAsyncCompletion(UAsyncFunctionResult* Result);
	bool WaitForAsyncResult(UAsyncFunctionResult* Result);
	FAgentPluginCapabilityListResult ListCapabilities();
	FAgentPluginCapabilityDetailsResult GetCapabilityResult(const TArray<FString>& CapabilityIds);
	TMap<FString, FAgentPluginCapabilityDetails> GetCapabilities(const TArray<FString>& CapabilityIds);

	/// Creates an isolated registry with the toolset registered.
	TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> MakeToolExecutionRegistry(const FString& WorkingDirectory);

	/// Runs a tool through one tool execution registry.
	FString RunTool(const TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>& Registry, const FString& ToolName, const FString& JsonInput);

	/// Creates a throwaway tool execution registry for WorkingDirectory and runs one tool through it.
	FString RunToolInWorkingDirectory(const FString& WorkingDirectory, const FString& ToolName, const FString& JsonInput);
	FTestToolExecutionSettings& GetToolExecutionSettings(const TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>& Registry);
END_DEFINE_SPEC(FAgentPluginToolsetSpec)

void FAgentPluginToolsetSpec::WriteTestFile(const FString& Path, const FString& Contents)
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	TestTrue(FString::Printf(TEXT("Wrote '%s'"), *Path), FFileHelper::SaveStringToFile(Contents, *Path));
}

void FAgentPluginToolsetSpec::WriteClaudeManifest(const FString& PluginRoot, const FString& PluginName)
{
	WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".claude-plugin"), TEXT("plugin.json")),
		FString::Printf(TEXT("{\"name\": \"%s\", \"description\": \"A Claude plugin.\"}"), *PluginName));
}

void FAgentPluginToolsetSpec::WriteCodexManifest(const FString& PluginRoot, const FString& PluginName, const FString& SkillsPath, const FString& AgentsPath)
{
	const FString SkillsField = SkillsPath.IsEmpty() ? FString() : FString::Printf(TEXT(", \"skills\": \"%s\""), *SkillsPath);
	const FString AgentsField = AgentsPath.IsEmpty() ? FString() : FString::Printf(TEXT(", \"agents\": \"%s\""), *AgentsPath);
	WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".codex-plugin"), TEXT("plugin.json")),
		FString::Printf(TEXT("{\"name\": \"%s\", \"version\": \"1.0.0\"%s%s}"), *PluginName, *SkillsField, *AgentsField));
}

void FAgentPluginToolsetSpec::WriteSkill(const FString& SkillDirectory, const FString& SkillName, const FString& SkillDescription, const FString& Body)
{
	WriteTestFile(FPaths::Combine(SkillDirectory, TEXT("SKILL.md")),
		FString::Printf(TEXT("---\nname: %s\ndescription: %s\n---\n\n%s\n"), *SkillName, *SkillDescription, *Body));
}

void FAgentPluginToolsetSpec::WriteAgent(const FString& AgentsDirectory, const FString& FileStem, const FString& AgentDescription, const FString& Body)
{
	// The reference plugin declares no 'name' for its agents, so the file stem has to supply it.
	WriteTestFile(FPaths::Combine(AgentsDirectory, FileStem + TEXT(".md")),
		FString::Printf(TEXT("---\ndescription: %s\ntools: Read, Write\n---\n\n%s\n"), *AgentDescription, *Body));
}

const FAgentPluginCapability* FAgentPluginToolsetSpec::FindCapability(const TArray<FAgentPluginCapability>& Capabilities, const FString& Id)
{
	return Capabilities.FindByPredicate([&Id](const FAgentPluginCapability& Capability) { return Capability.Id == Id; });
}

bool FAgentPluginToolsetSpec::WaitForAsyncCompletion(UAsyncFunctionResult* Result)
{
	if (!TestNotNull(TEXT("Async result"), Result))
	{
		return false;
	}
	const double Deadline = FPlatformTime::Seconds() + 10.0;
	while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::SleepNoStats(0.001f);
	}
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	return TestTrue(TEXT("Async result completed"), Result->bIsComplete);
}

bool FAgentPluginToolsetSpec::WaitForAsyncResult(UAsyncFunctionResult* Result)
{
	return WaitForAsyncCompletion(Result) && TestTrue(TEXT("Async result succeeded"), Result->Error.IsEmpty());
}

FAgentPluginCapabilityListResult FAgentPluginToolsetSpec::ListCapabilities()
{
	TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityList> Result(UAgentPluginToolset::ListCapabilities());
	return WaitForAsyncResult(Result.Get()) ? Result->Value : FAgentPluginCapabilityListResult();
}

FAgentPluginCapabilityDetailsResult FAgentPluginToolsetSpec::GetCapabilityResult(const TArray<FString>& CapabilityIds)
{
	TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityDetails> Result(UAgentPluginToolset::GetCapabilities(CapabilityIds));
	return WaitForAsyncResult(Result.Get()) ? Result->Value : FAgentPluginCapabilityDetailsResult();
}

TMap<FString, FAgentPluginCapabilityDetails> FAgentPluginToolsetSpec::GetCapabilities(const TArray<FString>& CapabilityIds)
{
	return GetCapabilityResult(CapabilityIds).Capabilities;
}

TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> FAgentPluginToolsetSpec::MakeToolExecutionRegistry(const FString& WorkingDirectory)
{
	UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
	TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = GlobalRegistry ? GlobalRegistry->Find(AgentPluginToolsetName) : nullptr;
	if (!TestTrue(TEXT("Agent plugin toolset registered"), Toolset.IsValid()))
	{
		return nullptr;
	}
	TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
	Registry->RegisterToolset(Toolset);
	ToolExecutionRegistries.Add(Registry);
	FTestToolExecutionSettings& Settings = ToolExecutionSettings.Add(&Registry.Get());
	Settings.WorkingDirectory = WorkingDirectory;
	return Registry;
}

FString FAgentPluginToolsetSpec::RunTool(
	const TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>& Registry, const FString& ToolName, const FString& JsonInput)
{
	FTestToolExecutionSettings& Settings = GetToolExecutionSettings(Registry);
	const TArray<FString>* AgentPluginDirectories = Settings.AgentPluginDirectories.IsSet() ? &Settings.AgentPluginDirectories.GetValue() : nullptr;
	UE::AgentPluginToolset::FScopedExecutionSettings ScopedSettings(Settings.WorkingDirectory, AgentPluginDirectories);
	TFuture<TValueOrError<FString, FString>> ResultFuture = Registry->ExecuteTool(ToolName, JsonInput);
	const double Deadline = FPlatformTime::Seconds() + 10.0;
	while (!ResultFuture.IsReady() && FPlatformTime::Seconds() < Deadline)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::SleepNoStats(0.001f);
	}
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	if (!TestTrue(FString::Printf(TEXT("'%s' completed"), *ToolName), ResultFuture.IsReady()))
	{
		return FString();
	}
	const TValueOrError<FString, FString> Result = ResultFuture.Get();
	if (!TestTrue(FString::Printf(TEXT("'%s' succeeded"), *ToolName), Result.HasValue()))
	{
		return FString();
	}
	return Result.GetValue();
}

FString FAgentPluginToolsetSpec::RunToolInWorkingDirectory(const FString& WorkingDirectory, const FString& ToolName, const FString& JsonInput)
{
	TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> Registry = MakeToolExecutionRegistry(WorkingDirectory);
	return Registry.IsValid() ? RunTool(Registry.ToSharedRef(), ToolName, JsonInput) : FString();
}

FTestToolExecutionSettings& FAgentPluginToolsetSpec::GetToolExecutionSettings(const TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>& Registry)
{
	return ToolExecutionSettings.FindChecked(&Registry.Get());
}

void FAgentPluginToolsetSpec::Define()
{
	BeforeEach([this]()
	{
		PreviousApplicationAgentPluginDirectories = UAgentPluginToolset::GetApplicationAgentPluginDirectories();
		UAgentPluginToolset::SetApplicationAgentPluginDirectories({});
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString()));
		FPaths::NormalizeDirectoryName(TemporaryDirectory);
		TestTrue(TEXT("Temporary directory created"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
		TestScopedSettings = MakeUnique<UE::AgentPluginToolset::FScopedExecutionSettings>(TemporaryDirectory, nullptr);
	});

	AfterEach([this]()
	{
		ToolExecutionRegistries.Reset();
		ToolExecutionSettings.Reset();
		UAgentPluginToolset::SetApplicationAgentPluginDirectories(PreviousApplicationAgentPluginDirectories);
		PreviousApplicationAgentPluginDirectories.Reset();
		TestScopedSettings.Reset();
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
		TemporaryDirectory.Reset();
	});

	Describe("Plugin discovery", [this]()
	{
		It("Lists a plugin, its skills, and its agents from one directory.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("ClaudePlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("claude-example"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("review")), TEXT("review"), TEXT("Reviews a change."), TEXT("# Review"));
			WriteAgent(FPaths::Combine(PluginRoot, TEXT("agents")), TEXT("review-worker"), TEXT("Reviews one file."), TEXT("# Review worker"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* Plugin = FindCapability(Capabilities, TEXT("plugin://claude-example"));
			const FAgentPluginCapability* Skill = FindCapability(Capabilities, TEXT("skill://claude-example/review"));
			const FAgentPluginCapability* Agent = FindCapability(Capabilities, TEXT("agent://claude-example/review-worker"));
			if (TestNotNull(TEXT("Plugin listed"), Plugin))
			{
				TestEqual(TEXT("Plugin type"), Plugin->Type, EAgentPluginCapabilityType::Plugin);
			}
			if (TestNotNull(TEXT("Skill listed"), Skill))
			{
				TestEqual(TEXT("Skill type"), Skill->Type, EAgentPluginCapabilityType::Skill);
				TestEqual(TEXT("Skill description"), Skill->Description, FString(TEXT("Reviews a change.")));
				TestEqual(TEXT("Skill reference"), Skill->Reference, FString(TEXT("claude-example:review")));
			}
			if (TestNotNull(TEXT("Agent listed"), Agent))
			{
				TestEqual(TEXT("Agent type"), Agent->Type, EAgentPluginCapabilityType::Agent);
				TestEqual(TEXT("Agent description"), Agent->Description, FString(TEXT("Reviews one file.")));
			}
		});

		It("Discovers metadata with ignored lists, exact keys, and quoted continuations.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("MetadataPlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("metadata"));
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("expected"), TEXT("SKILL.md")),
				TEXT("---\nName: ignored\nname: expected\nallowed-tools:\n- Read\n- Write\ndescription: \"Use when:\n    [details]\"\nDescription: ignored\n---\n\n# Parsed body"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestTrue(TEXT("Metadata skill has no listing warnings"), Listing.Warnings.IsEmpty());
			if (const FAgentPluginCapability* Skill = FindCapability(Listing.Capabilities, TEXT("skill://metadata/expected")))
			{
				TestEqual(TEXT("Parsed description listed"), Skill->Description, FString(TEXT("Use when: [details]")));
			}
			else
			{
				AddError(TEXT("Metadata skill was not listed."));
			}
			const FAgentPluginCapabilityDetailsResult Details = GetCapabilityResult({ TEXT("skill://metadata/expected") });
			TestTrue(TEXT("Metadata skill has no detail warnings"), Details.Warnings.IsEmpty());
			if (const FAgentPluginCapabilityDetails* Skill = Details.Capabilities.Find(TEXT("skill://metadata/expected")))
			{
				TestEqual(TEXT("Markdown body returned intact"), Skill->Instructions, FString(TEXT("# Parsed body")));
			}
			else
			{
				AddError(TEXT("Metadata skill details were not returned."));
			}
		});

		It("Reports a plugin capability's manifest as its source file.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("SourcePlugin"));
			const FString ManifestPath = FPaths::Combine(PluginRoot, TEXT(".claude-plugin"), TEXT("plugin.json"));
			WriteClaudeManifest(PluginRoot, TEXT("source-example"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TMap<FString, FAgentPluginCapabilityDetails> Capabilities = GetCapabilities({ TEXT("plugin://source-example") });
			const FAgentPluginCapabilityDetails* Details = Capabilities.Find(TEXT("plugin://source-example"));
			if (TestNotNull(TEXT("Plugin returned"), Details))
			{
				TestEqual(TEXT("Source file is the manifest"), Details->SourceFile, ManifestPath);
				TestEqual(TEXT("Source directory is the plugin root"), Details->SourceDirectory, PluginRoot);
			}
		});

		It("Returns the reason a capability was rejected to the caller.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("RejectingPlugin"));
			const FString SkillsRoot = FPaths::Combine(PluginRoot, TEXT("skills"));
			WriteClaudeManifest(PluginRoot, TEXT("rejecting"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("valid")), TEXT("valid"), TEXT("Loads correctly."), TEXT("# Valid"));
			WriteTestFile(FPaths::Combine(SkillsRoot, TEXT("broken"), TEXT("SKILL.md")), TEXT("# No frontmatter\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestNotNull(TEXT("Valid skill listed"), FindCapability(Listing.Capabilities, TEXT("skill://rejecting/valid")));
			// Without this the caller cannot tell "no such skill" from "your skill was rejected".
			TestEqual(TEXT("One rejection reported"), Listing.Warnings.Num(), 1);
			if (Listing.Warnings.Num() == 1)
			{
				TestTrue(TEXT("The warning names the rejected file"), Listing.Warnings[0].Contains(TEXT("broken")));
				TestTrue(TEXT("The warning says why"), Listing.Warnings[0].Contains(TEXT("frontmatter")));
			}
			const FAgentPluginCapabilityDetailsResult Details = GetCapabilityResult({ TEXT("skill://rejecting/valid") });
			TestNotNull(TEXT("Valid skill details returned"), Details.Capabilities.Find(TEXT("skill://rejecting/valid")));
			TestTrue(TEXT("Details report the rejected file"), Details.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("broken")) && Warning.Contains(TEXT("frontmatter")); }));
		});

		It("Treats an indented delimiter inside a description as content.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("RulePlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("rule-example"));
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("ruled"), TEXT("SKILL.md")),
				TEXT("---\nname: ruled\ndescription: |\n  First paragraph.\n  ---\n  Second paragraph.\n---\n\n# Ruled body\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* Skill = FindCapability(Capabilities, TEXT("skill://rule-example/ruled"));
			if (TestNotNull(TEXT("Skill listed"), Skill))
			{
				TestTrue(TEXT("Description keeps the text after the indented delimiter"), Skill->Description.Contains(TEXT("Second paragraph.")));
			}
			const TMap<FString, FAgentPluginCapabilityDetails> Details = GetCapabilities({ TEXT("skill://rule-example/ruled") });
			const FAgentPluginCapabilityDetails* Found = Details.Find(TEXT("skill://rule-example/ruled"));
			if (TestNotNull(TEXT("Skill details returned"), Found))
			{
				TestTrue(TEXT("Body starts after the real delimiter"), Found->Instructions.Contains(TEXT("# Ruled body")));
			}
		});

		It("References an agent the way a skill spells it.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("ReferencePlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("claude-code-unreal-plugin"));
			WriteAgent(FPaths::Combine(PluginRoot, TEXT("agents")), TEXT("critique-brian-cl"), TEXT("Brian's persona."), TEXT("# Brian"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* Agent = FindCapability(Capabilities, TEXT("agent://claude-code-unreal-plugin/critique-brian-cl"));
			if (TestNotNull(TEXT("Agent listed"), Agent))
			{
				// This is the exact string the skills pass as subagent_type.
				TestEqual(TEXT("Agent reference"), Agent->Reference, FString(TEXT("claude-code-unreal-plugin:critique-brian-cl")));
			}
		});

		It("Takes an agent name from its file stem, and prefers a frontmatter name when present.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("AgentNamePlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("agent-names"));
			WriteAgent(AgentsRoot, TEXT("from-stem"), TEXT("Named by its file."), TEXT("# Stem"));
			WriteTestFile(FPaths::Combine(AgentsRoot, TEXT("from-file.md")),
				TEXT("---\nname: from-frontmatter\ndescription: Named by its frontmatter.\n---\n\n# Frontmatter\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Stem named agent"), FindCapability(Capabilities, TEXT("agent://agent-names/from-stem")));
			TestNotNull(TEXT("Frontmatter named agent"), FindCapability(Capabilities, TEXT("agent://agent-names/from-frontmatter")));
			TestNull(TEXT("File stem is not used when a name is declared"), FindCapability(Capabilities, TEXT("agent://agent-names/from-file")));
		});

		It("Skips an agent with no description without hiding its siblings.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("MixedAgentPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("mixed-agents"));
			WriteAgent(AgentsRoot, TEXT("valid"), TEXT("Loads correctly."), TEXT("# Valid"));
			WriteTestFile(FPaths::Combine(AgentsRoot, TEXT("no-description.md")), TEXT("---\ntools: Read\n---\n\n# Incomplete\n"));
			WriteTestFile(FPaths::Combine(AgentsRoot, TEXT("not-markdown.txt")), TEXT("---\ndescription: Must stay ignored.\n---\n\n# Ignored\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Valid sibling survives"), FindCapability(Capabilities, TEXT("agent://mixed-agents/valid")));
			TestNull(TEXT("Agent without a description is skipped"), FindCapability(Capabilities, TEXT("agent://mixed-agents/no-description")));
			TestNull(TEXT("Non Markdown files are ignored"), FindCapability(Capabilities, TEXT("agent://mixed-agents/not-markdown")));
		});

		It("Discovers a Codex plugin that declares explicit skills and agents paths.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("CodexPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("codex-example"), TEXT("./custom-skills/"), TEXT("./custom-agents/"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("custom-skills"), TEXT("build")), TEXT("build"), TEXT("Builds a target."), TEXT("# Build"));
			WriteAgent(FPaths::Combine(PluginRoot, TEXT("custom-agents")), TEXT("builder"), TEXT("Builds one target."), TEXT("# Builder"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Codex skill listed"), FindCapability(Capabilities, TEXT("skill://codex-example/build")));
			TestNotNull(TEXT("Codex agent listed"), FindCapability(Capabilities, TEXT("agent://codex-example/builder")));
		});

		It("Rejects reserved separators in plugin, skill, and agent names.", [this]()
		{
			const FString InvalidPluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("InvalidPluginName"));
			WriteClaudeManifest(InvalidPluginRoot, TEXT("invalid/plugin"));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview InvalidPluginPreview = UAgentPluginToolset::PreviewAgentPluginDirectory(InvalidPluginRoot);
			TestFalse(TEXT("Plugin manifest rejected"), InvalidPluginPreview.Manifests.ContainsByPredicate([](const UE::AgentPluginToolset::FAgentPluginManifestSummary& Manifest) { return Manifest.Status == UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected; }));
			TestTrue(TEXT("Plugin warning names the reserved separator"), InvalidPluginPreview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("reserved '/' or ':'")); }));

			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("InvalidCapabilityNames"));
			const FString SkillsRoot = FPaths::Combine(PluginRoot, TEXT("skills"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("valid-plugin"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("invalid-skill")), TEXT("invalid/skill"), TEXT("Must be rejected."), TEXT("# Invalid skill"));
			WriteTestFile(FPaths::Combine(AgentsRoot, TEXT("invalid-agent.md")), TEXT("---\nname: invalid:agent\ndescription: Must be rejected.\n---\n\n# Invalid agent\n"));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestTrue(TEXT("Plugin manifest accepted"), Preview.Manifests.ContainsByPredicate([](const UE::AgentPluginToolset::FAgentPluginManifestSummary& Manifest) { return Manifest.Status == UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected; }));
			TestTrue(TEXT("Skill rejected"), Preview.Skills.IsEmpty());
			TestTrue(TEXT("Agent rejected"), Preview.Agents.IsEmpty());
			TestEqual(TEXT("Both capability names reported"), Preview.Warnings.FilterByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("reserved '/' or ':'")); }).Num(), 2);
		});

		It("Rejects a manifest agents path that escapes the plugin root.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("EscapingAgentsPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("escaping-agents"), FString(), TEXT("../OutsideAgents/"));
			WriteAgent(FPaths::Combine(TemporaryDirectory, TEXT("OutsideAgents")), TEXT("secret"), TEXT("Should never load."), TEXT("# Secret"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			TestNull(TEXT("Escaping plugin is not listed"), FindCapability(ListCapabilities().Capabilities, TEXT("plugin://escaping-agents")));
		});

		It("Rejects a manifest skills path that escapes the plugin root.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("EscapingSkillsPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("escaping-skills"), TEXT("../OutsideSkills/"), FString());
			WriteSkill(FPaths::Combine(TemporaryDirectory, TEXT("OutsideSkills"), TEXT("secret")), TEXT("secret"), TEXT("Should never load."), TEXT("# Secret"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			TestNull(TEXT("Escaping plugin is not listed"), FindCapability(ListCapabilities().Capabilities, TEXT("plugin://escaping-skills")));
		});

	#if PLATFORM_WINDOWS || PLATFORM_UNIX || PLATFORM_MAC
		It("Rejects a linked skill directory outside the plugin root.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("LinkedSkillPlugin"));
			const FString OutsideSkillDirectory = FPaths::Combine(TemporaryDirectory, TEXT("OutsideLinkedSkill"));
			const FString LinkedSkillDirectory = FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("linked"));
			WriteClaudeManifest(PluginRoot, TEXT("linked-skill"));
			WriteSkill(OutsideSkillDirectory, TEXT("secret"), TEXT("Must stay outside."), TEXT("# Secret"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(LinkedSkillDirectory), true);
			if (!TestTrue(TEXT("Created directory link"), CreateDirectoryLink(OutsideSkillDirectory, LinkedSkillDirectory)))
			{
				return;
			}

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestTrue(TEXT("Linked skill rejected"), Preview.Skills.IsEmpty());
			TestTrue(TEXT("Linked skill reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("symbolic link or junction")); }));
			TestTrue(TEXT("Removed directory link"), RemoveDirectoryLink(LinkedSkillDirectory));
			TestTrue(TEXT("Link target remains intact"), IFileManager::Get().FileExists(*FPaths::Combine(OutsideSkillDirectory, TEXT("SKILL.md"))));
		});
	#endif

	#if PLATFORM_UNIX || PLATFORM_MAC
		It("Rejects linked manifest, skill, agent, and workspace files.", [this]()
		{
			const FString LinkedManifestRoot = FPaths::Combine(TemporaryDirectory, TEXT("LinkedManifestPlugin"));
			const FString OutsideManifest = FPaths::Combine(TemporaryDirectory, TEXT("OutsideManifest.json"));
			const FString LinkedManifest = FPaths::Combine(LinkedManifestRoot, TEXT(".claude-plugin"), TEXT("plugin.json"));
			WriteTestFile(OutsideManifest, TEXT("{\"name\":\"outside-manifest\"}"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(LinkedManifest), true);
			TestTrue(TEXT("Created manifest link"), CreateFileLink(OutsideManifest, LinkedManifest));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview ManifestPreview = UAgentPluginToolset::PreviewAgentPluginDirectory(LinkedManifestRoot);
			TestFalse(TEXT("Linked manifest rejected"), ManifestPreview.Manifests.ContainsByPredicate([](const UE::AgentPluginToolset::FAgentPluginManifestSummary& Manifest) { return Manifest.Status == UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected; }));

			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("LinkedFilesPlugin"));
			const FString SkillFile = FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("linked"), TEXT("SKILL.md"));
			const FString AgentFile = FPaths::Combine(PluginRoot, TEXT("agents"), TEXT("linked.md"));
			const FString OutsideSkillFile = FPaths::Combine(TemporaryDirectory, TEXT("OutsideSkill.md"));
			const FString OutsideAgentFile = FPaths::Combine(TemporaryDirectory, TEXT("OutsideAgent.md"));
			WriteClaudeManifest(PluginRoot, TEXT("linked-files"));
			WriteTestFile(OutsideSkillFile, TEXT("---\nname: linked\ndescription: Outside skill.\n---\nBody"));
			WriteTestFile(OutsideAgentFile, TEXT("---\ndescription: Outside agent.\n---\nBody"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(SkillFile), true);
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(AgentFile), true);
			TestTrue(TEXT("Created skill file link"), CreateFileLink(OutsideSkillFile, SkillFile));
			TestTrue(TEXT("Created agent file link"), CreateFileLink(OutsideAgentFile, AgentFile));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview CapabilityPreview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestTrue(TEXT("Linked skill file rejected"), CapabilityPreview.Skills.IsEmpty());
			TestTrue(TEXT("Linked agent file rejected"), CapabilityPreview.Agents.IsEmpty());

			const FString WorkspaceDirectory = FPaths::Combine(TemporaryDirectory, TEXT("LinkedWorkspace"));
			const FString OutsideInstructions = FPaths::Combine(TemporaryDirectory, TEXT("OutsideInstructions.md"));
			const FString LinkedInstructions = FPaths::Combine(WorkspaceDirectory, TEXT("AGENTS.md"));
			WriteTestFile(OutsideInstructions, TEXT("# Outside instructions"));
			IFileManager::Get().MakeDirectory(*WorkspaceDirectory, true);
			TestTrue(TEXT("Created workspace file link"), CreateFileLink(OutsideInstructions, LinkedInstructions));
			const FString WorkspaceJson = RunToolInWorkingDirectory(WorkspaceDirectory, ListCapabilitiesToolName, TEXT("{}"));
			TestFalse(TEXT("Linked workspace file rejected"), WorkspaceJson.Contains(TEXT("workspace://AGENTS.md")));
			TestTrue(TEXT("Linked workspace file reported"), WorkspaceJson.Contains(TEXT("symbolic link or junction")));
		});
	#endif

		It("Exposes a plugin that ships both manifests once, under its Codex name.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("SharedPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("shared-codex"), FString(), FString());
			WriteClaudeManifest(PluginRoot, TEXT("shared-claude"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("deploy")), TEXT("deploy"), TEXT("Deploys a build."), TEXT("# Deploy"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Codex manifest wins"), FindCapability(Capabilities, TEXT("skill://shared-codex/deploy")));
			TestNull(TEXT("Claude manifest is not used as a second source"), FindCapability(Capabilities, TEXT("skill://shared-claude/deploy")));
			TestNull(TEXT("Only one plugin entry"), FindCapability(Capabilities, TEXT("plugin://shared-claude")));
		});

		It("Reports a single manifest without entries for absent formats.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("SingleManifest"));
			WriteCodexManifest(PluginRoot, TEXT("single-plugin"), FString(), FString());
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			if (TestEqual(TEXT("Only the present manifest is reported"), Preview.Manifests.Num(), 1))
			{
				TestEqual(TEXT("Manifest source"), Preview.Manifests[0].Source, FString(TEXT("Codex")));
				TestEqual(TEXT("Manifest selected"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected);
			}
		});

		It("Reports manifests in priority order with their declared names and selection status.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("DualPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("dual-codex"), FString(), FString());
			WriteClaudeManifest(PluginRoot, TEXT("dual-claude"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("inspect")), TEXT("inspect"), TEXT("Inspects a build."), TEXT("# Inspect"));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestTrue(TEXT("Directory exists"), Preview.bDirectoryExists);
			if (TestEqual(TEXT("Both manifests reported"), Preview.Manifests.Num(), 2))
			{
				TestEqual(TEXT("First manifest source"), Preview.Manifests[0].Source, FString(TEXT("Codex")));
				TestEqual(TEXT("First manifest path"), Preview.Manifests[0].FilePath, FPaths::Combine(PluginRoot, TEXT(".codex-plugin/plugin.json")));
				TestEqual(TEXT("First manifest name"), Preview.Manifests[0].PluginName, FString(TEXT("dual-codex")));
				TestEqual(TEXT("First manifest selected"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected);
				TestEqual(TEXT("Second manifest source"), Preview.Manifests[1].Source, FString(TEXT("Claude")));
				TestEqual(TEXT("Second manifest path"), Preview.Manifests[1].FilePath, FPaths::Combine(PluginRoot, TEXT(".claude-plugin/plugin.json")));
				TestEqual(TEXT("Second manifest name"), Preview.Manifests[1].PluginName, FString(TEXT("dual-claude")));
				TestEqual(TEXT("Second manifest unselected"), Preview.Manifests[1].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Unselected);
			}
			TestEqual(TEXT("Plugin name comes from the Codex manifest"), Preview.PluginName, FString(TEXT("dual-codex")));
			TestTrue(TEXT("Multiple valid manifests do not produce warnings"), Preview.Warnings.IsEmpty());
		});

		It("Uses a valid Claude manifest when the Codex manifest is invalid.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("FallbackPlugin"));
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".codex-plugin"), TEXT("plugin.json")), TEXT("{ invalid"));
			WriteClaudeManifest(PluginRoot, TEXT("claude-fallback"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("fallback")), TEXT("fallback"), TEXT("Uses Claude."), TEXT("# Fallback"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			const FAgentPluginCapability* Skill = FindCapability(Listing.Capabilities, TEXT("skill://claude-fallback/fallback"));
			TestNotNull(TEXT("Claude skill listed"), Skill);
			TestTrue(TEXT("Invalid Codex manifest reported"), Listing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT(".codex-plugin")); }));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			if (TestEqual(TEXT("Both manifests reported"), Preview.Manifests.Num(), 2))
			{
				TestEqual(TEXT("First manifest invalid"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Invalid);
				TestTrue(TEXT("Invalid manifest has no plugin name"), Preview.Manifests[0].PluginName.IsEmpty());
				TestEqual(TEXT("Second manifest selected"), Preview.Manifests[1].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected);
				TestEqual(TEXT("Selected manifest name"), Preview.Manifests[1].PluginName, FString(TEXT("claude-fallback")));
			}
		});

		It("Keeps the selected manifest when a lower-priority manifest is invalid.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("InvalidLowerPriority"));
			WriteCodexManifest(PluginRoot, TEXT("selected-plugin"), FString(), FString());
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".claude-plugin/plugin.json")), TEXT("{ invalid"));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			if (TestEqual(TEXT("Both manifests reported"), Preview.Manifests.Num(), 2))
			{
				TestEqual(TEXT("First manifest selected"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected);
				TestEqual(TEXT("Second manifest invalid"), Preview.Manifests[1].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Invalid);
				TestTrue(TEXT("Invalid manifest has no plugin name"), Preview.Manifests[1].PluginName.IsEmpty());
			}
			TestEqual(TEXT("Selected plugin name retained"), Preview.PluginName, FString(TEXT("selected-plugin")));
			TestTrue(TEXT("Invalid manifest reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT(".claude-plugin/plugin.json")); }));
		});

		It("Keeps equal manifest names separate without combining their capability paths.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("EqualNames"));
			WriteCodexManifest(PluginRoot, TEXT("shared-plugin"), TEXT("selected-skills"), FString());
			WriteClaudeManifest(PluginRoot, TEXT("shared-plugin"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("selected-skills/selected")), TEXT("selected"), TEXT("Selected skill."), TEXT("# Selected"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills/unselected")), TEXT("unselected"), TEXT("Unselected skill."), TEXT("# Unselected"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });
			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestEqual(TEXT("One plugin capability"), Listing.Capabilities.FilterByPredicate([](const FAgentPluginCapability& Capability) { return Capability.Type == EAgentPluginCapabilityType::Plugin; }).Num(), 1);
			TestNotNull(TEXT("Selected manifest supplies the skills path"), FindCapability(Listing.Capabilities, TEXT("skill://shared-plugin/selected")));
			TestNull(TEXT("Unselected manifest does not add skills"), FindCapability(Listing.Capabilities, TEXT("skill://shared-plugin/unselected")));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			if (TestEqual(TEXT("Both manifests retained"), Preview.Manifests.Num(), 2))
			{
				TestEqual(TEXT("Equal names retained"), Preview.Manifests[0].PluginName, Preview.Manifests[1].PluginName);
				TestEqual(TEXT("First manifest selected"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Selected);
				TestEqual(TEXT("Second manifest unselected"), Preview.Manifests[1].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Unselected);
			}
			TestTrue(TEXT("Equal manifest names do not produce warnings"), Listing.Warnings.IsEmpty());
		});

		It("Keeps personal capabilities when every manifest is invalid.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("InvalidManifests"));
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".codex-plugin/plugin.json")), TEXT("{ invalid"));
			WriteTestFile(FPaths::Combine(PluginRoot, TEXT(".claude-plugin/plugin.json")), TEXT("{ invalid"));
			const FString SkillDirectory = FPaths::Combine(PluginRoot, TEXT("skills/survivor"));
			WriteSkill(SkillDirectory, TEXT("survivor"), TEXT("Personal skill."), TEXT("# Survivor"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });
			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestNotNull(TEXT("Personal skill survives"), FindCapability(Listing.Capabilities, FString(TEXT("skill://")) + SkillDirectory));
			TestFalse(TEXT("No plugin is declared"), Listing.Capabilities.ContainsByPredicate([](const FAgentPluginCapability& Capability) { return Capability.Type == EAgentPluginCapabilityType::Plugin; }));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestEqual(TEXT("Both invalid manifests reported"), Preview.Manifests.Num(), 2);
			TestFalse(TEXT("No valid manifest"), Preview.Manifests.ContainsByPredicate([](const UE::AgentPluginToolset::FAgentPluginManifestSummary& Manifest) { return Manifest.Status != UE::AgentPluginToolset::EAgentPluginManifestStatus::Invalid; }));
			TestEqual(TEXT("Each invalid manifest produces a warning"), Preview.Warnings.Num(), 2);
		});

		It("Previews the skills and agents a plugin directory exposes without configuring anything.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("PreviewPlugin"));
			const FString SkillsRoot = FPaths::Combine(PluginRoot, TEXT("skills"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("preview-example"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("zulu")), TEXT("zulu"), TEXT("Last."), TEXT("# Zulu"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("alpha")), TEXT("alpha"), TEXT("First."), TEXT("# Alpha"));
			WriteTestFile(FPaths::Combine(SkillsRoot, TEXT("broken"), TEXT("SKILL.md")), TEXT("# No frontmatter\n"));
			WriteAgent(AgentsRoot, TEXT("worker"), TEXT("Does the work."), TEXT("# Worker"));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestEqual(TEXT("Plugin description"), Preview.PluginDescription, FString(TEXT("A Claude plugin.")));
			TestEqual(TEXT("Skills directory"), Preview.SkillsDirectory, SkillsRoot);
			TestEqual(TEXT("Agents directory"), Preview.AgentsDirectory, AgentsRoot);
			TestEqual(TEXT("Skill count"), Preview.Skills.Num(), 2);
			if (Preview.Skills.Num() == 2)
			{
				TestEqual(TEXT("First skill ID"), Preview.Skills[0].Id, FString(TEXT("skill://preview-example/alpha")));
				TestEqual(TEXT("First skill reference"), Preview.Skills[0].Reference, FString(TEXT("preview-example:alpha")));
				TestEqual(TEXT("Second skill ID"), Preview.Skills[1].Id, FString(TEXT("skill://preview-example/zulu")));
			}
			TestEqual(TEXT("Agent count"), Preview.Agents.Num(), 1);
			if (Preview.Agents.Num() == 1)
			{
				TestEqual(TEXT("Agent reference"), Preview.Agents[0].Reference, FString(TEXT("preview-example:worker")));
			}
			TestEqual(TEXT("Skipped file count"), Preview.Warnings.Num(), 1);
			if (Preview.Warnings.Num() == 1)
			{
				TestTrue(TEXT("Warning names the skipped file"), Preview.Warnings[0].Contains(TEXT("broken")));
			}
			TestTrue(TEXT("Previewing configures nothing"), UAgentPluginToolset::GetApplicationAgentPluginDirectories().IsEmpty());
		});

		It("Previews a directory that does not exist.", [this]()
		{
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(FPaths::Combine(TemporaryDirectory, TEXT("Missing")));
			TestFalse(TEXT("Directory does not exist"), Preview.bDirectoryExists);
			TestTrue(TEXT("No skills"), Preview.Skills.IsEmpty());
			TestTrue(TEXT("No agents"), Preview.Agents.IsEmpty());
			TestFalse(TEXT("A missing directory is reported"), Preview.Warnings.IsEmpty());
		});
	});

	Describe("Capability details", [this]()
	{
		It("Preserves the Markdown body as instructions and returns the source file.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("BodyPlugin"));
			const FString SkillDirectory = FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("document"));
			WriteClaudeManifest(PluginRoot, TEXT("body-example"));
			WriteTestFile(FPaths::Combine(SkillDirectory, TEXT("SKILL.md")),
				TEXT("---\nname: document\ndescription: Documents a system.\n---\n\n# Heading\n\nStep one.\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TMap<FString, FAgentPluginCapabilityDetails> Capabilities = GetCapabilities({ TEXT("skill://body-example/document") });
			const FAgentPluginCapabilityDetails* Details = Capabilities.Find(TEXT("skill://body-example/document"));
			if (TestNotNull(TEXT("Skill returned"), Details))
			{
				TestEqual(TEXT("Type"), Details->Type, EAgentPluginCapabilityType::Skill);
				TestTrue(TEXT("Instructions start at the body"), Details->Instructions.StartsWith(TEXT("# Heading")));
				TestTrue(TEXT("Instructions keep the rest of the body"), Details->Instructions.Contains(TEXT("Step one.")));
				TestFalse(TEXT("Instructions exclude the frontmatter"), Details->Instructions.Contains(TEXT("description:")));
				TestEqual(TEXT("Source directory"), Details->SourceDirectory, SkillDirectory);
				TestEqual(TEXT("Source file"), Details->SourceFile, FPaths::Combine(SkillDirectory, TEXT("SKILL.md")));
			}
		});

		It("Returns an agent body and its reference through GetCapabilities.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("AgentBodyPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("agent-body"));
			WriteAgent(AgentsRoot, TEXT("narrator"), TEXT("Narrates a change."), TEXT("# Narrator\n\nYou narrate."));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TMap<FString, FAgentPluginCapabilityDetails> Capabilities = GetCapabilities({ TEXT("agent://agent-body/narrator") });
			const FAgentPluginCapabilityDetails* Details = Capabilities.Find(TEXT("agent://agent-body/narrator"));
			if (TestNotNull(TEXT("Agent returned"), Details))
			{
				TestEqual(TEXT("Type"), Details->Type, EAgentPluginCapabilityType::Agent);
				TestEqual(TEXT("Reference"), Details->Reference, FString(TEXT("agent-body:narrator")));
				TestTrue(TEXT("Instructions"), Details->Instructions.Contains(TEXT("You narrate.")));
				TestEqual(TEXT("Source file"), Details->SourceFile, FPaths::Combine(AgentsRoot, TEXT("narrator.md")));
			}
		});
	});

	Describe("Personal directories and invalid files", [this]()
	{
		It("Reads skills and agents from a directory with no manifest.", [this]()
		{
			// This mirrors '~/.claude', which ships personal skills and agents and never declares a manifest.
			const FString UserRoot = FPaths::Combine(TemporaryDirectory, TEXT(".claude"));
			const FString SkillDirectory = FPaths::Combine(UserRoot, TEXT("skills"), TEXT("describe-cl"));
			const FString AgentsDirectory = FPaths::Combine(UserRoot, TEXT("agents"));
			WriteSkill(SkillDirectory, TEXT("describe-cl"), TEXT("Describes a changelist."), TEXT("# Describe"));
			WriteAgent(AgentsDirectory, TEXT("helper"), TEXT("Helps out."), TEXT("# Helper"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ UserRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* Skill = FindCapability(Capabilities, FString(TEXT("skill://")) + SkillDirectory);
			const FAgentPluginCapability* Agent = FindCapability(Capabilities, FString(TEXT("agent://")) + FPaths::Combine(AgentsDirectory, TEXT("helper.md")));
			if (TestNotNull(TEXT("Skill identified by path"), Skill))
			{
				TestEqual(TEXT("Skill references by bare name"), Skill->Reference, FString(TEXT("describe-cl")));
				TestEqual(TEXT("Skill description"), Skill->Description, FString(TEXT("Describes a changelist.")));
			}
			if (TestNotNull(TEXT("Agent identified by path"), Agent))
			{
				// A personal agent is not plugin-namespaced, so no prefix is invented for it.
				TestEqual(TEXT("Agent references by bare name"), Agent->Reference, FString(TEXT("helper")));
			}
			const bool bHasPluginEntry = Capabilities.ContainsByPredicate(
				[](const FAgentPluginCapability& Capability) { return Capability.Type == EAgentPluginCapabilityType::Plugin; });
			TestFalse(TEXT("No plugin entry without a manifest"), bHasPluginEntry);
		});

		It("Discovers cached plugins below marketplace directories.", [this]()
		{
			const FString UserRoot = FPaths::Combine(TemporaryDirectory, TEXT(".codex"));
			const FString PersonalSkillDirectory = FPaths::Combine(UserRoot, TEXT("skills"), TEXT("personal"));
			const FString CachedPluginRoot = FPaths::Combine(UserRoot, TEXT("plugins"), TEXT("cache"), TEXT("example-marketplace"), TEXT("cached-plugin"), TEXT("1.2.3"));
			WriteSkill(PersonalSkillDirectory, TEXT("personal"), TEXT("Personal skill."), TEXT("# Personal"));
			WriteCodexManifest(CachedPluginRoot, TEXT("cached-plugin"), TEXT("skills"), TEXT("agents"));
			WriteSkill(FPaths::Combine(CachedPluginRoot, TEXT("skills"), TEXT("cached")), TEXT("cached"), TEXT("Cached skill."), TEXT("# Cached"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ UserRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Personal skill listed"), FindCapability(Capabilities, FString(TEXT("skill://")) + PersonalSkillDirectory));
			TestNotNull(TEXT("Cached plugin listed"), FindCapability(Capabilities, TEXT("plugin://cached-plugin")));
			TestNotNull(TEXT("Cached skill listed"), FindCapability(Capabilities, TEXT("skill://cached-plugin/cached")));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(UserRoot);
			TestTrue(TEXT("Preview includes cached skill"), Preview.Skills.ContainsByPredicate([](const UE::AgentPluginToolset::FAgentPluginCapabilitySummary& Capability) { return Capability.Id == TEXT("skill://cached-plugin/cached"); }));
		});

		for (const FString& LinkedPath : { FString(TEXT("plugins")), FString(TEXT("plugins/cache")) })
		{
			It(FString::Printf(TEXT("Rejects cache discovery through linked %s directories."), *LinkedPath), [this, LinkedPath]()
			{
				const FString UserRoot = FPaths::Combine(TemporaryDirectory, TEXT("UserRoot"));
				const FString OutsideRoot = FPaths::Combine(TemporaryDirectory, TEXT("OutsideRoot"));
				const FString OutsideCache = LinkedPath == TEXT("plugins") ? FPaths::Combine(OutsideRoot, TEXT("cache")) : OutsideRoot;
				const FString PluginRoot = FPaths::Combine(OutsideCache, TEXT("marketplace/plugin/1.0.0"));
				WriteClaudeManifest(PluginRoot, TEXT("outside-plugin"));
				WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills/outside")), TEXT("outside"), TEXT("Outside skill."), TEXT("# Outside"));
				const FString Link = FPaths::Combine(UserRoot, LinkedPath);
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Link), true);
				if (!TestTrue(TEXT("Created cache directory link"), CreateDirectoryLink(OutsideRoot, Link)))
				{
					return;
				}
				UAgentPluginToolset::SetApplicationAgentPluginDirectories({ UserRoot });
				const FAgentPluginCapabilityListResult Listing = ListCapabilities();
				TestNull(TEXT("Outside plugin not listed"), FindCapability(Listing.Capabilities, TEXT("plugin://outside-plugin")));
				TestNull(TEXT("Outside skill not listed"), FindCapability(Listing.Capabilities, TEXT("skill://outside-plugin/outside")));
				TestTrue(TEXT("Linked cache reported"), Listing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("symbolic link or junction")); }));
				const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(UserRoot);
				TestTrue(TEXT("Outside skill not previewed"), Preview.Skills.IsEmpty());
				TestTrue(TEXT("Preview reports linked cache"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("symbolic link or junction")); }));
				TestTrue(TEXT("Removed cache directory link"), RemoveDirectoryLink(Link));
				TestTrue(TEXT("Link target remains intact"), IFileManager::Get().FileExists(*FPaths::Combine(PluginRoot, TEXT("skills/outside/SKILL.md"))));
			});
		}

		It("Selects one installed cache version without combining capabilities.", [this]()
		{
			const FString UserRoot = FPaths::Combine(TemporaryDirectory, TEXT(".claude"));
			const FString CacheRoot = FPaths::Combine(UserRoot, TEXT("plugins/cache/marketplace/plugin"));
			const FString OldRoot = FPaths::Combine(CacheRoot, TEXT("1.0.0"));
			const FString NewRoot = FPaths::Combine(CacheRoot, TEXT("2.0.0"));
			WriteClaudeManifest(OldRoot, TEXT("plugin"));
			WriteClaudeManifest(NewRoot, TEXT("plugin"));
			WriteSkill(FPaths::Combine(OldRoot, TEXT("skills/shared")), TEXT("shared"), TEXT("Old description."), TEXT("Old instructions"));
			WriteSkill(FPaths::Combine(OldRoot, TEXT("skills/removed")), TEXT("removed"), TEXT("Removed skill."), TEXT("Removed instructions"));
			WriteSkill(FPaths::Combine(NewRoot, TEXT("skills/shared")), TEXT("shared"), TEXT("New description."), TEXT("New instructions"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ UserRoot });

			const FAgentPluginCapabilityListResult Ambiguous = ListCapabilities();
			TestNull(TEXT("Ambiguous plugin omitted"), FindCapability(Ambiguous.Capabilities, TEXT("plugin://plugin")));
			TestTrue(TEXT("Version ambiguity reported"), Ambiguous.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("no unique installed version")); }));

			WriteTestFile(FPaths::Combine(UserRoot, TEXT("plugins/installed_plugins.json")), FString::Printf(TEXT(R"json({"version":2,"plugins":{"plugin@marketplace":[{"installPath":"%s"}]}})json"), *NewRoot));
			const FAgentPluginCapabilityListResult Installed = ListCapabilities();
			const FAgentPluginCapability* Shared = FindCapability(Installed.Capabilities, TEXT("skill://plugin/shared"));
			if (TestNotNull(TEXT("Installed skill listed"), Shared))
			{
				TestEqual(TEXT("Installed description selected"), Shared->Description, FString(TEXT("New description.")));
			}
			TestNull(TEXT("Removed skill omitted"), FindCapability(Installed.Capabilities, TEXT("skill://plugin/removed")));
			const TMap<FString, FAgentPluginCapabilityDetails> Details = GetCapabilities({ TEXT("skill://plugin/shared") });
			if (const FAgentPluginCapabilityDetails* SharedDetails = Details.Find(TEXT("skill://plugin/shared")))
			{
				TestTrue(TEXT("Installed instructions selected"), SharedDetails->Instructions.Contains(TEXT("New instructions")));
			}
			else
			{
				AddError(TEXT("Installed skill details missing"));
			}
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(UserRoot);
			TestEqual(TEXT("Preview uses selected version"), Preview.Skills.Num(), 1);
		});

		It("Keeps the first capability when two directories provide the same callable reference.", [this]()
		{
			const FString FirstRoot = FPaths::Combine(TemporaryDirectory, TEXT("First"), TEXT(".claude"));
			const FString SecondRoot = FPaths::Combine(TemporaryDirectory, TEXT("Second"), TEXT(".claude"));
			const FString FirstSkillDirectory = FPaths::Combine(FirstRoot, TEXT("skills"), TEXT("shared"));
			const FString SecondSkillDirectory = FPaths::Combine(SecondRoot, TEXT("skills"), TEXT("shared"));
			WriteSkill(FirstSkillDirectory, TEXT("shared"), TEXT("From the first directory."), TEXT("# First"));
			WriteSkill(SecondSkillDirectory, TEXT("shared"), TEXT("From the second directory."), TEXT("# Second"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ FirstRoot, SecondRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			const TArray<FAgentPluginCapability>& Capabilities = Listing.Capabilities;
			const int32 SkillCount = Capabilities.FilterByPredicate(
				[](const FAgentPluginCapability& Capability) { return Capability.Type == EAgentPluginCapabilityType::Skill; }).Num();
			TestEqual(TEXT("Only one callable skill survives"), SkillCount, 1);
			const FAgentPluginCapability* First = FindCapability(Capabilities, FString(TEXT("skill://")) + FirstSkillDirectory);
			const FAgentPluginCapability* Second = FindCapability(Capabilities, FString(TEXT("skill://")) + SecondSkillDirectory);
			if (TestNotNull(TEXT("First skill present"), First))
			{
				TestEqual(TEXT("First description"), First->Description, FString(TEXT("From the first directory.")));
			}
			TestNull(TEXT("Second skill omitted"), Second);
			TestTrue(TEXT("Duplicate reference reported"), Listing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("reference 'shared'")); }));
		});

		It("Ignores unsupported frontmatter values.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("UnsupportedFrontmatterPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("unsupported-frontmatter"));
			WriteTestFile(FPaths::Combine(AgentsRoot, TEXT("worker.md")), TEXT("---\ndescription: Uses supported fields.\ntools:\n  - Read\n  - Write\nmetadata: {owner: tools}\n---\n\n# Worker\n"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapability* Agent = FindCapability(ListCapabilities().Capabilities, TEXT("agent://unsupported-frontmatter/worker"));
			TestNotNull(TEXT("Agent listed"), Agent);
		});

		It("Rejects invalid UTF-8 instruction files.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("InvalidUtf8Plugin"));
			const FString SkillFile = FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("invalid"), TEXT("SKILL.md"));
			WriteClaudeManifest(PluginRoot, TEXT("invalid-utf8"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(SkillFile), true);
			const TArray<uint8> InvalidContents = { '-', '-', '-', '\n', 'n', 'a', 'm', 'e', ':', ' ', 'i', 'n', 'v', 'a', 'l', 'i', 'd', '\n', 'd', 'e', 's', 'c', 'r', 'i', 'p', 't', 'i', 'o', 'n', ':', ' ', 'I', 'n', 'v', 'a', 'l', 'i', 'd', '.', '\n', '-', '-', '-', '\n', 0xff };
			TestTrue(TEXT("Invalid UTF-8 file written"), FFileHelper::SaveArrayToFile(InvalidContents, *SkillFile));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestNull(TEXT("Invalid skill omitted"), FindCapability(Listing.Capabilities, TEXT("skill://invalid-utf8/invalid")));
			TestTrue(TEXT("Invalid UTF-8 reported"), Listing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("not valid UTF-8")); }));
		});

		It("Reads a directory whose manifest is malformed.", [this]()
		{
			const FString MalformedManifestRoot = FPaths::Combine(TemporaryDirectory, TEXT("BadManifest"));
			const FString SkillDirectory = FPaths::Combine(MalformedManifestRoot, TEXT("skills"), TEXT("survivor"));
			WriteTestFile(FPaths::Combine(MalformedManifestRoot, TEXT(".claude-plugin"), TEXT("plugin.json")), TEXT("{ not json"));
			WriteSkill(SkillDirectory, TEXT("survivor"), TEXT("Loads without a usable manifest."), TEXT("# Survivor"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ MalformedManifestRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Skill still loads"), FindCapability(Capabilities, FString(TEXT("skill://")) + SkillDirectory));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(MalformedManifestRoot);
			if (TestEqual(TEXT("Manifest file is present"), Preview.Manifests.Num(), 1))
			{
				TestEqual(TEXT("Manifest is not usable"), Preview.Manifests[0].Status, UE::AgentPluginToolset::EAgentPluginManifestStatus::Invalid);
				TestTrue(TEXT("Invalid manifest has no plugin name"), Preview.Manifests[0].PluginName.IsEmpty());
			}
			TestFalse(TEXT("The malformed manifest is reported"), Preview.Warnings.IsEmpty());
		});

		It("Reports missing explicit capability directories.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("MissingPathsPlugin"));
			WriteCodexManifest(PluginRoot, TEXT("missing-paths"), TEXT("missing-skills"), TEXT("missing-agents"));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestTrue(TEXT("Missing skills path reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("Skills directory")); }));
			TestTrue(TEXT("Missing agents path reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("Agents directory")); }));
		});

		It("Rejects oversized external text files.", [this]()
		{
			const FString OversizedText = FString::ChrN(1024 * 1024 + 1, TEXT('x'));
			const FString ManifestRoot = FPaths::Combine(TemporaryDirectory, TEXT("OversizedManifest"));
			WriteTestFile(FPaths::Combine(ManifestRoot, TEXT(".claude-plugin"), TEXT("plugin.json")), OversizedText);
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview ManifestPreview = UAgentPluginToolset::PreviewAgentPluginDirectory(ManifestRoot);
			TestTrue(TEXT("Oversized manifest reported"), ManifestPreview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("exceeds 1 MiB")); }));

			const FString SkillRoot = FPaths::Combine(TemporaryDirectory, TEXT("OversizedSkill"));
			WriteClaudeManifest(SkillRoot, TEXT("oversized-skill"));
			WriteTestFile(FPaths::Combine(SkillRoot, TEXT("skills"), TEXT("large"), TEXT("SKILL.md")), OversizedText);
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview SkillPreview = UAgentPluginToolset::PreviewAgentPluginDirectory(SkillRoot);
			TestTrue(TEXT("Oversized skill reported"), SkillPreview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("exceeds 1 MiB")); }));

			WriteTestFile(FPaths::Combine(TemporaryDirectory, TEXT("AGENTS.md")), OversizedText);
			const FString WorkspaceJson = RunToolInWorkingDirectory(TemporaryDirectory, ListCapabilitiesToolName, TEXT("{}"));
			TestTrue(TEXT("Oversized workspace instructions reported"), WorkspaceJson.Contains(TEXT("exceeds 1 MiB")));
		});

		It("Skips a directory with no manifest and nothing to read.", [this]()
		{
			const FString EmptyRoot = FPaths::Combine(TemporaryDirectory, TEXT("NothingHere"));
			WriteTestFile(FPaths::Combine(EmptyRoot, TEXT("README.md")), TEXT("# Not a plugin"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ EmptyRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestFalse(TEXT("Nothing is discovered from the empty directory"), Capabilities.ContainsByPredicate([](const FAgentPluginCapability& Capability) { return Capability.Type != EAgentPluginCapabilityType::WorkspaceInstructions; }));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(EmptyRoot);
			TestTrue(TEXT("The directory exists"), Preview.bDirectoryExists);
			TestFalse(TEXT("The rejection is reported"), Preview.Warnings.IsEmpty());
		});

		It("Skips a malformed SKILL.md without hiding its valid siblings.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("MixedPlugin"));
			const FString SkillsRoot = FPaths::Combine(PluginRoot, TEXT("skills"));
			WriteClaudeManifest(PluginRoot, TEXT("mixed"));
			WriteTestFile(FPaths::Combine(SkillsRoot, TEXT("no-frontmatter"), TEXT("SKILL.md")), TEXT("# Just a heading\n"));
			WriteTestFile(FPaths::Combine(SkillsRoot, TEXT("no-name"), TEXT("SKILL.md")), TEXT("---\ndescription: No name.\n---\nBody\n"));
			WriteTestFile(FPaths::Combine(SkillsRoot, TEXT("no-description"), TEXT("SKILL.md")), TEXT("---\nname: incomplete\n---\nBody\n"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("valid")), TEXT("valid"), TEXT("Loads correctly."), TEXT("# Valid"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Plugin listed"), FindCapability(Capabilities, TEXT("plugin://mixed")));
			TestNotNull(TEXT("Valid sibling survives"), FindCapability(Capabilities, TEXT("skill://mixed/valid")));
			TestNull(TEXT("Skill without a description is skipped"), FindCapability(Capabilities, TEXT("skill://mixed/incomplete")));
			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestEqual(TEXT("Only the valid skill is previewed"), Preview.Skills.Num(), 1);
			TestTrue(TEXT("Missing name is reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("a 'name'")); }));
		});
	});

	Describe("Discovery limits", [this]()
	{
		It("Bounds returned warnings by count and character count.", [this]()
		{
			TArray<FString> MissingDirectories;
			MissingDirectories.Reserve(1100);
			for (int32 Index = 0; Index < 1100; ++Index)
			{
				MissingDirectories.Add(FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("Missing-%04d"), Index)));
			}
			const FString ValidRoot = FPaths::Combine(TemporaryDirectory, TEXT("ValidAfterWarnings"));
			WriteClaudeManifest(ValidRoot, TEXT("valid-after-warnings"));
			WriteSkill(FPaths::Combine(ValidRoot, TEXT("skills"), TEXT("survivor")), TEXT("survivor"), TEXT("Found after warning truncation."), TEXT("# Survivor"));
			MissingDirectories.Add(ValidRoot);
			UAgentPluginToolset::SetApplicationAgentPluginDirectories(MissingDirectories);

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			int64 WarningCharacterCount = 0;
			for (const FString& Warning : Listing.Warnings)
			{
				WarningCharacterCount += Warning.Len();
			}
			TestEqual(TEXT("Warning count limit includes one truncation warning"), Listing.Warnings.Num(), 1000);
			TestTrue(TEXT("Warning character count is bounded"), WarningCharacterCount <= 1024 * 1024);
			TestTrue(TEXT("Final warning reports truncation"), !Listing.Warnings.IsEmpty() && Listing.Warnings.Last().Contains(TEXT("warning response limit")));
			TestNotNull(TEXT("Discovery continues after warning truncation"), FindCapability(Listing.Capabilities, TEXT("skill://valid-after-warnings/survivor")));
		});

		It("Limits capability file scans across configured directories.", [this]()
		{
			const FString FirstRoot = FPaths::Combine(TemporaryDirectory, TEXT("FirstInvalidPlugin"));
			const FString SecondRoot = FPaths::Combine(TemporaryDirectory, TEXT("SecondInvalidPlugin"));
			const FString FirstAgentsRoot = FPaths::Combine(FirstRoot, TEXT("agents"));
			const FString SecondAgentsRoot = FPaths::Combine(SecondRoot, TEXT("agents"));
			TestTrue(TEXT("First agents directory created"), IFileManager::Get().MakeDirectory(*FirstAgentsRoot, true));
			TestTrue(TEXT("Second agents directory created"), IFileManager::Get().MakeDirectory(*SecondAgentsRoot, true));
			bool bWroteFiles = true;
			for (int32 Index = 0; Index < 550; ++Index)
			{
				bWroteFiles &= FFileHelper::SaveStringToFile(TEXT("# Missing frontmatter\n"), *FPaths::Combine(FirstAgentsRoot, FString::Printf(TEXT("invalid-%04d.md"), Index)));
				bWroteFiles &= FFileHelper::SaveStringToFile(TEXT("# Missing frontmatter\n"), *FPaths::Combine(SecondAgentsRoot, FString::Printf(TEXT("invalid-%04d.md"), Index)));
			}
			TestTrue(TEXT("Invalid files written"), bWroteFiles);
			WriteAgent(SecondAgentsRoot, TEXT("zzzz-valid"), TEXT("Should not be reached."), TEXT("# Valid"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ FirstRoot, SecondRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestFalse(TEXT("File limit stops later capabilities"), Listing.Capabilities.ContainsByPredicate([](const FAgentPluginCapability& Capability) { return Capability.Description == TEXT("Should not be reached."); }));
		});

		It("Scans workspace instructions before configured plugins.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("BoundedPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			WriteClaudeManifest(PluginRoot, TEXT("bounded"));
			TestTrue(TEXT("Agents directory created"), IFileManager::Get().MakeDirectory(*AgentsRoot, true));
			bool bWroteFiles = true;
			for (int32 Index = 0; Index < 999; ++Index)
			{
				bWroteFiles &= FFileHelper::SaveStringToFile(TEXT("# Missing frontmatter\n"), *FPaths::Combine(AgentsRoot, FString::Printf(TEXT("invalid-%04d.md"), Index)));
			}
			TestTrue(TEXT("Invalid files written"), bWroteFiles);
			WriteTestFile(FPaths::Combine(TemporaryDirectory, TEXT("AGENTS.md")), TEXT("# Workspace instructions"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestNotNull(TEXT("Manifest is within the file limit"), FindCapability(Listing.Capabilities, TEXT("plugin://bounded")));
			TestNotNull(TEXT("Workspace file is within the file limit"), FindCapability(Listing.Capabilities, TEXT("workspace://AGENTS.md")));
		});
	});

	Describe("Cancellation", [this]()
	{
		It("Cancels asynchronous capability discovery.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("CancellationPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			TestTrue(TEXT("Agents directory created"), IFileManager::Get().MakeDirectory(*AgentsRoot, true));
			const FString InvalidContents = FString::ChrN(4096, TEXT('x'));
			bool bWroteFiles = true;
			for (int32 Index = 0; Index < 1000; ++Index)
			{
				bWroteFiles &= FFileHelper::SaveStringToFile(InvalidContents, *FPaths::Combine(AgentsRoot, FString::Printf(TEXT("invalid-%04d.md"), Index)));
			}
			TestTrue(TEXT("Cancellation files written"), bWroteFiles);
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityList> ListingResult(UAgentPluginToolset::ListCapabilities());
			UE::ToolsetRegistry::FToolCancellationSource ListingCancellation = MakeShared<UE::Tasks::FCancellationToken>();
			UE::ToolsetRegistry::FToolCallContext ListingContext;
			ListingContext.CancellationToken = ListingCancellation;
			ListingResult->SetToolCallContext(ListingContext);
			ListingCancellation->Cancel();
			if (WaitForAsyncCompletion(ListingResult.Get()))
			{
				TestEqual(TEXT("Listing cancellation error"), ListingResult->Error, FString(TEXT("Capability discovery was canceled.")));
			}

			TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityDetails> DetailsResult(UAgentPluginToolset::GetCapabilities({ TEXT("agent://missing") }));
			UE::ToolsetRegistry::FToolCancellationSource DetailsCancellation = MakeShared<UE::Tasks::FCancellationToken>();
			UE::ToolsetRegistry::FToolCallContext DetailsContext;
			DetailsContext.CancellationToken = DetailsCancellation;
			DetailsResult->SetToolCallContext(DetailsContext);
			DetailsCancellation->Cancel();
			if (WaitForAsyncCompletion(DetailsResult.Get()))
			{
				TestEqual(TEXT("Details cancellation error"), DetailsResult->Error, FString(TEXT("Capability discovery was canceled.")));
			}
		});
	});

	Describe("Response limits and ordering", [this]()
	{
		It("Uses separate summary and detail response budgets.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("LargeMetadataPlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("large-metadata"));
			const FString Instructions = FString::ChrN(900 * 1024, TEXT('i'));
			TArray<FString> CapabilityIds;
			for (int32 Index = 0; Index < 10; ++Index)
			{
				const FString SkillName = FString::Printf(TEXT("skill-%d"), Index);
				WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), SkillName), SkillName, TEXT("A large skill."), Instructions);
				CapabilityIds.Add(FString::Printf(TEXT("skill://large-metadata/%s"), *SkillName));
			}
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const FAgentPluginCapabilityListResult Listing = ListCapabilities();
			TestEqual(TEXT("Summary includes every skill"), Listing.Capabilities.FilterByPredicate([](const FAgentPluginCapability& Capability) { return Capability.Type == EAgentPluginCapabilityType::Skill; }).Num(), 10);
			TestFalse(TEXT("Instruction bodies do not consume the summary budget"), Listing.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("aggregate capability text limit")); }));
			const FAgentPluginCapabilityDetailsResult SelectedDetails = GetCapabilityResult({ CapabilityIds.Last() });
			TestNotNull(TEXT("Requested details returned"), SelectedDetails.Capabilities.Find(CapabilityIds.Last()));
			TestFalse(TEXT("Unrequested instruction bodies do not consume the detail budget"), SelectedDetails.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("aggregate capability text limit")); }));
			const FAgentPluginCapabilityDetailsResult Details = GetCapabilityResult(CapabilityIds);
			TestTrue(TEXT("Detail budget limits returned instructions"), Details.Capabilities.Num() < CapabilityIds.Num());
			TestTrue(TEXT("Detail budget reports its limit"), Details.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("aggregate capability text limit")); }));
		});

		It("Rejects more than 1000 requested capability IDs.", [this]()
		{
			TArray<FString> CapabilityIds;
			CapabilityIds.Reserve(1001);
			for (int32 Index = 0; Index < 1001; ++Index)
			{
				CapabilityIds.Add(FString::Printf(TEXT("skill://missing/%d"), Index));
			}
			TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityDetails> Result(UAgentPluginToolset::GetCapabilities(CapabilityIds));
			if (WaitForAsyncCompletion(Result.Get()))
			{
				TestEqual(TEXT("Input limit error"), Result->Error, FString(TEXT("CapabilityIds must contain at most 1000 entries.")));
			}
		});

		It("Keeps the first configured plugin when two produce the same capability ID.", [this]()
		{
			const FString FirstRoot = FPaths::Combine(TemporaryDirectory, TEXT("FirstCopy"));
			const FString SecondRoot = FPaths::Combine(TemporaryDirectory, TEXT("SecondCopy"));
			WriteClaudeManifest(FirstRoot, TEXT("duplicated"));
			WriteClaudeManifest(SecondRoot, TEXT("duplicated"));
			WriteSkill(FPaths::Combine(FirstRoot, TEXT("skills"), TEXT("shared")), TEXT("shared"), TEXT("From the first plugin."), TEXT("# First"));
			WriteSkill(FPaths::Combine(SecondRoot, TEXT("skills"), TEXT("shared")), TEXT("shared"), TEXT("From the second plugin."), TEXT("# Second"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ FirstRoot, SecondRoot });

			const TArray<FAgentPluginCapability> Capabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Plugin entry present"), FindCapability(Capabilities, TEXT("plugin://duplicated")));
			const FAgentPluginCapability* Skill = FindCapability(Capabilities, TEXT("skill://duplicated/shared"));
			if (TestNotNull(TEXT("Contested ID present"), Skill))
			{
				TestEqual(TEXT("First configured plugin wins"), Skill->Description, FString(TEXT("From the first plugin.")));
			}
		});

		It("Applies detail response limits after duplicate removal.", [this]()
		{
			const FString Instructions = FString::ChrN(900 * 1024, TEXT('i'));
			TArray<FString> PluginRoots;
			for (int32 Index = 0; Index < 9; ++Index)
			{
				const FString PluginRoot = FPaths::Combine(TemporaryDirectory, FString::Printf(TEXT("DuplicateBudget-%d"), Index));
				WriteClaudeManifest(PluginRoot, TEXT("duplicate-budget"));
				WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("shared")), TEXT("shared"), TEXT("Shared capability."), Instructions);
				PluginRoots.Add(PluginRoot);
			}
			const FString UniqueRoot = FPaths::Combine(TemporaryDirectory, TEXT("UniqueBudget"));
			WriteClaudeManifest(UniqueRoot, TEXT("unique-budget"));
			WriteSkill(FPaths::Combine(UniqueRoot, TEXT("skills"), TEXT("unique")), TEXT("unique"), TEXT("Unique capability."), Instructions);
			PluginRoots.Add(UniqueRoot);
			UAgentPluginToolset::SetApplicationAgentPluginDirectories(PluginRoots);

			const FAgentPluginCapabilityDetailsResult Details = GetCapabilityResult({ TEXT("skill://duplicate-budget/shared"), TEXT("skill://unique-budget/unique") });
			TestNotNull(TEXT("First duplicate details returned"), Details.Capabilities.Find(TEXT("skill://duplicate-budget/shared")));
			TestNotNull(TEXT("Unique details returned"), Details.Capabilities.Find(TEXT("skill://unique-budget/unique")));
		});

		It("Returns capability IDs in a deterministic order.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("OrderPlugin"));
			const FString SkillsRoot = FPaths::Combine(PluginRoot, TEXT("skills"));
			WriteClaudeManifest(PluginRoot, TEXT("ordered"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("zulu")), TEXT("zulu"), TEXT("Last."), TEXT("# Zulu"));
			WriteSkill(FPaths::Combine(SkillsRoot, TEXT("alpha")), TEXT("alpha"), TEXT("First."), TEXT("# Alpha"));
			WriteAgent(FPaths::Combine(PluginRoot, TEXT("agents")), TEXT("mike"), TEXT("Middle."), TEXT("# Mike"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			TArray<FString> Ids;
			const TArray<FAgentPluginCapability> OrderedCapabilities = ListCapabilities().Capabilities;
			for (const FAgentPluginCapability& Capability : OrderedCapabilities)
			{
				Ids.Add(Capability.Id);
			}
			TArray<FString> SortedIds = Ids;
			SortedIds.Sort([](const FString& Left, const FString& Right) { return Left < Right; });
			TestTrue(TEXT("Listed order matches sorted order"), Ids == SortedIds);
		});
	});

	Describe("Live configuration", [this]()
	{
		It("Applies file edits on the next ListCapabilities and GetCapabilities call.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("LivePlugin"));
			const FString SkillDirectory = FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("live"));
			WriteClaudeManifest(PluginRoot, TEXT("live-example"));
			WriteSkill(SkillDirectory, TEXT("live"), TEXT("Original description."), TEXT("# Original"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });

			const TArray<FAgentPluginCapability> BeforeCapabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* Before = FindCapability(BeforeCapabilities, TEXT("skill://live-example/live"));
			if (TestNotNull(TEXT("Original skill listed"), Before))
			{
				TestEqual(TEXT("Original description"), Before->Description, FString(TEXT("Original description.")));
			}

			WriteSkill(SkillDirectory, TEXT("live"), TEXT("Edited description."), TEXT("# Edited"));

			const TArray<FAgentPluginCapability> AfterCapabilities = ListCapabilities().Capabilities;
			const FAgentPluginCapability* After = FindCapability(AfterCapabilities, TEXT("skill://live-example/live"));
			if (TestNotNull(TEXT("Edited skill listed"), After))
			{
				TestEqual(TEXT("Edited description"), After->Description, FString(TEXT("Edited description.")));
			}
			const TMap<FString, FAgentPluginCapabilityDetails> Details = GetCapabilities({ TEXT("skill://live-example/live") });
			const FAgentPluginCapabilityDetails* EditedDetails = Details.Find(TEXT("skill://live-example/live"));
			if (TestNotNull(TEXT("Edited skill returned"), EditedDetails))
			{
				TestTrue(TEXT("Edited instructions"), EditedDetails->Instructions.Contains(TEXT("# Edited")));
			}
		});

		It("Clears removed agent plugin directories immediately.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("RemovablePlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("removable"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("temporary")), TEXT("temporary"), TEXT("Goes away."), TEXT("# Temporary"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot });
			const TArray<FAgentPluginCapability> ConfiguredCapabilities = ListCapabilities().Capabilities;
			TestNotNull(TEXT("Skill listed while configured"), FindCapability(ConfiguredCapabilities, TEXT("skill://removable/temporary")));

			UAgentPluginToolset::SetApplicationAgentPluginDirectories({});
			TestNull(TEXT("Removed skill is not listed"), FindCapability(ListCapabilities().Capabilities, TEXT("skill://removable/temporary")));
			TestTrue(TEXT("Configured list is empty"), UAgentPluginToolset::GetApplicationAgentPluginDirectories().IsEmpty());
		});

		It("Normalizes and deduplicates configured agent plugin directories.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("NormalizedPlugin"));
			IFileManager::Get().MakeDirectory(*PluginRoot, true);
			const FString PaddedPluginRoot = FString(TEXT("  ")) + PluginRoot + TEXT("  ");
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ PluginRoot, PluginRoot + TEXT("/"), FString(), PaddedPluginRoot });

			const TArray<FString> Configured = UAgentPluginToolset::GetApplicationAgentPluginDirectories();
			TestEqual(TEXT("Directory count"), Configured.Num(), 1);
			if (Configured.Num() == 1)
			{
				TestEqual(TEXT("Normalized directory"), Configured[0], PluginRoot);
			}
		});

		It("Lets one tool execution override the application agent plugin directory list.", [this]()
		{
			const FString ApplicationRoot = FPaths::Combine(TemporaryDirectory, TEXT("ApplicationPlugin"));
			const FString OverrideRoot = FPaths::Combine(TemporaryDirectory, TEXT("ExecutionPlugin"));
			WriteClaudeManifest(ApplicationRoot, TEXT("application-plugin"));
			WriteClaudeManifest(OverrideRoot, TEXT("execution-plugin"));
			WriteSkill(FPaths::Combine(ApplicationRoot, TEXT("skills"), TEXT("shared")), TEXT("shared"), TEXT("From the application list."), TEXT("# Application"));
			WriteSkill(FPaths::Combine(OverrideRoot, TEXT("skills"), TEXT("execution-only")), TEXT("execution-only"), TEXT("From the tool execution override."), TEXT("# Tool execution"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ ApplicationRoot });

			TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> ToolExecutionRegistry = MakeToolExecutionRegistry(TemporaryDirectory);
			if (!ToolExecutionRegistry.IsValid())
			{
				return;
			}
			GetToolExecutionSettings(ToolExecutionRegistry.ToSharedRef()).AgentPluginDirectories = TArray<FString>{ OverrideRoot };

			const FString OverriddenJson = RunTool(ToolExecutionRegistry.ToSharedRef(), ListCapabilitiesToolName, TEXT("{}"));
			TestTrue(TEXT("Tool execution sees its own plugin"), OverriddenJson.Contains(TEXT("skill://execution-plugin/execution-only")));
			TestFalse(TEXT("Tool execution no longer sees the application plugin"), OverriddenJson.Contains(TEXT("skill://application-plugin/shared")));

			GetToolExecutionSettings(ToolExecutionRegistry.ToSharedRef()).AgentPluginDirectories.Reset();
			const FString InheritedJson = RunTool(ToolExecutionRegistry.ToSharedRef(), ListCapabilitiesToolName, TEXT("{}"));
			TestTrue(TEXT("Clearing the override restores the application list"), InheritedJson.Contains(TEXT("skill://application-plugin/shared")));
			TestFalse(TEXT("Tool execution plugin is gone once the override is cleared"), InheritedJson.Contains(TEXT("skill://execution-plugin/execution-only")));
		});

		It("Lets one tool execution override the application agent plugin directory list with an empty list.", [this]()
		{
			const FString ApplicationRoot = FPaths::Combine(TemporaryDirectory, TEXT("ApplicationPlugin"));
			WriteClaudeManifest(ApplicationRoot, TEXT("application-plugin"));
			WriteSkill(FPaths::Combine(ApplicationRoot, TEXT("skills"), TEXT("shared")), TEXT("shared"), TEXT("From the application list."), TEXT("# Application"));
			UAgentPluginToolset::SetApplicationAgentPluginDirectories({ ApplicationRoot });

			TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> ToolExecutionRegistry = MakeToolExecutionRegistry(TemporaryDirectory);
			if (!ToolExecutionRegistry.IsValid())
			{
				return;
			}
			GetToolExecutionSettings(ToolExecutionRegistry.ToSharedRef()).AgentPluginDirectories.Emplace();

			const FString OverriddenJson = RunTool(ToolExecutionRegistry.ToSharedRef(), ListCapabilitiesToolName, TEXT("{}"));
			TestFalse(TEXT("The tool execution does not inherit the application plugin"), OverriddenJson.Contains(TEXT("skill://application-plugin/shared")));
			TestTrue(TEXT("The tool execution override remains present"), GetToolExecutionSettings(ToolExecutionRegistry.ToSharedRef()).AgentPluginDirectories.IsSet());
			TestTrue(TEXT("The tool execution override remains empty"), GetToolExecutionSettings(ToolExecutionRegistry.ToSharedRef()).AgentPluginDirectories.GetValue().IsEmpty());
		});

		It("Keeps the first skill when one plugin produces duplicate preview IDs.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("DuplicatePreviewPlugin"));
			WriteClaudeManifest(PluginRoot, TEXT("duplicate-preview"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("alpha")), TEXT("shared"), TEXT("First skill."), TEXT("# First"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("zulu")), TEXT("shared"), TEXT("Second skill."), TEXT("# Second"));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestEqual(TEXT("Only one duplicate skill previewed"), Preview.Skills.Num(), 1);
			if (Preview.Skills.Num() == 1)
			{
				TestEqual(TEXT("First skill wins"), Preview.Skills[0].Description, FString(TEXT("First skill.")));
			}
			TestTrue(TEXT("Duplicate preview reported"), Preview.Warnings.ContainsByPredicate([](const FString& Warning) { return Warning.Contains(TEXT("duplicate capability")); }));
		});

		It("Reports both source files when agents produce duplicate preview IDs.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("DuplicateAgentPreviewPlugin"));
			const FString AgentsRoot = FPaths::Combine(PluginRoot, TEXT("agents"));
			const FString FirstAgentFile = FPaths::Combine(AgentsRoot, TEXT("alpha.md"));
			const FString SecondAgentFile = FPaths::Combine(AgentsRoot, TEXT("zulu.md"));
			WriteClaudeManifest(PluginRoot, TEXT("duplicate-agent-preview"));
			WriteTestFile(FirstAgentFile, TEXT("---\nname: shared\ndescription: First agent.\n---\n# First"));
			WriteTestFile(SecondAgentFile, TEXT("---\nname: shared\ndescription: Second agent.\n---\n# Second"));

			const UE::AgentPluginToolset::FAgentPluginDirectoryPreview Preview = UAgentPluginToolset::PreviewAgentPluginDirectory(PluginRoot);
			TestEqual(TEXT("Only one duplicate agent previewed"), Preview.Agents.Num(), 1);
			if (Preview.Agents.Num() == 1)
			{
				TestEqual(TEXT("First agent wins"), Preview.Agents[0].Description, FString(TEXT("First agent.")));
			}
			TestTrue(TEXT("Duplicate warning reports both files"), Preview.Warnings.ContainsByPredicate([&FirstAgentFile, &SecondAgentFile](const FString& Warning) { return Warning.Contains(FirstAgentFile) && Warning.Contains(SecondAgentFile); }));
		});

		It("Captures scoped settings before asynchronous discovery.", [this]()
		{
			const FString PluginRoot = FPaths::Combine(TemporaryDirectory, TEXT("ScopedCopyPlugin"));
			const FString ScopedWorkspace = FPaths::Combine(TemporaryDirectory, TEXT("ScopedWorkspace"));
			WriteClaudeManifest(PluginRoot, TEXT("scoped-copy"));
			WriteSkill(FPaths::Combine(PluginRoot, TEXT("skills"), TEXT("copied")), TEXT("copied"), TEXT("Uses copied settings."), TEXT("# Copied"));
			WriteTestFile(FPaths::Combine(ScopedWorkspace, TEXT("AGENTS.md")), TEXT("# Scoped workspace"));
			TArray<FString> AgentPluginDirectories{ PluginRoot };
			TStrongObjectPtr<UToolCallAsyncResultAgentPluginCapabilityList> Result;
			{
				UE::AgentPluginToolset::FScopedExecutionSettings ScopedSettings(ScopedWorkspace, &AgentPluginDirectories);
				AgentPluginDirectories.Reset();
				Result.Reset(UAgentPluginToolset::ListCapabilities());
			}
			if (!WaitForAsyncResult(Result.Get()))
			{
				return;
			}
			TestNotNull(TEXT("Copied directory remains active"), FindCapability(Result->Value.Capabilities, TEXT("skill://scoped-copy/copied")));
			TestNotNull(TEXT("Copied working directory remains active"), FindCapability(Result->Value.Capabilities, TEXT("workspace://AGENTS.md")));
		});

		It("Keeps two tool executions on different agent plugin directory lists at the same time.", [this]()
		{
			const FString FirstRoot = FPaths::Combine(TemporaryDirectory, TEXT("FirstExecutionPlugin"));
			const FString SecondRoot = FPaths::Combine(TemporaryDirectory, TEXT("SecondExecutionPlugin"));
			WriteClaudeManifest(FirstRoot, TEXT("first-execution-plugin"));
			WriteClaudeManifest(SecondRoot, TEXT("second-execution-plugin"));
			WriteSkill(FPaths::Combine(FirstRoot, TEXT("skills"), TEXT("first")), TEXT("first"), TEXT("First tool execution only."), TEXT("# First"));
			WriteSkill(FPaths::Combine(SecondRoot, TEXT("skills"), TEXT("second")), TEXT("second"), TEXT("Second tool execution only."), TEXT("# Second"));

			TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> FirstRegistry = MakeToolExecutionRegistry(TemporaryDirectory);
			TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> SecondRegistry = MakeToolExecutionRegistry(TemporaryDirectory);
			if (!FirstRegistry.IsValid() || !SecondRegistry.IsValid())
			{
				return;
			}
			GetToolExecutionSettings(FirstRegistry.ToSharedRef()).AgentPluginDirectories = TArray<FString>{ FirstRoot };
			GetToolExecutionSettings(SecondRegistry.ToSharedRef()).AgentPluginDirectories = TArray<FString>{ SecondRoot };

			auto StartTool = [this](const TSharedRef<UE::ToolsetRegistry::FToolsetRegistry>& Registry)
			{
				const FTestToolExecutionSettings& Settings = GetToolExecutionSettings(Registry);
				UE::AgentPluginToolset::FScopedExecutionSettings ScopedSettings(Settings.WorkingDirectory, &Settings.AgentPluginDirectories.GetValue());
				return Registry->ExecuteTool(ListCapabilitiesToolName, TEXT("{}"));
			};
			TFuture<TValueOrError<FString, FString>> FirstFuture = StartTool(FirstRegistry.ToSharedRef());
			TFuture<TValueOrError<FString, FString>> SecondFuture = StartTool(SecondRegistry.ToSharedRef());
			TestFalse(TEXT("First execution remains pending when second starts"), FirstFuture.IsReady());
			TestFalse(TEXT("Second execution starts asynchronously"), SecondFuture.IsReady());
			const double Deadline = FPlatformTime::Seconds() + 10.0;
			while ((!FirstFuture.IsReady() || !SecondFuture.IsReady()) && FPlatformTime::Seconds() < Deadline)
			{
				FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
				FPlatformProcess::SleepNoStats(0.001f);
			}
			const bool bFirstCompleted = TestTrue(TEXT("First execution completed"), FirstFuture.IsReady());
			const bool bSecondCompleted = TestTrue(TEXT("Second execution completed"), SecondFuture.IsReady());
			if (!bFirstCompleted || !bSecondCompleted)
			{
				return;
			}
			const TValueOrError<FString, FString> FirstResult = FirstFuture.Get();
			const TValueOrError<FString, FString> SecondResult = SecondFuture.Get();
			const bool bFirstSucceeded = TestTrue(TEXT("First execution succeeded"), FirstResult.HasValue());
			const bool bSecondSucceeded = TestTrue(TEXT("Second execution succeeded"), SecondResult.HasValue());
			if (!bFirstSucceeded || !bSecondSucceeded)
			{
				return;
			}
			const FString& FirstJson = FirstResult.GetValue();
			const FString& SecondJson = SecondResult.GetValue();
			TestTrue(TEXT("First tool execution sees its own plugin"), FirstJson.Contains(TEXT("skill://first-execution-plugin/first")));
			TestFalse(TEXT("First tool execution does not see the other plugin"), FirstJson.Contains(TEXT("skill://second-execution-plugin/second")));
			TestTrue(TEXT("Second tool execution sees its own plugin"), SecondJson.Contains(TEXT("skill://second-execution-plugin/second")));
			TestFalse(TEXT("Second tool execution does not see the other plugin"), SecondJson.Contains(TEXT("skill://first-execution-plugin/first")));
		});
	});

	Describe("Workspace instructions", [this]()
	{
		It("Reads CLAUDE.md and AGENTS.md from the working directory root.", [this]()
		{
			WriteTestFile(FPaths::Combine(TemporaryDirectory, TEXT("CLAUDE.md")), TEXT("# Claude workspace rules"));
			WriteTestFile(FPaths::Combine(TemporaryDirectory, TEXT("AGENTS.md")), TEXT("# Agents workspace rules"));

			const FString ListJson = RunToolInWorkingDirectory(TemporaryDirectory, ListCapabilitiesToolName, TEXT("{}"));
			TestTrue(TEXT("CLAUDE.md listed"), ListJson.Contains(TEXT("workspace://CLAUDE.md")));
			TestTrue(TEXT("AGENTS.md listed"), ListJson.Contains(TEXT("workspace://AGENTS.md")));

			const FString GetJson = RunToolInWorkingDirectory(TemporaryDirectory, GetCapabilitiesToolName, TEXT(R"json({"CapabilityIds":["workspace://CLAUDE.md","workspace://AGENTS.md"]})json"));
			TestTrue(TEXT("Claude instructions returned"), GetJson.Contains(TEXT("# Claude workspace rules")));
			TestTrue(TEXT("Agents instructions returned"), GetJson.Contains(TEXT("# Agents workspace rules")));
			TestTrue(TEXT("Working directory returned as the source directory"), GetJson.Contains(TemporaryDirectory));
		});

		It("Ignores instruction files above and below the working directory root.", [this]()
		{
			const FString WorkspaceDirectory = FPaths::Combine(TemporaryDirectory, TEXT("Workspace"));
			IFileManager::Get().MakeDirectory(*WorkspaceDirectory, true);
			WriteTestFile(FPaths::Combine(TemporaryDirectory, TEXT("AGENTS.md")), TEXT("# Parent rules"));
			WriteTestFile(FPaths::Combine(WorkspaceDirectory, TEXT("Nested"), TEXT("AGENTS.md")), TEXT("# Nested rules"));

			const FString ListJson = RunToolInWorkingDirectory(WorkspaceDirectory, ListCapabilitiesToolName, TEXT("{}"));
			TestFalse(TEXT("No workspace instruction file is discovered"), ListJson.Contains(TEXT("workspace://AGENTS.md")));
		});

		It("Follows the scoped working directory.", [this]()
		{
			const FString FirstWorkspace = FPaths::Combine(TemporaryDirectory, TEXT("FirstExecution"));
			const FString SecondWorkspace = FPaths::Combine(TemporaryDirectory, TEXT("SecondExecution"));
			WriteTestFile(FPaths::Combine(FirstWorkspace, TEXT("AGENTS.md")), TEXT("# First tool execution rules"));
			WriteTestFile(FPaths::Combine(SecondWorkspace, TEXT("AGENTS.md")), TEXT("# Second tool execution rules"));

			const FString FirstJson = RunToolInWorkingDirectory(FirstWorkspace, GetCapabilitiesToolName, TEXT(R"json({"CapabilityIds":["workspace://AGENTS.md"]})json"));
			const FString SecondJson = RunToolInWorkingDirectory(SecondWorkspace, GetCapabilitiesToolName, TEXT(R"json({"CapabilityIds":["workspace://AGENTS.md"]})json"));
			TestTrue(TEXT("First tool execution sees its own file"), FirstJson.Contains(TEXT("# First tool execution rules")));
			TestFalse(TEXT("First tool execution does not see the other file"), FirstJson.Contains(TEXT("# Second tool execution rules")));
			TestTrue(TEXT("Second tool execution sees its own file"), SecondJson.Contains(TEXT("# Second tool execution rules")));
		});

		It("Applies workspace instruction edits on the next call.", [this]()
		{
			const FString InstructionsPath = FPaths::Combine(TemporaryDirectory, TEXT("AGENTS.md"));
			WriteTestFile(InstructionsPath, TEXT("# Original workspace rules"));
			const FString BeforeJson = RunToolInWorkingDirectory(TemporaryDirectory, GetCapabilitiesToolName, TEXT(R"json({"CapabilityIds":["workspace://AGENTS.md"]})json"));
			TestTrue(TEXT("Original instructions"), BeforeJson.Contains(TEXT("# Original workspace rules")));

			WriteTestFile(InstructionsPath, TEXT("# Edited workspace rules"));
			const FString AfterJson = RunToolInWorkingDirectory(TemporaryDirectory, GetCapabilitiesToolName, TEXT(R"json({"CapabilityIds":["workspace://AGENTS.md"]})json"));
			TestTrue(TEXT("Edited instructions"), AfterJson.Contains(TEXT("# Edited workspace rules")));
			TestFalse(TEXT("Original instructions are gone"), AfterJson.Contains(TEXT("# Original workspace rules")));
		});
	});
}

}

#endif
