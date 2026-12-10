// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KimodoModule.h"
#include "KimodoPoseGenerator.h"
#include "KimodoPoseGeneratorEditor.h"
#include "KimodoSettings.h"
#include "Scripting/KimodoWorkerShutdown.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineRegistry.h"
#include "Dialog/SCustomDialog.h"
#include "HAL/PlatformProcess.h"
#include "ISettingsModule.h"
#include "Styling/CoreStyle.h"
#include "ToolMenus.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#endif

#define LOCTEXT_NAMESPACE "Kimodo"

DEFINE_LOG_CATEGORY(LogKimodo);

namespace
{
	// One hyperlink row of the About dialog, opening Url in the default browser.
	TSharedRef<SWidget> MakeAboutKimodoLinkRow(const FText& Label, const TCHAR* Url)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SHyperlink)
				.Text(Label)
				.ToolTipText(FText::FromString(Url))
				.OnNavigate_Lambda([UrlString = FString(Url)]()
					{
						FPlatformProcess::LaunchURL(*UrlString, nullptr, nullptr);
					})
			];
	}

	void ShowAboutKimodoDialog()
	{
		const TSharedRef<SCustomDialog> AboutDialog = SNew(SCustomDialog)
			.Title(LOCTEXT("AboutKimodoTitle", "About Kimodo"))
			.Content()
			[
				SNew(SBox)
				.MaxDesiredWidth(560.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AboutKimodoSummary",
							"Kimodo is a motion diffusion model created by NVIDIA. "
							"This Unreal Engine plugin which integrates Kimodo is developed by Epic Games, Inc."))
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						// Required attribution under the Meta Llama 3 Community License: Kimodo encodes
						// its text prompts with a Meta Llama 3 based text encoder.
						SNew(STextBlock)
						.Text(LOCTEXT("AboutKimodoBuiltWithLlama", "Built with Meta Llama 3"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AboutKimodoDownloadNote",
							"The Kimodo model weights and the Meta Llama 3 text encoder are downloaded from "
							"Hugging Face on first use and are not redistributed with this plugin."))
						.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 4.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AboutKimodoLinksHeader", "Licenses and Attributions"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoProjectPageLink", "Kimodo project page (NVIDIA Research)"),
							TEXT("https://research.nvidia.com/labs/sil/projects/kimodo/"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoGithubLink", "Kimodo source code on GitHub (Apache License 2.0)"),
							TEXT("https://github.com/nv-tlabs/kimodo"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoModelLicenseLink", "Kimodo model weights (NVIDIA Open Model License)"),
							TEXT("https://www.nvidia.com/en-us/agreements/enterprise-software/nvidia-open-model-license/"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						// The NVIDIA Open Model License requires use of the model to be consistent with these terms.
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoTrustworthyAILink", "NVIDIA Trustworthy AI terms"),
							TEXT("https://www.nvidia.com/en-us/agreements/trustworthy-ai/terms/"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoLlamaLicenseLink", "Meta Llama 3 (Meta Llama 3 Community License)"),
							TEXT("https://llama.meta.com/llama3/license/"))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 2.0f)
					[
						MakeAboutKimodoLinkRow(
							LOCTEXT("AboutKimodoLlm2VecLink", "LLM2Vec text encoder adapters by McGill NLP (MIT License)"),
							TEXT("https://github.com/McGill-NLP/llm2vec"))
					]
				]
			]
			.Buttons({
				SCustomDialog::FButton(LOCTEXT("AboutKimodoClose", "Close"), FSimpleDelegate(), SCustomDialog::EButtonRole::Confirm)
			});

		AboutDialog->ShowModal();
	}
}

namespace
{
	// ID of the Kimodo submenu under Pose Generators in the Sequencer AnimGenOffline dropdown.
	const FName KimodoPoseGeneratorMenuId("Kimodo");

