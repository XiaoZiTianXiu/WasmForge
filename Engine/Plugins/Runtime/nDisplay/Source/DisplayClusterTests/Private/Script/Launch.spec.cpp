// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Blueprints/DisplayClusterBlueprint.h"
#include "Curves/CurveFloat.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorSubsystem.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DISPLAYCLUSTER_MULTIUSER
#include "DisplayClusterMultiUserSettings.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::LaunchTests
{
	// DisplayClusterLaunch and Switchboard are separate plugins (DisplayClusterLaunch depends on nDisplay), so this
	// module can't link them: their subsystems are reached by reflection, as Python reaches them.
	const TCHAR* const LaunchSubsystemClassPath = TEXT("/Script/DisplayClusterLaunchEditor.DisplayClusterLaunchEditorSubsystem");
	const TCHAR* const SwitchboardSubsystemClassPath = TEXT("/Script/SwitchboardEditor.SwitchboardEditorSubsystem");
	const TCHAR* const SwitchboardSettingsClassPath = TEXT("/Script/SwitchboardEditor.SwitchboardEditorSettings");

	/** The editor subsystem of the class at ClassPath, or null if its plugin isn't enabled. */
	UEditorSubsystem* FindEditorSubsystem(const TCHAR* ClassPath)
	{
		UClass* SubsystemClass = FindObject<UClass>(nullptr, ClassPath);
		if (SubsystemClass == nullptr || GEditor == nullptr || !SubsystemClass->IsChildOf(UEditorSubsystem::StaticClass()))
		{
			return nullptr;
		}

		return GEditor->GetEditorSubsystemBase(SubsystemClass);
	}
}

BEGIN_DEFINE_SPEC(FLaunchScriptSpec, "DisplayCluster.Script.Launch", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	ADisplayClusterRootActor* EditorStage = nullptr;
	UWorld* World = nullptr;

	/** Calls LaunchNodes through reflection and checks it returns a completed result whose error contains ExpectedError. */
	void ExpectLaunchNodesError(UObject* LaunchSubsystem, ADisplayClusterRootActor* RootActor, const TArray<FString>& NodeIds, const FString& PrimaryNodeId, const FString& ExpectedError);

	/** The launched node ids reported by the Launch subsystem. */
	TArray<FString> GetLaunchedNodeIds(UObject* LaunchSubsystem);

	/** The Switchboard settings' VirtualEnvironmentPath, or null (with an error) if it can't be found. */
	FDirectoryPath* FindSwitchboardVirtualEnvironmentPath();

END_DEFINE_SPEC(FLaunchScriptSpec)

void FLaunchScriptSpec::ExpectLaunchNodesError(UObject* LaunchSubsystem, ADisplayClusterRootActor* RootActor, const TArray<FString>& NodeIds, const FString& PrimaryNodeId, const FString& ExpectedError)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(LaunchSubsystem, TEXT("LaunchNodes"));
	if (Params.GetFunction() == nullptr)
	{
		AddError(TEXT("LaunchNodes is not a UFunction of the Launch subsystem"));
		return;
	}

	Params.Set<UObject*>(TEXT("RootActor"), RootActor);
	Params.Set<TArray<FString>>(TEXT("NodeIds"), NodeIds);
	Params.Set<FString>(TEXT("PrimaryNodeId"), PrimaryNodeId);

	FString ScriptError;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError);
	TestFalse(FString::Printf(TEXT("LaunchNodes reports '%s' through its result, not by raising"), *ExpectedError), bRaised);

	UObject** ReturnValue = Params.Find<UObject*>(TEXT("ReturnValue"));
	const UAsyncFunctionResult* Result = ReturnValue ? Cast<UAsyncFunctionResult>(*ReturnValue) : nullptr;
	if (Result == nullptr)
	{
		AddError(FString::Printf(TEXT("LaunchNodes returned no result for the '%s' case"), *ExpectedError));
		return;
	}

	TestTrue(FString::Printf(TEXT("The result of the '%s' case is complete"), *ExpectedError), Result->bIsComplete);
	TestTrue(FString::Printf(TEXT("The error '%s' contains '%s'"), *Result->Error, *ExpectedError), Result->Error.Contains(ExpectedError));
	TestEqual(FString::Printf(TEXT("No node was launched in the '%s' case"), *ExpectedError), GetLaunchedNodeIds(LaunchSubsystem).Num(), 0);
}

