// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Interfaces/MetasoundFrontendSourceInterface.h"
#include "MetasoundDataReference.h"
#include "MetasoundEditorInterfaceTypes.h"
#include "MetasoundEditorModule.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundSource.h"
#include "MetasoundTrigger.h"
#include "Modules/ModuleManager.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorInterfacesSpec,
	TEXT("Audio.Editor.MetaSoundEditorSubsystem.Interfaces"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool bWasRestricted = false;

	Metasound::Editor::IMetasoundEditorModule& GetEditorModule() const
	{
		return FModuleManager::GetModuleChecked<Metasound::Editor::IMetasoundEditorModule>(
			Metasound::Editor::IMetasoundEditorModule::ModuleName);
	}

	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		// Expected stays out of the description: the filter above would swallow the failure.
		if (!TestTrue(TEXT("Raised the expected error"), Raised.Contains(Expected)))
		{
			AddInfo(FString::Printf(TEXT("Raised: '%s'"), *Raised));
		}
	}

	const FMetaSoundInterfaceClassOptions* FindSourceOptions(const FMetaSoundInterfaceInfo& Info)
	{
		const FString SourcePath = UMetaSoundSource::StaticClass()->GetPathName();
		return Info.UClassOptions.FindByPredicate([&SourcePath](const FMetaSoundInterfaceClassOptions& Options) { return Options.ClassPath == SourcePath; });
	}

END_DEFINE_SPEC(FMetaSoundEditorInterfacesSpec)

