// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/SlateStyleRegistry.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleMacros.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"

TSharedPtr<FModularTestRunnerStyle> FModularTestRunnerStyle::StyleInstance = nullptr;

void FModularTestRunnerStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		FSlateStyleRegistry::RegisterSlateStyle(Get());
	}
}

void FModularTestRunnerStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(Get());
		StyleInstance.Reset();
	}
}

FModularTestRunnerStyle::FModularTestRunnerStyle() : FSlateStyleSet("ModularTestRunnerStyle")
{
	Init();
}

void FModularTestRunnerStyle::Init()
{
	SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestRunnerEditor")); Plugin.IsValid())
	{
		SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources"));

		Set("ModularTestRunner.NotRun", new IMAGE_BRUSH_SVG(TEXT("Icons/not-run"), CoreStyleConstants::Icon16x16));
		Set("ModularTestRunner.Section", FAppStyle::GetFontStyle("NormalFont"));
		Set("ModularTestRunner.PluginSection", FAppStyle::GetFontStyle("BoldFont"));
	}

	Set("ModularTestRunner.TabIcon", new CORE_IMAGE_BRUSH_SVG(TEXT("Starship/Common/Test"), CoreStyleConstants::Icon16x16));

	if (const ISlateStyle* AutomationWindowStyle = FSlateStyleRegistry::FindSlateStyle("AutomationWindowStyle"))
	{
		Set("ModularTestRunner.RunTests", new FSlateBrush(*AutomationWindowStyle->GetBrush("AutomationWindow.RunTests")));
		Set("ModularTestRunner.StopTests", new FSlateBrush(*AutomationWindowStyle->GetBrush("AutomationWindow.StopTests")));
		Set("ModularTestRunner.RefreshTests", new FSlateBrush(*AutomationWindowStyle->GetBrush("AutomationWindow.RefreshTests")));
		Set("ModularTestRunner.Success", new FSlateBrush(*AutomationWindowStyle->GetBrush("Automation.Success")));
		Set("ModularTestRunner.Fail", new FSlateBrush(*AutomationWindowStyle->GetBrush("Automation.Fail")));
		Set("ModularTestRunner.InProcess", new FSlateBrush(*AutomationWindowStyle->GetBrush("Automation.InProcess")));
	}

	// The automation window's Skipped glyph reads as a pass at a glance; a tinted minus-circle does not.
	// Gray, not Warning: a skip is deliberate, and yellow belongs to warnings alone.
	FSlateBrush* SkippedBrush = new FSlateBrush(*FAppStyle::Get().GetBrush("Icons.MinusCircle"));
	SkippedBrush->TintColor = FStyleColors::AccentGray;
	Set("ModularTestRunner.Skipped", SkippedBrush);

	Set("ModularTestRunner.TagChip", new FSlateColorBrush(FStyleColors::Recessed));
	Set("ModularTestRunner.TagChipText", FTextBlockStyle(FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SmallText")).SetColorAndOpacity(FSlateColor::UseSubduedForeground()));

	const FTextBlockStyle& LogText = FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText");
	Set("ModularTestRunner.LogError", FTextBlockStyle(LogText).SetColorAndOpacity(FStyleColors::Error));
	Set("ModularTestRunner.LogWarning", FTextBlockStyle(LogText).SetColorAndOpacity(FStyleColors::Warning));
}

const FModularTestRunnerStyle& FModularTestRunnerStyle::Get()
{
	if(!StyleInstance.IsValid())
	{
		StyleInstance = MakeShared<FModularTestRunnerStyle>();
	}

	return *StyleInstance;
}