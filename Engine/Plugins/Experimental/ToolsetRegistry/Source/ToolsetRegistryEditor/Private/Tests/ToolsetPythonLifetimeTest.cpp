// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/FileManager.h"
#include "IPythonScriptPlugin.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PythonScriptTypes.h"
#include "Templates/SharedPointer.h"
#include "Tests/FakeToolset.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/NameTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ToolsetRegistry
{

BEGIN_DEFINE_SPEC(
	FToolsetPythonLifetimeSpec,
	"AIAssistant.ToolsetRegistry.Validity.Python",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FToolsetPythonLifetimeSpec)

void FToolsetPythonLifetimeSpec::Define()
{
	It(TEXT("passes the Python registration and reinstancing tests"), [this]
	{
		IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (!Python->IsPythonAvailable())
		{
			AddWarning(TEXT("Python is unavailable; toolset reinstancing integration tests ")
				TEXT("were skipped"));
			return;
		}

		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteStatement;
		Command.Command = TEXT(
			"import sys, unittest; "
			"from toolset_registry.tests import test_registration_lifetime; "
			"assert unittest.TextTestRunner(stream=sys.stdout, verbosity=2).run("
			"unittest.defaultTestLoader.loadTestsFromModule(test_registration_lifetime)"
			").wasSuccessful()");
		TestTrue(TEXT("Python registration and reinstancing tests passed"),
			Python->ExecPythonCommandEx(Command));
	});

	It(TEXT("drops a content module's toolsets on unload and lets them register again"), [this]
	{
		IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (!Python->IsPythonAvailable())
		{
			AddWarning(
				TEXT("Python is unavailable; toolset unloading integration tests were skipped"));
			return;
		}

		const FString Tag =
			TEXT("ToolsetLifetime") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString ModuleName = Tag.ToLower();
		const FString ContentDirectory =
			FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / Tag);
		const FString PythonDirectory = ContentDirectory / TEXT("Python");
		const FString MountPoint = TEXT("/") + Tag + TEXT("/");
		const FName PermissionOwner(*Tag);
		IFileManager::Get().MakeDirectory(*PythonDirectory, true);

		FString Source = TEXT("import unreal\n");
		const TArray<FString> Suffixes = { TEXT("Registered"), TEXT("Bulk"), TEXT("Direct") };
		for (const FString& Suffix : Suffixes)
		{
			Source += FString::Printf(TEXT(
				"@unreal.uclass()\n"
				"class %s%s(unreal.ToolsetDefinition):\n"
				"    @unreal.ufunction(static=True, ret=int, meta={'AICallable': ''})\n"
				"    def version():\n"
				"        return 1\n"), *Tag, *Suffix);
		}
		ON_SCOPE_EXIT
		{
			FPackageName::UnRegisterMountPoint(MountPoint, ContentDirectory + TEXT("/"));
			Python->RemoveStartupScriptAllowPath(PermissionOwner);
			Python->ExecPythonCommand(TEXT(
				"globals().pop('_toolset_lifetime_registration', None); "
				"globals().pop('_toolset_lifetime_module', None)"));
			IFileManager::Get().DeleteDirectory(*ContentDirectory, false, true);
		};
		if (!TestTrue(TEXT("Fixture source written"),
			FFileHelper::SaveStringToFile(Source, *(PythonDirectory / ModuleName + TEXT(".py")))))
		{
			return;
		}
		Python->AddStartupScriptAllowPath(PermissionOwner, MountPoint + TEXT("Python/"));
		FPackageName::RegisterMountPoint(MountPoint, ContentDirectory + TEXT("/"));

		const FString RegisterCommand = FString::Printf(TEXT(
			"import unreal; import %s as _toolset_lifetime_module; "
			"from toolset_registry.registration import Registration; "
			"from toolset_registry._registry_interface import register_toolset_classes; "
			"_toolset_lifetime_registration = "
			"Registration([_toolset_lifetime_module.%sRegistered]); "
			"assert _toolset_lifetime_registration.register(); "
			"assert not register_toolset_classes([_toolset_lifetime_module.%sBulk]); "
			"unreal.ToolsetRegistry.register_toolset_class(_toolset_lifetime_module.%sDirect)"),
			*ModuleName, *Tag, *Tag, *Tag);
		if (!TestTrue(TEXT("All registration APIs succeed"),
			Python->ExecPythonCommand(*RegisterCommand)))
		{
			return;
		}
		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		TSharedRef<FFakeToolset> Sibling = MakeShared<FFakeToolset>(Tag + TEXT("Sibling"));
		Registry->RegisterToolset(Sibling);
		ON_SCOPE_EXIT
		{
			Registry->UnregisterToolset(Sibling);
		};

		TestTrue(TEXT("Explicit reload succeeds"), Python->ExecPythonCommand(TEXT(
			"from toolset_registry._reload import reload_module; "
			"reload_module(_toolset_lifetime_module)")));
		for (const FString& Suffix : Suffixes)
		{
			const FString ToolsetName = ModuleName + TEXT(".") + Tag + Suffix;
			TestTrue(TEXT("Reload preserves registered toolset"),
				Registry->Find(ToolsetName).IsValid());
			AddExpectedMessage(
				FString::Printf(
					TEXT("Unregistering Toolset %s because its class is unloading"), *ToolsetName),
				ELogVerbosity::Display, EAutomationExpectedMessageFlags::Contains, 1);
		}
		TestTrue(TEXT("Content module unload succeeds"), Python->UnloadPythonContentModule(Tag));
		for (const FString& Suffix : Suffixes)
		{
			TestFalse(TEXT("Unload removes toolset"),
				Registry->Find(ModuleName + TEXT(".") + Tag + Suffix).IsValid());
		}
		TestTrue(TEXT("Unrelated toolset survives"),
			Registry->Find(Tag + TEXT("Sibling")).IsValid());
		TestTrue(TEXT("Unregister after automatic cleanup is harmless"),
			Python->ExecPythonCommand(TEXT("_toolset_lifetime_registration.unregister()")));

		TestTrue(TEXT("Content module can load again"), Python->LoadPythonContentModule(Tag));
		TestTrue(TEXT("Toolsets can register again"), Python->ExecPythonCommand(*RegisterCommand));
		for (const FString& Suffix : Suffixes)
		{
			TestTrue(TEXT("Reloaded content module owns a new toolset"),
				Registry->Find(ModuleName + TEXT(".") + Tag + Suffix).IsValid());
		}
		// Explicitly unregister the second generation so only the first unload is expected to log
		// above.
		Python->ExecPythonCommand(TEXT(
			"from toolset_registry._registry_interface import "
			"find_toolset_classes, unregister_toolset_classes; "
			"unregister_toolset_classes(find_toolset_classes([_toolset_lifetime_module]))"));
	});
}

}

#endif
