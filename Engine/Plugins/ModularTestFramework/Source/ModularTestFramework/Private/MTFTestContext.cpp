// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFTestContext.h"

namespace UE::MTF
{
	EMTFTestContext GetCurrentProcessContexts()
	{
		// Mirror FAutomation's predicates in AutomationTest.cpp.
		const bool bRunningCommandlet = IsRunningCommandlet();
		const bool bRunningEditor     = GIsEditor && !bRunningCommandlet;
		const bool bRunningClient     = !GIsEditor && !IsRunningDedicatedServer() && !FPlatformProperties::IsProgram();
		const bool bRunningServer     = !GIsEditor && !IsRunningClientOnly()       && !FPlatformProperties::IsProgram();

		EMTFTestContext Result = EMTFTestContext::None;
		if (bRunningEditor)     Result |= EMTFTestContext::Editor;
		if (bRunningClient)     Result |= EMTFTestContext::Client;
		if (bRunningServer)     Result |= EMTFTestContext::Server;
		if (bRunningCommandlet) Result |= EMTFTestContext::Commandlet;
		return Result;
	}

	bool IsTestApplicable(EMTFTestContext RequiredContext, EMTFTestContext SuiteSupportedContexts, EMTFTestContext ProcessContexts)
	{
		return Matches(RequiredContext, SuiteSupportedContexts & ProcessContexts);
	}

	EAutomationTestFlags ToFAutomationFlags(EMTFTestContext Context)
	{
		EAutomationTestFlags Result = EAutomationTestFlags::None;
		if (EnumHasAnyFlags(Context, EMTFTestContext::Editor))
		{
			Result |= EAutomationTestFlags::EditorContext;
		}
		if (EnumHasAnyFlags(Context, EMTFTestContext::Client))
		{
			Result |= EAutomationTestFlags::ClientContext;
		}
		if (EnumHasAnyFlags(Context, EMTFTestContext::Server))
		{
			Result |= EAutomationTestFlags::ServerContext;
		}
		if (EnumHasAnyFlags(Context, EMTFTestContext::Commandlet))
		{
			Result |= EAutomationTestFlags::CommandletContext;
		}
		// Wildcard: report every context MTF models so SF groups the test under all of them.
		if (Context == EMTFTestContext::None)
		{
			Result = EAutomationTestFlags::EditorContext
				| EAutomationTestFlags::ClientContext
				| EAutomationTestFlags::ServerContext
				| EAutomationTestFlags::CommandletContext;
		}
		return Result;
	}

	EAutomationTestFlags MakeFullFlags(EMTFTestContext Context)
	{
		return ToFAutomationFlags(Context)
			| EAutomationTestFlags::ProductFilter
			| EAutomationTestFlags::EngineFilter
			| EAutomationTestFlags::MediumPriority;
	}

	FString ToString(EMTFTestContext Context)
	{
		if (Context == EMTFTestContext::None)
		{
			return TEXT("None");
		}
		TArray<const TCHAR*> Names;
		if (EnumHasAnyFlags(Context, EMTFTestContext::Editor))     Names.Add(TEXT("Editor"));
		if (EnumHasAnyFlags(Context, EMTFTestContext::Client))     Names.Add(TEXT("Client"));
		if (EnumHasAnyFlags(Context, EMTFTestContext::Server))     Names.Add(TEXT("Server"));
		if (EnumHasAnyFlags(Context, EMTFTestContext::Commandlet)) Names.Add(TEXT("Commandlet"));
		return FString::Join(Names, TEXT("|"));
	}
}