TArray<FString> FLaunchScriptSpec::GetLaunchedNodeIds(UObject* LaunchSubsystem)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(LaunchSubsystem, TEXT("GetLaunchedNodeIds"));
	FString ScriptError;
	if (Params.GetFunction() == nullptr || DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError))
	{
		AddError(FString::Printf(TEXT("GetLaunchedNodeIds failed: %s"), *ScriptError));
		return {};
	}

	const TArray<FString>* NodeIds = Params.Find<TArray<FString>>(TEXT("ReturnValue"));
	return NodeIds ? *NodeIds : TArray<FString>();
}

FDirectoryPath* FLaunchScriptSpec::FindSwitchboardVirtualEnvironmentPath()
{
	UClass* SettingsClass = FindObject<UClass>(nullptr, UE::DisplayCluster::Script::LaunchTests::SwitchboardSettingsClassPath);
	UObject* Settings = SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
	const FStructProperty* PathProperty = SettingsClass ? CastField<FStructProperty>(SettingsClass->FindPropertyByName(TEXT("VirtualEnvironmentPath"))) : nullptr;
	if (Settings == nullptr || PathProperty == nullptr || PathProperty->Struct != FDirectoryPath::StaticStruct())
	{
		AddError(TEXT("SwitchboardEditorSettings has no VirtualEnvironmentPath"));
		return nullptr;
	}

	return PathProperty->ContainerPtrToValuePtr<FDirectoryPath>(Settings);
}

void FLaunchScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::LaunchTests;

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		if (EditorStage)
		{
			if (UWorld* StageWorld = EditorStage->GetWorld())
			{
				StageWorld->DestroyActor(EditorStage);
			}
			EditorStage = nullptr;
		}

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}
	});

	Describe("LaunchNodes", [this]()
	{
		It("completes with an error and starts no process for each invalid request", [this]()
		{
			UEditorSubsystem* LaunchSubsystem = FindEditorSubsystem(LaunchSubsystemClassPath);
			if (LaunchSubsystem == nullptr)
			{
				AddWarning(TEXT("The nDisplay Launch plugin isn't enabled; skipped the LaunchNodes checks"));
				return;
			}

			TestEqual(TEXT("Nothing is launched before the test"), GetLaunchedNodeIds(LaunchSubsystem).Num(), 0);

			Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (Blueprint == nullptr || EditorWorld == nullptr)
			{
				AddError(TEXT("Couldn't create the test asset or find the editor world"));
				return;
			}

			ExpectLaunchNodesError(LaunchSubsystem, nullptr, { TEXT("Node_0") }, FString(), TEXT("RootActor is null"));

			// A stage outside the editor's level
			World = DisplayClusterTestUtils::CreateWorld();
			ADisplayClusterRootActor* OtherWorldStage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
			if (OtherWorldStage == nullptr)
			{
				AddError(TEXT("Couldn't place the test stage in the test world"));
				return;
			}
			ExpectLaunchNodesError(LaunchSubsystem, OtherWorldStage, { TEXT("Node_0") }, FString(), TEXT("isn't placed in the level open in the editor"));

			// The remaining checks need a stage in the editor's level
			EditorStage = DisplayClusterScriptTestUtils::PlaceTestStage(EditorWorld, Blueprint);
			if (EditorStage == nullptr)
			{
				AddError(TEXT("Couldn't place the test stage in the editor world"));
				return;
			}

			ExpectLaunchNodesError(LaunchSubsystem, EditorStage, {}, FString(), TEXT("NodeIds is empty"));
			ExpectLaunchNodesError(LaunchSubsystem, EditorStage, { TEXT("Node_0"), TEXT("NoSuchNode") }, FString(), TEXT("NoSuchNode"));
			ExpectLaunchNodesError(LaunchSubsystem, EditorStage, { TEXT("Node_0"), TEXT("Node_0") }, FString(), TEXT("more than once"));
			ExpectLaunchNodesError(LaunchSubsystem, EditorStage, { TEXT("Node_0") }, TEXT("Node_1"), TEXT("isn't one of the launched nodes"));

			// A valid request with an unsaved asset fails instead of prompting (the /Temp test asset is never saved)
			Blueprint->MarkPackageDirty();
			ExpectLaunchNodesError(LaunchSubsystem, EditorStage, { TEXT("Node_0"), TEXT("Node_1") }, TEXT("Node_0"), TEXT("unsaved changes"));
		});

		It("TerminateLaunchedNodes is a no-op when nothing runs", [this]()
		{
			UEditorSubsystem* LaunchSubsystem = FindEditorSubsystem(LaunchSubsystemClassPath);
			if (LaunchSubsystem == nullptr)
			{
				AddWarning(TEXT("The nDisplay Launch plugin isn't enabled; skipped the TerminateLaunchedNodes check"));
				return;
			}

			FString ScriptError;
			TestFalse(TEXT("TerminateLaunchedNodes doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(LaunchSubsystem, TEXT("TerminateLaunchedNodes"), nullptr, ScriptError));
			TestEqual(TEXT("Nothing is launched"), GetLaunchedNodeIds(LaunchSubsystem).Num(), 0);
		});
	});

	Describe("Switchboard", [this]()
	{
		It("raises when Switchboard isn't installed", [this]()
		{
			UEditorSubsystem* SwitchboardSubsystem = FindEditorSubsystem(SwitchboardSubsystemClassPath);
			if (SwitchboardSubsystem == nullptr)
			{
				AddWarning(TEXT("The Switchboard plugin isn't enabled; skipped the Switchboard checks"));
				return;
			}

			FDirectoryPath* VirtualEnvironmentPath = FindSwitchboardVirtualEnvironmentPath();
			if (VirtualEnvironmentPath == nullptr)
			{
				return;
			}

			// An empty virtual environment fails Switchboard's verification (no interpreter)
			const FString EmptyVenvDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("DisplayClusterScriptTests"), FGuid::NewGuid().ToString()));
			IFileManager::Get().MakeDirectory(*EmptyVenvDir, true);
			const FString OriginalVenvPath = VirtualEnvironmentPath->Path;
			VirtualEnvironmentPath->Path = EmptyVenvDir;

			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(SwitchboardSubsystem, TEXT("LaunchSwitchboard"));
				Params.Set<FString>(TEXT("Arguments"), TEXT("--help"));
				FString ScriptError;
				TestTrue(TEXT("LaunchSwitchboard raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError));
				TestTrue(FString::Printf(TEXT("LaunchSwitchboard's error '%s' says how to install Switchboard"), *ScriptError), ScriptError.Contains(TEXT("install Switchboard")));
			}

			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(SwitchboardSubsystem, TEXT("CreateSwitchboardConfig"));
				FString ScriptError;
				TestTrue(TEXT("CreateSwitchboardConfig raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError));
				TestTrue(FString::Printf(TEXT("CreateSwitchboardConfig's error '%s' says how to install Switchboard"), *ScriptError), ScriptError.Contains(TEXT("install Switchboard")));
			}

			{
				DisplayClusterScriptTestUtils::FScriptCallParams Params(SwitchboardSubsystem, TEXT("IsSwitchboardRunning"));
				FString ScriptError;
				TestFalse(TEXT("IsSwitchboardRunning doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError));
				const bool* bRunning = Params.Find<bool>(TEXT("ReturnValue"));
				TestTrue(TEXT("No Switchboard runs from an empty virtual environment"), bRunning != nullptr && !*bRunning);
			}

			VirtualEnvironmentPath->Path = OriginalVenvPath;
			IFileManager::Get().DeleteDirectory(*EmptyVenvDir, false, true);
		});

		It("CreateSwitchboardConfig raises for a negative number of editor devices", [this]()
		{
			UEditorSubsystem* SwitchboardSubsystem = FindEditorSubsystem(SwitchboardSubsystemClassPath);
			if (SwitchboardSubsystem == nullptr)
			{
				AddWarning(TEXT("The Switchboard plugin isn't enabled; skipped the CreateSwitchboardConfig check"));
				return;
			}

			DisplayClusterScriptTestUtils::FScriptCallParams Params(SwitchboardSubsystem, TEXT("CreateSwitchboardConfig"));
			const FStructProperty* OptionsProperty = Params.GetFunction() ? CastField<FStructProperty>(Params.GetFunction()->FindPropertyByName(TEXT("Options"))) : nullptr;
			const FIntProperty* NumEditorDevicesProperty = OptionsProperty ? CastField<FIntProperty>(OptionsProperty->Struct->FindPropertyByName(TEXT("NumEditorDevices"))) : nullptr;
			void* Options = OptionsProperty ? OptionsProperty->ContainerPtrToValuePtr<void>(Params.GetData()) : nullptr;
			if (NumEditorDevicesProperty == nullptr || Options == nullptr)
			{
				AddError(TEXT("CreateSwitchboardConfig has no Options.NumEditorDevices"));
				return;
			}
			NumEditorDevicesProperty->SetPropertyValue_InContainer(Options, -1);

			FString ScriptError;
			TestTrue(TEXT("CreateSwitchboardConfig raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, ScriptError));
			TestTrue(FString::Printf(TEXT("The error '%s' names NumEditorDevices"), *ScriptError), ScriptError.Contains(TEXT("NumEditorDevices")));
		});

		It("StopSwitchboard and StopSwitchboardListener raise when this editor started neither", [this]()
		{
			UEditorSubsystem* SwitchboardSubsystem = FindEditorSubsystem(SwitchboardSubsystemClassPath);
			if (SwitchboardSubsystem == nullptr)
			{
				AddWarning(TEXT("The Switchboard plugin isn't enabled; skipped the stop checks"));
				return;
			}

			FString ScriptError;
			TestTrue(TEXT("StopSwitchboard raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(SwitchboardSubsystem, TEXT("StopSwitchboard"), nullptr, ScriptError));
			TestTrue(FString::Printf(TEXT("StopSwitchboard's error '%s' says no Switchboard this editor started is running"), *ScriptError),
				ScriptError.Contains(TEXT("No Switchboard that this editor started is running")));

			TestTrue(TEXT("StopSwitchboardListener raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(SwitchboardSubsystem, TEXT("StopSwitchboardListener"), nullptr, ScriptError));
			TestTrue(FString::Printf(TEXT("StopSwitchboardListener's error '%s' says no listener this editor started is running"), *ScriptError),
				ScriptError.Contains(TEXT("No SwitchboardListener that this editor started is running")));
		});
	});

#if WITH_DISPLAYCLUSTER_MULTIUSER
	Describe("DisplayClusterMultiUserSettings", [this]()
	{
		It("excludes ExcludedClasses and includes AdditionalIncludedClasses", [this]()
		{
			UPackage* Package = CreatePackage(TEXT("/Temp/DisplayClusterMultiUserFilterTest"));
			UDisplayClusterMultiUserSettings* Settings = NewObject<UDisplayClusterMultiUserSettings>(GetTransientPackage());
			UDisplayClusterConfigurationClusterNode* ConfigObject = NewObject<UDisplayClusterConfigurationClusterNode>(Package);
			UCurveFloat* OtherObject = NewObject<UCurveFloat>(Package);
			UCurveFloat* TransientObject = NewObject<UCurveFloat>(Package, NAME_None, RF_Transient);
			if (Package == nullptr || Settings == nullptr || ConfigObject == nullptr || OtherObject == nullptr || TransientObject == nullptr)
			{
				AddError(TEXT("Couldn't create the test objects"));
				return;
			}

			// Start from empty lists, whatever the project's settings hold
			Settings->ExcludedClasses.Reset();
			Settings->AdditionalIncludedClasses.Reset();

			TestTrue(TEXT("A non-template config object is included by default"),
				Settings->GetFilterResult(ConfigObject, Package) == EDisplayClusterMultiUserFilterResult::Include);
			TestTrue(TEXT("An unrelated object is left to Concert's defaults"),
				Settings->GetFilterResult(OtherObject, Package) == EDisplayClusterMultiUserFilterResult::UseDefault);
			TestTrue(TEXT("A null object is left to Concert's defaults"),
				Settings->GetFilterResult(nullptr, Package) == EDisplayClusterMultiUserFilterResult::UseDefault);

			Settings->AdditionalIncludedClasses.Add(UCurveBase::StaticClass());
			TestTrue(TEXT("An object of a subclass of an additional class is included"),
				Settings->GetFilterResult(OtherObject, Package) == EDisplayClusterMultiUserFilterResult::Include);
			TestTrue(TEXT("A transient object of an additional class isn't included"),
				Settings->GetFilterResult(TransientObject, Package) == EDisplayClusterMultiUserFilterResult::UseDefault);
			TestTrue(TEXT("An object of an additional class in the transient package isn't included"),
				Settings->GetFilterResult(OtherObject, GetTransientPackage()) == EDisplayClusterMultiUserFilterResult::UseDefault);
			TestTrue(TEXT("The CDO of an additional class isn't included"),
				Settings->GetFilterResult(GetDefault<UCurveFloat>(), GetDefault<UCurveFloat>()->GetPackage()) == EDisplayClusterMultiUserFilterResult::UseDefault);

			Settings->ExcludedClasses.Add(UDisplayClusterConfigurationClusterNode::StaticClass());
			Settings->ExcludedClasses.Add(UCurveFloat::StaticClass());
			TestTrue(TEXT("An excluded config object is excluded"),
				Settings->GetFilterResult(ConfigObject, Package) == EDisplayClusterMultiUserFilterResult::Exclude);
			TestTrue(TEXT("Exclusion wins over AdditionalIncludedClasses"),
				Settings->GetFilterResult(OtherObject, Package) == EDisplayClusterMultiUserFilterResult::Exclude);

			DisplayClusterTestUtils::CleanUpPackage(Package);
		});
	});
#endif

	Describe("Python", [this]()
	{
		It("exposes the Launch, Switchboard and Multi-User script API", [this]()
		{
			TArray<FString> Checks;
			if (FindObject<UClass>(nullptr, LaunchSubsystemClassPath))
			{
				Checks.Add(TEXT("('DisplayClusterLaunchEditorSubsystem', 'launch_nodes terminate_launched_nodes get_launched_node_ids')"));
			}
			if (FindObject<UClass>(nullptr, SwitchboardSubsystemClassPath))
			{
				Checks.Add(TEXT("('SwitchboardEditorSubsystem', 'launch_switchboard launch_switchboard_listener is_switchboard_running is_switchboard_listener_running create_switchboard_config')"));
			}
#if WITH_DISPLAYCLUSTER_MULTIUSER
			Checks.Add(TEXT("('DisplayClusterMultiUserSettings', 'additional_included_classes excluded_classes')"));
#endif
			if (Checks.IsEmpty())
			{
				AddWarning(TEXT("Neither nDisplay Launch nor Switchboard is enabled; skipped the Python check"));
				return;
			}

			const FString Expression = FString::Printf(
				TEXT("[c + '.' + n for c, ns in [%s] for n in ns.split() if not hasattr(getattr(__import__('unreal'), c, None), n)]"),
				*FString::Join(Checks, TEXT(", ")));

			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the Python check"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Every function and property is visible in Python"), Result, FString(TEXT("[]")));
			}
		});
	});
}

#endif