void FMetaSoundEditorInterfacesSpec::Define()
{
	BeforeEach([this]()
	{
		bWasRestricted = GetEditorModule().IsRestrictedMode();
		GetEditorModule().SetRestrictedMode(false);
	});

	AfterEach([this]()
	{
		GetEditorModule().SetRestrictedMode(bWasRestricted);
	});

	Describe(TEXT("GetAllInterfaces"), [this]()
	{
		It(TEXT("lists each interface once, at its highest version"), [this]()
		{
			using namespace Metasound::Frontend;

			const TArray<FMetasoundFrontendVersion> Versions = UMetaSoundEditorSubsystem::GetAllInterfaces();
			TestTrue(TEXT("Has UE.Source.OneShot"), Versions.Contains(SourceOneShotInterface::GetVersion()));

			const int32 SourceCount = Versions.FilterByPredicate([](const FMetasoundFrontendVersion& Version) { return Version.Name == SourceInterface::GetVersion().Name; }).Num();
			TestEqual(TEXT("UE.Source listed once"), SourceCount, 1);
			TestTrue(TEXT("UE.Source at its highest version"), Versions.Contains(SourceInterface::GetVersion()));
			TestFalse(TEXT("Drops UE.Source 1.0"), Versions.Contains(SourceInterfaceV1_0::GetVersion()));
		});

		It(TEXT("sorts by name"), [this]()
		{
			const TArray<FMetasoundFrontendVersion> Versions = UMetaSoundEditorSubsystem::GetAllInterfaces();
			for (int32 Index = 1; Index < Versions.Num(); ++Index)
			{
				TestTrue(*FString::Printf(TEXT("'%s' sorts after '%s'"), *Versions[Index].Name.ToString(), *Versions[Index - 1].Name.ToString()),
					Versions[Index - 1].Name.LexicalLess(Versions[Index].Name));
			}
		});

		It(TEXT("works in restricted mode"), [this]()
		{
			GetEditorModule().SetRestrictedMode(true);
			TArray<FMetasoundFrontendVersion> Versions;
			const FString Raised = CaptureErrors([&Versions]() { Versions = UMetaSoundEditorSubsystem::GetAllInterfaces(); });
			TestEqual(TEXT("Raised"), Raised, FString());
			TestFalse(TEXT("Lists interfaces"), Versions.IsEmpty());
		});
	});

	Describe(TEXT("GetInterfaceInfo"), [this]()
	{
		It(TEXT("describes the one-shot interface"), [this]()
		{
			using namespace Metasound::Frontend;

			FMetaSoundInterfaceInfo Info;
			const FString Raised = CaptureErrors([&Info]() { Info = UMetaSoundEditorSubsystem::GetInterfaceInfo(SourceOneShotInterface::GetVersion().Name); });
			TestEqual(TEXT("Raised"), Raised, FString());
			TestEqual(TEXT("Version"), Info.Version, SourceOneShotInterface::GetVersion());
			TestFalse(TEXT("Has a description"), Info.Description.IsEmpty());
			TestTrue(TEXT("No inputs"), Info.Inputs.IsEmpty());
			if (TestEqual(TEXT("Outputs"), Info.Outputs.Num(), 1))
			{
				TestEqual(TEXT("Output name"), Info.Outputs[0].Name, SourceOneShotInterface::Outputs::OnFinished);
				TestEqual(TEXT("Output type"), Info.Outputs[0].TypeName, Metasound::GetMetasoundDataTypeName<Metasound::FTrigger>());
				TestFalse(TEXT("Output description"), Info.Outputs[0].Description.IsEmpty());
			}

			const FMetaSoundInterfaceClassOptions* SourceOptions = FindSourceOptions(Info);
			if (TestNotNull(TEXT("Has MetaSoundSource options"), SourceOptions))
			{
				TestTrue(TEXT("Modifiable"), SourceOptions->bIsModifiable);
				TestTrue(TEXT("Default"), SourceOptions->bIsDefault);
			}
		});

		It(TEXT("resolves the highest version and reports a fixed interface"), [this]()
		{
			using namespace Metasound::Frontend;

			const FMetaSoundInterfaceInfo Info = UMetaSoundEditorSubsystem::GetInterfaceInfo(SourceInterface::GetVersion().Name);
			TestEqual(TEXT("Version"), Info.Version, SourceInterface::GetVersion());
			TestTrue(TEXT("Has OnPlay"), Info.Inputs.ContainsByPredicate([](const FMetaSoundNodeClassPin& Pin) { return Pin.Name == SourceInterface::Inputs::OnPlay; }));

			const FMetaSoundInterfaceClassOptions* SourceOptions = FindSourceOptions(Info);
			if (TestNotNull(TEXT("Has MetaSoundSource options"), SourceOptions))
			{
				TestFalse(TEXT("Not modifiable"), SourceOptions->bIsModifiable);
			}
		});

		It(TEXT("describes every listed interface"), [this]()
		{
			for (const FMetasoundFrontendVersion& Version : UMetaSoundEditorSubsystem::GetAllInterfaces())
			{
				FMetaSoundInterfaceInfo Info;
				const FString Raised = CaptureErrors([&Info, &Version]() { Info = UMetaSoundEditorSubsystem::GetInterfaceInfo(Version.Name); });
				TestEqual(*FString::Printf(TEXT("'%s' raised"), *Version.Name.ToString()), Raised, FString());
				TestEqual(*FString::Printf(TEXT("'%s' version"), *Version.Name.ToString()), Info.Version, Version);
			}
		});

		It(TEXT("works in restricted mode"), [this]()
		{
			GetEditorModule().SetRestrictedMode(true);
			FMetaSoundInterfaceInfo Info;
			const FString Raised = CaptureErrors([&Info]() { Info = UMetaSoundEditorSubsystem::GetInterfaceInfo(Metasound::Frontend::SourceOneShotInterface::GetVersion().Name); });
			TestEqual(TEXT("Raised"), Raised, FString());
			TestEqual(TEXT("Outputs"), Info.Outputs.Num(), 1);
		});

		It(TEXT("rejects an unregistered interface"), [this]()
		{
			ExpectRaise(TEXT("GetInterfaceInfo: No registered MetaSound interface 'NoSuchInterface'"), []() { UMetaSoundEditorSubsystem::GetInterfaceInfo(TEXT("NoSuchInterface")); });
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
