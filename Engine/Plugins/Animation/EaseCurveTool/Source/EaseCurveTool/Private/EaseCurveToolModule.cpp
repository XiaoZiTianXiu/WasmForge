// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolModule.h"
#include "EaseCurveEditorExtension.h"
#include "EaseCurveStyle.h"
#include "EaseCurveToolCommands.h"
#include "EaseCurveToolExtender.h"
#include "EaseCurveToolSubsystem.h"
#include "ICurveEditorModule.h"
#include "Menus/EaseCurveLibraryMenu.h"
#include "ToolMenus.h"

void FEaseCurveToolModule::StartupModule()
{
	using namespace UE::EaseCurveTool;

	SubsystemToolsetRegistration.Emplace(UEaseCurveToolSubsystem::StaticClass());

	FEaseCurveToolCommands::Register();

	// Ensure singleton instances are created
	FEaseCurveStyle::Get();
	FEaseCurveToolExtender::Get().Startup();

	RegisterContentBrowserExtender();
	RegisterCurveEditorExtender();
}

void FEaseCurveToolModule::ShutdownModule()
{
	using namespace UE::EaseCurveTool;

	UnregisterCurveEditorExtender();
	UnregisterContentBrowserExtender();

	FEaseCurveToolExtender::Get().Shutdown();

	FEaseCurveToolCommands::Unregister();

	SubsystemToolsetRegistration.Reset();
}

void FEaseCurveToolModule::RegisterContentBrowserExtender()
{
	static FDelayedAutoRegisterHelper DelayedAutoRegister(EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
		{
			UE::EaseCurveTool::FEaseCurveLibraryMenu::RegisterMenus();
		}));
	});
}

void FEaseCurveToolModule::UnregisterContentBrowserExtender()
{
	UE::EaseCurveTool::FEaseCurveLibraryMenu::UnregisterMenus();
}

void FEaseCurveToolModule::RegisterCurveEditorExtender()
{
	using namespace UE::EaseCurveTool;

	ICurveEditorModule* const CurveEditorModule = FModuleManager::GetModulePtr<ICurveEditorModule>(TEXT("CurveEditor"));
	if (!CurveEditorModule)
	{
		return;
	}

	CurveEditorExtenderHandle = CurveEditorModule->RegisterEditorExtension(
		FOnCreateCurveEditorExtension::CreateLambda([](const TWeakPtr<FCurveEditor> InCurveEditor)
		{
			return MakeShared<FEaseCurveEditorExtension>(InCurveEditor);
		}));
}

void FEaseCurveToolModule::UnregisterCurveEditorExtender()
{
	if (!CurveEditorExtenderHandle.IsValid())
	{
		return;
	}

	if (ICurveEditorModule* const CurveEditorModule = FModuleManager::GetModulePtr<ICurveEditorModule>(TEXT("CurveEditor")))
	{
		CurveEditorModule->UnregisterEditorExtension(CurveEditorExtenderHandle);
	}

	CurveEditorExtenderHandle.Reset();
}

IMPLEMENT_MODULE(FEaseCurveToolModule, EaseCurveTool)