	// Fills the Kimodo submenu. It runs on every open, which keeps the cache size in the label current.
	void PopulateKimodoMenu(UToolMenu* Menu)
	{
		if (Menu == nullptr)
		{
			return;
		}

		FToolMenuSection& Section = Menu->FindOrAddSection("Kimodo");

		Section.AddMenuEntry(
			"KimodoOpenSettings",
			LOCTEXT("KimodoOpenSettings", "Open Kimodo Settings"),
			LOCTEXT("KimodoOpenSettingsTooltip",
				"Open Editor Preferences scrolled to the Kimodo plugin section, where the Hugging Face token, model and text encoder placement, and idle unload are configured."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Settings"),
			FUIAction(FExecuteAction::CreateLambda([]()
				{
					if (ISettingsModule* SettingsModule = FModuleManager::LoadModulePtr<ISettingsModule>("Settings"))
					{
						SettingsModule->ShowViewer(TEXT("Editor"), TEXT("Plugins"), TEXT("Kimodo"));
					}
				})));

		Section.AddMenuEntry(
			"KimodoUnloadModel",
			LOCTEXT("KimodoUnloadModel", "Unload Kimodo Model"),
			LOCTEXT("KimodoUnloadModelTooltip",
				"Cancel every generation and shut down the inference worker process, freeing all VRAM and RAM held by the cached Kimodo model. The next Generate relaunches the worker and reloads the model. Safe to press when no model is loaded."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(FExecuteAction::CreateLambda([]()
				{
					// The model lives in the inference worker process, so stopping the workers releases everything at once.
					UE::Kimodo::Scripting::ShutdownWorkersAndGenerations();
				})));

		// The label carries the size so the entry says what it would reclaim.
		const uint64 CacheBytes = UKimodoSettings::GetTextEncoderCacheSizeBytes();
		const FText ClearCacheLabel = CacheBytes > 0
			? FText::Format(LOCTEXT("KimodoClearTextEncoderCache",
				"Clear Kimodo Text Encoder Cache ({0})"), UKimodoSettings::GetTextEncoderCacheSizeText(CacheBytes))
			: LOCTEXT("KimodoClearTextEncoderCacheEmpty",
				"Clear Kimodo Text Encoder Cache (empty)");

		Section.AddMenuEntry(
			"KimodoClearTextEncoderCache",
			ClearCacheLabel,
			LOCTEXT("KimodoClearTextEncoderCacheTooltip",
				"Delete the cached quantized Llama 3 text encoder. Reading it back makes a cold load about three times faster by skipping the quantization pass and the adapter merge, so clearing it costs the next Generate one rebuild. Cancels every generation and unloads the model first, since the worker may hold the files open."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(
				FExecuteAction::CreateLambda([]()
					{
						UKimodoSettings::ClearTextEncoderCache();
					}),
				FCanExecuteAction::CreateLambda([CacheBytes]()
					{
						return CacheBytes > 0;
					})));

		Section.AddMenuEntry(
			"KimodoAbout",
			LOCTEXT("KimodoAbout", "About Kimodo"),
			LOCTEXT("KimodoAboutTooltip",
				"Show information about the Kimodo motion diffusion model, including its licenses and attributions."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Info"),
			FUIAction(FExecuteAction::CreateLambda([]()
				{
					ShowAboutKimodoDialog();
				})));
	}
}

void FKimodoModule::StartupModule()
{
#if WITH_DEV_AUTOMATION_TESTS
	FAutomationTestFramework::Get().GetOnLeavingTestSection(TEXT("Kimodo.Slow")).AddRaw(
		this, &FKimodoModule::HandleGenerationTestsComplete);
#endif
	// Register our pose generator editor factory with the AnimGenOffline registry.
	UE::AnimGenOffline::FAnimGenOfflineModule& AnimGenOfflineModule =
		FModuleManager::LoadModuleChecked<UE::AnimGenOffline::FAnimGenOfflineModule>("AnimGenOffline");

	AnimGenOfflineModule.GetRegistry().RegisterPoseGenerator(
		UKimodoPoseGenerator::StaticClass(),
		[](UObject* Outer)
			{
				return UKimodoPoseGeneratorEditor::MakeInstance(Outer);
			}
	);

	const UKimodoPoseGenerator* Generator = GetDefault<UKimodoPoseGenerator>();
	if (!Generator)
	{
		return;
	}

	// What scripts and AI agents are told about the generator: its agent skill and guide, the properties that hold its variation count and seed,
	// and what helps an agent choose between generators.
	UE::AnimGenOffline::FAnimGenOfflinePoseGeneratorScriptingInfo ScriptingInfo;
	ScriptingInfo.AgentSkillPath = TEXT("/Kimodo/Python/kimodo_toolset/skills/kimodo_PY.KimodoSkill");
	ScriptingInfo.AgentGuidePath = TEXT("Experimental/Animation/Kimodo/Content/Python/kimodo_toolset/KimodoPythonGuide.md");
	ScriptingInfo.VariationCountPropertyName = UKimodoPoseGenerator::GetNumVariationsPropertyName();
	ScriptingInfo.SeedPropertyName = UKimodoPoseGenerator::GetRandomSeedPropertyName();
	ScriptingInfo.StrengthsSummary = TEXT("Strong text to animation with full body target poses at given frames, end effector goals, target transforms as waypoints and prompts that change over time, along Sequencer paths with strafes. A longer section is generated in automatic prompt segments of at most 10 seconds.");
	ScriptingInfo.RecommendedMaxDurationSeconds = static_cast<double>(UKimodoPoseGenerator::MaxPromptSegmentFrames) / Generator->GetModelFrameRate().AsDecimal();
	ScriptingInfo.bFollowsPath = true;
	ScriptingInfo.bCanStrafe = true;
	AnimGenOfflineModule.GetRegistry().RegisterPoseGeneratorScriptingInfo(UKimodoPoseGenerator::StaticClass(), MoveTemp(ScriptingInfo));
	FAnimGenOfflineCharacterFavorite Favorite;
	Favorite.FavoriteId = FName("Kimodo.SOMA");
	Favorite.Name = TEXT("SOMA");
	Favorite.Settings.PoseGeneratorClass = FSoftClassPath(UKimodoPoseGenerator::StaticClass());
	Favorite.Settings.SkeletalMeshPath = Generator->GetGenerationSkeletalMeshPath();
	Favorite.Settings.ControlRigAssetPath = Generator->GetControlRigAssetPath();
	Favorite.Settings.bCreateSpline = true;
	Favorite.Settings.bAddTransformTrack = true;
	Favorite.Settings.bSetupLayeredControlRig = true;
	AnimGenOfflineModule.GetRegistry().RegisterDefaultCharacterFavorite(Favorite, Generator->GetGenerationSkeletalMeshPath());

	// List the Kimodo tools under Pose Generators in the Sequencer AnimGenOffline dropdown, named
	// like the generator so the submenu matches what the section headers call it.
	AnimGenOfflineModule.GetRegistry().RegisterPoseGeneratorMenu(
		KimodoPoseGeneratorMenuId,
		UKimodoPoseGenerator::StaticClass()->GetDisplayNameText(),
		LOCTEXT("KimodoSubMenuTooltip", "Kimodo settings, model management, cache management, and information."),
		&PopulateKimodoMenu);
}

void FKimodoModule::ShutdownModule()
{
#if WITH_DEV_AUTOMATION_TESTS
	FAutomationTestFramework::Get().GetOnLeavingTestSection(TEXT("Kimodo.Slow")).RemoveAll(this);
#endif
	// Skip during engine exit: UClass memory may be freed and the registry dies with
	// AnimGenOffline anyway. Hot-reload (not exiting) still falls through.
	if (IsEngineExitRequested())
	{
		return;
	}

	// Unregister our pose generator editor factory and menu.
	if (FModuleManager::Get().IsModuleLoaded("AnimGenOffline"))
	{
		UE::AnimGenOffline::FAnimGenOfflineModule& AnimGenOfflineModule =
			FModuleManager::GetModuleChecked<UE::AnimGenOffline::FAnimGenOfflineModule>("AnimGenOffline");

		AnimGenOfflineModule.GetRegistry().UnregisterPoseGeneratorMenu(KimodoPoseGeneratorMenuId);
		AnimGenOfflineModule.GetRegistry().UnregisterPoseGeneratorScriptingInfo(UKimodoPoseGenerator::StaticClass());
		AnimGenOfflineModule.GetRegistry().UnregisterPoseGenerator(UKimodoPoseGenerator::StaticClass());
		AnimGenOfflineModule.GetRegistry().UnregisterDefaultCharacterFavorite(FName("Kimodo.SOMA"));
	}
}

#if WITH_DEV_AUTOMATION_TESTS
void FKimodoModule::HandleGenerationTestsComplete(const FString& Section)
{
	UE::AnimGenOffline::Tests::ReleaseTestMemory(true);
}
#endif

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FKimodoModule, Kimodo)
