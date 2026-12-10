// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ConfigContext.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Templates/SubclassOf.h"
#include "Settings/DisplayClusterConfiguratorOutputMappingSettings.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::SettingsTests
{
	/** A settings class, and one of its config properties that the tests change. */
	struct FSettingsClassInfo
	{
		const TCHAR* ClassPath;
		const TCHAR* PythonName;
		/** C++ name of a top-level config property. */
		const TCHAR* Property;
		const TCHAR* PythonProperty;
		/** ImportText values; a test sets whichever differs from the current value. A struct value may list only some fields. */
		const TCHAR* ValueA;
		const TCHAR* ValueB;
		/** False when PostEditChangeProperty does more than save (the test then doesn't change the class). */
		bool bChangeInTests;
	};

	// Classes of plugins that aren't enabled (or modules that don't build on this platform) are skipped with a warning.
	const FSettingsClassInfo SettingsClasses[] =
	{
		{ TEXT("/Script/DisplayClusterConfigurator.DisplayClusterConfiguratorEditorSettings"), TEXT("DisplayClusterConfiguratorEditorSettings"),
			TEXT("bEditorShowFloor"), TEXT("editor_show_floor"), TEXT("False"), TEXT("True"), true },
		{ TEXT("/Script/DisplayClusterConfigurator.DisplayClusterConfiguratorOutputMappingSettings"), TEXT("DisplayClusterConfiguratorOutputMappingSettings"),
			TEXT("CanvasSettings"), TEXT("canvas_settings"), TEXT("(bShowOutsideViewports=True)"), TEXT("(bShowOutsideViewports=False)"), true },
		{ TEXT("/Script/DisplayClusterMonitor.DisplayClusterMonitorSettings"), TEXT("DisplayClusterMonitorSettings"),
			TEXT("HeartbeatInterval"), TEXT("heartbeat_interval"), TEXT("2.5"), TEXT("3.5"), true },
		{ TEXT("/Script/DisplayClusterMessageInterception.DisplayClusterMessageInterceptionSettings"), TEXT("DisplayClusterMessageInterceptionSettings"),
			TEXT("InterceptionSettings"), TEXT("interception_settings"), TEXT("(TimeoutSeconds=2.5)"), TEXT("(TimeoutSeconds=1.5)"), true },
		{ TEXT("/Script/DisplayClusterStageMonitoring.DisplayClusterStageMonitoringSettings"), TEXT("DisplayClusterStageMonitoringSettings"),
			TEXT("bEnableNvidiaHitchDetection"), TEXT("enable_nvidia_hitch_detection"), TEXT("False"), TEXT("True"), true },
		{ TEXT("/Script/DisplayClusterLaunchEditor.DisplayClusterLaunchEditorProjectSettings"), TEXT("DisplayClusterLaunchEditorProjectSettings"),
			TEXT("LogFileName"), TEXT("log_file_name"), TEXT("ScriptSettingsTestA"), TEXT("ScriptSettingsTestB"), true },
		{ TEXT("/Script/LiveLinkOverNDisplay.LiveLinkOverNDisplaySettings"), TEXT("LiveLinkOverNDisplaySettings"),
			TEXT("bIsEnabled"), TEXT("is_enabled"), TEXT("False"), TEXT("True"), true },
		{ TEXT("/Script/StageMonitorCommon.StageMonitoringSettings"), TEXT("StageMonitoringSettings"),
			TEXT("TimeoutInterval"), TEXT("timeout_interval"), TEXT("12.5"), TEXT("11.5"), true },
		// Its PostEditChangeProperty also rewrites the engine, game viewport and input classes in the project's Default*.ini
		{ TEXT("/Script/DisplayClusterEditor.DisplayClusterEditorSettings"), TEXT("DisplayClusterEditorSettings"),
			TEXT("bEnabled"), TEXT("enabled"), TEXT(""), TEXT(""), false },
	};

	/** A struct, enum or class that must have a Python wrapper, with one of its Python attributes (empty for enums and classes). */
	struct FScriptTypeInfo
	{
		const TCHAR* Path;
		const TCHAR* PythonName;
		const TCHAR* PythonAttribute;
	};

	const FScriptTypeInfo ScriptTypes[] =
	{
		{ TEXT("/Script/DisplayClusterConfigurator.DisplayClusterOutputMappingCanvasSettings"), TEXT("DisplayClusterOutputMappingCanvasSettings"), TEXT("show_outside_viewports") },
		{ TEXT("/Script/DisplayClusterConfigurator.DisplayClusterHostArrangementSettings"), TEXT("DisplayClusterHostArrangementSettings"), TEXT("arrangement_type") },
		{ TEXT("/Script/DisplayClusterConfigurator.DisplayClusterNodeAlignmentSettings"), TEXT("DisplayClusterNodeAlignmentSettings"), TEXT("snap_proximity") },
		{ TEXT("/Script/DisplayClusterConfigurator.EDisplayClusterHostArrangementType"), TEXT("DisplayClusterHostArrangementType"), TEXT("") },
		{ TEXT("/Script/DisplayClusterMessageInterception.MessageInterceptionSettings"), TEXT("MessageInterceptionSettings"), TEXT("timeout_seconds") },
		{ TEXT("/Script/DisplayClusterLaunchEditor.DisplayClusterLaunchLoggingConstruct"), TEXT("DisplayClusterLaunchLoggingConstruct"), TEXT("verbosity_level") },
		{ TEXT("/Script/DisplayClusterLaunchEditor.EDisplayClusterLaunchLogVerbosity"), TEXT("DisplayClusterLaunchLogVerbosity"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageMonitorSettings"), TEXT("StageMonitorSettings"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageDataProviderSettings"), TEXT("StageDataProviderSettings"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageDataExportSettings"), TEXT("StageDataExportSettings"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageFramePerformanceSettings"), TEXT("StageFramePerformanceSettings"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageHitchDetectionSettings"), TEXT("StageHitchDetectionSettings"), TEXT("") },
		{ TEXT("/Script/StageMonitorCommon.StageMessageTypeWrapper"), TEXT("StageMessageTypeWrapper"), TEXT("") },
		{ TEXT("/Script/DisplayClusterTimeManagement.DisplayClusterCustomTimeStep"), TEXT("DisplayClusterCustomTimeStep"), TEXT("") },
	};

	const TCHAR* const ConfiguratorEditorSettingsPath = TEXT("/Script/DisplayClusterConfigurator.DisplayClusterConfiguratorEditorSettings");
	const TCHAR* const ConfiguratorFloorMeshPath = TEXT("/nDisplay/Meshes/sm_nDisplayGrid.sm_nDisplayGrid");
	const TCHAR* const LegacyOutputMappingSection = TEXT("nDisplay.OutputMapping");

	/** Storage for one value of a property, initialized and destroyed with the property. */
	class FPropertyValue
	{
	public:
		explicit FPropertyValue(const FProperty* InProperty)
			: Property(InProperty)
		{
			if (Property != nullptr)
			{
				Data = FMemory::Malloc(Property->GetSize(), Property->GetMinAlignment());
				Property->InitializeValue(Data);
			}
		}

		~FPropertyValue()
		{
			if (Property != nullptr && Data != nullptr)
			{
				Property->DestroyValue(Data);
				FMemory::Free(Data);
			}
		}

		FPropertyValue(const FPropertyValue&) = delete;
		FPropertyValue& operator=(const FPropertyValue&) = delete;

		void* Get() const { return Data; }

	private:
		const FProperty* Property = nullptr;
		void* Data = nullptr;
	};

	/** Sets a property of a settings object as the details panel and Python's set_editor_property do. */
	void SetPropertyLikeEditor(UObject* Object, FProperty* Property, const void* NewValue)
	{
		if (Object == nullptr || Property == nullptr || NewValue == nullptr)
		{
			return;
		}

		Object->PreEditChange(Property);
		Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(Object), NewValue);
		FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
		Object->PostEditChangeProperty(ChangedEvent);
	}

	/** The ini file a class's settings are saved to by PostEditChangeProperty: Default<Config>.ini for defaultconfig classes. */
	FString GetSavedIniFile(const UObject* SettingsObject)
	{
		if (SettingsObject == nullptr)
		{
			return FString();
		}

		return SettingsObject->GetClass()->HasAnyClassFlags(CLASS_DefaultConfig)
			? SettingsObject->GetDefaultConfigFilename()
			: SettingsObject->GetClass()->GetConfigName();
	}

	/** Reads a property's saved text: from the file on disk for defaultconfig classes, else from GConfig. */
	bool ReadSavedPropertyText(const UObject* SettingsObject, const FProperty* Property, FString& OutText)
	{
		if (SettingsObject == nullptr || Property == nullptr || GConfig == nullptr)
		{
			return false;
		}

		const FString Section = SettingsObject->GetClass()->GetPathName();
		const FString IniFile = GetSavedIniFile(SettingsObject);
		if (SettingsObject->GetClass()->HasAnyClassFlags(CLASS_DefaultConfig))
		{
			FConfigFile File;
			File.Read(IniFile);
			return File.GetString(*Section, *Property->GetName(), OutText);
		}

		return GConfig->GetString(*Section, *Property->GetName(), OutText, IniFile);
	}

	/** The nDisplay grid floor components of open Config Editor viewports. */
	TArray<UStaticMeshComponent*> FindConfigEditorFloors()
	{
		TArray<UStaticMeshComponent*> Floors;
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		{
			UStaticMeshComponent* Component = *It;
			if (Component == nullptr)
			{
				continue;
			}

			const UStaticMesh* Mesh = Component->GetStaticMesh();
			if (Mesh != nullptr && Component->IsRegistered() && Component->GetOwner() == nullptr && Mesh->GetPathName() == ConfiguratorFloorMeshPath)
			{
				Floors.Add(Component);
			}
		}
		return Floors;
	}

	const TCHAR* const NDisplaySettingsClassPath = TEXT("/Script/DisplayClusterEditor.DisplayClusterEditorSettings");

	void SetBoolLikeEditor(UObject* Object, FBoolProperty* Property, bool bValue)
	{
		if (Property == nullptr)
		{
			return;
		}

		const bool bNewValue = bValue;
		SetPropertyLikeEditor(Object, Property, &bNewValue);
	}

	/** A bool as the file on disk has it; false when the key is missing, as a reload would read it. */
	bool ReadBoolFromFile(const FString& IniFile, const FString& Section, const TCHAR* Key)
	{
		FConfigFile File;
		File.Read(IniFile);
		bool bValue = false;
		File.GetBool(*Section, Key, bValue);
		return bValue;
	}

	FString ReadStringFromFile(const FString& IniFile, const TCHAR* Section, const TCHAR* Key)
	{
		FConfigFile File;
		File.Read(IniFile);
		FString Value;
		File.GetString(Section, Key, Value);
		return Value;
	}

	bool HasKeyInFile(const FString& IniFile, const TCHAR* Section, const TCHAR* Key)
	{
		FConfigFile File;
		File.Read(IniFile);
		FString Value;
		return File.GetString(Section, Key, Value);
	}

	/**
	 * The project's DefaultEngine, DefaultGame and DefaultInput.ini, and the session settings the nDisplay settings handler
	 * changes in them, so a test can put both back.
	 */
	class FProjectConfigBackup
	{
	public:
		/** Returns false, capturing nothing, when one of the files is read-only. */
		bool Capture()
		{
			const TCHAR* const FileNames[] = { TEXT("DefaultEngine.ini"), TEXT("DefaultGame.ini"), TEXT("DefaultInput.ini") };
			for (const TCHAR* FileName : FileNames)
			{
				FFileBackup& Backup = Files.AddDefaulted_GetRef();
				Backup.Path = FPaths::Combine(FPaths::ProjectConfigDir(), FileName);
				Backup.bExists = IFileManager::Get().FileExists(*Backup.Path);
				if (Backup.bExists && IFileManager::Get().IsReadOnly(*Backup.Path))
				{
					ReadOnlyFile = Backup.Path;
					Files.Reset();
					return false;
				}

				if (Backup.bExists)
				{
					FFileHelper::LoadFileToArray(Backup.Bytes, *Backup.Path);
				}
			}

			BorderlessWindowProperty = FindBorderlessWindowProperty();
			if (BorderlessWindowProperty != nullptr)
			{
				bBorderlessWindow = BorderlessWindowProperty->GetPropertyValue_InContainer(BorderlessWindowProperty->GetOwnerClass()->GetDefaultObject());
			}

			PlayerInputClass = UInputSettings::GetDefaultPlayerInputClass();
			return true;
		}

		const FString& GetReadOnlyFile() const
		{
			return ReadOnlyFile;
		}

		/** Writes the files back as they were, restores the session settings, and reloads GConfig from the files. */
		void Restore() const
		{
			for (const FFileBackup& Backup : Files)
			{
				if (Backup.bExists)
				{
					FFileHelper::SaveArrayToFile(Backup.Bytes, *Backup.Path);
				}
				else
				{
					IFileManager::Get().Delete(*Backup.Path, false, true, true);
				}
			}

			if (BorderlessWindowProperty != nullptr)
			{
				UObject* GeneralProjectSettings = BorderlessWindowProperty->GetOwnerClass()->GetDefaultObject();
				BorderlessWindowProperty->SetPropertyValue_InContainer(GeneralProjectSettings, bBorderlessWindow);
				GeneralProjectSettings->SaveConfig();
			}

			if (UInputSettings* InputSettings = GetMutableDefault<UInputSettings>())
			{
				InputSettings->SetDefaultPlayerInputClass(PlayerInputClass);
				InputSettings->SaveConfig();
			}

			GConfig->LoadFile(FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultEngine.ini")));

			FConfigContext Context = FConfigContext::ForceReloadIntoGConfig();
			Context.bWriteDestIni = false;
			Context.Load(TEXT("Engine"));
			Context.Load(TEXT("Game"));
			Context.Load(TEXT("Input"));
		}

		/** Whether every file on disk has the captured bytes (or is still missing). */
		bool MatchesDisk() const
		{
			for (const FFileBackup& Backup : Files)
			{
				if (IFileManager::Get().FileExists(*Backup.Path) != Backup.bExists)
				{
					return false;
				}

				TArray<uint8> Bytes;
				if (Backup.bExists && (!FFileHelper::LoadFileToArray(Bytes, *Backup.Path) || Bytes != Backup.Bytes))
				{
					return false;
				}
			}

			return true;
		}

	private:
		struct FFileBackup
		{
			FString Path;
			bool bExists = false;
			TArray<uint8> Bytes;
		};

		/** UGeneralProjectSettings::bUseBorderlessWindow, found by name: its module doesn't export the class. */
		static FBoolProperty* FindBorderlessWindowProperty()
		{
			UClass* GeneralProjectSettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/EngineSettings.GeneralProjectSettings"));
			return GeneralProjectSettingsClass ? CastField<FBoolProperty>(GeneralProjectSettingsClass->FindPropertyByName(TEXT("bUseBorderlessWindow"))) : nullptr;
		}

		TArray<FFileBackup> Files;
		FString ReadOnlyFile;
		FBoolProperty* BorderlessWindowProperty = nullptr;
		bool bBorderlessWindow = false;
		TSubclassOf<UPlayerInput> PlayerInputClass;
	};
}

BEGIN_DEFINE_SPEC(FSettingsScriptSpec, "DisplayCluster.Script.Settings", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;

	/** Evaluates a Python expression and checks its repr. Skips with a warning if Python isn't available. */
	void ExpectPython(const FString& What, const FString& Expression, const FString& ExpectedRepr);

	/** Sets a property from ImportText on a temporary copy of its current value, through Pre/PostEditChange. Returns false on failure. */
	bool SetPropertyFromText(UObject* Object, FProperty* Property, const TCHAR* ValueText);

	/** Opens a Config Editor on a new test asset. Returns false (with an error) on failure. */
	bool OpenConfigEditor();

END_DEFINE_SPEC(FSettingsScriptSpec)

void FSettingsScriptSpec::ExpectPython(const FString& What, const FString& Expression, const FString& ExpectedRepr)
{
	FString Result;
	bool bPythonAvailable = false;
	const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(Expression, Result, bPythonAvailable);
	if (!bPythonAvailable)
	{
		AddWarning(FString::Printf(TEXT("Python isn't available; skipped the check that %s"), *What));
		return;
	}

	if (TestTrue(FString::Printf(TEXT("The Python check that %s ran"), *What), bSucceeded))
	{
		TestEqual(*What, Result, ExpectedRepr);
	}
}

bool FSettingsScriptSpec::SetPropertyFromText(UObject* Object, FProperty* Property, const TCHAR* ValueText)
{
	using namespace UE::DisplayCluster::Script::SettingsTests;

	if (Object == nullptr || Property == nullptr)
	{
		AddError(TEXT("SetPropertyFromText: null object or property"));
		return false;
	}

	FPropertyValue NewValue(Property);
	Property->CopyCompleteValue(NewValue.Get(), Property->ContainerPtrToValuePtr<void>(Object));
	if (Property->ImportText_Direct(ValueText, NewValue.Get(), Object, PPF_None) == nullptr)
	{
		AddError(FString::Printf(TEXT("Couldn't import '%s' into %s"), ValueText, *Property->GetName()));
		return false;
	}

	SetPropertyLikeEditor(Object, Property, NewValue.Get());
	return true;
}

bool FSettingsScriptSpec::OpenConfigEditor()
{
	UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
	if (AssetEditors == nullptr || Blueprint == nullptr)
	{
		AddError(TEXT("Couldn't create the test asset or find the asset editor subsystem"));
		return false;
	}

	if (!AssetEditors->OpenEditorForAsset(Blueprint))
	{
		AddError(TEXT("Couldn't open the Config Editor on the test asset"));
		return false;
	}

	return true;
}

void FSettingsScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::SettingsTests;

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		if (Blueprint)
		{
			if (UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
			{
				AssetEditors->CloseAllEditorsForAsset(Blueprint);
			}

			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}
	});

	Describe("Python wrappers", [this]()
	{
		It("exist for every settings class, with a known field in help() and readable on the CDO", [this]()
		{
			TArray<FString> Pairs;
			for (const FSettingsClassInfo& Info : SettingsClasses)
			{
				if (FindObject<UClass>(nullptr, Info.ClassPath) == nullptr)
				{
					AddWarning(FString::Printf(TEXT("%s isn't loaded (plugin disabled or not built for this platform); skipped"), Info.ClassPath));
					continue;
				}
				Pairs.Add(FString::Printf(TEXT("('%s', '%s')"), Info.PythonName, Info.PythonProperty));
			}

			// Lists the classes that are missing, don't document the field, or can't read it from the CDO
			ExpectPython(TEXT("every settings class has a wrapper that documents and reads its field"),
				FString::Printf(TEXT("(lambda u: [c for c, f in (%s,) if not hasattr(u, c) or ('``' + f + '``') not in (getattr(u, c).__doc__ or '') or (u.get_default_object(getattr(u, c)).get_editor_property(f), False)[1]])(__import__('unreal'))"),
					*FString::Join(Pairs, TEXT(", "))),
				TEXT("[]"));
		});

		It("exist for every settings struct and enum, with their fields as attributes", [this]()
		{
			TArray<FString> Names;
			TArray<FString> Attributes;
			for (const FScriptTypeInfo& Info : ScriptTypes)
			{
				if (FindObject<UField>(nullptr, Info.Path) == nullptr)
				{
					AddWarning(FString::Printf(TEXT("%s isn't loaded (plugin disabled or not built for this platform); skipped"), Info.Path));
					continue;
				}

				Names.Add(FString::Printf(TEXT("'%s'"), Info.PythonName));
				if (*Info.PythonAttribute != TEXT('\0'))
				{
					Attributes.Add(FString::Printf(TEXT("('%s', '%s')"), Info.PythonName, Info.PythonAttribute));
				}
			}

			if (Names.IsEmpty())
			{
				return;
			}

			ExpectPython(TEXT("every settings struct and enum has a wrapper"),
				FString::Printf(TEXT("[n for n in (%s,) if not hasattr(__import__('unreal'), n)]"), *FString::Join(Names, TEXT(", "))),
				TEXT("[]"));

			if (!Attributes.IsEmpty())
			{
				ExpectPython(TEXT("the settings structs expose their fields as attributes"),
					FString::Printf(TEXT("(lambda u: [s + '.' + f for s, f in (%s,) if not hasattr(getattr(u, s)(), f)])(__import__('unreal'))"), *FString::Join(Attributes, TEXT(", "))),
					TEXT("[]"));
			}
		});

		It("lets scripts set the nDisplay timestep's frame rate as an attribute", [this]()
		{
			ExpectPython(TEXT("frame_rate defaults to 24 fps"),
				TEXT("(lambda t: (t.frame_rate.numerator, t.frame_rate.denominator))(__import__('unreal').DisplayClusterCustomTimeStep())"),
				TEXT("(24, 1)"));

			ExpectPython(TEXT("frame_rate is writable as an attribute"),
				TEXT("(lambda u: (lambda t: (setattr(t, 'frame_rate', u.FrameRate(50, 1)), t.frame_rate.numerator)[1])(u.DisplayClusterCustomTimeStep()))(__import__('unreal'))"),
				TEXT("50"));
		});

		It("builds a launch logging entry from Python", [this]()
		{
			if (FindObject<UScriptStruct>(nullptr, TEXT("/Script/DisplayClusterLaunchEditor.DisplayClusterLaunchLoggingConstruct")) == nullptr)
			{
				AddWarning(TEXT("nDisplay Launch isn't enabled; skipped"));
				return;
			}

			ExpectPython(TEXT("DisplayClusterLaunchLoggingConstruct takes category and verbosity_level"),
				TEXT("(lambda u: (lambda e: (str(e.category), e.verbosity_level == u.DisplayClusterLaunchLogVerbosity.VERY_VERBOSE))(u.DisplayClusterLaunchLoggingConstruct(category='LogDisplayClusterRender', verbosity_level=u.DisplayClusterLaunchLogVerbosity.VERY_VERBOSE)))(__import__('unreal'))"),
				TEXT("('LogDisplayClusterRender', True)"));
		});
	});

	Describe("PostEditChangeProperty", [this]()
	{
		It("saves each settings class to its ini, without a transaction", [this]()
		{
			if (GEditor == nullptr || GConfig == nullptr)
			{
				AddError(TEXT("The test needs the editor and GConfig"));
				return;
			}

			for (const FSettingsClassInfo& Info : SettingsClasses)
			{
				UClass* Class = FindObject<UClass>(nullptr, Info.ClassPath);
				if (!Info.bChangeInTests || Class == nullptr)
				{
					continue;
				}

				UObject* Settings = Class->GetDefaultObject();
				FProperty* Property = Class->FindPropertyByName(Info.Property);
				if (Settings == nullptr || Property == nullptr)
				{
					AddError(FString::Printf(TEXT("%s has no property %s"), Info.ClassPath, Info.Property));
					continue;
				}

				const FString IniFile = GetSavedIniFile(Settings);
				if (Class->HasAnyClassFlags(CLASS_DefaultConfig) && IFileManager::Get().FileExists(*IniFile) && IFileManager::Get().IsReadOnly(*IniFile))
				{
					AddWarning(FString::Printf(TEXT("%s is read-only (check it out to test); skipped %s"), *IniFile, Info.ClassPath));
					continue;
				}

				// A project ini the test creates is deleted afterwards, so the test leaves no new file in the project
				const bool bCreatesIniFile = Class->HasAnyClassFlags(CLASS_DefaultConfig) && !IFileManager::Get().FileExists(*IniFile);

				void* Value = Property->ContainerPtrToValuePtr<void>(Settings);
				FPropertyValue OriginalValue(Property);
				Property->CopyCompleteValue(OriginalValue.Get(), Value);

				const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

				if (!SetPropertyFromText(Settings, Property, Info.ValueA))
				{
					continue;
				}

				if (Property->Identical(Value, OriginalValue.Get()) && !SetPropertyFromText(Settings, Property, Info.ValueB))
				{
					continue;
				}

				TestFalse(FString::Printf(TEXT("%s.%s changed"), Info.PythonName, Info.Property), Property->Identical(Value, OriginalValue.Get()));

				FString SavedText;
				if (TestTrue(FString::Printf(TEXT("%s.%s is in %s"), Info.PythonName, Info.Property, *IniFile), ReadSavedPropertyText(Settings, Property, SavedText)))
				{
					FPropertyValue SavedValue(Property);
					const bool bImported = Property->ImportText_Direct(*SavedText, SavedValue.Get(), Settings, PPF_None) != nullptr;
					TestTrue(FString::Printf(TEXT("%s.%s was saved with its new value (saved: %s)"), Info.PythonName, Info.Property, *SavedText),
						bImported && Property->Identical(Value, SavedValue.Get()));
				}

				TestEqual(*FString::Printf(TEXT("Changing %s recorded no transaction"), Info.PythonName), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
				TestFalse(FString::Printf(TEXT("Changing %s left no transaction open"), Info.PythonName), GEditor->IsTransactionActive());

				// Restore (and save) the original value
				SetPropertyLikeEditor(Settings, Property, OriginalValue.Get());
				TestTrue(FString::Printf(TEXT("%s.%s was restored"), Info.PythonName, Info.Property), Property->Identical(Value, OriginalValue.Get()));

				if (bCreatesIniFile)
				{
					IFileManager::Get().Delete(*IniFile, false, true, true);
				}
			}
		});
		It("logs an error naming the ini when a setting can't be saved, and keeps the change for the session", [this]()
		{
			using namespace UE::DisplayCluster::Script::SettingsTests;

			// Classes whose PostEditChangeProperty only saves, with a property to toggle. The check needs their project ini to
			// exist and be read-only, as files that aren't checked out are; it never writes or creates a project file.
			struct FReadOnlyCase
			{
				const TCHAR* ClassPath;
				const TCHAR* Property;
				const TCHAR* ValueA;
				const TCHAR* ValueB;
			};

			const FReadOnlyCase Cases[] =
			{
				{ TEXT("/Script/DisplayClusterMonitor.DisplayClusterMonitorSettings"), TEXT("HeartbeatInterval"), TEXT("2.5"), TEXT("3.5") },
				{ TEXT("/Script/DisplayClusterMultiUser.DisplayClusterMultiUserSettings"), TEXT("ExcludedClasses"), TEXT("(\"/Script/Engine.Light\")"), TEXT("()") },
			};

			int32 NumChecked = 0;
			for (const FReadOnlyCase& Case : Cases)
			{
				UClass* Class = FindObject<UClass>(nullptr, Case.ClassPath);
				UObject* Settings = Class ? Class->GetDefaultObject() : nullptr;
				FProperty* Property = Class ? Class->FindPropertyByName(Case.Property) : nullptr;
				if (Settings == nullptr || Property == nullptr)
				{
					AddInfo(FString::Printf(TEXT("%s isn't loaded; skipped"), Case.ClassPath));
					continue;
				}

				const FString IniFile = Settings->GetDefaultConfigFilename();
				if (!IFileManager::Get().FileExists(*IniFile) || !IFileManager::Get().IsReadOnly(*IniFile))
				{
					AddInfo(FString::Printf(TEXT("%s is missing or writable; skipped the failed-save check of %s"), *IniFile, Case.ClassPath));
					continue;
				}

				const FDateTime TimeStampBefore = IFileManager::Get().GetTimeStamp(*IniFile);
				AddExpectedError(FPaths::GetCleanFilename(IniFile), EAutomationExpectedErrorFlags::Contains, 0, false);

				void* Value = Property->ContainerPtrToValuePtr<void>(Settings);
				FPropertyValue OriginalValue(Property);
				Property->CopyCompleteValue(OriginalValue.Get(), Value);

				if (!SetPropertyFromText(Settings, Property, Case.ValueA))
				{
					continue;
				}

				if (Property->Identical(Value, OriginalValue.Get()) && !SetPropertyFromText(Settings, Property, Case.ValueB))
				{
					continue;
				}

				TestFalse(FString::Printf(TEXT("%s.%s changed for the session"), Case.ClassPath, Case.Property), Property->Identical(Value, OriginalValue.Get()));

				SetPropertyLikeEditor(Settings, Property, OriginalValue.Get());
				TestTrue(FString::Printf(TEXT("%s.%s was restored"), Case.ClassPath, Case.Property), Property->Identical(Value, OriginalValue.Get()));
				TestTrue(FString::Printf(TEXT("%s is unchanged"), *IniFile), IFileManager::Get().IsReadOnly(*IniFile) && IFileManager::Get().GetTimeStamp(*IniFile) == TimeStampBefore);
				++NumChecked;
			}

			if (NumChecked == 0)
			{
				AddWarning(TEXT("No settings class had a read-only project ini; the failed-save check didn't run"));
			}
		});
		It("saves the nDisplay integration and replication flags with the classes they set, and keeps them through later edits", [this]()
		{
			using namespace UE::DisplayCluster::Script::SettingsTests;

			UClass* Class = FindObject<UClass>(nullptr, NDisplaySettingsClassPath);
			UObject* Settings = Class ? Class->GetDefaultObject() : nullptr;
			FBoolProperty* EnabledProperty = Class ? CastField<FBoolProperty>(Class->FindPropertyByName(TEXT("bEnabled"))) : nullptr;
			FBoolProperty* ReplicationProperty = Class ? CastField<FBoolProperty>(Class->FindPropertyByName(TEXT("bClusterReplicationEnabled"))) : nullptr;
			if (Settings == nullptr || EnabledProperty == nullptr || ReplicationProperty == nullptr)
			{
				AddError(TEXT("The nDisplay editor settings class or its bEnabled / bClusterReplicationEnabled properties weren't found"));
				return;
			}

			// The settings handler rewrites the project's DefaultEngine, DefaultGame and DefaultInput.ini. The test runs only
			// where they are writable (checked out), and puts them back byte for byte.
			FProjectConfigBackup Backup;
			if (!Backup.Capture())
			{
				AddWarning(FString::Printf(TEXT("%s is read-only (check the project's Default*.ini files out to test); skipped"), *Backup.GetReadOnlyFile()));
				return;
			}

			const bool bOriginalEnabled = EnabledProperty->GetPropertyValue_InContainer(Settings);
			const bool bOriginalReplication = ReplicationProperty->GetPropertyValue_InContainer(Settings);

			const FString DefaultEnginePath = FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DefaultEngine.ini"));
			const FString Section = Class->GetPathName();

			SetBoolLikeEditor(Settings, ReplicationProperty, !bOriginalReplication);
			TestEqual(TEXT("bClusterReplicationEnabled is saved"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bClusterReplicationEnabled")), !bOriginalReplication);
			TestEqual(TEXT("The DisplayCluster net connection is set exactly when replication is enabled"),
				HasKeyInFile(DefaultEnginePath, TEXT("/Script/DisplayClusterReplication.DisplayClusterNetDriver"), TEXT("NetConnectionClassName")), !bOriginalReplication);

			SetBoolLikeEditor(Settings, EnabledProperty, !bOriginalEnabled);
			TestEqual(TEXT("bEnabled is saved"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bEnabled")), !bOriginalEnabled);
			TestEqual(TEXT("The game engine class matches bEnabled"), ReadStringFromFile(DefaultEnginePath, TEXT("/Script/Engine.Engine"), TEXT("GameEngine")),
				FString(!bOriginalEnabled ? TEXT("/Script/DisplayCluster.DisplayClusterGameEngine") : TEXT("/Script/Engine.GameEngine")));
			TestEqual(TEXT("bClusterReplicationEnabled is still saved after the bEnabled edit"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bClusterReplicationEnabled")), !bOriginalReplication);

			// The Project Settings window saves the section again after each edit (FSettingsSection::Save)
			Settings->TryUpdateDefaultConfigFile();

			SetBoolLikeEditor(Settings, ReplicationProperty, bOriginalReplication);
			TestEqual(TEXT("bClusterReplicationEnabled is saved after it changes back"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bClusterReplicationEnabled")), bOriginalReplication);
			TestEqual(TEXT("bEnabled is still saved after the replication edit"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bEnabled")), !bOriginalEnabled);

			SetBoolLikeEditor(Settings, EnabledProperty, bOriginalEnabled);
			TestEqual(TEXT("bEnabled is saved after it changes back"), ReadBoolFromFile(DefaultEnginePath, Section, TEXT("bEnabled")), bOriginalEnabled);

			Backup.Restore();
			TestTrue(TEXT("The project's Default*.ini files are back as they were"), Backup.MatchesDisk());
		});
	});

	Describe("Configurator editor settings", [this]()
	{
		It("hide and show the floor of an open Config Editor viewport live", [this]()
		{
			UClass* SettingsClass = FindObject<UClass>(nullptr, ConfiguratorEditorSettingsPath);
			UObject* Settings = SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
			FBoolProperty* ShowFloor = SettingsClass ? CastField<FBoolProperty>(SettingsClass->FindPropertyByName(TEXT("bEditorShowFloor"))) : nullptr;
			if (Settings == nullptr || ShowFloor == nullptr)
			{
				AddError(TEXT("UDisplayClusterConfiguratorEditorSettings::bEditorShowFloor wasn't found"));
				return;
			}

			if (!OpenConfigEditor())
			{
				return;
			}

			const TArray<UStaticMeshComponent*> Floors = FindConfigEditorFloors();
			if (Floors.IsEmpty())
			{
				AddWarning(TEXT("The Config Editor's 3D viewport wasn't created (its tab isn't open in the layout); skipped"));
				return;
			}

			const bool bOriginalShowFloor = ShowFloor->GetPropertyValue_InContainer(Settings);

			SetPropertyFromText(Settings, ShowFloor, TEXT("False"));
			for (const UStaticMeshComponent* Floor : Floors)
			{
				TestFalse(TEXT("The floor is hidden without reopening the editor"), Floor->IsVisible());
			}

			SetPropertyFromText(Settings, ShowFloor, TEXT("True"));
			for (const UStaticMeshComponent* Floor : Floors)
			{
				TestTrue(TEXT("The floor is shown again"), Floor->IsVisible());
			}

			SetPropertyFromText(Settings, ShowFloor, bOriginalShowFloor ? TEXT("True") : TEXT("False"));
		});
	});

	Describe("Output Mapping settings", [this]()
	{
		It("migrate the legacy [nDisplay.OutputMapping] keys once", [this]()
		{
			UDisplayClusterConfiguratorOutputMappingSettings* Settings = GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>();
			if (Settings == nullptr || GConfig == nullptr)
			{
				AddError(TEXT("The Output Mapping settings or GConfig don't exist"));
				return;
			}

			const FDisplayClusterOutputMappingCanvasSettings OriginalCanvas = Settings->CanvasSettings;
			const FDisplayClusterHostArrangementSettings OriginalArrangement = Settings->HostArrangementSettings;
			const FDisplayClusterNodeAlignmentSettings OriginalAlignment = Settings->NodeAlignmentSettings;

			const bool bLegacyShowRuler = !OriginalCanvas.bShowRuler;
			const EDisplayClusterHostArrangementType LegacyArrangement = OriginalArrangement.ArrangementType == EDisplayClusterHostArrangementType::Grid
				? EDisplayClusterHostArrangementType::Vertical
				: EDisplayClusterHostArrangementType::Grid;
			const int32 LegacyGridSize = OriginalArrangement.GridSize == 7 ? 8 : 7;
			const int32 LegacySnapProximity = OriginalAlignment.SnapProximity == 33 ? 34 : 33;

			GConfig->SetBool(LegacyOutputMappingSection, TEXT("OutputMappingSettings.bShowRuler"), bLegacyShowRuler, GEditorPerProjectIni);
			GConfig->SetInt(LegacyOutputMappingSection, TEXT("HostArrangementSettings.ArrnagementType"), static_cast<int32>(LegacyArrangement), GEditorPerProjectIni);
			GConfig->SetInt(LegacyOutputMappingSection, TEXT("HostArrangementSettings.GridSize"), LegacyGridSize, GEditorPerProjectIni);
			GConfig->SetInt(LegacyOutputMappingSection, TEXT("NodeAlignmentSettings.SnapProximity"), LegacySnapProximity, GEditorPerProjectIni);

			UDisplayClusterConfiguratorOutputMappingSettings::MigrateLegacySettings();

			TestTrue(TEXT("bShowRuler was migrated"), Settings->CanvasSettings.bShowRuler == bLegacyShowRuler);
			TestEqual(TEXT("The misspelled ArrnagementType key was migrated"), static_cast<int32>(Settings->HostArrangementSettings.ArrangementType), static_cast<int32>(LegacyArrangement));
			TestEqual(TEXT("GridSize was migrated"), Settings->HostArrangementSettings.GridSize, LegacyGridSize);
			TestEqual(TEXT("SnapProximity was migrated"), Settings->NodeAlignmentSettings.SnapProximity, LegacySnapProximity);
			TestTrue(TEXT("Keys that weren't saved keep their value"), Settings->CanvasSettings.bShowOutsideViewports == OriginalCanvas.bShowOutsideViewports);

			int32 LeftoverValue = 0;
			TestFalse(TEXT("The legacy keys were removed"), GConfig->GetInt(LegacyOutputMappingSection, TEXT("NodeAlignmentSettings.SnapProximity"), LeftoverValue, GEditorPerProjectIni));

			// A second migration finds nothing and changes nothing
			Settings->NodeAlignmentSettings.SnapProximity = OriginalAlignment.SnapProximity;
			UDisplayClusterConfiguratorOutputMappingSettings::MigrateLegacySettings();
			TestEqual(TEXT("A second migration is a no-op"), Settings->NodeAlignmentSettings.SnapProximity, OriginalAlignment.SnapProximity);

			Settings->CanvasSettings = OriginalCanvas;
			Settings->HostArrangementSettings = OriginalArrangement;
			Settings->NodeAlignmentSettings = OriginalAlignment;
			Settings->SaveConfig();
		});

		It("keep a script edit when a Config Editor closes", [this]()
		{
			UDisplayClusterConfiguratorOutputMappingSettings* Settings = GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>();
			FProperty* CanvasProperty = Settings ? Settings->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UDisplayClusterConfiguratorOutputMappingSettings, CanvasSettings)) : nullptr;
			if (Settings == nullptr || CanvasProperty == nullptr)
			{
				AddError(TEXT("The Output Mapping settings don't exist"));
				return;
			}

			if (!OpenConfigEditor())
			{
				return;
			}

			const bool bOriginal = Settings->CanvasSettings.bShowOutsideViewports;
			const bool bEdited = !bOriginal;
			SetPropertyFromText(Settings, CanvasProperty, bEdited ? TEXT("(bShowOutsideViewports=True)") : TEXT("(bShowOutsideViewports=False)"));
			TestTrue(TEXT("The edit reached the settings object the open view reads"), Settings->CanvasSettings.bShowOutsideViewports == bEdited);

			UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
			if (AssetEditors != nullptr)
			{
				AssetEditors->CloseAllEditorsForAsset(Blueprint);
			}

			TestTrue(TEXT("Closing the editor didn't overwrite the edit"), Settings->CanvasSettings.bShowOutsideViewports == bEdited);

			FString SavedText;
			if (TestTrue(TEXT("The canvas settings are saved"), ReadSavedPropertyText(Settings, CanvasProperty, SavedText)))
			{
				FPropertyValue SavedValue(CanvasProperty);
				const bool bImported = CanvasProperty->ImportText_Direct(*SavedText, SavedValue.Get(), Settings, PPF_None) != nullptr;
				const FDisplayClusterOutputMappingCanvasSettings* SavedCanvas = static_cast<const FDisplayClusterOutputMappingCanvasSettings*>(SavedValue.Get());
				TestTrue(TEXT("The saved value is the edited one"), bImported && SavedCanvas != nullptr && SavedCanvas->bShowOutsideViewports == bEdited);
			}

			SetPropertyFromText(Settings, CanvasProperty, bOriginal ? TEXT("(bShowOutsideViewports=True)") : TEXT("(bShowOutsideViewports=False)"));
		});
	});
}

#endif
