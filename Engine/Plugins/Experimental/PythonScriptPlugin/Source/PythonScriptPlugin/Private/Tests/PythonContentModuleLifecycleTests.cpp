// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "IPythonAdditionalPaths.h"
#include "IPythonScriptPlugin.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/MountPoint.h"
#include "Misc/NamePermissionList.h"
#include "Templates/RefCounting.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/StringBuilder.h"
#include "PyCore.h"
#include "PyReferenceCollector.h"
#include "PyGIL.h"
#include "PythonScriptPlugin.h"
#include "PythonScriptPluginSettings.h"
#include "PyTest.h"
#include "PyUtil.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/WeakObjectPtr.h"

#if WITH_EDITOR
#include "IAssetTools.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#endif	// WITH_EDITOR

/**
 * Lifecycle tests for content-backed Python Content Modules and script-owned additional paths.
 *
 * These are C++ tests on purpose: a Python-hosted test that unloads a content module can unload the module hosting the
 * test runner itself. The fixture below is the only content module any test tears down; the boot content modules are never touched.
 *
 * Fixture state remains observable through builtins after its Python modules have been unloaded.
 */
namespace PythonContentModuleLifecycleTests
{
	/**
	 * Python 3.13+ tracebacks can add a marker line (e.g. "    ~~~~^^^^") under a frame's source line; older versions never print it.
	 * Tests that expect a traceback ignore these lines, so the same expectations hold on every supported Python version.
	 */
	static void IgnoreTracebackMarkerLines(FAutomationTestBase& Test)
	{
		Test.AddExpectedMessage(TEXT("\\s*[~^]+\\s*"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Exact, -1, true);
	}

	struct FNativeContentModuleTestCallback
	{
		TFunction<void()> Callback;
	};

	static PyObject* InvokeNativeContentModuleTestCallback(PyObject* Self, PyObject* Args)
	{
		FNativeContentModuleTestCallback* Context = static_cast<FNativeContentModuleTestCallback*>(PyCapsule_GetPointer(Self, "PythonContentModuleTests.Callback"));
		if (!Context)
		{
			return nullptr;
		}
		Context->Callback();
		Py_RETURN_NONE;
	}

	static bool InstallNativeContentModuleTestCallback(const FString& Name, FNativeContentModuleTestCallback& Context)
	{
		{
			FPyScopedGIL GIL;
			static PyMethodDef Method = { "_content_module_test_callback", &InvokeNativeContentModuleTestCallback, METH_NOARGS, nullptr };
			FPyObjectPtr Capsule = FPyObjectPtr::StealReference(PyCapsule_New(&Context, "PythonContentModuleTests.Callback", nullptr));
			FPyObjectPtr Callback = Capsule ? FPyObjectPtr::StealReference(PyCFunction_New(&Method, Capsule.Get())) : FPyObjectPtr();
			if (!Callback || PyDict_SetItemString(PyEval_GetBuiltins(), TCHAR_TO_UTF8(*Name), Callback.Get()) != 0)
			{
				PyUtil::LogPythonError();
				return false;
			}
		}
		return true;
	}

	static void RemoveNativeContentModuleTestCallback(const FString& Name)
	{
		{
			FPyScopedGIL GIL;
			if (PyDict_DelItemString(PyEval_GetBuiltins(), TCHAR_TO_UTF8(*Name)) != 0)
			{
				PyErr_Clear();
			}
		}
	}

	constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter;

	class FScopedContentLifecycleFailure
	{
	public:
		explicit FScopedContentLifecycleFailure(const char* FunctionName, const char* FailureScript = "def fail(*args):\n    raise RuntimeError('Injected content lifecycle failure')\n")
		{
			{
				FPyScopedGIL GIL;
				FPyObjectPtr Module = FPyObjectPtr::StealReference(PyImport_ImportModule("_unreal_content_lifecycle"));
				if (Module)
				{
					Callable = FPyObjectPtr::StealReference(PyObject_GetAttrString(Module, FunctionName));
				}
				if (Callable)
				{
					OriginalCode = FPyObjectPtr::StealReference(PyObject_GetAttrString(Callable, "__code__"));
				}
				FPyObjectPtr Globals = FPyObjectPtr::StealReference(PyDict_New());
				FPyObjectPtr Result = FPyObjectPtr::StealReference(PyRun_String(FailureScript, Py_file_input, Globals, Globals));
				if (OriginalCode && Result)
				{
					FPyObjectPtr FailureCode = FPyObjectPtr::StealReference(PyObject_GetAttrString(PyDict_GetItemString(Globals, "fail"), "__code__"));
					// C++ holds the original callable, so replacing the module attribute would not inject a failure.
					bInstalled = FailureCode && PyObject_SetAttrString(Callable, "__code__", FailureCode) == 0;
				}
				if (!bInstalled)
				{
					PyUtil::LogPythonError();
				}
			}
		}

		~FScopedContentLifecycleFailure()
		{
			{
				FPyScopedGIL GIL;
				if (bInstalled && PyObject_SetAttrString(Callable, "__code__", OriginalCode) != 0)
				{
					PyUtil::LogPythonError();
				}
				OriginalCode.Reset();
				Callable.Reset();
			}
		}

		bool IsInstalled() const
		{
			return bInstalled;
		}

	private:
		FPyObjectPtr Callable;
		FPyObjectPtr OriginalCode;
		bool bInstalled = false;
	};

	static IPythonScriptPlugin* GetInitializedPython(FAutomationTestBase& Test)
	{
		IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (!Python || !Python->IsPythonInitialized())
		{
			Test.AddError(TEXT("Python must be initialized to validate content module lifecycle behavior"));
			return nullptr;
		}
		return Python;
	}

	/** Evaluate a Python expression in the console execution namespace and return its repr, or empty (with a test error) on failure. */
	static FString Eval(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FString& Expression)
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
		Command.Flags = EPythonCommandFlags::Unattended;
		Command.Command = Expression;
		if (!Python.ExecPythonCommandEx(Command))
		{
			Test.AddError(FString::Printf(TEXT("Python evaluation of '%s' failed: %s"), *Expression, *Command.CommandResult));
			return FString();
		}
		return Command.CommandResult;
	}

	/** Run a multi-line Python snippet in the console execution namespace; errors are reported as test errors. */
	static bool Exec(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FString& Code)
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.FileExecutionScope = EPythonFileExecutionScope::Public;
		Command.Flags = EPythonCommandFlags::Unattended;
		Command.Command = Code;
		if (!Python.ExecPythonCommandEx(Command))
		{
			Test.AddError(FString::Printf(TEXT("Python snippet failed: %s"), *Command.CommandResult));
			return false;
		}
		return true;
	}

	static bool EvalBool(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FString& Expression)
	{
		return Eval(Test, Python, Expression) == TEXT("True");
	}

	static int32 EvalInt(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FString& Expression)
	{
		return FCString::Atoi(*Eval(Test, Python, Expression));
	}

	/** Strip the quotes off the repr of a Python str. */
	static FString EvalString(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FString& Expression)
	{
		FString Repr = Eval(Test, Python, Expression);
		if (Repr.Len() >= 2 && (Repr[0] == TEXT('\'') || Repr[0] == TEXT('"')) && Repr[Repr.Len() - 1] == Repr[0])
		{
			Repr.MidInline(1, Repr.Len() - 2);
		}
		return Repr;
	}

	static void ForceGarbageCollection()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/true);
	}

	enum class EFixtureResources
	{
		PythonOnly,
		ClassOnly,
		TypesAndCallbacks,
		FullLifecycle,
	};

	constexpr const TCHAR* ScriptGlobalCleanupCases[] = { TEXT("PrivateGlobals"), TEXT("RetainedInList"), TEXT("OtherModuleGlobals") };

	/**
	 * Every live UObject under any of the slash-terminated package roots, including the packages themselves.
	 * This catches leaks not covered by the named canaries without building paths for unrelated editor objects.
	 */
	static TArray<FString> FindObjectsUnderPackageRoots(TConstArrayView<FString> InPackageRoots)
	{
		TArray<FString> Paths;
		for (TObjectIterator<UPackage> It(RF_NoFlags, EInternalObjectFlags::Garbage); It; ++It) // UE 5.9 has UE6's constructor
		{
			FString PackagePath = It->GetPathName();
			for (const FString& Root : InPackageRoots)
			{
				if (PackagePath.StartsWith(Root))
				{
					Paths.Add(MoveTemp(PackagePath));
					ForEachObjectWithOuter(*It, [&Paths](UObject* Object)
					{
						Paths.Add(Object->GetPathName());
					}, EGetObjectsFlags::IncludeNestedObjects, RF_NoFlags, EInternalObjectFlags::Garbage);
					break;
				}
			}
		}
		return Paths;
	}

	/** Redirectors the class generator leaves in /Engine/PythonTypes for the fixture's short type names. */
	static TArray<FString> FindLegacyRedirectorsForFixture(const FString& InTag)
	{
		TArray<FString> Paths;
		if (UObject* Container = GetPythonTypeContainer())
		{
			ForEachObjectWithOuter(Container, [&InTag, &Paths](UObject* InObject)
			{
				if (InObject->IsA<UObjectRedirector>() && InObject->GetName().StartsWith(InTag))
				{
					Paths.Add(InObject->GetPathName());
				}
			}, EGetObjectsFlags::None, RF_NoFlags, EInternalObjectFlags::Garbage);
		}
		return Paths;
	}

	/**
	 * A generated Python directory mounted as a content module. Python state written by the fixture's scripts lives in builtins._pycontenttest_<Tag>, which survives the
	 * purge of the fixture's modules.
	 */
	class FContentModuleFixture
	{
	public:
		explicit FContentModuleFixture(const FString& InName, const FString& InParentPythonDirectory = FString())
			: Tag(FString::Printf(TEXT("PyContentTest%s%s"), *InName, *FGuid::NewGuid().ToString(EGuidFormats::Digits).Right(8)))
			, ModuleName(Tag.ToLower() + TEXT("_mod"))
			, ContentDir(FPaths::ConvertRelativePathToFull((InParentPythonDirectory.IsEmpty() ? FPaths::ProjectIntermediateDir() / TEXT("PyContentTests") : InParentPythonDirectory) / Tag))
			, PythonDir(ContentDir / TEXT("Python"))
			, OwnerName(*Tag)
		{
			IFileManager::Get().MakeDirectory(*PythonDir, /*Tree*/true);
		}

		~FContentModuleFixture()
		{
			Unmount();

			IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
			if (Python && Python->IsPythonInitialized())
			{
				// Drop the parked state and anything a failed test left in sys.modules, so fixtures never see each other
				Python->ExecPythonCommand(*FString::Printf(TEXT("import builtins, sys; builtins.__dict__.pop('_pycontenttest_%s', None); sys.modules.pop('%s', None); sys.modules.pop('%s_unres', None); sys.modules.pop('%s_unres_other', None)"), *Tag, *ModuleName, *ModuleName, *ModuleName));
			}

			IFileManager::Get().DeleteDirectory(*ContentDir, /*RequireExists*/false, /*Tree*/true);
		}

		const FString& GetTag() const
		{
			return Tag;
		}
		const FString& GetModuleName() const
		{
			return ModuleName;
		}
		const FString& GetPythonDir() const
		{
			return PythonDir;
		}
		const FString& GetMountPoint() const
		{
			return MountPoint;
		}
		const FString& GetContentModuleName() const
		{
			return Tag;
		}
		const FString& GetPackageRoot() const
		{
			return PackageRoot;
		}

		/** Python expression for the fixture's parked state dict. */
		FString State() const
		{
			return FString::Printf(TEXT("__import__('builtins')._pycontenttest_%s"), *Tag);
		}

		FString StateEntry(const TCHAR* InKey) const
		{
			return FString::Printf(TEXT("%s['%s']"), *State(), InKey);
		}

		/** Path name of the generated Unreal type for the given Python type name declared in the fixture module. */
		FString GeneratedTypePath(const TCHAR* InTypeSuffix) const
		{
			return FString::Printf(TEXT("%s/%s_PY.%s%s"), *PackageRoot, *ModuleName, *Tag, InTypeSuffix);
		}

		/**
		 * Write the fixture scripts. InBaseFixture, when given, makes the fixture's class derive from that fixture's
		 * generated class instead of unreal.Object (the cross-content module inheritance case).
		 * The default only records startup; type and callback tests opt into their resources.
		 */
		void WriteScripts(EFixtureResources Resources = EFixtureResources::PythonOnly, const FContentModuleFixture* InBaseFixture = nullptr)
		{
			const bool bAdditionalResources = Resources == EFixtureResources::TypesAndCallbacks || Resources == EFixtureResources::FullLifecycle;
			TStringBuilder<4096> Module;
			Module.Appendf(TEXT("import builtins, sys, unreal\n"));
			if (bAdditionalResources)
			{
				Module.Appendf(TEXT("import os, tempfile\n"));
			}
			Module.Appendf(TEXT("state = builtins._pycontenttest_%s = {'init_ran': 0}\n"), *Tag);
			if (Resources != EFixtureResources::PythonOnly)
			{
				AppendGeneratedTypes(Module, InBaseFixture, Resources);
			}
			if (Resources == EFixtureResources::FullLifecycle)
			{
				// Live instances trigger editor-wide reference replacement on unload. Only lifecycle tests need them.
				AppendInstances(Module);
			}
			if (bAdditionalResources)
			{
				AppendCallbacks(Module);
				AppendUnresolvedType(Module);
				AppendTeardown(Module, Resources);
			}
			FFileHelper::SaveStringToFile(Module.ToString(), *(PythonDir / ModuleName + TEXT(".py")));

			const FString InitScript = FString::Printf(TEXT("import %s\n%s.state['init_ran'] += 1\n"), *ModuleName, *ModuleName);
			FFileHelper::SaveStringToFile(InitScript, *(PythonDir / TEXT("init_unreal.py")));
		}

		/** Write ticker and shutdown callbacks, optionally with a generated class for lifetime checks. */
		bool WriteCallbackScripts(bool bWithTypes = true)
		{
			WriteScripts(bWithTypes ? EFixtureResources::ClassOnly : EFixtureResources::PythonOnly);
			TStringBuilder<2048> Module;
			AppendCallbacks(Module);
			AppendTeardown(Module, EFixtureResources::PythonOnly);
			return FFileHelper::SaveStringToFile(Module.ToString(), *(PythonDir / ModuleName + TEXT(".py")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		}

		/**
		 * Mount the fixture. In restrictive mode (UEFN) the fixture grants its own start-up script permission first,
		 * so the tests exercise the same behaviour everywhere; the restrictive-mode test opts out of that.
		 */
		bool Mount(const bool bAllowStartupScriptInRestrictiveMode = true)
		{
			check(MountPoint.IsEmpty());
			MountPoint = TEXT("/") + Tag;
			PackageRoot = MountPoint / TEXT("Python");
			if (bAllowStartupScriptInRestrictiveMode)
			{
				IPythonScriptPlugin::Get()->AddStartupScriptAllowPath(OwnerName, PackageRoot + TEXT("/"));
			}
			FPackageName::RegisterMountPoint(MountPoint + TEXT("/"), ContentDir + TEXT("/"));
			return true;
		}

		void Unmount()
		{
			if (MountPoint.IsEmpty())
			{
				return;
			}

			IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
			FPackageName::UnRegisterMountPoint(MountPoint + TEXT("/"), ContentDir + TEXT("/"));

			if (Python)
			{
				Python->RemoveStartupScriptAllowPath(OwnerName);
			}
			MountPoint.Reset();
		}

	private:
		void AppendGeneratedTypes(FStringBuilderBase& Module, const FContentModuleFixture* BaseFixture, EFixtureResources Resources) const
		{
			const FString BaseImport = BaseFixture ? FString::Printf(TEXT("import %s"), *BaseFixture->ModuleName) : FString();
			const FString BaseClass = BaseFixture ? FString::Printf(TEXT("%s.%sObject"), *BaseFixture->ModuleName, *BaseFixture->Tag) : FString(TEXT("unreal.Object"));
			Module.Appendf(TEXT("%s\n"), *BaseImport);
			Module.Appendf(TEXT("@unreal.uclass()\n"));
			Module.Appendf(TEXT("class %sObject(%s):\n"), *Tag, *BaseClass);
			Module.Appendf(TEXT("    %s_value = unreal.uproperty(int)\n"), *ModuleName); // unique per fixture: a derived class may not redeclare its base's property
			if (Resources != EFixtureResources::ClassOnly)
			{
				Module.Appendf(TEXT("@unreal.ustruct()\n"));
				Module.Appendf(TEXT("class %sStruct(unreal.StructBase):\n"), *Tag);
				Module.Appendf(TEXT("    a = unreal.uproperty(int)\n"));
				Module.Appendf(TEXT("@unreal.uenum()\n"));
				Module.Appendf(TEXT("class %sEnum(unreal.EnumBase):\n"), *Tag);
				Module.Appendf(TEXT("    A = 0\n"));
				Module.Appendf(TEXT("    B = 1\n"));
			}
			Module.Appendf(TEXT("state['class_ref'] = %sObject\n"), *Tag);
		}

		void AppendInstances(FStringBuilderBase& Module) const
		{
			Module.Appendf(TEXT("instance = unreal.new_object(%sObject)\n"), *Tag);
			Module.Appendf(TEXT("instance.%s_value = 42\n"), *ModuleName);
			Module.Appendf(TEXT("state['instance_path'] = instance.get_path_name()\n"));
			// Python references to a wrapper and to the generated type that outlive the content module, to see what touching them does afterwards
			Module.Appendf(TEXT("state['instance_ref'] = instance\n"));
			Module.Appendf(TEXT("held_object = unreal.new_object(unreal.PyTestObject)\n")); // any concrete class outside the content_module; unreal.Object is abstract
			Module.Appendf(TEXT("state['held_object_path'] = held_object.get_path_name()\n"));
		}

		void AppendCallbacks(FStringBuilderBase& Module) const
		{
			Module.Appendf(TEXT("state.update(torn_down=0, ticks=0, shutdown_cb=0, unregistered_cb=0, torn_down_saw_module=None)\n"));
			Module.Appendf(TEXT("def _tick(delta):\n"));
			Module.Appendf(TEXT("    state['ticks'] += 1\n"));
			Module.Appendf(TEXT("    return True\n"));
			Module.Appendf(TEXT("ticker = unreal.register_ticker_callback(_tick)\n"));
			Module.Appendf(TEXT("def _shutdown():\n"));
			Module.Appendf(TEXT("    state['shutdown_cb'] += 1\n"));
			Module.Appendf(TEXT("unreal.register_python_shutdown_callback(_shutdown)\n"));
			// Registered and dropped again, so the unload must not run it: the ledger has to honour an unregister
			Module.Appendf(TEXT("def _unregistered():\n"));
			Module.Appendf(TEXT("    state['unregistered_cb'] += 1\n"));
			Module.Appendf(TEXT("unreal.unregister_python_shutdown_callback(unreal.register_python_shutdown_callback(_unregistered))\n"));
		}

		void AppendUnresolvedType(FStringBuilderBase& Module) const
		{
			// A type declared from a file outside every mount, engine and project directory: not attributable on its own
			Module.Appendf(TEXT("_tmpdir = tempfile.mkdtemp(prefix='pycontenttest_')\n"));
			Module.Appendf(TEXT("with open(os.path.join(_tmpdir, '%s_unres.py'), 'w') as f:\n"), *ModuleName);
			Module.Appendf(TEXT("    f.write('import unreal\\n@unreal.uclass()\\nclass %sUnresolved(unreal.Object):\\n    pass\\n')\n"), *Tag);
			Module.Appendf(TEXT("sys.path.append(_tmpdir)\n"));
			Module.Appendf(TEXT("import %s_unres\n"), *ModuleName);
			Module.Appendf(TEXT("state['unresolved_class_path'] = %s_unres.%sUnresolved.static_class().get_path_name()\n"), *ModuleName, *Tag);
			// The same short class name in a second unmappable file must have a distinct generated identity.
			Module.Appendf(TEXT("with open(os.path.join(_tmpdir, '%s_unres_other.py'), 'w') as f:\n"), *ModuleName);
			Module.Appendf(TEXT("    f.write('import unreal\\n@unreal.uclass()\\nclass %sUnresolved(unreal.Object):\\n    pass\\n')\n"), *Tag);
			Module.Appendf(TEXT("import %s_unres_other\n"), *ModuleName);
			Module.Appendf(TEXT("state['other_unresolved_class_path'] = %s_unres_other.%sUnresolved.static_class().get_path_name()\n"), *ModuleName, *Tag);
		}

		void AppendTeardown(FStringBuilderBase& Module, EFixtureResources Resources) const
		{
			const bool bAdditionalResources = Resources == EFixtureResources::TypesAndCallbacks || Resources == EFixtureResources::FullLifecycle;
			Module.Appendf(TEXT("def _teardown():\n"));
			Module.Appendf(TEXT("    state['torn_down'] += 1\n"));
			Module.Appendf(TEXT("    state['torn_down_saw_module'] = '%s' in sys.modules\n"), *ModuleName);
			// Which fixture modules were still importable when this content module stopped: the batch contract says all of those unloading with it
			Module.Appendf(TEXT("    state['torn_down_saw_modules'] = [n for n in sys.modules if n.startswith('pycontenttest')]\n"));
			if (bAdditionalResources)
			{
				Module.Appendf(TEXT("    import shutil\n"));
				Module.Appendf(TEXT("    sys.path.remove(_tmpdir)\n"));
				Module.Appendf(TEXT("    shutil.rmtree(_tmpdir, ignore_errors=True)\n"));
				// The temp module lives outside the content module directory, so the content module purge rightly leaves it in sys.modules; this content module imported it, so this content module drops it
				Module.Appendf(TEXT("    sys.modules.pop('%s_unres', None)\n"), *ModuleName);
				Module.Appendf(TEXT("    sys.modules.pop('%s_unres_other', None)\n"), *ModuleName);
				Module.Appendf(TEXT("    if unreal.is_editor():\n"));
				Module.Appendf(TEXT("        unreal.ToolMenus.get().remove_section('LevelEditor.MainMenu.Tools', '%sSection')\n"), *Tag);
			}
			Module.Appendf(TEXT("unreal.register_python_shutdown_callback(_teardown)\n"));
			if (bAdditionalResources)
			{
				Module.Appendf(TEXT("if unreal.is_editor():\n"));
				Module.Appendf(TEXT("    unreal.ToolMenus.get().extend_menu('LevelEditor.MainMenu.Tools').add_section('%sSection', '%s')\n"), *Tag, *Tag);
			}
		}

		FString Tag;
		FString ModuleName;
		FString ContentDir;
		FString PythonDir;
		FName OwnerName;
		FString MountPoint;
		FString PackageRoot;
	};

	/** Batch final cleanup only after a test has finished observing the fixtures independently. */
	static void UnmountFixtures(IPythonScriptPlugin& Python, TConstArrayView<FContentModuleFixture*> Fixtures)
	{
		TArray<FString> ContentModuleNames;
		ContentModuleNames.Reserve(Fixtures.Num());
		for (const FContentModuleFixture* Fixture : Fixtures)
		{
			ContentModuleNames.Add(Fixture->GetContentModuleName());
		}
		Python.UnloadPythonContentModules(ContentModuleNames);
		for (FContentModuleFixture* Fixture : Fixtures)
		{
			Fixture->Unmount();
		}
	}

	/** Removes registrations even when ownership assertions fail. */
	struct FCallbackOwnershipFixture
	{
		FContentModuleFixture Origin{ TEXT("CallbackOrigin") };
		FContentModuleFixture Other{ TEXT("CallbackOther") };

		~FCallbackOwnershipFixture()
		{
			IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
			if (Python && Python->IsPythonInitialized())
			{
				Python->ExecPythonCommand(*FString::Printf(TEXT(
					"for handle in getattr(__import__('builtins'), '_pycontenttest_%s', {}).get('tickers', []):\n"
					"    __import__('unreal').unregister_ticker_callback(handle)\n"
					"for handle in getattr(__import__('builtins'), '_pycontenttest_%s', {}).get('shutdown_handles', []):\n"
					"    __import__('unreal').unregister_python_shutdown_callback(handle)\n"),
					*Origin.GetTag(), *Origin.GetTag()));
			}
		}
	};

	static bool WriteDualCallbackScripts(
		FAutomationTestBase& Test,
		FContentModuleFixture& Registering,
		const FContentModuleFixture& Additional,
		bool bWithTypes = true)
	{
		if (!Test.TestTrue(TEXT("Callback fixture setup"), Registering.WriteCallbackScripts(bWithTypes)))
		{
			return false;
		}
		const FString Filename = Registering.GetPythonDir() / Registering.GetModuleName() + TEXT(".py");
		FString Module;
		if (!Test.TestTrue(TEXT("Callback fixture read"), FFileHelper::LoadFileToString(Module, *Filename)))
		{
			return false;
		}
		const FString ResourceCheck = bWithTypes
			? FString::Printf(TEXT("%s.%sObject.static_class() and %s.%sObject.static_class()"),
				*Registering.GetModuleName(), *Registering.GetTag(), *Additional.GetModuleName(), *Additional.GetTag())
			: FString::Printf(TEXT("%s.state is %s and %s.state is %s"),
				*Registering.GetModuleName(), *Registering.State(), *Additional.GetModuleName(), *Additional.State());
		Module += FString::Printf(TEXT(
			"import weakref\n"
			"state.update(dual_calls=[], dual_resources=[], dual_refs={}, dual_handles={})\n"
			"def register_dual(content_module, label, raises=False):\n"
			"    def callback():\n"
			"        unreal.unregister_python_shutdown_callback(state['dual_handles'][label])\n"
			"        state['dual_calls'].append(label)\n"
			"        if label in ('dual', 'raises'):\n"
			"            import %s, %s\n"
			"            state['dual_resources'].append(bool(%s))\n"
			"        if raises:\n"
			"            raise RuntimeError('dual callback fixture failure')\n"
			"    state['dual_refs'][label] = weakref.ref(callback)\n"
			"    if label == 'implicit':\n"
			"        handle = unreal.register_python_shutdown_callback(callback)\n"
			"    else:\n"
			"        handle = unreal.register_python_shutdown_callback(callback, content_module=content_module)\n"
			"    state['dual_handles'][label] = handle\n"),
			*Registering.GetModuleName(), *Additional.GetModuleName(), *ResourceCheck);
		return Test.TestTrue(TEXT("Callback fixture written"), FFileHelper::SaveStringToFile(Module, *Filename));
	}

	/** Counts the LogPython lines containing the given text while alive. Verbosity is not checked: the automation framework lowers it for expected messages. */
	class FLogPythonLineCounter : public FOutputDevice
	{
	public:
		explicit FLogPythonLineCounter(const TCHAR* InNeedle)
			: Needle(InNeedle)
		{
			// Buffered messages from earlier phases must not enter this counter.
			GLog->FlushThreadedLogs();
			GLog->AddOutputDevice(this);
		}

		virtual ~FLogPythonLineCounter()
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == LogPython.GetCategoryName() && FCString::Strstr(V, *Needle))
			{
				++Count;
			}
		}

		int32 GetCount() const
		{
			// Serialize may run on the log thread after the operation being tested returns.
			GLog->FlushThreadedLogs();
			return Count;
		}

	private:
		FString Needle;
		int32 Count = 0;
	};

	/** Records content module delegate broadcasts for one content module, and what the Python side looked like when unloading fired. */
	struct FContentModuleEventRecorder
	{
		FContentModuleEventRecorder(IPythonScriptPlugin& InPython, const FContentModuleFixture& InFixture)
			: Python(InPython)
			, Fixture(InFixture)
		{
			LoadedHandle = Python.OnPythonContentModuleLoaded().AddRaw(this, &FContentModuleEventRecorder::OnLoaded);
			UnloadingHandle = Python.OnPythonContentModuleUnloading().AddRaw(this, &FContentModuleEventRecorder::OnUnloading);
			UnloadedHandle = Python.OnPythonContentModuleUnloaded().AddRaw(this, &FContentModuleEventRecorder::OnUnloaded);
		}

		~FContentModuleEventRecorder()
		{
			Python.OnPythonContentModuleLoaded().Remove(LoadedHandle);
			Python.OnPythonContentModuleUnloading().Remove(UnloadingHandle);
			Python.OnPythonContentModuleUnloaded().Remove(UnloadedHandle);
		}

		int32 LoadedCount = 0;
		int32 UnloadingCount = 0;
		int32 UnloadedCount = 0;
		bool bModuleImportableWhenUnloading = false;
		bool bGeneratedClassAliveWhenUnloading = false;
		FPythonContentModuleInfo LastLoadedContentModule;

	private:
		void OnLoaded(const FPythonContentModuleInfo& InContentModule)
		{
			if (InContentModule.Name == Fixture.GetContentModuleName())
			{
				++LoadedCount;
				LastLoadedContentModule = InContentModule;
			}
		}

		void OnUnloading(const FPythonContentModuleInfo& InContentModule)
		{
			if (InContentModule.Name == Fixture.GetContentModuleName())
			{
				++UnloadingCount;

				FPythonCommandEx Command;
				Command.ExecutionMode = EPythonCommandExecutionMode::EvaluateStatement;
				Command.Command = FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName());
				bModuleImportableWhenUnloading = Python.ExecPythonCommandEx(Command) && Command.CommandResult == TEXT("True");
				bGeneratedClassAliveWhenUnloading = FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))) != nullptr;
			}
		}

		void OnUnloaded(const FPythonContentModuleInfo& InContentModule)
		{
			if (InContentModule.Name == Fixture.GetContentModuleName())
			{
				++UnloadedCount;
			}
		}

		IPythonScriptPlugin& Python;
		const FContentModuleFixture& Fixture;
		FDelegateHandle LoadedHandle;
		FDelegateHandle UnloadingHandle;
		FDelegateHandle UnloadedHandle;
	};

	/**
	 * Permission tests must not inherit UEFN's developer allow-all or Python path grants.
	 * Declare before the fixtures so their cleanup finishes before the editor's policy is restored.
	 */
	class FScopedContentModulePermissions
	{
	public:
		FScopedContentModulePermissions(FPythonScriptPlugin& InPython, IConsoleVariable& InRestrictiveMode, IConsoleVariable& InDynamicLifecycle, bool bInRestrictiveMode = true)
			: Python(InPython)
			, RestrictiveMode(InRestrictiveMode)
			, bWasRestrictive(RestrictiveMode.GetBool())
			, DynamicLifecycle(InDynamicLifecycle)
			, bWasDynamic(DynamicLifecycle.GetBool())
			, SavedAllowedPaths(MoveTemp(Python.StartupScriptAllowedPaths))
			, SavedAllowAllOwners(MoveTemp(Python.StartupScriptAllowAllOwners))
			, bSavedPendingReconciliation(Python.bPendingContentModulePermissionReconciliation)
		{
			check(!Python.PermissionTestContentModules);
			Python.PermissionTestContentModules = &ContentModuleNames;
			Python.StartupScriptAllowedPaths = FPathPermissionList();
			Python.StartupScriptAllowAllOwners.Reset();
			Python.bPendingContentModulePermissionReconciliation = false;
			RestrictiveMode.ReplaceCurrentPriorityAndTag(bInRestrictiveMode);
			DynamicLifecycle.ReplaceCurrentPriorityAndTag(false);
		}

		~FScopedContentModulePermissions()
		{
			RestrictiveMode.ReplaceCurrentPriorityAndTag(bWasRestrictive);
			DynamicLifecycle.ReplaceCurrentPriorityAndTag(bWasDynamic);
			Python.StartupScriptAllowedPaths = MoveTemp(SavedAllowedPaths);
			Python.StartupScriptAllowAllOwners = MoveTemp(SavedAllowAllOwners);
			Python.bPendingContentModulePermissionReconciliation = bSavedPendingReconciliation;
			Python.PermissionTestContentModules = nullptr;
		}

		FScopedContentModulePermissions(const FScopedContentModulePermissions&) = delete;
		FScopedContentModulePermissions& operator=(const FScopedContentModulePermissions&) = delete;

		/** Register before mounting; replacement producers keep the original content module's name. */
		void AddContentModule(const FString& Name)
		{
			ContentModuleNames.Add(Name);
		}

	private:
		FPythonScriptPlugin& Python;
		IConsoleVariable& RestrictiveMode;
		bool bWasRestrictive;
		IConsoleVariable& DynamicLifecycle;
		bool bWasDynamic;
		FPathPermissionList SavedAllowedPaths;
		TSet<FName> SavedAllowAllOwners;
		bool bSavedPendingReconciliation;
		TSet<FString> ContentModuleNames;
	};

	/** The assertions shared by every mount mode for a freshly loaded fixture. */
	static void CheckFixtureLoaded(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FContentModuleFixture& Fixture, const FContentModuleEventRecorder& Recorder)
	{
		Test.TestEqual(TEXT("init_unreal.py ran once on load"), EvalInt(Test, Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
		Test.TestEqual(TEXT("OnPythonContentModuleLoaded fired once"), Recorder.LoadedCount, 1);
		Test.TestEqual(TEXT("Loaded content module reports the fixture's package root"), Recorder.LastLoadedContentModule.PackageRoot, Fixture.GetPackageRoot());
		Test.TestTrue(TEXT("Loaded content module reports the fixture's Python directory"), FPaths::IsSamePath(Recorder.LastLoadedContentModule.PythonPath, Fixture.GetPythonDir()));

		TArray<FPythonContentModuleInfo> ContentModules;
		Python.GetPythonContentModules(ContentModules);
		Test.TestTrue(TEXT("GetPythonContentModules lists the fixture"), ContentModules.ContainsByPredicate([&Fixture](const FPythonContentModuleInfo& InContentModule) { return InContentModule.Name == Fixture.GetContentModuleName(); }));

		Test.TestNotNull(TEXT("Generated class exists under the content module's package root"), FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))));
		Test.TestNotNull(TEXT("Generated struct exists under the content module's package root"), FindObject<UScriptStruct>(nullptr, *Fixture.GeneratedTypePath(TEXT("Struct"))));
		Test.TestNotNull(TEXT("Generated enum exists under the content module's package root"), FindObject<UEnum>(nullptr, *Fixture.GeneratedTypePath(TEXT("Enum"))));
	}

	/** The assertions shared by every mount mode for a fixture that has been unloaded. Call after a forced GC. */
	static void CheckFixtureUnloaded(FAutomationTestBase& Test, IPythonScriptPlugin& Python, const FContentModuleFixture& Fixture, const FContentModuleEventRecorder& Recorder)
	{
		Test.TestEqual(TEXT("OnPythonContentModuleUnloading fired once"), Recorder.UnloadingCount, 1);
		Test.TestTrue(TEXT("Module was still importable when OnPythonContentModuleUnloading fired"), Recorder.bModuleImportableWhenUnloading);
		Test.TestTrue(TEXT("Generated class was still alive when OnPythonContentModuleUnloading fired"), Recorder.bGeneratedClassAliveWhenUnloading);

		Test.TestEqual(TEXT("ContentModule teardown callback ran once"), EvalInt(Test, Python, Fixture.StateEntry(TEXT("torn_down"))), 1);
		Test.TestTrue(TEXT("Teardown callback ran while the module was still in sys.modules"), EvalBool(Test, Python, Fixture.StateEntry(TEXT("torn_down_saw_module"))));
		Test.TestEqual(TEXT("Second callback registered by the content module ran once, at content module unload"), EvalInt(Test, Python, Fixture.StateEntry(TEXT("shutdown_cb"))), 1);
		Test.TestEqual(TEXT("Callback unregistered before the unload never ran"), EvalInt(Test, Python, Fixture.StateEntry(TEXT("unregistered_cb"))), 0);

		Test.TestFalse(TEXT("Module is gone from sys.modules"), EvalBool(Test, Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName())));
		Test.TestFalse(TEXT("ContentModule directory is gone from sys.path"), EvalBool(Test, Python, FString::Printf(TEXT("any(__import__('os').path.normcase(p) == __import__('os').path.normcase(r'%s') for p in __import__('sys').path)"), *Fixture.GetPythonDir())));

		TArray<FPythonContentModuleInfo> ContentModules;
		Python.GetPythonContentModules(ContentModules);
		Test.TestFalse(TEXT("GetPythonContentModules no longer lists the fixture"), ContentModules.ContainsByPredicate([&Fixture](const FPythonContentModuleInfo& InContentModule) { return InContentModule.Name == Fixture.GetContentModuleName(); }));

		Test.TestNull(TEXT("Generated class is unfindable after unload and GC"), FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))));
		Test.TestNull(TEXT("Generated struct is unfindable after unload and GC"), FindObject<UScriptStruct>(nullptr, *Fixture.GeneratedTypePath(TEXT("Struct"))));
		Test.TestNull(TEXT("Generated enum is unfindable after unload and GC"), FindObject<UEnum>(nullptr, *Fixture.GeneratedTypePath(TEXT("Enum"))));

#if WITH_EDITOR
		if (UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools"))
		{
			Test.TestNull(TEXT("Menu section registered by the Python Content Module is gone"), ToolsMenu->FindSection(*(Fixture.GetTag() + TEXT("Section"))));
		}
#endif	// WITH_EDITOR
	}
}

class FPythonContentModuleLifecycleTestBase : public FAutomationTestBase
{
public:
	FPythonContentModuleLifecycleTestBase(const FString& InName, bool bInComplexTask)
		: FAutomationTestBase(InName, bInComplexTask)
	{
	}

	virtual bool CanRunInEnvironment(const FString& TestParams, FString* OutReason, bool* OutWarn) const override
	{
		const IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (!Python || !Python->IsPythonAvailable())
		{
			if (OutReason)
			{
				*OutReason = TEXT("Python is disabled or unavailable in this environment.");
			}

			if (OutWarn)
			{
				*OutWarn = false;
			}

			return false;
		}

		return true;
	}

protected:
	bool RunPhase(const TCHAR* Name, TFunctionRef<bool()> Phase)
	{
		PushContext(Name);
		const bool bSucceeded = Phase();
		if (!bSucceeded)
		{
			AddError(FString::Printf(TEXT("Scenario failed: %s"), Name));
		}
		// Check before the next phase can replace a repeated expected-message pattern.
		HasMetExpectedMessages();
		PopContext();
		return bSucceeded;
	}

	bool RunPhase(const TCHAR* Name, bool (FPythonContentModuleLifecycleTestBase::*Phase)(const FString&), const FString& Parameters = FString())
	{
		return RunPhase(Name, [this, Phase, &Parameters]()
		{
			return (this->*Phase)(Parameters);
		});
	}

	TArray<FString> PluginCleanupRoots;

	bool RunAdditionalPathBehavior(const FString& Parameters);
	bool RunPurgedStructContainers(const FString& Parameters);
	bool RunAdditionalPathPluginUnmount(const FString& Parameters);
	bool RunContentModuleImportAndGlobalCleanup(const FString& Parameters);
	bool PrepareScriptGlobalCleanup(
		IPythonScriptPlugin& Python,
		const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture);
	bool CheckScriptGlobalCleanup(
		IPythonScriptPlugin& Python,
		const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture);
	bool RunModulePurgeReplacement(const FString& Parameters);
	bool RunContentModuleStartupNamespace(const FString& Parameters);
	bool RunContentModuleCallbackOwnership(const FString& Parameters);
	bool RunContentModuleDualCallback(const FString& Parameters);
	bool RunContentModuleDualCallbackReentrancy(const FString& Parameters);
	bool RunContentModuleBatchUnload(const FString& Parameters);
	bool RunContentModuleResources(const FString& Parameters);
	bool RunContentModuleLoadedNotifications(const FString& Parameters);
	bool RunContentModuleUnloadedNotifications(const FString& Parameters);
	bool RunContentModulePermissionModes(const FString& Parameters);
	bool RunPermissionModeCase(
		PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
		PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder,
		const FString& Parameters);
	bool RunSitePackagePermissionCase(PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture, const FString& Parameters);
#if WITH_EDITOR
	bool RunContentModuleAssetVisibilityPermission(const FString& Parameters);
	bool RunStartupOverrideWithdrawal(const FString& Parameters);
#endif
	bool RunContentModuleBatchedPermission(
		PythonContentModuleLifecycleTests::FContentModuleFixture& First,
		PythonContentModuleLifecycleTests::FContentModuleFixture& Second);
	bool RunContentModuleAllowAllOverride(const FString& Parameters);
	bool RunAdditionalPathRemoval(
		IPythonScriptPlugin& Python,
		const PythonContentModuleLifecycleTests::FContentModuleFixture& Mounted,
		const PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder);
	bool RunAdditionalPathNaming(const FString& Parameters);
	bool RunContentModuleOverlappingContentPaths(const FString& Parameters);
	bool RunContentModuleRemovedProducerRestore(const FString& Parameters);
	bool RunContentModuleDeferredMount(const FString& Parameters);
	bool RunContentModuleScriptRemovalGuard(
		IPythonScriptPlugin& Python,
		PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
		const PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder);
	bool RunContentModulePendingUnloadMount(const FString& Parameters);
	bool RunContentModuleEditorCancellation(const FString& Parameters);
	bool RunEditorCancellationCase(
		PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
		const PythonContentModuleLifecycleTests::FContentModuleFixture& RegistrationFixture,
		const FString& Parameters);
	bool RunContentModuleLateCallback(const FString& Parameters);
	bool RunShutdownCallbackGuard(const FString& Parameters);
	bool RunContentModulePathIndex(const FString& Parameters);
	bool RunContentModuleNaming(
		IPythonScriptPlugin& Python,
		const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture);
};

bool FPythonContentModuleLifecycleTestBase::RunAdditionalPathBehavior(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture Fixture(TEXT("PathOnly"));
	IPythonAdditionalPaths& Paths = Python->GetAdditionalPathsInterface();
	const FName Owner(*Fixture.GetTag());
	const FString NamingRoot = TEXT("/Engine/") + Fixture.GetTag();
	const FString ModuleFilename = Fixture.GetPythonDir() / Fixture.GetModuleName() + TEXT(".py");
	const FString Module = FString::Printf(TEXT(
		"import builtins, unreal\n"
		"state = builtins._pycontenttest_%s = {'shutdown': 0}\n"
		"@unreal.uclass()\n"
		"class %sObject(unreal.Object):\n"
		"    pass\n"
		"def cleanup():\n"
		"    state['shutdown'] += 1\n"
		"state['handle'] = unreal.register_python_shutdown_callback(cleanup)\n"), *Fixture.GetTag(), *Fixture.GetTag());
	TestTrue(TEXT("Additional module written"), FFileHelper::SaveStringToFile(Module, *ModuleFilename));
	TestTrue(TEXT("Additional startup canary written"), FFileHelper::SaveStringToFile(TEXT("raise RuntimeError('Additional path must not start automatically')\n"), *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))));
	ON_SCOPE_EXIT
	{
		Paths.RemoveAdditionalPaths(Owner);
		Python->ExecPythonCommand(*FString::Printf(TEXT("state = getattr(__import__('builtins'), '_pycontenttest_%s', {})\nif 'handle' in state:\n    __import__('unreal').unregister_python_shutdown_callback(state['handle'])\n"), *Fixture.GetTag()));
		FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPath(NamingRoot + TEXT("/"));
	};
	for (int32 Iteration = 0; Iteration < 2; ++Iteration)
	{
		TestTrue(TEXT("Named path added from Python"), EvalBool(*this, *Python, FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.add_additional_path(r'%s', '%s', '%s')"), *Fixture.GetPythonDir(), *Owner.ToString(), *NamingRoot)));
		TestFalse(TEXT("Adding a path does not create an engine mount"), FPackageName::MountPointExists(NamingRoot));
		TestNull(TEXT("Adding a named path does not create a content module"), FPythonScriptPlugin::Get()->FindContentModuleForFilename(ModuleFilename));
		TArray<FString> StartupPaths;
		FPythonScriptPlugin::Get()->GetStartupScriptPaths(StartupPaths);
		TestFalse(TEXT("Interpreter startup discovery excludes script-owned paths"), StartupPaths.Contains(Fixture.GetPythonDir()));
		FString MappedFilename;
		TestTrue(TEXT("Stable naming mapping remains available"), Paths.TryConvertFilenameToAdditionalPathMountPoint(ModuleFilename, MappedFilename));
		TestEqual(TEXT("Stable name is unchanged"), MappedFilename, NamingRoot / Fixture.GetModuleName());
		TestTrue(TEXT("Explicit import succeeds"), Exec(*this, *Python, FString::Printf(TEXT("import %s"), *Fixture.GetModuleName())));
		const FString TypePath = FString::Printf(TEXT("%s/%s_PY.%sObject"), *NamingRoot, *Fixture.GetModuleName(), *Fixture.GetTag());
		TestNotNull(TEXT("Additional path still gives generated types stable names"), FindObject<UClass>(nullptr, *TypePath));
		const FString Remove = Iteration == 0
			? FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.remove_additional_path(r'%s', '%s')"), *Fixture.GetPythonDir(), *Owner.ToString())
			: FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.remove_additional_paths('%s')"), *Owner.ToString());
		TestTrue(TEXT("Named path removed from Python without a content module error"), EvalBool(*this, *Python, Remove));
		TestTrue(TEXT("Removing a path does not unload an imported module"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName())));
		TestNotNull(TEXT("Removing a path does not purge its generated type"), FindObject<UClass>(nullptr, *TypePath));
		TestEqual(TEXT("Removing a path does not run teardown callbacks"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("shutdown"))), 0);
		MappedFilename.Reset();
		TestFalse(TEXT("Removed naming mapping is gone"), Paths.TryConvertFilenameToAdditionalPathMountPoint(ModuleFilename, MappedFilename));
		{
			FPyScopedGIL GIL;
			TestFalse(TEXT("Removed path is no longer searched"), PyUtil::GetSystemPaths().Contains(Fixture.GetPythonDir()));
		}
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunPurgedStructContainers(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture Fixture(TEXT("PurgedStructContainers"));
	IPythonAdditionalPaths& Paths = Python->GetAdditionalPathsInterface();
	const FName Owner(*Fixture.GetTag());
	const FString NamingRoot = TEXT("/Engine/") + Fixture.GetTag();
	const FString ModuleFilename = Fixture.GetPythonDir() / Fixture.GetModuleName() + TEXT(".py");
	const FString State = FString::Printf(TEXT("__import__('builtins')._pycontenttest_%s"), *Fixture.GetTag());

	// Owned containers and a struct value of the generated struct outlive the module (they're held by builtins), as a script global or a leaked reference could
	const FString Module = FString::Printf(TEXT(
		"import builtins, unreal\n"
		"state = builtins._pycontenttest_%s = {}\n"
		"@unreal.ustruct()\n"
		"class %sStruct(unreal.StructBase):\n"
		"    a = unreal.uproperty(int)\n"
		"array = unreal.Array(%sStruct)\n"
		"array.append(%sStruct())\n"
		"fixed_array = unreal.FixedArray(%sStruct, 2)\n"
		"map = unreal.Map(int, %sStruct)\n"
		"map[1] = %sStruct()\n"
		"struct_value = %sStruct()\n"
		"state['containers'] = {'array': array, 'fixed_array': fixed_array, 'map': map, 'struct': struct_value}\n"),
		*Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag());
	if (!TestTrue(TEXT("Container module written"), FFileHelper::SaveStringToFile(Module, *ModuleFilename)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Paths.RemoveAdditionalPaths(Owner);
		Python->ExecPythonCommand(*FString::Printf(TEXT("__import__('builtins').__dict__.pop('_pycontenttest_%s', None); __import__('sys').modules.pop('%s', None)"), *Fixture.GetTag(), *Fixture.GetModuleName()));
		FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPath(NamingRoot + TEXT("/"));
	};

	TestTrue(TEXT("Named path added"), EvalBool(*this, *Python, FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.add_additional_path(r'%s', '%s', '%s')"), *Fixture.GetPythonDir(), *Owner.ToString(), *NamingRoot)));
	if (!Exec(*this, *Python, FString::Printf(TEXT("import %s"), *Fixture.GetModuleName())))
	{
		return false;
	}

	const FString CanUse = TEXT("def can_use(container):\n"
		"    try:\n"
		"        container.copy()\n"
		"    except Exception:\n"
		"        return False\n"
		"    return True\n");
	const TCHAR* ContainerNames[] = { TEXT("array"), TEXT("fixed_array"), TEXT("map"), TEXT("struct") };
	for (const TCHAR* ContainerName : ContainerNames)
	{
		TestTrue(FString::Printf(TEXT("'%s' is usable before its struct is purged"), ContainerName), Exec(*this, *Python, FString::Printf(TEXT("%s\nassert can_use(%s['containers']['%s'])\n"), *CanUse, *State, ContainerName)));
	}

	// Purging the struct while the containers hold elements of it must not read the nulled struct on the container properties
	TestTrue(TEXT("Named path removed"), EvalBool(*this, *Python, FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.remove_additional_paths('%s')"), *Owner.ToString())));
	FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPath(NamingRoot + TEXT("/"));

	for (const TCHAR* ContainerName : ContainerNames)
	{
		TestTrue(FString::Printf(TEXT("'%s' is invalid once its struct is purged"), ContainerName), Exec(*this, *Python, FString::Printf(TEXT("%s\nassert not can_use(%s['containers']['%s'])\n"), *CanUse, *State, ContainerName)));
	}

	// Releasing the invalidated wrappers must not destroy elements of the purged struct a second time. The module's globals and the console's
	// binding of the module also reference the wrappers, so drop those as well as the state, and check that nothing else still references them
	// (they don't support weak references) before releasing them.
	const FString Release = FString::Printf(TEXT(
		"def release_purged_struct_containers():\n"
		"    import gc, sys\n"
		"    state = %s\n"
		"    held = list(state['containers'].values())\n"
		"    globals().pop('%s', None)\n"
		"    sys.modules.pop('%s', None)\n"
		"    state.clear()\n"
		"    gc.collect()\n"
		"    only_held = all(sys.getrefcount(held[index]) == 2 for index in range(len(held)))\n"
		"    held.clear()\n"
		"    gc.collect()\n"
		"    return only_held\n"
		"released = release_purged_struct_containers()\n"
		"del release_purged_struct_containers\n"),
		*State, *Fixture.GetModuleName(), *Fixture.GetModuleName());
	TestTrue(TEXT("Invalidated containers can be released"), Exec(*this, *Python, Release) && EvalBool(*this, *Python, TEXT("released")));
	Exec(*this, *Python, TEXT("del released\n"));
	return true;
}


bool FPythonContentModuleLifecycleTestBase::RunAdditionalPathPluginUnmount(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	struct FPluginUnmountCase
	{
		FPluginUnmountCase(const TCHAR* InName, bool bInExpectPurge)
			: Name(InName)
			, bExpectPurge(bInExpectPurge)
		{
		}

		const TCHAR* Name;
		bool bExpectPurge;
		FString PythonDirectory;
		FString PackageRoot;
		FString ModuleName;
		FString TypeName;
		FString TypePath;
		TWeakObjectPtr<UClass> WeakClass;
		TWeakObjectPtr<UObject> WeakInstance;
		bool bNeedsTypeCleanup = false;
	};
	FPluginUnmountCase Cases[] = {
		{ TEXT("Unowned"), true },
		{ TEXT("SharedNamingRoot"), false },
		{ TEXT("NestedNamingRoot"), false },
		{ TEXT("ParentNamingRoot"), false },
		{ TEXT("SiblingNamingRoot"), true }
	};
	FContentModuleFixture Scripts(TEXT("ExternalPlugin"));
	FContentModuleFixture OtherScripts(TEXT("ExternalOther"));
	IPluginManager& PluginManager = IPluginManager::Get();
	IPythonAdditionalPaths& Paths = Python->GetAdditionalPathsInterface();
	const FName Owner(*Scripts.GetTag());
	const FName OtherOwner(*OtherScripts.GetTag());
	const FString PluginDirectory = FPaths::GetPath(Scripts.GetPythonDir()) / TEXT("Plugin");
	const FString PluginFilename = PluginDirectory / Scripts.GetTag() + TEXT(".uplugin");
	const FString ContentDirectory = PluginDirectory / TEXT("Content");
	const FString PluginPythonRoot = (TEXT("/") + Scripts.GetTag()) / TEXT("Python");
	bool bPluginMounted = false;
	ON_SCOPE_EXIT
	{
		if (bPluginMounted)
		{
			PluginManager.UnmountExplicitlyLoadedPlugin(Scripts.GetTag(), nullptr);
		}
		Paths.RemoveAdditionalPaths(OtherOwner);
		Paths.RemoveAdditionalPaths(Owner);
		for (const FPluginUnmountCase& Case : Cases)
		{
			Exec(*this, *Python, FString::Printf(TEXT(
				"if '%s' in __import__('sys').modules:\n"
				"    __import__('sys').modules['%s'].instance = None\n"
				"__import__('sys').modules.pop('%s', None)\n"), *Case.ModuleName, *Case.ModuleName, *Case.ModuleName));
			if (Case.bNeedsTypeCleanup)
			{
				PluginCleanupRoots.Add(Case.PackageRoot + TEXT("/"));
			}
		}
		if (!PluginCleanupRoots.IsEmpty())
		{
			// Survival has been checked. Collect fixture instances before type cleanup to avoid editor-wide reference replacement.
			Exec(*this, *Python, TEXT("__import__('gc').collect()"));
			ForceGarbageCollection();
		}
		PluginManager.RemoveFromPluginsList(PluginFilename);
	};

	if (!TestTrue(TEXT("Empty plugin content directory created"), IFileManager::Get().MakeDirectory(*ContentDirectory, true))
		|| !TestTrue(TEXT("Plugin descriptor written"), FFileHelper::SaveStringToFile(
			TEXT("{\"FileVersion\":3,\"Version\":1,\"CanContainContent\":true,\"ExplicitlyLoaded\":true,\"EnabledByDefault\":false}"), *PluginFilename))
		|| !TestTrue(TEXT("Plugin discovered"), PluginManager.AddToPluginsList(PluginFilename)))
	{
		return false;
	}
	bPluginMounted = PluginManager.MountExplicitlyLoadedPlugin(Scripts.GetTag());
	if (!TestTrue(TEXT("Shared plugin mounted"), bPluginMounted))
	{
		return false;
	}
	TestFalse(TEXT("Plugin has no physical Python directory"), IFileManager::Get().DirectoryExists(*(ContentDirectory / TEXT("Python"))));
	for (FPluginUnmountCase& Case : Cases)
	{
		PushContext(Case.Name);
		ON_SCOPE_EXIT
		{
			PopContext();
		};
		Case.PythonDirectory = Scripts.GetPythonDir() / Case.Name;
		// Even the parent-owner case must not protect another case's package subtree.
		const FString CaseRoot = PluginPythonRoot / Case.Name;
		Case.PackageRoot = CaseRoot / TEXT("Types");
		Case.ModuleName = Scripts.GetModuleName() + TEXT("_") + Case.Name;
		Case.TypeName = Scripts.GetTag() + Case.Name + TEXT("Object");
		Case.TypePath = FString::Printf(TEXT("%s/%s_PY.%s"), *Case.PackageRoot, *Case.ModuleName, *Case.TypeName);
		const FString ModuleFilename = Case.PythonDirectory / Case.ModuleName + TEXT(".py");
		const FString Module = FString::Printf(TEXT(
			"import unreal\n"
			"@unreal.uclass()\n"
			"class %s(unreal.Object):\n"
			"    pass\n"
			"instance = unreal.new_object(%s)\n"), *Case.TypeName, *Case.TypeName);
		if (!TestTrue(TEXT("External script directory created"), IFileManager::Get().MakeDirectory(*Case.PythonDirectory, true))
			|| !TestTrue(TEXT("External script written"), FFileHelper::SaveStringToFile(Module, *ModuleFilename))
			|| !TestTrue(TEXT("External path registered"), Paths.AddAdditionalPath(Case.PythonDirectory, Owner, Case.PackageRoot)))
		{
			return false;
		}
		Case.bNeedsTypeCleanup = true;
		if (!TestTrue(TEXT("External module imported"), Exec(*this, *Python, FString::Printf(TEXT("__import__('%s')"), *Case.ModuleName))))
		{
			return false;
		}
		TestNull(TEXT("External path does not create a content module"), FPythonScriptPlugin::Get()->FindContentModuleForFilename(ModuleFilename));
		Case.WeakClass = FindObject<UClass>(nullptr, *Case.TypePath);
		const FString InstancePath = EvalString(*this, *Python, FString::Printf(TEXT("__import__('%s').instance.get_path_name()"), *Case.ModuleName));
		Case.WeakInstance = FindObject<UObject>(nullptr, *InstancePath);
		if (!TestTrue(TEXT("Generated class found under the plugin naming root"), Case.WeakClass.IsValid())
			|| !TestTrue(TEXT("Generated instance found"), Case.WeakInstance.IsValid()))
		{
			return false;
		}

		if (FCString::Strcmp(Case.Name, TEXT("Unowned")) != 0)
		{
			FString OtherPackageRoot = Case.PackageRoot;
			if (FCString::Strcmp(Case.Name, TEXT("NestedNamingRoot")) == 0)
			{
				OtherPackageRoot /= TEXT("Nested");
			}
			else if (FCString::Strcmp(Case.Name, TEXT("ParentNamingRoot")) == 0)
			{
				OtherPackageRoot = CaseRoot;
			}
			else if (FCString::Strcmp(Case.Name, TEXT("SiblingNamingRoot")) == 0)
			{
				OtherPackageRoot += TEXT("Sibling");
			}
			const FString OtherDirectory = OtherScripts.GetPythonDir() / Case.Name;
			if (!TestTrue(TEXT("Other owner's directory created"), IFileManager::Get().MakeDirectory(*OtherDirectory, true))
				|| !TestTrue(TEXT("Other owner's naming root registered"), Paths.AddAdditionalPath(OtherDirectory, OtherOwner, OtherPackageRoot.ToLower())))
			{
				return false;
			}
		}
	}

	if (!TestTrue(TEXT("Shared plugin unmounted through plugin manager"), PluginManager.UnmountExplicitlyLoadedPlugin(Scripts.GetTag(), nullptr)))
	{
		return false;
	}
	bPluginMounted = false;
	for (const FPluginUnmountCase& Case : Cases)
	{
		if (Case.bExpectPurge)
		{
			TestFalse(FString::Printf(TEXT("%s class purged before any extra collection"), Case.Name), Case.WeakClass.IsValid());
			TestFalse(FString::Printf(TEXT("%s instance purged before any extra collection"), Case.Name), Case.WeakInstance.IsValid());
		}
	}
	// Protected producers must keep their types and instances alive through collection.
	ForceGarbageCollection();

	TArray<FString> RemainingPaths;
	TestFalse(TEXT("Plugin-owned additional paths removed"), Paths.GetAdditionalPaths(Owner, RemainingPaths));
	for (FPluginUnmountCase& Case : Cases)
	{
		PushContext(Case.Name);
		ON_SCOPE_EXIT
		{
			PopContext();
		};
		FString MappedFilename;
		const FString ModuleFilename = Case.PythonDirectory / Case.ModuleName + TEXT(".py");
		TestFalse(TEXT("Plugin-owned naming mapping removed"), Paths.TryConvertFilenameToAdditionalPathMountPoint(ModuleFilename, MappedFilename));
		{
			FPyScopedGIL GIL;
			TestFalse(TEXT("External path removed from sys.path"), PyUtil::GetSystemPaths().Contains(Case.PythonDirectory));
		}
		TestEqual(TEXT("Generated class lifetime respects remaining producers"), Case.WeakClass.IsValid(), !Case.bExpectPurge);
		TestEqual(TEXT("Generated instance lifetime respects remaining producers"), Case.WeakInstance.IsValid(), !Case.bExpectPurge);
		TestEqual(TEXT("Generated class registration respects remaining producers"),
			EvalBool(*this, *Python, FString::Printf(TEXT("__import__('%s').%s.static_class() is None"), *Case.ModuleName, *Case.TypeName)), Case.bExpectPurge);
		TestTrue(TEXT("Plugin unmount does not change legacy sys.modules behavior"),
			EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Case.ModuleName)));

		if (Case.bExpectPurge)
		{
			UClass* RemainingClass = FindObject<UClass>(nullptr, *Case.TypePath);
			TestNull(TEXT("Generated class no longer resolves"), RemainingClass);
			// Successful unmount already purged these objects; avoid another global type scan.
			Case.bNeedsTypeCleanup = RemainingClass != nullptr || Case.WeakClass.IsValid() || Case.WeakInstance.IsValid();
		}
	}
	return true;
}


bool FPythonContentModuleLifecycleTestBase::RunContentModuleImportAndGlobalCleanup(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture Fixture(TEXT("Finalizer"));
	FContentModuleFixture Survivor(TEXT("FinalizerSurvivor"));
	const FName SurvivorOwner(*Survivor.GetTag());
	// The import forms need distinct Python modules, not distinct content mounts.
	const TCHAR* Cases[] = { TEXT("File"), TEXT("Package"), TEXT("NamespacePackage"), TEXT("CustomLoader") };
	ON_SCOPE_EXIT
	{
		Fixture.Unmount();
		Python->GetAdditionalPathsInterface().RemoveAdditionalPaths(SurvivorOwner);
		for (const TCHAR* Case : ScriptGlobalCleanupCases)
		{
			Exec(*this, *Python, FString::Printf(TEXT("__import__('sys').modules.pop('%s_%s', None)"), *Fixture.GetModuleName(), Case));
		}
		for (const TCHAR* Case : Cases)
		{
			const bool bPackage = FCString::Strcmp(Case, TEXT("Package")) == 0 || FCString::Strcmp(Case, TEXT("NamespacePackage")) == 0;
			const FString RootModuleName = Fixture.GetModuleName() + TEXT("_") + Case;
			const FString ModuleName = RootModuleName + (bPackage ? TEXT(".child") : TEXT(""));
			const FString FreshName = RootModuleName + (bPackage ? TEXT(".fresh") : TEXT("_fresh"));
			Exec(*this, *Python, FString::Printf(TEXT(
				"import builtins, sys, unreal\n"
				"state = getattr(builtins, '_pycontenttest_%s', {}).get('%s', {})\n"
				"for handle in state.get('ticker_handles', []):\n"
				"    unreal.unregister_ticker_callback(handle)\n"
				"finder = state.get('finder')\n"
				"if finder in sys.meta_path:\n"
				"    sys.meta_path.remove(finder)\n"
				"sys.modules.pop('%s', None)\n"
				"sys.modules.pop('%s', None)\n"
				"sys.modules.pop('%s.live', None)\n"
				"sys.modules.pop('%s', None)\n"
				"del state, finder\n"),
				*Fixture.GetTag(), Case, *FreshName, *ModuleName, *RootModuleName, *RootModuleName));
		}
	};
	TStringBuilder<512> InitScript;
	for (const TCHAR* Case : Cases)
	{
		PushContext(Case);
		ON_SCOPE_EXIT
		{
			PopContext();
		};
		const bool bNamespacePackage = FCString::Strcmp(Case, TEXT("NamespacePackage")) == 0;
		const bool bPackage = FCString::Strcmp(Case, TEXT("Package")) == 0 || bNamespacePackage;
		const bool bCustomLoader = FCString::Strcmp(Case, TEXT("CustomLoader")) == 0;
		const FString RootModuleName = Fixture.GetModuleName() + TEXT("_") + Case;
		const FString ModuleName = RootModuleName + (bPackage ? TEXT(".child") : TEXT(""));
		const FString FreshName = RootModuleName + (bPackage ? TEXT(".fresh") : TEXT("_fresh"));
		const FString State = Fixture.StateEntry(Case);
		const FString ModuleDirectory = bPackage ? Fixture.GetPythonDir() / RootModuleName : Fixture.GetPythonDir();
		IFileManager::Get().MakeDirectory(*ModuleDirectory, true);
		const FString Filename = ModuleDirectory / (bPackage ? TEXT("child.py") : RootModuleName + TEXT(".py"));
		const FString FreshFilename = ModuleDirectory / (bPackage ? TEXT("fresh.py") : RootModuleName + TEXT("_fresh.py"));
		if (bPackage && !bNamespacePackage)
		{
			TestTrue(TEXT("Package written"), FFileHelper::SaveStringToFile(TEXT(""), *(ModuleDirectory / TEXT("__init__.py"))));
		}
		if (bNamespacePackage)
		{
			const FString SurvivorDirectory = Survivor.GetPythonDir() / RootModuleName;
			IFileManager::Get().MakeDirectory(*SurvivorDirectory, true);
			TestTrue(TEXT("Surviving namespace portion written"), FFileHelper::SaveStringToFile(TEXT("value = 42\n"), *(SurvivorDirectory / TEXT("live.py"))));
			TestTrue(TEXT("Surviving namespace search path registered"), Python->GetAdditionalPathsInterface().AddAdditionalPath(Survivor.GetPythonDir(), SurvivorOwner));
		}
		const FString SurvivingImport = bNamespacePackage
			? FString::Printf(TEXT("        state['survivor_imported'] = importer('%s.live').value == 42\n"), *RootModuleName)
			: FString();
		const FString Source = FString::Printf(TEXT(
			"import builtins, importlib, sys, unreal, weakref\n"
			"state = builtins.__dict__.setdefault('_pycontenttest_%s', {}).setdefault('%s', {})\n"
			"state['loads'] = state.get('loads', 0) + 1\n"
			"state.update(finalized=0, blocked=0, types_blocked=0, tickers_blocked=0, ticker_handles=[], ticker_refs=[], errors=[])\n"
			"def on_shutdown(state=state, name=__name__):\n"
			"    state['callback_import'] = importlib.import_module(name) is sys.modules[name]\n"
			"unreal.register_python_shutdown_callback(on_shutdown)\n"
			"class Cleanup:\n"
			"    def __del__(self, state=state, importer=importlib.import_module, name=__name__, unreal=unreal, weakref=weakref):\n"
			"        state['finalized'] += 1\n"
			"        callback = lambda dt: True\n"
			"        state['ticker_refs'].append(weakref.ref(callback))\n"
			"        try:\n"
			"            state['ticker_handles'].append(unreal.register_ticker_callback(callback))\n"
			"        except RuntimeError as error:\n"
			"            if 'unloading' in str(error):\n"
			"                state['tickers_blocked'] += 1\n"
			"            else:\n"
			"                state['errors'].append(str(error))\n"
			"        except Exception as error:\n"
			"            state['errors'].append(str(error))\n"
			"        for target in (name, '%s'):\n"
			"            try:\n"
			"                importer(target)\n"
			"            except ModuleNotFoundError:\n"
			"                state['blocked'] += 1\n"
			"            except Exception as error:\n"
			"                state['errors'].append(str(error))\n"
			"%s"
			"        for decorator, base, suffix in ((unreal.uclass, unreal.Object, 'Object'), (unreal.ustruct, unreal.StructBase, 'Struct'), (unreal.uenum, unreal.EnumBase, 'Enum')):\n"
			"            try:\n"
			"                members = {'__module__': name}\n"
			"                if suffix == 'Enum':\n"
			"                    members['A'] = unreal.uvalue(0)\n"
			"                decorator()(type('%s%sFinalizer' + suffix, (base,), members))\n"
			"            except RuntimeError as error:\n"
			"                if 'unloading' in str(error):\n"
			"                    state['types_blocked'] += 1\n"
			"                else:\n"
			"                    state['errors'].append(str(error))\n"
			"            except Exception as error:\n"
			"                state['errors'].append(str(error))\n"
			"cleanup = Cleanup()\n"
			"cleanup.cycle = cleanup\n"),
			*Fixture.GetTag(), Case, *FreshName, *SurvivingImport, *Fixture.GetTag(), Case);
		if (!TestTrue(TEXT("Finalizer source written"), FFileHelper::SaveStringToFile(Source, *Filename))
			|| !TestTrue(TEXT("Fresh import canary written"), FFileHelper::SaveStringToFile(TEXT("raise AssertionError('closing module executed')\n"), *FreshFilename)))
		{
			return false;
		}
		if (bCustomLoader)
		{
			const FString FinderName = Fixture.GetTag() + TEXT("Finder");
			if (!Exec(*this, *Python, FString::Printf(TEXT(
				"class %s:\n"
				"    def find_spec(self, fullname, path=None, target=None):\n"
				"        if fullname in ('%s', '%s'):\n"
				"            return __import__('importlib.machinery', fromlist=['ModuleSpec']).ModuleSpec(fullname, self, origin=r'%s')\n"
				"    def create_module(self, spec):\n"
				"        return None\n"
				"    def exec_module(self, module):\n"
				"        with open(r'%s') as source:\n"
				"            exec(compile(source.read(), r'%s', 'exec'), module.__dict__)\n"
				"__import__('builtins').__dict__.setdefault('_pycontenttest_%s', {}).setdefault('%s', {})['finder'] = %s()\n"
				"__import__('sys').meta_path.insert(0, %s['finder'])\n"
				"del %s\n"),
				*FinderName, *ModuleName, *FreshName, *Filename, *Filename, *Filename,
				*Fixture.GetTag(), Case, *FinderName, *State, *FinderName)))
			{
				return false;
			}
		}
		InitScript.Appendf(TEXT("__import__('%s')\n"), *ModuleName);
	}
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	if (!TestTrue(TEXT("Startup written"), FFileHelper::SaveStringToFile(InitScript.ToString(), *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Finalizer fixture mounted"), Fixture.Mount()))
	{
		return false;
	}
	for (const TCHAR* Case : Cases)
	{
		PushContext(Case);
		TestEqual(TEXT("Module loaded once"), EvalInt(*this, *Python, Fixture.StateEntry(Case) + TEXT("['loads']")), 1);
		if (FCString::Strcmp(Case, TEXT("CustomLoader")) == 0)
		{
			TestTrue(TEXT("Custom module has spec origin without __file__"), EvalBool(*this, *Python,
				FString::Printf(TEXT("not hasattr(__import__('sys').modules['%s_%s'], '__file__')"), *Fixture.GetModuleName(), Case)));
		}
		PopContext();
	}
	TestEqual(TEXT("All import variants share one content module load"), Recorder.LoadedCount, 1);
	if (!PrepareScriptGlobalCleanup(*Python, Fixture))
	{
		return false;
	}
	{
		FLogPythonLineCounter ReferrerDiagnostics(TEXT("'fx_utils'"));
		TestTrue(TEXT("Shared import and globals content module unloaded"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
		TestEqual(TEXT("Original alias is reported for each independent module"), ReferrerDiagnostics.GetCount(), int32(UE_ARRAY_COUNT(ScriptGlobalCleanupCases)));
	}
	CheckScriptGlobalCleanup(*Python, Fixture);
	for (const TCHAR* Case : Cases)
	{
		PushContext(Case);
		const bool bNamespacePackage = FCString::Strcmp(Case, TEXT("NamespacePackage")) == 0;
		const bool bPackage = FCString::Strcmp(Case, TEXT("Package")) == 0 || bNamespacePackage;
		const FString RootModuleName = Fixture.GetModuleName() + TEXT("_") + Case;
		const FString ModuleName = RootModuleName + (bPackage ? TEXT(".child") : TEXT(""));
		const FString FreshName = RootModuleName + (bPackage ? TEXT(".fresh") : TEXT("_fresh"));
		const FString State = Fixture.StateEntry(Case);
		TestTrue(TEXT("Teardown callback could still import its module"), EvalBool(*this, *Python, State + TEXT("['callback_import']")));
		TestEqual(TEXT("Finalizer ran"), EvalInt(*this, *Python, State + TEXT("['finalized']")), 1);
		TestEqual(TEXT("Finalizer ticker registration was blocked"), EvalInt(*this, *Python, State + TEXT("['tickers_blocked']")), 1);
		TestTrue(TEXT("Rejected finalizer ticker retains no callable"), EvalBool(*this, *Python,
			FString::Printf(TEXT("len(%s['ticker_refs']) == 1 and all(ref() is None for ref in %s['ticker_refs'])"), *State, *State)));
		TestEqual(TEXT("Finalizer created no ticker handles"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['ticker_handles'])"), *State)), 0);
		Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['ticker_handles']:\n    __import__('unreal').unregister_ticker_callback(handle)\n"), *State));
		TestEqual(TEXT("Reimport and fresh import were blocked"), EvalInt(*this, *Python, State + TEXT("['blocked']")), 2);
		TestEqual(TEXT("Class, struct and enum generation were blocked"), EvalInt(*this, *Python, State + TEXT("['types_blocked']")), 3);
		TestEqual(TEXT("No unexpected finalizer errors"), Eval(*this, *Python, State + TEXT("['errors']")), FString(TEXT("[]")));
		TestEqual(TEXT("No replacement module executed"), EvalInt(*this, *Python, State + TEXT("['loads']")), 1);
		TestFalse(TEXT("Original module is absent"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' in __import__('sys').modules"), *ModuleName)));
		TestFalse(TEXT("Fresh module is absent"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' in __import__('sys').modules"), *FreshName)));
		if (bNamespacePackage)
		{
			TestTrue(TEXT("Finalizer could import the surviving namespace portion"), EvalBool(*this, *Python, State + TEXT("['survivor_imported']")));
		}
		PopContext();
	}
	TestEqual(TEXT("All import variants share one content module unload"), Recorder.UnloadingCount, 1);
	TestTrue(TEXT("Root can load again after the barrier is removed"), Python->LoadPythonContentModule(Fixture.GetContentModuleName()));
	for (const TCHAR* Case : Cases)
	{
		PushContext(Case);
		TestEqual(TEXT("Reload executed a new module"), EvalInt(*this, *Python, Fixture.StateEntry(Case) + TEXT("['loads']")), 2);
		PopContext();
	}
	Fixture.Unmount();
	TestEqual(TEXT("All import variants share one content module reload"), Recorder.LoadedCount, 2);
	TestEqual(TEXT("Final dismount unloads the shared content module once"), Recorder.UnloadingCount, 2);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::PrepareScriptGlobalCleanup(
	IPythonScriptPlugin& Python,
	const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture)
{
	using namespace PythonContentModuleLifecycleTests;
	for (const TCHAR* Case : ScriptGlobalCleanupCases)
	{
		const FString Filename = Fixture.GetPythonDir() / (Fixture.GetModuleName() + TEXT("_") + Case + TEXT(".py"));
		if (!TestTrue(TEXT("Independent module source written"), FFileHelper::SaveStringToFile(TEXT("value = 42\n"), *Filename)))
		{
			return false;
		}
	}
	if (!Exec(*this, Python, TEXT("__import__('importlib').invalidate_caches()\n")))
	{
		return false;
	}
	for (const TCHAR* Case : ScriptGlobalCleanupCases)
	{
		const bool bOtherModuleGlobals = FCString::Strcmp(Case, TEXT("OtherModuleGlobals")) == 0;
		const bool bRetainedInList = FCString::Strcmp(Case, TEXT("RetainedInList")) == 0;
		const FString ModuleName = Fixture.GetModuleName() + TEXT("_") + Case;
		if (!Exec(*this, Python, FString::Printf(TEXT(
			"def retain_script_globals():\n"
			"    import sys, weakref\n"
			"    module = __import__('%s')\n"
			"    state = %s['%s'] = {}\n"
			"    state['module_ref'] = weakref.ref(module)\n"
			"    state['script_globals'] = {'__name__': '%s', 'unrelated': sys, 'rebound_alias': 42}\n"
			"    state['script_globals']['fx_utils'] = module\n"
			"    for index in range(12):\n"
			"        state['script_globals']['alias_' + str(index)] = module\n"
			"    state['other_references'] = [module] if %s else []\n"
			"retain_script_globals()\n"
			"del retain_script_globals\n"),
			*ModuleName, *Fixture.State(), Case, bOtherModuleGlobals ? TEXT("surviving_module") : TEXT("__main__"),
			bRetainedInList ? TEXT("True") : TEXT("False"))))
		{
			return false;
		}
		AddExpectedError(FString::Printf(TEXT("module '%s' %s"), *ModuleName,
			bOtherModuleGlobals || bRetainedInList ? TEXT("is still referenced") : TEXT("was released by automatic cleanup")), EAutomationExpectedErrorFlags::Contains, 1);
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::CheckScriptGlobalCleanup(
	IPythonScriptPlugin& Python,
	const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture)
{
	using namespace PythonContentModuleLifecycleTests;
	PushContext(TEXT("ScriptGlobalReferenceGraphs"));
	ON_SCOPE_EXIT
	{
		PopContext();
	};
	for (const TCHAR* Case : ScriptGlobalCleanupCases)
	{
		PushContext(Case);
		const bool bOtherModuleGlobals = FCString::Strcmp(Case, TEXT("OtherModuleGlobals")) == 0;
		const bool bRetainedInList = FCString::Strcmp(Case, TEXT("RetainedInList")) == 0;
		const FString ModuleName = Fixture.GetModuleName() + TEXT("_") + Case;
		const FString State = FString::Printf(TEXT("%s['%s']"), *Fixture.State(), Case);
		TestFalse(TEXT("Module removed from sys.modules"), EvalBool(*this, Python,
			FString::Printf(TEXT("'%s' in __import__('sys').modules"), *ModuleName)));
		TestEqual(TEXT("Collection result accounts for references outside script globals"), EvalBool(*this, Python,
			State + TEXT("['module_ref']() is not None")), bOtherModuleGlobals || bRetainedInList);
		TestEqual(TEXT("Only script-global aliases are removed, including aliases beyond the diagnostic limit"), EvalInt(*this, Python,
			FString::Printf(TEXT("len(%s['script_globals'])"), *State)), bOtherModuleGlobals ? 16 : 3);
		TestTrue(TEXT("Unrelated and rebound bindings are preserved"), EvalBool(*this, Python,
			FString::Printf(TEXT("%s['script_globals']['unrelated'] is __import__('sys') and %s['script_globals']['rebound_alias'] == 42"), *State, *State)));
		TestEqual(TEXT("References in arbitrary containers are not deleted"), EvalInt(*this, Python,
			FString::Printf(TEXT("len(%s['other_references'])"), *State)), bRetainedInList ? 1 : 0);
		Exec(*this, Python, FString::Printf(TEXT("%s.pop('%s')\n"), *Fixture.State(), Case));
		PopContext();
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunModulePurgeReplacement(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture Fixture(TEXT("Replacement"));
	const FString ModuleName = Fixture.GetModuleName();
	const FString Filename = Fixture.GetPythonDir() / ModuleName + TEXT(".py");
	// Direct sys.modules mutation bypasses import finders; leak reporting must inspect new objects too.
	const FString Script = TEXT(
		"import sys, types\n"
		"class Cleanup:\n"
		"    def __del__(self, modules=sys.modules, module_type=types.ModuleType, name=__name__, filename=__file__):\n"
		"        replacement = module_type(name)\n"
		"        replacement.__file__ = filename\n"
		"        modules[name] = replacement\n"
		"cleanup = Cleanup()\n"
		"cleanup.cycle = cleanup\n");
	if (!TestTrue(TEXT("Replacement source written"), FFileHelper::SaveStringToFile(Script, *Filename)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Exec(*this, *Python, FString::Printf(TEXT("__import__('sys').modules.pop('%s', None)\n"), *ModuleName));
	};
	if (!Exec(*this, *Python, FString::Printf(TEXT(
		"import importlib.util, sys\n"
		"def %s_load():\n"
		"    spec = importlib.util.spec_from_file_location('%s', r'%s')\n"
		"    module = importlib.util.module_from_spec(spec)\n"
		"    sys.modules[spec.name] = module\n"
		"    spec.loader.exec_module(module)\n"
		"%s_load()\n"
		"del %s_load\n"),
		*Fixture.GetTag(), *ModuleName, *Filename, *Fixture.GetTag(), *Fixture.GetTag())))
	{
		return false;
	}
	{
		FPyScopedGIL GIL;
		const FString Paths[] = { Fixture.GetPythonDir() };
		TArray<PyUtil::FPurgedModulesUnderPath> Results;
		const char* InvalidResultScripts[] = {
			"def fail(*args):\n    return None\n",
			"def fail(*args):\n    return []\n",
			"def fail(*args):\n    return [None]\n",
			"def fail(*args):\n    return [([],)]\n",
			"def fail(*args):\n    return [(None, [])]\n",
			"def fail(*args):\n    return [([42], [])]\n",
			"def fail(*args):\n    return [([], None)]\n",
			"def fail(*args):\n    return [([], [None])]\n",
			"def fail(*args):\n    return [([], [('module', 'summary')])]\n",
			"def fail(*args):\n    return [([], [(42, 'summary', True)])]\n",
			"def fail(*args):\n    return [([], [('module', None, True)])]\n",
			"def fail(*args):\n    return [([], [('module', 'summary', None)])]\n",
		};
		Results.AddDefaulted_GetRef().PurgedModules.Add(TEXT("PreviousResult"));
		for (const char* InvalidResultScript : InvalidResultScripts)
		{
			FScopedContentLifecycleFailure Failure("_ue_purge_modules", InvalidResultScript);
			if (!TestTrue(TEXT("Malformed result injection installed"), Failure.IsInstalled()))
			{
				return false;
			}
			AddExpectedError(TEXT("Unexpected result from Python content module purge helper"), EAutomationExpectedErrorFlags::Contains, 1);
			TestFalse(TEXT("Malformed purge result is rejected"), PyUtil::PurgeImportedModulesUnderPaths(Paths, {}, Results));
			TestNull(TEXT("Malformed result leaves no pending Python exception"), PyErr_Occurred());
			TestTrue(TEXT("Failed decoding preserves the previous results"), Results.Num() == 1
				&& Results[0].PurgedModules.Num() == 1 && Results[0].PurgedModules[0] == TEXT("PreviousResult"));
		}
		if (!TestTrue(TEXT("Purge completed"), PyUtil::PurgeImportedModulesUnderPaths(Paths, {}, Results))
			|| !TestEqual(TEXT("One root reported"), Results.Num(), 1))
		{
			return false;
		}
		TestTrue(TEXT("Replacement is removed from sys.modules"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' not in __import__('sys').modules"), *ModuleName)));
		TestTrue(TEXT("Replacement is reported even if the original module died"), Results[0].LeakedModules.ContainsByPredicate([&ModuleName](const PyUtil::FLeakedPythonModule& Leak)
		{
			return Leak.Name == ModuleName && !Leak.bStillReferenced
				&& Leak.ReferrerSummary == TEXT("Module inserted into sys.modules during purge; removed by cleanup");
		}));
	}

	if (!TestTrue(TEXT("Replacement startup written"), FFileHelper::SaveStringToFile(FString::Printf(TEXT("import %s\n"), *ModuleName), *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Replacement fixture mounted"), Fixture.Mount()))
	{
		return false;
	}
	AddExpectedError(FString::Printf(TEXT("module '%s' was released by automatic cleanup during module purge.\nPurge diagnostics:\n    Module inserted into sys.modules during purge; removed by cleanup"), *ModuleName), EAutomationExpectedErrorFlags::Contains, 1);
	FLogPythonLineCounter ReferrerClaims(TEXT("Direct Python referrers before automatic cleanup"));
	FLogPythonLineCounter CollectionClaims(TEXT("after initially surviving Python garbage collection"));
	TestTrue(TEXT("Replacement fixture unloads"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestEqual(TEXT("Replacement status is not described as direct referrers"), ReferrerClaims.GetCount(), 0);
	TestEqual(TEXT("Replacement is not described as an initial collection survivor"), CollectionClaims.GetCount(), 0);
	for (const bool bKeepOrigin : { false, true })
	{
		FContentModuleFixture NativeFinalizer(TEXT("NativeFinalizer"));
		const FString NativeScript = FString::Printf(TEXT(
			"import builtins, sys, types, unreal\n"
			"state = builtins._pycontenttest_%s = {'finalized': False, 'held_at_teardown': False}\n"
			"@unreal.uclass()\n"
			"class %sObject(unreal.Object):\n"
			"    pass\n"
			"class Cleanup:\n"
			"    def __del__(self, modules=sys.modules, module_type=types.ModuleType, name=__name__, filename=__file__, state=state):\n"
			"        replacement = module_type(name)\n"
			"%s"
			"        modules[name] = replacement\n"
			"        state['finalized'] = True\n"
			"def teardown():\n"
			"    unreal.create_python_object_handle(Cleanup())\n"
			"    state['held_at_teardown'] = not state['finalized']\n"
			"unreal.register_python_shutdown_callback(teardown)\n"),
			*NativeFinalizer.GetTag(), *NativeFinalizer.GetTag(), bKeepOrigin ? TEXT("        replacement.__file__ = filename\n") : TEXT(""));
		if (!TestTrue(TEXT("Native finalizer module written"), FFileHelper::SaveStringToFile(NativeScript, *(NativeFinalizer.GetPythonDir() / NativeFinalizer.GetModuleName() + TEXT(".py"))))
			|| !TestTrue(TEXT("Native finalizer startup written"), FFileHelper::SaveStringToFile(FString::Printf(TEXT("import %s\n"), *NativeFinalizer.GetModuleName()), *(NativeFinalizer.GetPythonDir() / TEXT("init_unreal.py")))))
		{
			return false;
		}
		NativeFinalizer.Mount();
		TestNotNull(TEXT("Native finalizer fixture has a generated type to collect"), FindObject<UClass>(nullptr, *NativeFinalizer.GeneratedTypePath(TEXT("Object"))));
		TestTrue(TEXT("Native finalizer fixture unloads"), Python->UnloadPythonContentModule(NativeFinalizer.GetContentModuleName()));
		TestTrue(TEXT("Native handle retains the finalizer through teardown callbacks"), EvalBool(*this, *Python, NativeFinalizer.StateEntry(TEXT("held_at_teardown"))));
		TestTrue(TEXT("Native garbage collection invokes the finalizer"), EvalBool(*this, *Python, NativeFinalizer.StateEntry(TEXT("finalized"))));
		TestTrue(TEXT("Post-GC replacement is purged even without an origin"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' not in __import__('sys').modules"), *NativeFinalizer.GetModuleName())));
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleStartupNamespace(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	// Selection edge cases need only Python modules, not additional content-module load/unload cycles.
	{
		FPyScopedGIL GIL;
		struct FExportCase
		{
			const TCHAR* Label;
			const char* Script;
			const char* Expected;
			PyObject* ExpectedError;
		};

		const TArray<FExportCase> Cases =
		{
			{ TEXT("Default public names and case"), "", "{'foo': foo, 'Foo': Foo, 'dependency': dependency}", nullptr },
			{ TEXT("Default exports ignore non-string globals"), "globals()[1] = None\nvars()[(1, 2)] = None\ndef public_function():\n    return foo", "{'foo': foo, 'Foo': Foo, 'dependency': dependency, 'public_function': public_function}", nullptr },
			{ TEXT("Explicit underscore names and duplicate entries"), "__all__ = ['foo', '_helper', '__internal', 'foo']", "{'foo': foo, '_helper': _helper, '__internal': __internal}", nullptr },
			{ TEXT("Tuple exports"), "__all__ = ('Foo', 'dependency')", "{'Foo': Foo, 'dependency': dependency}", nullptr },
			{ TEXT("Sequence exports without a length"), "class Names:\n    def __getitem__(self, index):\n        return ('foo', '_helper')[index]\n__all__ = Names()", "{'foo': foo, '_helper': _helper}", nullptr },
			{ TEXT("Empty exports"), "__all__ = []", "{}", nullptr },
			{ TEXT("Missing attribute"), "__all__ = ['foo', 'missing']", nullptr, PyExc_AttributeError },
			{ TEXT("Non-string entry"), "__all__ = ['foo', 1]", nullptr, PyExc_TypeError },
			{ TEXT("Invalid export sequence"), "__all__ = None", nullptr, PyExc_TypeError },
			{ TEXT("Iterator-only exports are not sequences"), "__all__ = (name for name in ('foo',))", nullptr, PyExc_TypeError },
			{ TEXT("Sequence error"), "class Names:\n    def __getitem__(self, index):\n        raise RuntimeError('selection failed')\n__all__ = Names()", nullptr, PyExc_RuntimeError },
			{ TEXT("Dynamic attribute"), "__all__ = ['dynamic']\ndef __getattr__(name):\n    return 9", "{'dynamic': 9}", nullptr },
		};

		for (const FExportCase& Case : Cases)
		{
			FPyObjectPtr Module = FPyObjectPtr::StealReference(PyModule_New("_startup_export_test"));
			if (!Module)
			{
				PyUtil::LogPythonError();
				return false;
			}
			PyObject* Globals = PyModule_GetDict(Module);
			FPyObjectPtr Setup = FPyObjectPtr::StealReference(PyRun_String(
				"foo = 1\nFoo = 2\n_helper = 3\n__internal = 4\nimport json as dependency\n", Py_file_input, Globals, Globals));
			FPyObjectPtr Configured = Setup ? FPyObjectPtr::StealReference(PyRun_String(Case.Script, Py_file_input, Globals, Globals)) : FPyObjectPtr();
			if (!Configured)
			{
				PyUtil::LogPythonError();
				return false;
			}
			FPyObjectPtr Exports = FPythonScriptPlugin::SelectContentModuleStartupExports(Module);
			if (Case.ExpectedError)
			{
				TestFalse(Case.Label, bool(Exports));
				TestTrue(Case.Label, PyErr_ExceptionMatches(Case.ExpectedError) != 0);
				PyErr_Clear();
			}
			else if (TestTrue(Case.Label, bool(Exports)))
			{
				FPyObjectPtr Expected = FPyObjectPtr::StealReference(PyRun_String(Case.Expected, Py_eval_input, Globals, Globals));
				TestTrue(Case.Label, Expected && PyObject_RichCompareBool(Exports, Expected, Py_EQ) == 1);
			}
			if (PyErr_Occurred())
			{
				PyUtil::LogPythonError();
				return false;
			}
		}
	}

	FContentModuleFixture Older(TEXT("StartupOlder"));
	FContentModuleFixture Newer(TEXT("StartupNewer"));
	const FName OlderPathOwner(*Older.GetTag());
	const FString Prefix = Older.GetTag().ToLower();
	const FString ConsoleName = Eval(*this, *Python, TEXT("globals().get('__name__')"));
	const FString ConsoleFile = Eval(*this, *Python, TEXT("globals().get('__file__')"));
	Exec(*this, *Python, FString::Printf(TEXT("import json as %s_external\n"), *Prefix));
	ON_SCOPE_EXIT
	{
		FContentModuleFixture* Fixtures[] = { &Older, &Newer };
		UnmountFixtures(*Python, Fixtures);
		Python->GetAdditionalPathsInterface().RemoveAdditionalPaths(OlderPathOwner);
		Exec(*this, *Python, FString::Printf(TEXT("[globals().pop(key) for key in list(globals()) if key.startswith('%s')]\n"), *Prefix));
	};

	auto WriteStartup = [this, &Prefix, &Older](const FContentModuleFixture& Fixture, const int32 Value, const bool bFail)
	{
		FString Script = TEXT(
			"@PREFIX@_value = @VALUE@\n"
			"@PREFIX@_same = 7\n"
			"import json as @PREFIX@_json\n"
			"import os as @PREFIX@_os\n"
			"import json as @PREFIX@_external\n"
			"import @ORIGIN@ as @PREFIX@_origin\n"
			"def _@PREFIX@_helper():\n"
			"    return @PREFIX@_value\n"
			"def @PREFIX@_read():\n"
			"    return _@PREFIX@_helper()\n"
			"@PREFIX@_alias = @PREFIX@_read\n"
			"@PREFIX@_reassigned = @PREFIX@_read\n"
			"class @PREFIX@_type:\n"
			"    pass\n"
			"@PREFIX@_instance = @PREFIX@_type()\n"
			"@STATE@ = {\n"
			"    'module_name': __name__,\n"
			"    'module_ref': __import__('weakref').ref(__import__('sys').modules[__name__]),\n"
			"    'function_ref': __import__('weakref').ref(@PREFIX@_read),\n"
			"    'instance_ref': __import__('weakref').ref(@PREFIX@_instance),\n"
			"    'origin_ref': __import__('weakref').ref(@PREFIX@_origin),\n"
			"    'shutdown_value': None,\n"
			"}\n"
			"def @PREFIX@_shutdown():\n"
			"    @STATE@['shutdown_value'] = @PREFIX@_read()\n"
			"    @STATE@['shutdown_registered'] = __name__ in __import__('sys').modules\n"
			"unreal.register_python_shutdown_callback(@PREFIX@_shutdown)\n");
		if (Fixture.GetTag() != Older.GetTag())
		{
			Script += TEXT("__all__ = [name for name in globals() if name.startswith('@PREFIX@')] + ['_@PREFIX@_helper', 'unreal', '__name__', '__file__']\n");
		}
		Script.ReplaceInline(TEXT("@PREFIX@"), *Prefix);
		Script.ReplaceInline(TEXT("@ORIGIN@"), *Older.GetModuleName());
		Script.ReplaceInline(TEXT("@STATE@"), *Fixture.State());
		Script.ReplaceInline(TEXT("@VALUE@"), *FString::FromInt(Value));
		if (bFail)
		{
			Script += FString::Printf(TEXT(
				"%s['after_removal'] = False\n"
				"unreal.PythonScriptLibrary.remove_additional_paths('%s')\n"
				"%s['after_removal'] = True\n"), *Fixture.State(), *Fixture.GetTag(), *Fixture.State());
		}
		return TestTrue(TEXT("Startup script written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))));
	};

	TestTrue(TEXT("Additional path registered before content startup"), Python->GetAdditionalPathsInterface().AddAdditionalPath(Older.GetPythonDir(), OlderPathOwner));
	if (!TestTrue(TEXT("Shared project import written"), FFileHelper::SaveStringToFile(TEXT("value = 1\n"), *(Older.GetPythonDir() / Older.GetModuleName() + TEXT(".py")))))
	{
		return false;
	}
	AddExpectedError(TEXT("Cannot remove mount-managed Python path"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	IgnoreTracebackMarkerLines(*this);
	AddExpectedMessage(FString::Printf(TEXT("File \"%s\""), *(Older.GetPythonDir() / TEXT("init_unreal.py"))), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	AddExpectedMessage(FString::Printf(TEXT("unreal.PythonScriptLibrary.remove_additional_paths('%s')"), *Older.GetTag()), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	if (!WriteStartup(Older, 11, true) || !TestTrue(TEXT("Older mounted"), Older.Mount())
		|| !WriteStartup(Newer, 22, false) || !TestTrue(TEXT("Newer mounted"), Newer.Mount()))
	{
		return false;
	}

	TestFalse(TEXT("Uncaught removal error stopped the startup script"), EvalBool(*this, *Python, Older.StateEntry(TEXT("after_removal"))));
	TArray<FString> OwnedPaths;
	TestTrue(TEXT("ContentModule ownership was not removed"), Python->GetAdditionalPathsInterface().GetAdditionalPaths(OlderPathOwner, OwnedPaths));
	TestTrue(TEXT("Managed search path remains registered"), OwnedPaths.Contains(Older.GetPythonDir()));
	const FString OlderModuleName = EvalString(*this, *Python, Older.StateEntry(TEXT("module_name")));
	const FString NewerModuleName = EvalString(*this, *Python, Newer.StateEntry(TEXT("module_name")));
	TestEqual(TEXT("Older startup uses its content module name"), OlderModuleName, TEXT("_ue_content_init_") + Older.GetContentModuleName());
	TestEqual(TEXT("Newer startup uses its content module name"), NewerModuleName, TEXT("_ue_content_init_") + Newer.GetContentModuleName());
	TestNotEqual(TEXT("Each startup has its own module"), OlderModuleName, NewerModuleName);
	TestEqual(TEXT("Startup does not replace the console module name"), Eval(*this, *Python, TEXT("globals().get('__name__')")), ConsoleName);
	TestEqual(TEXT("Startup does not replace the console filename"), Eval(*this, *Python, TEXT("globals().get('__file__')")), ConsoleFile);
	TestEqual(TEXT("Last startup exports a bare callable"), EvalInt(*this, *Python, Prefix + TEXT("_read()")), 22);
	TestTrue(TEXT("Function aliases are exported"), EvalBool(*this, *Python, Prefix + TEXT("_alias is ") + Prefix + TEXT("_read")));
	TestEqual(TEXT("Explicit __all__ exports an underscore helper"), EvalInt(*this, *Python, TEXT("_") + Prefix + TEXT("_helper()")), 22);
	TestTrue(TEXT("The function belongs to the generated module"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s_read.__module__ == '%s'"), *Prefix, *NewerModuleName)));
	TestTrue(TEXT("Module metadata preserves the startup file"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s_read.__globals__['__file__'] == %s_read.__globals__['__spec__'].origin == r'%s'"),
			*Prefix, *Prefix, *(Newer.GetPythonDir() / TEXT("init_unreal.py")))));
	TestEqual(TEXT("Later startup does not replace earlier function globals"), EvalInt(*this, *Python,
		FString::Printf(TEXT("getattr(__import__('sys').modules['%s'], '%s_read')()"), *OlderModuleName, *Prefix)), 11);

	Exec(*this, *Python, FString::Printf(TEXT("%s_value = 42\n%s_reassigned = 99\n"), *Prefix, *Prefix));
	TestEqual(TEXT("Console assignments do not replace module globals"), EvalInt(*this, *Python, Prefix + TEXT("_read()")), 22);
	Exec(*this, *Python, FString::Printf(TEXT("vars(__import__('sys').modules['%s']).pop('%s_origin')\n"), *NewerModuleName, *Prefix));

	TestTrue(TEXT("Older content module unloaded without dismounting"), Python->UnloadPythonContentModule(Older.GetContentModuleName()));
	TestTrue(TEXT("First startup module is removed from sys.modules"), EvalBool(*this, *Python,
		Older.StateEntry(TEXT("module_name")) + TEXT(" not in __import__('sys').modules")));
	TestTrue(TEXT("First startup module was collected"), EvalBool(*this, *Python, Older.StateEntry(TEXT("module_ref")) + TEXT("() is None")));
	TestTrue(TEXT("First startup function was collected"), EvalBool(*this, *Python, Older.StateEntry(TEXT("function_ref")) + TEXT("() is None")));
	TestTrue(TEXT("First startup instance was collected"), EvalBool(*this, *Python, Older.StateEntry(TEXT("instance_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Shared export bookkeeping does not retain a purged project module"), EvalBool(*this, *Python, Older.StateEntry(TEXT("origin_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Physical-origin purge takes precedence over another console exporter"), EvalBool(*this, *Python,
		FString::Printf(TEXT("'%s_origin' not in globals()"), *Prefix)));
	TestEqual(TEXT("Older shutdown can still call its isolated function after a startup error"), EvalInt(*this, *Python, Older.StateEntry(TEXT("shutdown_value"))), 11);
	TestTrue(TEXT("Failed startup's shutdown runs before module removal"), EvalBool(*this, *Python, Older.StateEntry(TEXT("shutdown_registered"))));
	TestEqual(TEXT("Older unload preserves the newer function"), EvalInt(*this, *Python, Prefix + TEXT("_read()")), 22);
	TestEqual(TEXT("Equal objects retain the surviving exporter"), EvalInt(*this, *Python, Prefix + TEXT("_same")), 7);
	TestEqual(TEXT("User value survives the older unload"), EvalInt(*this, *Python, Prefix + TEXT("_value")), 42);
	TestEqual(TEXT("User function replacement survives the older unload"), EvalInt(*this, *Python, Prefix + TEXT("_reassigned")), 99);

	// Reload reverses the export order on the same pair, covering latest-exporter removal without a third fixture.
	if (!WriteStartup(Older, 33, false) || !TestTrue(TEXT("Older reloaded"), Python->LoadPythonContentModule(Older.GetContentModuleName())))
	{
		return false;
	}
	TestEqual(TEXT("Reload reuses the content module name"), EvalString(*this, *Python, Older.StateEntry(TEXT("module_name"))), OlderModuleName);
	TestEqual(TEXT("Reload exports the new function"), EvalInt(*this, *Python, Prefix + TEXT("_read()")), 33);
	TestEqual(TEXT("Reload does not replace the surviving startup's globals"), EvalInt(*this, *Python,
		FString::Printf(TEXT("getattr(__import__('sys').modules['%s'], '%s_read')()"), *NewerModuleName, *Prefix)), 22);
	Exec(*this, *Python, FString::Printf(TEXT("%s_value = 42\n%s_reassigned = 99\n"), *Prefix, *Prefix));
	Older.Unmount();
	TestTrue(TEXT("Reloaded startup module is removed from sys.modules"), EvalBool(*this, *Python,
		Older.StateEntry(TEXT("module_name")) + TEXT(" not in __import__('sys').modules")));
	TestTrue(TEXT("Reloaded module is collected while the other startup survives"), EvalBool(*this, *Python, Older.StateEntry(TEXT("module_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Reloaded function is collected while the other startup survives"), EvalBool(*this, *Python, Older.StateEntry(TEXT("function_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Reloaded instance is collected while the other startup survives"), EvalBool(*this, *Python, Older.StateEntry(TEXT("instance_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Unloading the latest exporter does not restore shadowed exports"), EvalBool(*this, *Python,
		FString::Printf(TEXT("'%s_read' not in globals()"), *Prefix)));
	TestEqual(TEXT("Equal objects survive until their last exporting generation unloads"), EvalInt(*this, *Python, Prefix + TEXT("_same")), 7);
	TestTrue(TEXT("Shared standard imports survive either unload order"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s_json is __import__('json') and %s_os is __import__('os')"), *Prefix, *Prefix)));
	Newer.Unmount();
	TestEqual(TEXT("Unload preserves the console module name"), Eval(*this, *Python, TEXT("globals().get('__name__')")), ConsoleName);
	TestEqual(TEXT("Unload preserves the console filename"), Eval(*this, *Python, TEXT("globals().get('__file__')")), ConsoleFile);
	TestTrue(TEXT("Both generated modules were collected"), EvalBool(*this, *Python,
		Older.StateEntry(TEXT("module_ref")) + TEXT("() is None and ") + Newer.StateEntry(TEXT("module_ref")) + TEXT("() is None")));
	TestTrue(TEXT("Both functions were collected"), EvalBool(*this, *Python,
		Older.StateEntry(TEXT("function_ref")) + TEXT("() is None and ") + Newer.StateEntry(TEXT("function_ref")) + TEXT("() is None")));
	TestEqual(TEXT("Reloaded shutdown can still call its isolated function"), EvalInt(*this, *Python, Older.StateEntry(TEXT("shutdown_value"))), 33);
	TestEqual(TEXT("Newer shutdown can still call its isolated function"), EvalInt(*this, *Python, Newer.StateEntry(TEXT("shutdown_value"))), 22);
	TestTrue(TEXT("Shutdown callbacks run before module removal"), EvalBool(*this, *Python,
		Older.StateEntry(TEXT("shutdown_registered")) + TEXT(" and ") + Newer.StateEntry(TEXT("shutdown_registered"))));
	TestTrue(TEXT("Explicit underscore exports are removed on unload"), EvalBool(*this, *Python,
		FString::Printf(TEXT("'_%s_helper' not in globals()"), *Prefix)));
	TestTrue(TEXT("All unchanged startup exports were removed"), EvalBool(*this, *Python,
		FString::Printf(TEXT("not any(key.startswith('%s') and key not in ('%s_value', '%s_reassigned', '%s_external') for key in globals())"), *Prefix, *Prefix, *Prefix, *Prefix)));
	TestTrue(TEXT("A pre-existing identical console import survives all exporters"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s_external is __import__('json')"), *Prefix)));
	TestEqual(TEXT("User replacement of a value survives both unloads"), EvalInt(*this, *Python, Prefix + TEXT("_value")), 42);
	TestEqual(TEXT("User replacement of a function survives both unloads"), EvalInt(*this, *Python, Prefix + TEXT("_reassigned")), 99);
	TestTrue(TEXT("The injected unreal binding is not owned by startup"), EvalBool(*this, *Python, TEXT("unreal is __import__('unreal')")));

	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleCallbackOwnership(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	FCallbackOwnershipFixture Fixture;
	const FString State = Fixture.Origin.State();
	const FString OriginFilename = Fixture.Origin.GetPythonDir() / TEXT("init_unreal.py");
	const FString OtherFilename = Fixture.Other.GetPythonDir() / TEXT("init_unreal.py");
	const FString UnownedFilename = FPaths::GetPath(Fixture.Origin.GetPythonDir()) / TEXT("unowned.py");
	const FString RegisterName = Fixture.Origin.GetTag() + TEXT("_register");
	const TCHAR* Cases[] = {
		TEXT("AfterStartup"), TEXT("MissingGlobalsFilename"), TEXT("DuringOtherStartup"),
		TEXT("UnownedFileDuringStartup"), TEXT("SyntheticGlobals"), TEXT("SyntheticActiveModule")
	};
	const FString RegistrationScript = FString::Printf(TEXT(
		"def %s(label, all_state=%s):\n"
		"    import unreal\n"
		"    state = all_state['cases'][label]\n"
		"    state['file_at_registration'] = globals().get('__file__')\n"
		"    def tick(delta):\n"
		"        state['ticks'] += 1\n"
		"        return True\n"
		"    def shutdown():\n"
		"        state['shutdown'] += 1\n"
		"    ticker = unreal.register_ticker_callback(tick)\n"
		"    all_state['tickers'].append(ticker)\n"
		"    shutdown_handle = unreal.register_python_shutdown_callback(shutdown)\n"
		"    all_state['shutdown_handles'].append(shutdown_handle)\n"
		"    state['registrations'] += 1\n"), *RegisterName, *State);
	const FString OriginScript = FString::Printf(TEXT(
		"%s = {'tickers': [], 'shutdown_handles': [], 'cases': {}}\n"), *State)
		+ RegistrationScript + FString::Printf(TEXT("%s['register'] = %s\ndel %s\n"), *State, *RegisterName, *RegisterName);
	if (!TestTrue(TEXT("Origin startup script written"), FFileHelper::SaveStringToFile(OriginScript, *OriginFilename))
		|| !TestTrue(TEXT("Unowned script written"), FFileHelper::SaveStringToFile(RegistrationScript, *UnownedFilename))
		|| !TestTrue(TEXT("Origin mounted"), Fixture.Origin.Mount())
		|| !TestTrue(TEXT("Startup-defined function retained"), EvalBool(*this, *Python, FString::Printf(TEXT("callable(%s['register'])"), *State))))
	{
		return false;
	}
	TestTrue(TEXT("Startup function retains its source filename"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s['register'].__code__.co_filename == r'%s'"), *State, *OriginFilename)));
	TestTrue(TEXT("Startup globals retain their filename"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s['register'].__globals__['__file__'] == r'%s'"), *State, *OriginFilename)));
	TestNull(TEXT("Real file is outside all content module Python directories"), FPythonScriptPlugin::Get()->FindContentModuleForFilename(UnownedFilename));
	for (const TCHAR* Case : Cases)
	{
		if (!Exec(*this, *Python, FString::Printf(TEXT(
			"%s['cases']['%s'] = {'ticks': 0, 'shutdown': 0, 'registrations': 0}\n"), *State, Case)))
		{
			return false;
		}
	}

	// Each synthetic function needs its own globals so filename mutations cannot alter another route.
	const FString OtherScript = FString::Printf(TEXT(
		"%s['register']('DuringOtherStartup')\n"
		"with open(r'%s') as source:\n"
		"    registration_source = source.read()\n"
		"exec(compile(registration_source, r'%s', 'exec'), globals())\n"
		"%s('UnownedFileDuringStartup')\n"
		"del %s\n"
		"for label, namespace in (('SyntheticGlobals', {'__file__': r'%s'}), ('SyntheticActiveModule', {})):\n"
		"    exec(compile(registration_source, '<string>', 'exec'), namespace)\n"
		"    namespace['%s'](label)\n"
		"del label, namespace, registration_source\n"),
		*State, *UnownedFilename, *UnownedFilename, *RegisterName, *RegisterName, *OriginFilename, *RegisterName);
	if (!TestTrue(TEXT("Other startup script written"), FFileHelper::SaveStringToFile(OtherScript, *OtherFilename))
		|| !TestTrue(TEXT("Other mounted"), Fixture.Other.Mount()))
	{
		return false;
	}
	if (!Exec(*this, *Python, FString::Printf(TEXT(
		"%s['register']('AfterStartup')\n"
		"def register_without_globals_filename():\n"
		"    import types\n"
		"    original = %s['register']\n"
		"    namespace = dict(original.__globals__)\n"
		"    namespace.pop('__file__', None)\n"
		"    register = types.FunctionType(original.__code__, namespace, argdefs=original.__defaults__)\n"
		"    register('MissingGlobalsFilename')\n"
		"register_without_globals_filename()\n"
		"del register_without_globals_filename\n"), *State, *State)))
	{
		return false;
	}
	// The console has no inferred owner: these registrations must use the explicit module.
	if (!Exec(*this, *Python, FString::Printf(TEXT(
		"def register_explicit_callbacks(state=%s):\n"
		"    import unreal\n"
		"    state.update(kept_cb=0, dropped_cb=0)\n"
		"    state['kept_handle'] = unreal.register_python_shutdown_callback(lambda: state.__setitem__('kept_cb', state['kept_cb'] + 1), content_module='%s')\n"
		"    state['shutdown_handles'].append(state['kept_handle'])\n"
		"    dropped = unreal.register_python_shutdown_callback(lambda: state.__setitem__('dropped_cb', state['dropped_cb'] + 1), content_module='%s')\n"
		"    unreal.unregister_python_shutdown_callback(dropped)\n"
		"register_explicit_callbacks()\n"
		"del register_explicit_callbacks\n"), *State, *Fixture.Origin.GetContentModuleName(), *Fixture.Origin.GetContentModuleName())))
	{
		return false;
	}
	for (const TCHAR* Case : Cases)
	{
		PushContext(Case);
		const FString CaseState = FString::Printf(TEXT("%s['cases']['%s']"), *State, Case);
		const bool bMissingFilename = FCString::Strcmp(Case, TEXT("MissingGlobalsFilename")) == 0 || FCString::Strcmp(Case, TEXT("SyntheticActiveModule")) == 0;
		const FString ExpectedFilename = FCString::Strcmp(Case, TEXT("UnownedFileDuringStartup")) == 0 ? OtherFilename : OriginFilename;
		TestTrue(TEXT("Registration observes the expected globals filename"), EvalBool(*this, *Python,
			CaseState + TEXT("['file_at_registration'] == ") + (bMissingFilename ? FString(TEXT("None")) : FString::Printf(TEXT("r'%s'"), *ExpectedFilename))));
		TestEqual(TEXT("One ticker and shutdown callback registered"), EvalInt(*this, *Python, CaseState + TEXT("['registrations']")), 1);
		PopContext();
	}
	TestEqual(TEXT("Every route registered one ticker"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['tickers'])"), *State)), int32(UE_ARRAY_COUNT(Cases)));
	TestEqual(TEXT("Every route and the explicit owner registered a shutdown callback"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['shutdown_handles'])"), *State)), int32(UE_ARRAY_COUNT(Cases)) + 1);

	PyCore::TickTickerCallbacks(0.0f);
	for (const TCHAR* Case : Cases)
	{
		TestTrue(FString::Printf(TEXT("%s ticker runs before unload"), Case), EvalInt(*this, *Python, FString::Printf(TEXT("%s['cases']['%s']['ticks']"), *State, Case)) > 0);
	}
	Fixture.Other.Unmount();
	for (const TCHAR* Case : Cases)
	{
		const bool bOwnedByOther = FCString::Strcmp(Case, TEXT("SyntheticActiveModule")) == 0;
		const FString CaseState = FString::Printf(TEXT("%s['cases']['%s']"), *State, Case);
		TestEqual(FString::Printf(TEXT("%s shutdown after Other unload"), Case), EvalInt(*this, *Python, CaseState + TEXT("['shutdown']")), bOwnedByOther ? 1 : 0);
		Exec(*this, *Python, CaseState + TEXT("['ticks_before'] = ") + CaseState + TEXT("['ticks']"));
	}
	PyCore::TickTickerCallbacks(0.0f);
	for (const TCHAR* Case : Cases)
	{
		const bool bOwnedByOther = FCString::Strcmp(Case, TEXT("SyntheticActiveModule")) == 0;
		const FString CaseState = FString::Printf(TEXT("%s['cases']['%s']"), *State, Case);
		TestTrue(FString::Printf(TEXT("%s ticker lifetime after Other unload"), Case), EvalBool(*this, *Python,
			CaseState + TEXT("['ticks']") + (bOwnedByOther ? TEXT(" == ") : TEXT(" > ")) + CaseState + TEXT("['ticks_before']")));
	}
	Fixture.Origin.Unmount();
	for (const TCHAR* Case : Cases)
	{
		const bool bUnowned = FCString::Strcmp(Case, TEXT("UnownedFileDuringStartup")) == 0;
		const FString CaseState = FString::Printf(TEXT("%s['cases']['%s']"), *State, Case);
		TestEqual(FString::Printf(TEXT("%s shutdown runs once only for owned code"), Case), EvalInt(*this, *Python, CaseState + TEXT("['shutdown']")), bUnowned ? 0 : 1);
		Exec(*this, *Python, CaseState + TEXT("['ticks_before'] = ") + CaseState + TEXT("['ticks']"));
	}
	PyCore::TickTickerCallbacks(0.0f);
	for (const TCHAR* Case : Cases)
	{
		const bool bUnowned = FCString::Strcmp(Case, TEXT("UnownedFileDuringStartup")) == 0;
		const FString CaseState = FString::Printf(TEXT("%s['cases']['%s']"), *State, Case);
		TestTrue(FString::Printf(TEXT("%s ticker lifetime after Origin unload"), Case), EvalBool(*this, *Python,
			CaseState + TEXT("['ticks']") + (bUnowned ? TEXT(" > ") : TEXT(" == ")) + CaseState + TEXT("['ticks_before']")));
		TestEqual(FString::Printf(TEXT("%s shutdown was not invoked again"), Case), EvalInt(*this, *Python, CaseState + TEXT("['shutdown']")), bUnowned ? 0 : 1);
	}
	TestEqual(TEXT("Callback registered on behalf of the content module ran at that content module's unload"), EvalInt(*this, *Python, State + TEXT("['kept_cb']")), 1);
	TestEqual(TEXT("Callback unregistered before the unload never ran"), EvalInt(*this, *Python, State + TEXT("['dropped_cb']")), 0);
	Exec(*this, *Python, FString::Printf(TEXT("__import__('unreal').unregister_python_shutdown_callback(%s['kept_handle'])"), *State));
	return true;
}


bool FPythonContentModuleLifecycleTestBase::RunContentModuleDualCallback(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	FContentModuleFixture First(TEXT("DualFirst"));
	FContentModuleFixture Second(TEXT("DualSecond"));
	FContentModuleFixture* Fixtures[] = { &First, &Second };
	if (!WriteDualCallbackScripts(*this, First, Second) || !WriteDualCallbackScripts(*this, Second, First))
	{
		return false;
	}
	AddExpectedError(TEXT("RuntimeError: dual callback fixture failure"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2, false);
	IgnoreTracebackMarkerLines(*this);
	AddExpectedMessage(TEXT("raise RuntimeError('dual callback fixture failure')"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 2, false);
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		AddExpectedMessage(FString::Printf(TEXT("%s.py\", line"), *Fixture->GetModuleName()), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		Fixture->Mount();
	}
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		const FContentModuleFixture& Other = Fixture == &First ? Second : First;
		Exec(*this, *Python, FString::Printf(TEXT(
			"import unreal, %s\n"
			"state = %s\n"
			"for content_module, label in (('%s', 'dual'), ('%s', 'same'), (None, 'none'), ('', 'empty'), (None, 'implicit'), ('%s', 'dropped')):\n"
			"    %s.register_dual(content_module, label)\n"
			"unreal.unregister_python_shutdown_callback(state['dual_handles']['dropped'])\n"
			"%s.register_dual('%s', 'raises', True)\n"
			"state['global_calls'] = 0\n"
			"state['global_handles'] = [unreal.register_python_shutdown_callback(lambda state=state: state.__setitem__('global_calls', state['global_calls'] + 1), **kwargs) for kwargs in ({}, {'content_module': None}, {'content_module': ''})]\n"),
			*Fixture->GetModuleName(), *Fixture->State(), *Other.GetContentModuleName(), *Fixture->GetContentModuleName(), *Other.GetContentModuleName(),
			*Fixture->GetModuleName(), *Fixture->GetModuleName(), *Other.GetContentModuleName()));
		TestTrue(TEXT("Unregister releases the callable immediately"), EvalBool(*this, *Python, Fixture->StateEntry(TEXT("dual_refs")) + TEXT("['dropped']() is None")));
	}
	ON_SCOPE_EXIT
	{
		for (const FContentModuleFixture* Fixture : Fixtures)
		{
			Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['global_handles']:\n    __import__('unreal').unregister_python_shutdown_callback(handle)\n"), *Fixture->State()));
		}
	};

	bool bCheckedClosingAdditional = false;
	const FDelegateHandle Listener = Python->OnPythonContentModuleUnloading().AddLambda([this, Python, &First, &Second, &bCheckedClosingAdditional](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == First.GetContentModuleName())
		{
			bCheckedClosingAdditional = true;
			Exec(*this, *Python, FString::Printf(TEXT(
				"import %s\n"
				"state = %s\n"
				"try:\n"
				"    %s.register_dual('%s', 'rejected')\n"
				"except RuntimeError as error:\n"
				"    state['rejection'] = str(error)\n"
				"%s.register_dual(None, 'guard_none')\n"),
				*Second.GetModuleName(), *Second.State(), *Second.GetModuleName(), *First.GetContentModuleName(), *Second.GetModuleName()));
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(Listener);
	};
	// Reciprocal registrations cover both ownership directions on each unload.
	TestTrue(TEXT("First dependency unloads"), Python->UnloadPythonContentModule(First.GetContentModuleName()));
	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		TestEqual(TEXT("Either dependency invokes the callback"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("dual_calls")) + TEXT(".count('dual')")), 1);
	}
	TestEqual(TEXT("Other registrations still depend only on the registering content module"), Eval(*this, *Python, Second.StateEntry(TEXT("dual_calls"))), FString(TEXT("['raises', 'dual']")));
	TestTrue(TEXT("Closing additional dependency was checked"), bCheckedClosingAdditional);
	TestTrue(TEXT("Rejection names the additional content module, not the live registering content module"), EvalBool(*this, *Python,
		FString::Printf(TEXT("'%s' in %s.get('rejection', '')"), *First.GetContentModuleName(), *Second.State())));
	TestTrue(TEXT("Rejected callback has no owned reference or handle"), EvalBool(*this, *Python,
		FString::Printf(TEXT("%s['dual_refs']['rejected']() is None and 'rejected' not in %s['dual_handles']"), *Second.State(), *Second.State())));
	TestTrue(TEXT("Second dependency unloads"), Python->UnloadPythonContentModule(Second.GetContentModuleName()));
	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		const bool bCheckedGuard = Fixture == &Second;
		TestEqual(TEXT("Every retained registration runs exactly once, even after an exception"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s)"), *Fixture->StateEntry(TEXT("dual_calls")))), bCheckedGuard ? 7 : 6);
		const TCHAR* ExpectedLabels = bCheckedGuard
			? TEXT("['dual', 'empty', 'guard_none', 'implicit', 'none', 'raises', 'same']")
			: TEXT("['dual', 'empty', 'implicit', 'none', 'raises', 'same']");
		TestTrue(TEXT("Each label runs once and the removed or rejected callbacks never run"), EvalBool(*this, *Python, FString::Printf(TEXT("sorted(%s) == %s"), *Fixture->StateEntry(TEXT("dual_calls")), ExpectedLabels)));
		TestEqual(TEXT("Both callbacks saw both content modules' modules and types"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_resources"))), FString(TEXT("[True, True]")));
		TestTrue(TEXT("Consumed and removed registrations release all callables"), EvalBool(*this, *Python, FString::Printf(TEXT("all(ref() is None for ref in %s.values())"), *Fixture->StateEntry(TEXT("dual_refs")))));
		TestEqual(TEXT("No-content module registrations still wait for shutdown"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("global_calls"))), 0);
		Exec(*this, *Python, FString::Printf(TEXT("for handle in %s.values():\n    __import__('unreal').unregister_python_shutdown_callback(handle)\n"), *Fixture->StateEntry(TEXT("dual_handles"))));
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleDualCallbackReentrancy(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FPythonScriptPlugin* Implementation = FPythonScriptPlugin::Get();
	const bool bDismount = Parameters == TEXT("Dismount");
	const bool bFromDelegate = Parameters == TEXT("Delegate");
	// The callback route covers type lifetime; the other routes only need module and callback lifetime canaries.
	const bool bWithTypes = !bDismount && !bFromDelegate;
	FContentModuleFixture Registering(TEXT("NestedRegistering"));
	FContentModuleFixture Additional(TEXT("NestedAdditional"));
	if (!WriteDualCallbackScripts(*this, Registering, Additional, bWithTypes) || !WriteDualCallbackScripts(*this, Additional, Registering, bWithTypes))
	{
		return false;
	}
	Additional.Mount();
	Registering.Mount();
	// Each unload is registering-first for one callback and additional-first for the reciprocal callback.
	FContentModuleFixture* Fixtures[] = { &Registering, &Additional };
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		const FContentModuleFixture& Other = Fixture == &Registering ? Additional : Registering;
		Exec(*this, *Python, FString::Printf(TEXT("import %s\n%s.register_dual('%s', 'dual')\n"), *Fixture->GetModuleName(), *Fixture->GetModuleName(), *Other.GetContentModuleName()));
	}
	const FString FirstContentModuleName = Registering.GetContentModuleName();
	const FString SecondContentModuleName = Additional.GetContentModuleName();
	const FString NativeName = TEXT("_") + Registering.GetTag();
	int32 NestedRequests = 0;
	FNativeContentModuleTestCallback Native;
	Native.Callback = [this, Python, Implementation, &SecondContentModuleName, &Registering, &Additional, &NestedRequests, bDismount, bWithTypes]()
	{
		++NestedRequests;
		if (bDismount)
		{
			Additional.Unmount();
		}
		else
		{
			TestFalse(TEXT("Nested dependency unload is deferred"), Python->UnloadPythonContentModule(SecondContentModuleName));
		}
		TestTrue(TEXT("Deferred dependency rejects new registrations"), Implementation->IsPythonContentModuleUnloading(SecondContentModuleName));
		Exec(*this, *Python, FString::Printf(TEXT(
			"import unreal\n"
			"state = %s\n"
			"state['pending_rejected'] = False\n"
			"try:\n"
			"    state['pending_handle'] = unreal.register_python_shutdown_callback(lambda: None, content_module='%s')\n"
			"except RuntimeError:\n"
			"    state['pending_rejected'] = True\n"), *Registering.State(), *SecondContentModuleName));
		TestTrue(TEXT("Registration API rejects the deferred dependency"), EvalBool(*this, *Python, Registering.StateEntry(TEXT("pending_rejected"))));
		Implementation->NextDeferredContentModuleCheckTime = 0.0;
		Implementation->ProcessDeferredContentModuleUnloads();
		for (const FContentModuleFixture* Fixture : { &Registering, &Additional })
		{
			TestTrue(TEXT("Original module survives reentrant deferred processing"), EvalBool(*this, *Python,
				FString::Printf(TEXT("__import__('sys').modules.get('%s').state is %s"), *Fixture->GetModuleName(), *Fixture->State())));
			if (bWithTypes)
			{
				TestNotNull(TEXT("Types survive reentrant deferred processing"), FindObject<UClass>(nullptr, *Fixture->GeneratedTypePath(TEXT("Object"))));
			}
		}
	};
	if (!TestTrue(TEXT("Native unload probe installed"), InstallNativeContentModuleTestCallback(NativeName, Native)))
	{
		return false;
	}
	FDelegateHandle Listener;
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(Listener);
		// Cancel the Python registration before Native expires, even if teardown remains deferred.
		Exec(*this, *Python, FString::Printf(TEXT(
			"handle = __import__('builtins').__dict__.pop('%s_handle', None)\n"
			"if handle is not None:\n"
			"    __import__('unreal').unregister_python_shutdown_callback(handle)\n"
			"del handle\n"), *NativeName));
		RemoveNativeContentModuleTestCallback(NativeName);
		Implementation->NextDeferredContentModuleCheckTime = 0.0;
		Implementation->ProcessDeferredContentModuleUnloads();
	};
	if (!bFromDelegate)
	{
		// This runs after the dual callback has moved out of the ledger into the execution snapshot.
		Exec(*this, *Python, FString::Printf(TEXT("__import__('builtins').%s_handle = __import__('unreal').register_python_shutdown_callback(__import__('builtins').%s, content_module='%s')\n"), *NativeName, *NativeName, *FirstContentModuleName));
	}
	else
	{
		Listener = Python->OnPythonContentModuleUnloading().AddLambda([&FirstContentModuleName, &Native](const FPythonContentModuleInfo& ContentModule)
		{
			if (ContentModule.Name == FirstContentModuleName)
			{
				Native.Callback();
			}
		});
	}
	TestTrue(TEXT("Outer dependency unloads immediately"), Python->UnloadPythonContentModule(FirstContentModuleName));
	TestEqual(TEXT("Nested unload was requested once"), NestedRequests, 1);
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		TestEqual(TEXT("Pending callback used both live dependencies"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_resources"))), FString(TEXT("[True]")));
		TestEqual(TEXT("Pending callback ran once"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_calls"))), FString(TEXT("['dual']")));
	}
	Implementation->NextDeferredContentModuleCheckTime = 0.0;
	Implementation->ProcessDeferredContentModuleUnloads();
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		TestTrue(TEXT("Module is eventually purged"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' not in __import__('sys').modules"), *Fixture->GetModuleName())));
		if (bWithTypes)
		{
			TestNull(TEXT("Types are eventually purged"), FindObject<UClass>(nullptr, *Fixture->GeneratedTypePath(TEXT("Object"))));
		}
		TestEqual(TEXT("Deferred unload does not retry the consumed callback"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_calls"))), FString(TEXT("['dual']")));
		TestTrue(TEXT("Consumed callback releases its callable"), EvalBool(*this, *Python, Fixture->StateEntry(TEXT("dual_refs")) + TEXT("['dual']() is None")));
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleBatchUnload(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	// The explicit batch also covers dependent classes; the survivor must remain untouched.
	FContentModuleFixture FirstFixture(TEXT("F"));
	FirstFixture.WriteScripts(EFixtureResources::TypesAndCallbacks);
	FContentModuleEventRecorder FirstRecorder(*Python, FirstFixture);
	FContentModuleFixture SecondFixture(TEXT("G"));
	SecondFixture.WriteScripts(EFixtureResources::TypesAndCallbacks, &FirstFixture);
	FContentModuleEventRecorder SecondRecorder(*Python, SecondFixture);
	FContentModuleFixture SurvivorFixture(TEXT("H"));
	SurvivorFixture.WriteScripts(EFixtureResources::TypesAndCallbacks);
	FContentModuleEventRecorder SurvivorRecorder(*Python, SurvivorFixture);

	TestTrue(TEXT("First fixture mounted"), FirstFixture.Mount());
	TestTrue(TEXT("Survivor fixture mounted"), SurvivorFixture.Mount());
	TestTrue(TEXT("Second fixture mounted"), SecondFixture.Mount());
	CheckFixtureLoaded(*this, *Python, FirstFixture, FirstRecorder);
	CheckFixtureLoaded(*this, *Python, SecondFixture, SecondRecorder);
	CheckFixtureLoaded(*this, *Python, SurvivorFixture, SurvivorRecorder);

	TWeakObjectPtr<UClass> WeakFirstClass = FindObject<UClass>(nullptr, *FirstFixture.GeneratedTypePath(TEXT("Object")));
	TWeakObjectPtr<UClass> WeakSecondClass = FindObject<UClass>(nullptr, *SecondFixture.GeneratedTypePath(TEXT("Object")));
	TWeakObjectPtr<UClass> WeakSurvivorClass = FindObject<UClass>(nullptr, *SurvivorFixture.GeneratedTypePath(TEXT("Object")));
	if (!TestTrue(TEXT("Base class generated"), WeakFirstClass.IsValid()) || !TestTrue(TEXT("Derived class generated"), WeakSecondClass.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Derived class really derives from the other content module's class"), WeakSecondClass->GetSuperClass(), WeakFirstClass.Get());

	FPythonScriptPlugin* PythonImplementation = FPythonScriptPlugin::Get();
	TArray<FString> ExpectedSurvivorNames;
	for (const FPythonScriptPlugin::FPythonContentModule& ContentModule : PythonImplementation->PythonContentModules)
	{
		if (ContentModule.Info.Name != FirstFixture.GetContentModuleName() && ContentModule.Info.Name != SecondFixture.GetContentModuleName())
		{
			ExpectedSurvivorNames.Add(ContentModule.Info.Name);
		}
	}
	TArray<FString> UnloadingNames;
	bool bCallbackRan = false;
	const FDelegateHandle Handle = Python->OnPythonContentModuleUnloading().AddLambda([this, Python, PythonImplementation, &FirstFixture, &SecondFixture, &ExpectedSurvivorNames, &UnloadingNames, &bCallbackRan](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == FirstFixture.GetContentModuleName() || ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			UnloadingNames.Add(ContentModule.Name);
			TArray<FString> SurvivorNames;
			for (int32 Index = 0; Index < PythonImplementation->PythonContentModules.Num(); ++Index)
			{
				const FString& Name = PythonImplementation->PythonContentModules[Index].Info.Name;
				SurvivorNames.Add(Name);
				TestEqual(TEXT("Survivor lookup matches its compacted position before callbacks"), PythonImplementation->FindPythonContentModuleIndex(Name), Index);
			}
			TestTrue(TEXT("Batch detachment preserves survivor order"), SurvivorNames == ExpectedSurvivorNames);
			TestEqual(TEXT("Detached modules have no live index entries"), PythonImplementation->PythonContentModuleIndices.Num(), SurvivorNames.Num());
		}
		if (ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			bCallbackRan = true;
			TestFalse(TEXT("A content module in the active batch cannot unload recursively"), Python->UnloadPythonContentModule(FirstFixture.GetContentModuleName()));
			TestFalse(TEXT("A content module cannot reload before its purge completes"), Python->LoadPythonContentModule(SecondFixture.GetContentModuleName()));
			TestTrue(TEXT("First content module's module remains available to second content module's callbacks"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *FirstFixture.GetModuleName())));
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(Handle);
	};

	const FString ContentModuleNames[] = { SecondFixture.GetContentModuleName(), FirstFixture.GetContentModuleName(), SecondFixture.GetContentModuleName() };
	{
		FLogPythonLineCounter CrossContentModuleWarnings(TEXT("derives from"));
		FLogPythonLineCounter ImplicitUnloadWarnings(TEXT("is also being unloaded because its generated classes depend on"));
		TestEqual(TEXT("Duplicate names still unload exactly two content modules"), Python->UnloadPythonContentModules(ContentModuleNames), 2);
		TestEqual(TEXT("No cross-content module subclass warning when the subclass unloads with its base"), CrossContentModuleWarnings.GetCount(), 0);
		TestEqual(TEXT("No implicit unload warning for an explicit batch"), ImplicitUnloadWarnings.GetCount(), 0);
	}

	const TArray<FString> ExpectedUnloadingNames = { SecondFixture.GetContentModuleName(), FirstFixture.GetContentModuleName() };
	TestTrue(TEXT("Batch callbacks retain request order, independent of registry order"), UnloadingNames == ExpectedUnloadingNames);
	TestTrue(TEXT("Reentrant batch listener ran"), bCallbackRan);
	Python->OnPythonContentModuleUnloading().Remove(Handle);
	CheckFixtureUnloaded(*this, *Python, FirstFixture, FirstRecorder);
	CheckFixtureUnloaded(*this, *Python, SecondFixture, SecondRecorder);
	TestFalse(TEXT("First content module's generated class canary is stale"), WeakFirstClass.IsValid());
	TestFalse(TEXT("Second content module's generated class canary is stale"), WeakSecondClass.IsValid());

	// Every content module's callbacks run before any content module's modules go, so each one could still see the other's module
	TestTrue(TEXT("First content module's teardown callback ran while the second content module's module was still importable"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in %s"), *SecondFixture.GetModuleName(), *FirstFixture.StateEntry(TEXT("torn_down_saw_modules")))));
	TestTrue(TEXT("Second content module's teardown callback ran while the first content module's module was still importable"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in %s"), *FirstFixture.GetModuleName(), *SecondFixture.StateEntry(TEXT("torn_down_saw_modules")))));

	TestEqual(TEXT("Survivor was never told it was unloading"), SurvivorRecorder.UnloadingCount, 0);
	TestEqual(TEXT("Survivor's teardown callback did not run"), EvalInt(*this, *Python, SurvivorFixture.StateEntry(TEXT("torn_down"))), 0);
	TestTrue(TEXT("Survivor's generated class is still alive"), WeakSurvivorClass.IsValid());
	TestTrue(TEXT("Survivor's module is still importable"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *SurvivorFixture.GetModuleName())));
	{
		TArray<FPythonContentModuleInfo> ContentModules;
		Python->GetPythonContentModules(ContentModules);
		TestTrue(TEXT("Survivor is still listed as loaded"), ContentModules.ContainsByPredicate([&SurvivorFixture](const FPythonContentModuleInfo& InContentModule) { return InContentModule.Name == SurvivorFixture.GetContentModuleName(); }));
	}

	TestEqual(TEXT("Unloading content modules that are no longer loaded is a no-op"), Python->UnloadPythonContentModules(ContentModuleNames), 0);

	// Reload before another tick to verify that removed delegates retain no Python references.
	TestTrue(TEXT("Base fixture reloaded"), Python->LoadPythonContentModule(FirstFixture.GetContentModuleName()));
	TestTrue(TEXT("Derived fixture reloaded"), Python->LoadPythonContentModule(SecondFixture.GetContentModuleName()));
	TestEqual(TEXT("Base loaded delegate fired on both generations"), FirstRecorder.LoadedCount, 2);
	TestEqual(TEXT("Derived loaded delegate fired on both generations"), SecondRecorder.LoadedCount, 2);
	for (const FContentModuleFixture* Fixture : { &FirstFixture, &SecondFixture })
	{
		TestEqual(TEXT("Startup ran once in the new generation"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("init_ran"))), 1);
#if WITH_EDITOR
		if (UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools"))
		{
			TestNotNull(TEXT("Menu section recreated on reload"), ToolsMenu->FindSection(*(Fixture->GetTag() + TEXT("Section"))));
		}
#endif	// WITH_EDITOR
	}
	WeakFirstClass = FindObject<UClass>(nullptr, *FirstFixture.GeneratedTypePath(TEXT("Object")));
	WeakSecondClass = FindObject<UClass>(nullptr, *SecondFixture.GeneratedTypePath(TEXT("Object")));
	if (!TestTrue(TEXT("Base class recreated"), WeakFirstClass.IsValid()) || !TestTrue(TEXT("Derived class recreated"), WeakSecondClass.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Reloaded derived class still depends on the base"), WeakSecondClass->GetSuperClass(), WeakFirstClass.Get());
	AddExpectedError(TEXT("is also being unloaded because its generated classes depend on"), EAutomationExpectedErrorFlags::Contains, 1);
	FirstFixture.Unmount();
	TestFalse(TEXT("Base class purged"), WeakFirstClass.IsValid());
	TestFalse(TEXT("Derived class purged along with its base"), WeakSecondClass.IsValid());
	TestEqual(TEXT("Derived content module teardown ran with its base"), EvalInt(*this, *Python, SecondFixture.StateEntry(TEXT("torn_down"))), 1);
	TestFalse(TEXT("Derived Python module removed"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *SecondFixture.GetModuleName())));
	TestFalse(TEXT("Derived content module already unregistered"), Python->UnloadPythonContentModule(SecondFixture.GetContentModuleName()));
	SecondFixture.Unmount();
	TestEqual(TEXT("Unmounting does not repeat derived content module teardown"), EvalInt(*this, *Python, SecondFixture.StateEntry(TEXT("torn_down"))), 1);
	TestEqual(TEXT("Both generations broadcast base unloading"), FirstRecorder.UnloadingCount, 2);
	TestEqual(TEXT("Both generations broadcast derived unloading"), SecondRecorder.UnloadingCount, 2);
	TestEqual(TEXT("Implicit dependency teardown also spares the survivor"), SurvivorRecorder.UnloadingCount, 0);
	TestTrue(TEXT("Survivor's generated class survives both batches"), WeakSurvivorClass.IsValid());
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleResources(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	FContentModuleFixture Fixture(TEXT("Resources"));
	Fixture.WriteScripts(EFixtureResources::FullLifecycle);
	const FString SitePackagesPath = Fixture.GetPythonDir() / PyUtil::GetSitePackageSubdirs()[0];
	TestTrue(TEXT("Fixture site-packages directory created"), IFileManager::Get().MakeDirectory(*SitePackagesPath, true));
	const FString CachedModuleName = TEXT("unreal_") + Fixture.GetModuleName();
	TestTrue(TEXT("Fixture cache canary written"), FFileHelper::SaveStringToFile(TEXT("# Module cache canary\n"), *(Fixture.GetPythonDir() / CachedModuleName + TEXT(".py"))));
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	TestTrue(TEXT("Fixture mounted"), Fixture.Mount());
	CheckFixtureLoaded(*this, *Python, Fixture, Recorder);
	TWeakObjectPtr<UClass> WeakClass = FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object")));
	TWeakObjectPtr<UObject> WeakHeldObject = FindObject<UObject>(nullptr, *EvalString(*this, *Python, Fixture.StateEntry(TEXT("held_object_path"))));
	TestTrue(TEXT("Held object canary found"), WeakHeldObject.IsValid());
	const FString UnresolvedClassPath = EvalString(*this, *Python, Fixture.StateEntry(TEXT("unresolved_class_path")));
	TestTrue(FString::Printf(TEXT("Type from an unresolvable file was placed under the loading content module: %s"), *UnresolvedClassPath), UnresolvedClassPath.StartsWith(Fixture.GetPackageRoot() / TEXT("_UnresolvedTypes/")));
	TWeakObjectPtr<UClass> WeakUnresolvedClass = FindObject<UClass>(nullptr, *UnresolvedClassPath);
	TestTrue(TEXT("Unresolved class found"), WeakUnresolvedClass.IsValid());
	const FString OtherUnresolvedClassPath = EvalString(*this, *Python, Fixture.StateEntry(TEXT("other_unresolved_class_path")));
	TWeakObjectPtr<UClass> WeakOtherUnresolvedClass = FindObject<UClass>(nullptr, *OtherUnresolvedClassPath);
	TestTrue(TEXT("Second unresolved class found"), WeakOtherUnresolvedClass.IsValid());
	TestNotEqual(TEXT("Same-named types from different unmappable files stay distinct"), UnresolvedClassPath, OtherUnresolvedClassPath);
	TestTrue(TEXT("Both unresolved classes belong to the content module"), OtherUnresolvedClassPath.StartsWith(Fixture.GetPackageRoot() / TEXT("_UnresolvedTypes/")));

	const int32 RedirectorsBefore = FindLegacyRedirectorsForFixture(Fixture.GetTag()).Num();

	// A live object outside the content module referencing an instance of the content module's class: the reference must be nulled, not left dangling
	TStrongObjectPtr<UPyTestTypeHint> ExternalHolder(NewObject<UPyTestTypeHint>(GetTransientPackage()));
	UObject* Instance = FindObject<UObject>(nullptr, *EvalString(*this, *Python, Fixture.StateEntry(TEXT("instance_path"))));
	if (!TestNotNull(TEXT("Instance of the content module's class found"), Instance))
	{
		return false;
	}
	TWeakObjectPtr<UObject> WeakInstance = Instance;
	UObject* ExternalInstance = NewObject<UObject>(GetTransientPackage(), Instance->GetClass());
	ExternalHolder->ObjectArrayProp.Add(ExternalInstance);
	TWeakObjectPtr<UObject> WeakExternalInstance = ExternalInstance;

	FPythonScriptPlugin* PythonImplementation = FPythonScriptPlugin::Get();
	const int32 OriginalContentModuleIndex = PythonImplementation->FindPythonContentModuleIndex(Fixture.GetContentModuleName());
	if (!TestTrue(TEXT("Resource fixture is registered before teardown"), OriginalContentModuleIndex != INDEX_NONE))
	{
		return false;
	}
	const uint64 OriginalGeneration = PythonImplementation->PythonContentModules[OriginalContentModuleIndex].Generation;
	{
		FScopedContentLifecycleFailure Failure("_ue_block_imports");
		if (!TestTrue(TEXT("Import-blocker failure installed"), Failure.IsInstalled()))
		{
			return false;
		}
		AddExpectedError(TEXT("Injected content lifecycle failure"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		IgnoreTracebackMarkerLines(*this);
		AddExpectedError(TEXT("File \"<string>\", line 2, in fail"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("failed to block imports from closing roots"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Failed teardown is not reported as an unload"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	}
	TestEqual(TEXT("Failed cleanup does not broadcast completion"), Recorder.UnloadedCount, 0);
	TestTrue(TEXT("Failed teardown remains pending"), PythonImplementation->IsPythonContentModuleUnloadPending(Fixture.GetContentModuleName()));
	TestFalse(TEXT("Failed teardown cannot reload"), Python->LoadPythonContentModule(Fixture.GetContentModuleName()));
	TestTrue(TEXT("Generated class survives blocker failure"), WeakClass.IsValid());
	TestTrue(TEXT("Generated instance survives blocker failure"), WeakInstance.IsValid());
	TestNotNull(TEXT("Failed teardown retains filename ownership"), PythonImplementation->FindContentModuleForFilename(Fixture.GetPythonDir() / TEXT("init_unreal.py")));
	TestNotNull(TEXT("Failed teardown retains path ownership"), PythonImplementation->FindContentModuleForPythonPath(Fixture.GetPythonDir()));
	const int32 ContentModuleIndex = PythonImplementation->FindPythonContentModuleIndex(Fixture.GetContentModuleName());
	if (TestTrue(TEXT("Failed teardown remains tracked"), ContentModuleIndex != INDEX_NONE))
	{
		TestEqual(TEXT("Failed teardown retains its generation"), PythonImplementation->PythonContentModules[ContentModuleIndex].Generation, OriginalGeneration);
	}
	TestTrue(TEXT("Blocker failure retains the module cache entry"), PyUtil::GetOnDiskUnrealModulesCache().HasModule(*CachedModuleName));
	TestNotNull(TEXT("Blocker failure retains site-packages ownership"), PythonImplementation->FindContentModuleForPythonPath(SitePackagesPath));
	TestTrue(TEXT("Blocker failure retains console exports"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in globals()"), *Fixture.GetModuleName())));
	{
		FScopedContentLifecycleFailure Failure("_ue_purge_modules");
		if (!TestTrue(TEXT("Module-purge failure installed"), Failure.IsInstalled()))
		{
			return false;
		}
		AddExpectedError(TEXT("Injected content lifecycle failure"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		IgnoreTracebackMarkerLines(*this);
		AddExpectedError(TEXT("File \"<string>\", line 2, in fail"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Cannot finish purging Python content modules"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Failed module purge is not reported as an unload"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	}
	TestEqual(TEXT("Failed purge does not broadcast completion"), Recorder.UnloadedCount, 0);
	TestEqual(TEXT("Retries notify unloading only once"), Recorder.UnloadingCount, 1);
	TestEqual(TEXT("Retries run script teardown only once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("torn_down"))), 1);
	TestTrue(TEXT("Module remains available for a purge retry"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName())));
	TestNotNull(TEXT("Purge failure retains path ownership"), PythonImplementation->FindContentModuleForPythonPath(Fixture.GetPythonDir()));
	TestFalse(TEXT("Flagged types are collected even when module purge fails"), WeakClass.IsValid());
	TestTrue(TEXT("Content module unloaded while its mount remains registered"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestEqual(TEXT("Successful cleanup retry broadcasts completion once"), Recorder.UnloadedCount, 1);
	TestTrue(TEXT("Unloading leaves the content mount registered"), FPackageName::MountPointExists(Fixture.GetMountPoint()));
	CheckFixtureUnloaded(*this, *Python, Fixture, Recorder);
	TestFalse(TEXT("Retry removes the module cache entry"), PyUtil::GetOnDiskUnrealModulesCache().HasModule(*CachedModuleName));
	TestFalse(TEXT("Retry removes console exports"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in globals()"), *Fixture.GetModuleName())));
	{
		FPyScopedGIL GIL;
		TestFalse(TEXT("Retry removes site-packages from sys.path"), PyUtil::GetSystemPaths().Contains(SitePackagesPath));
	}
	TestNull(TEXT("Retry releases site-packages ownership"), PythonImplementation->FindContentModuleForPythonPath(SitePackagesPath));
	TestFalse(TEXT("Generated class canary is stale"), WeakClass.IsValid());
	TestFalse(TEXT("Instance canary is stale"), WeakInstance.IsValid());
	TestFalse(TEXT("Unresolved class purged with its content module"), WeakUnresolvedClass.IsValid());
	TestFalse(TEXT("Second unresolved class purged with its content module"), WeakOtherUnresolvedClass.IsValid());

	TestFalse(TEXT("Instance is gone even though an outside object referenced it"), WeakExternalInstance.IsValid());
	TestTrue(TEXT("Outside object's reference to the purged instance was nulled"), ExternalHolder->ObjectArrayProp.Num() == 1 && ExternalHolder->ObjectArrayProp[0] == nullptr);

	// Python code that kept a reference to a purged instance or to the purged type gets a Python exception, never a crash
	Exec(*this, *Python, FString::Printf(TEXT(
		"import unreal\n"
		"state = %s\n"
		"try:\n"
		"    state['instance_ref'].get_name()\n"
		"    state['dead_instance_access'] = 'no error'\n"
		"except Exception as error:\n"
		"    state['dead_instance_access'] = type(error).__name__\n"
		"try:\n"
		"    unreal.new_object(state['class_ref'])\n"
		"    state['dead_class_new'] = 'no error'\n"
		"except Exception as error:\n"
		"    state['dead_class_new'] = type(error).__name__\n"
		"state['dead_class_static_class'] = repr(state['class_ref'].static_class())\n"), *Fixture.State()));
	const FString DeadInstanceAccess = EvalString(*this, *Python, Fixture.StateEntry(TEXT("dead_instance_access")));
	const FString DeadClassNew = EvalString(*this, *Python, Fixture.StateEntry(TEXT("dead_class_new")));
	TestNotEqual(TEXT("Calling a method on a wrapper of a purged instance raises a Python exception"), DeadInstanceAccess, FString(TEXT("no error")));
	TestNotEqual(TEXT("new_object on the purged Python type raises a Python exception"), DeadClassNew, FString(TEXT("no error")));
	TestEqual(TEXT("static_class() of the purged Python type is None"), EvalString(*this, *Python, Fixture.StateEntry(TEXT("dead_class_static_class"))), FString(TEXT("None")));
	AddInfo(FString::Printf(TEXT("Touching purged Python objects: instance method -> %s, new_object -> %s"), *DeadInstanceAccess, *DeadClassNew));

	// The failed purge already collected generated types, so the successful retry has no type GC to run.
	ForceGarbageCollection();
	TestFalse(TEXT("Object held only by the content module was collected without another ticker tick"), WeakHeldObject.IsValid());

	const FString PackageRoot = Fixture.GetPackageRoot() + TEXT("/");
	const TArray<FString> Survivors = FindObjectsUnderPackageRoots(MakeArrayView(&PackageRoot, 1));
	for (const FString& Survivor : Survivors)
	{
		AddError(FString::Printf(TEXT("Engine object survived the content module unload: %s"), *Survivor));
	}
	TestEqual(TEXT("No engine object remains under the content module's package root"), Survivors.Num(), 0);

	const TArray<FString> Redirectors = FindLegacyRedirectorsForFixture(Fixture.GetTag());
	for (const FString& Redirector : Redirectors)
	{
		AddError(FString::Printf(TEXT("Legacy redirector survived the content module unload: %s"), *Redirector));
	}
	TestEqual(FString::Printf(TEXT("Legacy redirectors for the content module's types are gone (%d existed while loaded)"), RedirectorsBefore), Redirectors.Num(), 0);

	TestTrue(TEXT("Outside object's reference is still null"), ExternalHolder->ObjectArrayProp.Num() == 1 && ExternalHolder->ObjectArrayProp[0] == nullptr);

	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleLoadedNotifications(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycle = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode exists"), RestrictiveMode) || !TestNotNull(TEXT("Dynamic lifecycle exists"), DynamicLifecycle))
	{
		return false;
	}
	FScopedContentModulePermissions Permissions(*FPythonScriptPlugin::Get(), *RestrictiveMode, *DynamicLifecycle);
	FContentModuleFixture Delayed(TEXT("LoadOrderDelayed"));
	Delayed.WriteScripts(EFixtureResources::PythonOnly);
	FContentModuleFixture FirstFixture(TEXT("ReplayFirst"));
	FirstFixture.WriteScripts(EFixtureResources::PythonOnly);
	FContentModuleFixture SecondFixture(TEXT("ReplaySecond"));
	SecondFixture.WriteScripts(EFixtureResources::PythonOnly);
	Permissions.AddContentModule(Delayed.GetContentModuleName());
	Permissions.AddContentModule(FirstFixture.GetContentModuleName());
	Permissions.AddContentModule(SecondFixture.GetContentModuleName());
	TestTrue(TEXT("Delayed fixture mounted without startup permission"), Delayed.Mount(false));
	TestTrue(TEXT("First fixture mounted"), FirstFixture.Mount());

	int32 ReplayCount = 0;
	int32 LaterLoadCount = 0;
	int32 SecondLoadCount = 0;
	TArray<int32> NotificationSequence;
	const FDelegateHandle ReplayHandle = Python->RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate::CreateLambda([&ReplayCount, &LaterLoadCount, &FirstFixture, &SecondFixture](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == FirstFixture.GetContentModuleName())
		{
			++ReplayCount;
		}
		else if (ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			++LaterLoadCount;
		}
	}));
	FDelegateHandle NestedHandle;
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleLoaded().Remove(ReplayHandle);
		Python->OnPythonContentModuleLoaded().Remove(NestedHandle);
	};
	TestEqual(TEXT("Already loaded content module replayed to a late subscriber"), ReplayCount, 1);
	TestEqual(TEXT("Unloaded content module is not replayed"), LaterLoadCount, 0);

	NestedHandle = Python->RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate::CreateLambda([this, &FirstFixture, &SecondFixture, &SecondLoadCount, &NotificationSequence, Sequence = 0](const FPythonContentModuleInfo& ContentModule) mutable
	{
		if (ContentModule.Name == FirstFixture.GetContentModuleName())
		{
			NotificationSequence.Add(++Sequence);
			TestTrue(TEXT("Second fixture mounted during replay"), SecondFixture.Mount());
		}
		else if (ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			NotificationSequence.Add(++Sequence);
			++SecondLoadCount;
		}
	}));
	Python->OnPythonContentModuleLoaded().Remove(NestedHandle);
	NestedHandle.Reset();
	TestEqual(TEXT("Nested load is delivered once"), SecondLoadCount, 1);
	TestTrue(TEXT("Replay and nested load share mutable callback state"), NotificationSequence == TArray<int32>({ 1, 2 }));
	TestEqual(TEXT("Original content module is not replayed again during the nested load"), ReplayCount, 1);
	TestEqual(TEXT("Late subscriber also hears the later nested load"), LaterLoadCount, 1);

	const FName GrantOwner(*Delayed.GetTag());
	Python->AddStartupScriptAllowPath(GrantOwner, Delayed.GetPackageRoot() + TEXT("/"));

	TArray<FString> EnumeratedNames;
	TArray<FPythonContentModuleInfo> LoadedModules;
	LoadedModules.AddDefaulted_GetRef().Name = TEXT("CallerEntry");
	Python->GetPythonContentModules(LoadedModules);
	TestEqual(TEXT("Enumeration preserves existing caller entries"), LoadedModules[0].Name, FString(TEXT("CallerEntry")));
	for (const FPythonContentModuleInfo& ContentModule : LoadedModules)
	{
		if (ContentModule.Name == Delayed.GetContentModuleName() || ContentModule.Name == FirstFixture.GetContentModuleName() || ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			EnumeratedNames.Add(ContentModule.Name);
		}
	}
	const TArray<FString> ExpectedOrder = { FirstFixture.GetContentModuleName(), SecondFixture.GetContentModuleName(), Delayed.GetContentModuleName() };
	TestTrue(TEXT("Enumeration follows successful load order despite earlier denied registration"), EnumeratedNames == ExpectedOrder);
	TArray<FString> ReplayedNames;
	const FDelegateHandle OrderReplay = Python->RegisterOnPythonContentModuleLoaded(FOnPythonContentModuleEvent::FDelegate::CreateLambda([&Delayed, &FirstFixture, &SecondFixture, &ReplayedNames](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == Delayed.GetContentModuleName() || ContentModule.Name == FirstFixture.GetContentModuleName() || ContentModule.Name == SecondFixture.GetContentModuleName())
		{
			ReplayedNames.Add(ContentModule.Name);
		}
	}));
	Python->OnPythonContentModuleLoaded().Remove(OrderReplay);
	TestTrue(TEXT("Replay follows successful load order"), ReplayedNames == ExpectedOrder);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleUnloadedNotifications(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	FPythonScriptPlugin* Implementation = FPythonScriptPlugin::Get();
	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycle = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode exists"), RestrictiveMode) || !TestNotNull(TEXT("Dynamic lifecycle exists"), DynamicLifecycle))
	{
		return false;
	}
	FScopedContentModulePermissions Permissions(*Implementation, *RestrictiveMode, *DynamicLifecycle);
	FContentModuleFixture First(TEXT("UnloadedFirst"));
	FContentModuleFixture Second(TEXT("UnloadedSecond"));
	FContentModuleFixture Pending(TEXT("UnloadedPending"));
	FContentModuleEventRecorder FirstRecorder(*Python, First);
	FContentModuleEventRecorder PendingRecorder(*Python, Pending);
	for (FContentModuleFixture* Fixture : { &First, &Second, &Pending })
	{
		Permissions.AddContentModule(Fixture->GetContentModuleName());
		Fixture->WriteScripts(EFixtureResources::PythonOnly);
	}
	TestTrue(TEXT("First fixture mounted"), First.Mount());
	TestTrue(TEXT("Second fixture mounted"), Second.Mount());
	TestTrue(TEXT("Pending fixture mounted without permission"), Pending.Mount(false));
	TestEqual(TEXT("Denied fixture has not loaded"), PendingRecorder.LoadedCount, 0);
	TestTrue(TEXT("Pending registration unloads"), Python->UnloadPythonContentModule(Pending.GetContentModuleName()));
	TestEqual(TEXT("Never-started registration broadcasts completion"), PendingRecorder.UnloadedCount, 1);
	TestEqual(TEXT("Never-started registration needs no unloading callback"), PendingRecorder.UnloadingCount, 0);

	int32 CompletionCount = 0;
	bool bReloadOnCompletion = true;
	const FDelegateHandle CompletionHandle = Python->OnPythonContentModuleUnloaded().AddLambda([this, Python, Implementation, &First, &Second, &CompletionCount, &bReloadOnCompletion](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name != First.GetContentModuleName() && ContentModule.Name != Second.GetContentModuleName())
		{
			return;
		}
		if (CompletionCount == 0)
		{
			TestFalse(TEXT("First reservation released before batch completion"), Implementation->PythonContentModuleReservations.Contains(First.GetContentModuleName()));
			TestFalse(TEXT("Second reservation released before batch completion"), Implementation->PythonContentModuleReservations.Contains(Second.GetContentModuleName()));
		}
		++CompletionCount;
		if (bReloadOnCompletion)
		{
			TestTrue(TEXT("Reload accepted inside completion callback"), Python->LoadPythonContentModule(ContentModule.Name));
			const FContentModuleFixture& Fixture = ContentModule.Name == First.GetContentModuleName() ? First : Second;
			TestTrue(TEXT("Startup imports work inside completion callback"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName())));
		}
	});
	FDelegateHandle LoadedHandle;
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloaded().Remove(CompletionHandle);
		Python->OnPythonContentModuleLoaded().Remove(LoadedHandle);
		Implementation->NextDeferredContentModuleCheckTime = 0.0;
		Implementation->ProcessDeferredContentModuleUnloads();
	};
	const TArray<FString> Names = { First.GetContentModuleName(), Second.GetContentModuleName() };
	TestEqual(TEXT("Entire batch unloaded"), Python->UnloadPythonContentModules(Names), 2);
	TestEqual(TEXT("One completion per removed registration"), CompletionCount, 2);
	TestEqual(TEXT("First fixture reloaded synchronously"), FirstRecorder.LoadedCount, 2);

	bReloadOnCompletion = false;
	TestTrue(TEXT("First fixture removed before deferred case"), Python->UnloadPythonContentModule(First.GetContentModuleName()));
	const int32 BeforeDeferredUnload = CompletionCount;
	LoadedHandle = Python->OnPythonContentModuleLoaded().AddLambda([this, Python, &First](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == First.GetContentModuleName())
		{
			TestFalse(TEXT("Unload waits for loaded listeners"), Python->UnloadPythonContentModule(ContentModule.Name));
		}
	});
	Python->LoadPythonContentModule(First.GetContentModuleName());
	Python->OnPythonContentModuleLoaded().Remove(LoadedHandle);
	LoadedHandle.Reset();
	TestTrue(TEXT("Unload is pending after loaded dispatch"), Implementation->IsPythonContentModuleUnloadPending(First.GetContentModuleName()));
	TestEqual(TEXT("Deferral does not report completion"), CompletionCount, BeforeDeferredUnload);
	TestFalse(TEXT("Reload is rejected while teardown is pending"), Python->LoadPythonContentModule(First.GetContentModuleName()));
	bReloadOnCompletion = true;
	Implementation->NextDeferredContentModuleCheckTime = 0.0;
	Implementation->ProcessDeferredContentModuleUnloads();
	TestEqual(TEXT("Deferred unload broadcasts completion once"), CompletionCount, BeforeDeferredUnload + 1);
	TestFalse(TEXT("Reloaded generation is not pending unload"), Implementation->IsPythonContentModuleUnloadPending(First.GetContentModuleName()));
	TestEqual(TEXT("Deferred completion restarted the fixture"), FirstRecorder.LoadedCount, 4);
	return !HasAnyErrors();
}

bool FPythonContentModuleLifecycleTestBase::RunContentModulePermissionModes(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycle = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode exists"), RestrictiveMode)
		|| !TestNotNull(TEXT("Dynamic lifecycle cvar exists"), DynamicLifecycle))
	{
		return false;
	}

	FScopedContentModulePermissions Permissions(*FPythonScriptPlugin::Get(), *RestrictiveMode, *DynamicLifecycle);
	FContentModuleFixture RestrictiveShipping(TEXT("RestrictiveShipping"));
	TestTrue(TEXT("Interpreter support remains permitted without project grants"), FPythonScriptPlugin::IsStartupScriptPermitted(
		FPackageName::LongPackageNameToFilename(TEXT("/PythonScriptPlugin/Python/unreal_core"), TEXT(".py")), FPathPermissionList()));
	TestTrue(TEXT("Core decorators are available before project consent"), EvalBool(*this, *Python, TEXT("callable(getattr(unreal, 'uclass', None))")));
	FContentModuleFixture RestrictiveDeveloper(TEXT("RestrictiveDeveloper"));
	FContentModuleFixture UnrestrictedShipping(TEXT("UnrestrictedShipping"));
	FContentModuleFixture UnrestrictedDeveloper(TEXT("UnrestrictedDeveloper"));
	FContentModuleFixture WithoutStartup(TEXT("SiteWithoutStartup"));
	FContentModuleFixture WithStartup(TEXT("SiteWithStartup"));
	FContentModuleFixture EarlyWithoutStartup(TEXT("EarlySiteWithoutStartup"));
	FContentModuleFixture EarlyWithStartup(TEXT("EarlySiteWithStartup"));
	FContentModuleFixture BatchFirst(TEXT("BatchPermissionFirst"));
	FContentModuleFixture BatchSecond(TEXT("BatchPermissionSecond"));
	FContentModuleFixture* SiteFixtures[] = { &WithoutStartup, &WithStartup, &EarlyWithoutStartup, &EarlyWithStartup };
	FContentModuleFixture* Fixtures[] = { &RestrictiveShipping, &RestrictiveDeveloper, &UnrestrictedShipping, &UnrestrictedDeveloper, &WithoutStartup, &WithStartup, &EarlyWithoutStartup, &EarlyWithStartup, &BatchFirst, &BatchSecond };
	FContentModuleEventRecorder Recorders[] = {
		FContentModuleEventRecorder(*Python, RestrictiveShipping),
		FContentModuleEventRecorder(*Python, RestrictiveDeveloper),
		FContentModuleEventRecorder(*Python, UnrestrictedShipping),
		FContentModuleEventRecorder(*Python, UnrestrictedDeveloper)
	};
	const TCHAR* Cases[] = { TEXT("Restrictive.ShippingPython"), TEXT("Restrictive.DeveloperPython"), TEXT("Unrestricted.ShippingPython"), TEXT("Unrestricted.DeveloperPython") };
	ON_SCOPE_EXIT
	{
		UnmountFixtures(*Python, Fixtures);
		for (const FContentModuleFixture* Fixture : Fixtures)
		{
			Python->RemoveStartupScriptAllowPath(FName(*(Fixture->GetTag() + TEXT("Grant"))));
		}
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Recorders); ++Index)
	{
		Permissions.AddContentModule(Fixtures[Index]->GetContentModuleName());
		RunPhase(Cases[Index], [this, &Fixtures, &Recorders, &Cases, Index]()
		{
			return RunPermissionModeCase(*Fixtures[Index], Recorders[Index], Cases[Index]);
		});
	}
	RestrictiveMode->ReplaceCurrentPriorityAndTag(true);
	const TCHAR* SiteCases[] = { TEXT("WithoutStartupScript"), TEXT("WithStartupScript"), TEXT("BeforeStartup.WithoutStartupScript"), TEXT("BeforeStartup.WithStartupScript") };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SiteFixtures); ++Index)
	{
		Permissions.AddContentModule(SiteFixtures[Index]->GetContentModuleName());
		RunPhase(SiteCases[Index], [this, &SiteFixtures, &SiteCases, Index]()
		{
			return RunSitePackagePermissionCase(*SiteFixtures[Index], SiteCases[Index]);
		});
		SiteFixtures[Index]->Unmount();
	}
	Permissions.AddContentModule(BatchFirst.GetContentModuleName());
	Permissions.AddContentModule(BatchSecond.GetContentModuleName());
	RunPhase(TEXT("BatchedGrantsBeforeLoadedCallbacks"), [this, &BatchFirst, &BatchSecond]()
	{
		return RunContentModuleBatchedPermission(BatchFirst, BatchSecond);
	});
	UnmountFixtures(*Python, Fixtures);
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Recorders); ++Index)
	{
		TestEqual(TEXT("Every loaded lifetime is unloaded exactly once"), Recorders[Index].UnloadingCount, Recorders[Index].LoadedCount);
		TestFalse(TEXT("Unmount removes the Python module in every mode"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixtures[Index]->GetModuleName())));
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunPermissionModeCase(
	PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
	PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder,
	const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	const bool bRestrictive = Parameters.StartsWith(TEXT("Restrictive."));
	const bool bAllowAll = Parameters.EndsWith(TEXT(".DeveloperPython"));
	RestrictiveMode->ReplaceCurrentPriorityAndTag(bRestrictive);
	TestEqual(TEXT("Requested restrictive mode is active"), RestrictiveMode->GetBool(), bRestrictive);
	Fixture.WriteScripts(EFixtureResources::PythonOnly);
	const FName OverrideOwner(*(Fixture.GetTag() + TEXT("Override")));
	const FName OtherOverrideOwner(*(Fixture.GetTag() + TEXT("OtherOverride")));
	const FName GrantOwner(*(Fixture.GetTag() + TEXT("Grant")));
	ON_SCOPE_EXIT
	{
		Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
		Python->UnregisterPythonContentAllowAllOverride(OtherOverrideOwner);
	};

	// UEFN's non-shipping Python policy holds allow-all independently of restrictive mode.
	if (bAllowAll)
	{
		Python->RegisterPythonContentAllowAllOverride(OverrideOwner);
		Python->RegisterPythonContentAllowAllOverride(OtherOverrideOwner);
	}
	TestTrue(TEXT("Fixture mounted without a path grant"), Fixture.Mount(false));
	const bool bInitiallyPermitted = !bRestrictive || bAllowAll;
	const FString IsImported = FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName());
	TestEqual(TEXT("Initial startup follows the mode and override policy"), Recorder.LoadedCount, bInitiallyPermitted ? 1 : 0);
	TestEqual(TEXT("Only permitted content is imported"), EvalBool(*this, *Python, IsImported), bInitiallyPermitted);
	{
		FPyScopedGIL GIL;
		TestEqual(TEXT("Only permitted content is exposed on sys.path"), PyUtil::GetSystemPaths().Contains(Fixture.GetPythonDir()), bInitiallyPermitted);
	}
	TestEqual(TEXT("Denied content cannot be found by normal imports"), EvalBool(*this, *Python,
		FString::Printf(TEXT("__import__('importlib.util', fromlist=['util']).find_spec('%s') is not None"), *Fixture.GetModuleName())), bInitiallyPermitted);
	if (bInitiallyPermitted)
	{
		TestEqual(TEXT("Permitted startup ran once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
	}

	if (bAllowAll)
	{
		Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
		TestEqual(TEXT("Another override owner keeps the content loaded"), Recorder.UnloadingCount, 0);
		TestTrue(TEXT("Another override owner keeps the Python module"), EvalBool(*this, *Python, IsImported));
		Python->UnregisterPythonContentAllowAllOverride(OtherOverrideOwner);
		TestEqual(TEXT("Last override withdrawal unloads only restrictive content"), Recorder.UnloadingCount, bRestrictive ? 1 : 0);
		TestEqual(TEXT("Unrestricted content remains imported without an override"), EvalBool(*this, *Python, IsImported), !bRestrictive);
	}

	Python->AddStartupScriptAllowPath(GrantOwner, Fixture.GetPackageRoot() + TEXT("/"));
	const int32 ExpectedLoads = bRestrictive && bAllowAll ? 2 : 1;
	TestEqual(TEXT("Path grant admits pending content without restarting loaded content"), Recorder.LoadedCount, ExpectedLoads);
	TestEqual(TEXT("Current startup ran once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
	Python->AddStartupScriptAllowPath(GrantOwner, Fixture.GetPackageRoot() + TEXT("/"));
	TestEqual(TEXT("Repeated grant does not restart content"), Recorder.LoadedCount, ExpectedLoads);
	Python->RemoveStartupScriptAllowPath(GrantOwner);
	TestTrue(TEXT("Removing a path grant does not unload content"), EvalBool(*this, *Python, IsImported));
	// Protect completed cases from later policy changes until the shared final teardown.
	Python->AddStartupScriptAllowPath(GrantOwner, Fixture.GetPackageRoot() + TEXT("/"));
	TestEqual(TEXT("Restoring the cleanup grant does not restart content"), Recorder.LoadedCount, ExpectedLoads);
	const TArray<FString> Paths = { Fixture.GetPackageRoot() + TEXT("/") };
	Python->SetStartupScriptAllowPaths(GrantOwner, Paths);
	TestEqual(TEXT("Replacing unchanged permissions preserves the loaded generation"), Recorder.LoadedCount, ExpectedLoads);
	const FName OtherGrantOwner(*(Fixture.GetTag() + TEXT("OtherGrant")));
	Python->SetStartupScriptAllowPaths(OtherGrantOwner, Paths);
	Python->SetStartupScriptAllowPaths(GrantOwner, {});
	TestTrue(TEXT("Another owner's grant preserves admitted content"), EvalBool(*this, *Python, IsImported));
	Python->SetStartupScriptAllowPaths(OtherGrantOwner, {});
	TestEqual(TEXT("Atomic revocation unloads only content losing its last permission"), EvalBool(*this, *Python, IsImported), !bRestrictive);
	{
		FPyScopedGIL GIL;
		TestEqual(TEXT("Revocation withdraws the denied root from sys.path"), PyUtil::GetSystemPaths().Contains(Fixture.GetPythonDir()), !bRestrictive);
	}
	Python->SetStartupScriptAllowPaths(GrantOwner, Paths);
	TestEqual(TEXT("Restoring permission starts a new denied lifetime"), Recorder.LoadedCount, ExpectedLoads + (bRestrictive ? 1 : 0));
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunSitePackagePermissionCase(PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture, const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	const FName AllowOwner(*(Fixture.GetTag() + TEXT("Allow")));
	const FString CallbackName = TEXT("_") + Fixture.GetTag() + TEXT("_grant");
	const FString SiteRunCount = FString::Printf(TEXT("getattr(__import__('builtins'), '_pycontenttest_%s', {}).get('site_runs', 0)"), *Fixture.GetTag());
	int32 PermissionCallbackCount = 0;
	FNativeContentModuleTestCallback Callback;
	Callback.Callback = [this, Python, &Fixture, &Recorder, AllowOwner, &PermissionCallbackCount]()
	{
		++PermissionCallbackCount;
		Python->AddStartupScriptAllowPath(AllowOwner, Fixture.GetPackageRoot() + TEXT("/"));
		TestEqual(TEXT("Nested permission grant cannot announce unfinished site initialization"), Recorder.LoadedCount, 0);
		TestEqual(TEXT("Startup script waits until all site packages finish"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 0);
	};
	// The Python capsule needs the whole context so the trampoline can invoke its Callback member.
	if (!InstallNativeContentModuleTestCallback(CallbackName, Callback)) //-V1051
	{
		AddError(TEXT("Could not install site-package permission callback"));
		return false;
	}
	ON_SCOPE_EXIT
	{
		Python->RemoveStartupScriptAllowPath(AllowOwner);
		RemoveNativeContentModuleTestCallback(CallbackName);
	};

	// Count the .pth statement itself, not an imported module whose cache could hide repeated initialization.
	const FString SiteScript = FString::Printf(TEXT(
		"import builtins; builtins._pycontenttest_%s = getattr(builtins, '_pycontenttest_%s', {'site_runs': 0, 'init_ran': 0}); "
		"builtins._pycontenttest_%s['site_runs'] += 1; builtins.%s()\n"),
		*Fixture.GetTag(), *Fixture.GetTag(), *Fixture.GetTag(), *CallbackName);
	for (const FString& SiteSubdir : PyUtil::GetSitePackageSubdirs())
	{
		const FString SitePath = Fixture.GetPythonDir() / SiteSubdir;
		if (!TestTrue(TEXT("Site-packages directory created"), IFileManager::Get().MakeDirectory(*SitePath, true))
			|| !TestTrue(TEXT("Site-package sentinel written"), FFileHelper::SaveStringToFile(SiteScript, *(SitePath / TEXT("bootstrap.pth")))))
		{
			return false;
		}
	}

	const bool bWithStartupScript = Parameters.EndsWith(TEXT("WithStartupScript"));
	const FString StartupScriptPath = Fixture.GetPythonDir() / TEXT("init_unreal.py");
	if (bWithStartupScript)
	{
		const FString StartupScript = FString::Printf(TEXT(
			"assert %s['site_runs'] == %d\n%s['init_ran'] += 1\n"),
			*Fixture.State(), PyUtil::GetSitePackageSubdirs().Num(), *Fixture.State());
		if (!TestTrue(TEXT("Startup script written"), FFileHelper::SaveStringToFile(StartupScript, *StartupScriptPath)))
		{
			return false;
		}
	}
	TestEqual(TEXT("Startup script presence matches the test case"), FPaths::FileExists(StartupScriptPath), bWithStartupScript);
	FPythonScriptPlugin& PythonPlugin = static_cast<FPythonScriptPlugin&>(*Python);
	const bool bBeforeStartup = Parameters.StartsWith(TEXT("BeforeStartup."));
	{
		TGuardValue<bool> StartupGuard(PythonPlugin.bIsFullyInitialized, !bBeforeStartup);
		TestTrue(TEXT("Denied fixture mounted"), Fixture.Mount(/*bAllowStartupScriptInRestrictiveMode*/false));
		TestFalse(TEXT("Site-package initialization rejects the denied scope"), PythonPlugin.InitializePythonContentModuleSitePackages(Fixture.GetContentModuleName(), PythonPlugin.BuildStartupScriptPermissionList()));
		TestEqual(TEXT("Denied .pth imports did not execute"), EvalInt(*this, *Python, SiteRunCount), 0);
		TestEqual(TEXT("Denied content module remains pending even without init_unreal.py"), Recorder.LoadedCount, 0);
		TestEqual(TEXT("Denied .pth did not invoke its permission callback"), PermissionCallbackCount, 0);
		{
			FPyScopedGIL GIL;
			const TArray<FString> DeniedPaths = PyUtil::GetSystemPaths();
			TestFalse(TEXT("Denied root is absent from sys.path"), DeniedPaths.Contains(Fixture.GetPythonDir()));
			for (const FString& SiteSubdir : PyUtil::GetSitePackageSubdirs())
			{
				TestFalse(TEXT("Denied site-packages are absent from sys.path"), DeniedPaths.Contains(Fixture.GetPythonDir() / SiteSubdir));
			}
		}

		Python->AddStartupScriptAllowPath(AllowOwner, Fixture.GetPackageRoot() + TEXT("/"));
		if (bBeforeStartup)
		{
			TestEqual(TEXT("Grant before startup leaves executable initialization deferred"), EvalInt(*this, *Python, SiteRunCount), 0);
			const FPathPermissionList Permissions = PythonPlugin.BuildStartupScriptPermissionList();
			TestTrue(TEXT("Startup initializes admitted site packages"), PythonPlugin.InitializePythonContentModuleSitePackages(Fixture.GetContentModuleName(), Permissions));
			PythonPlugin.CompletePythonContentModuleLoad(Fixture.GetContentModuleName(), Permissions);
			TestEqual(TEXT("Loaded event waits for interpreter startup to finish"), Recorder.LoadedCount, 0);
		}
	}
	Python->AddStartupScriptAllowPath(AllowOwner, Fixture.GetPackageRoot() + TEXT("/"));
	const int32 SitePackageCount = PyUtil::GetSitePackageSubdirs().Num();
	TestEqual(TEXT("Every recognized site-package directory initialized once"), EvalInt(*this, *Python, SiteRunCount), SitePackageCount);
	TestEqual(TEXT("Each .pth attempted a nested permission grant"), PermissionCallbackCount, SitePackageCount);
	TestEqual(TEXT("Admitted content module announced once"), Recorder.LoadedCount, 1);
	TestEqual(TEXT("Startup script ran after site packages if present"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), bWithStartupScript ? 1 : 0);

	Python->AddStartupScriptAllowPath(AllowOwner, Fixture.GetPackageRoot() + TEXT("/"));
	TestTrue(TEXT("Loading an admitted content module succeeds"), Python->LoadPythonContentModule(Fixture.GetContentModuleName()));
	TestEqual(TEXT("Repeated grants and loads do not repeat .pth execution"), EvalInt(*this, *Python, SiteRunCount), SitePackageCount);
	TestEqual(TEXT("Repeated grants and loads do not repeat the loaded event"), Recorder.LoadedCount, 1);
	return true;
}

#if WITH_EDITOR
bool FPythonContentModuleLifecycleTestBase::RunContentModuleAssetVisibilityPermission(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	IConsoleVariable* RestrictiveModeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycleCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode cvar exists"), RestrictiveModeCVar)
		|| !TestNotNull(TEXT("Dynamic lifecycle cvar exists"), DynamicLifecycleCVar))
	{
		return false;
	}
	FPythonScriptPlugin& PythonPlugin = static_cast<FPythonScriptPlugin&>(*Python);
	if (!TestNull(TEXT("Real permission checks are not overridden"), PythonPlugin.PermissionTestContentModules))
	{
		return false;
	}

	// Exercise the real AssetTools list, without the permission-test override. Unique fixture roots keep
	// permission refreshes from admitting any pending scripts belonging to the live editor session.
	TGuardValue<FPathPermissionList> PythonPathsGuard(PythonPlugin.StartupScriptAllowedPaths, FPathPermissionList());
	TGuardValue<TSet<FName>> AllowAllGuard(PythonPlugin.StartupScriptAllowAllOwners, TSet<FName>());
	FPathPermissionList& AssetFolders = IAssetTools::Get().GetFolderPermissionList().Get();
	TGuardValue<FPathPermissionList> AssetFoldersGuard(AssetFolders, FPathPermissionList());
	const bool bWasRestrictive = RestrictiveModeCVar->GetBool();
	const bool bWasDynamic = DynamicLifecycleCVar->GetBool();
	const bool bDynamicLifecycle = Parameters == TEXT("DynamicLifecycle");
	RestrictiveModeCVar->ReplaceCurrentPriorityAndTag(true);
	DynamicLifecycleCVar->ReplaceCurrentPriorityAndTag(bDynamicLifecycle);
	ON_SCOPE_EXIT
	{
		RestrictiveModeCVar->ReplaceCurrentPriorityAndTag(bWasRestrictive);
		DynamicLifecycleCVar->ReplaceCurrentPriorityAndTag(bWasDynamic);
	};

	FContentModuleFixture Fixture(TEXT("AssetVisibilityPermission"));
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	const FName GrantOwner(*Fixture.GetTag());
	const TArray<FString> UnrelatedPaths = { TEXT("/") + Fixture.GetTag() + TEXT("Unrelated/Python/") };
	// Legacy empty lists permit mounted paths; keep this fixture pending until its asset-folder grant arrives.
	PythonPlugin.StartupScriptAllowedPaths.AddAllowListItem(GrantOwner, UnrelatedPaths[0]);
	if (!Exec(*this, *Python, FString::Printf(TEXT("import builtins\nbuiltins._pycontenttest_%s = {'init_ran': 0}\n"), *Fixture.GetTag()))
		|| !TestTrue(TEXT("Startup counter script written"), FFileHelper::SaveStringToFile(Fixture.StateEntry(TEXT("init_ran")) + TEXT(" += 1\n"), *(Fixture.GetPythonDir() / TEXT("init_unreal.py")))))
	{
		return false;
	}
	TestTrue(TEXT("Unconsented project scope mounted"), Fixture.Mount(false));
	TestEqual(TEXT("Startup initially pending"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 0);

	const FString ProjectPythonPath = Fixture.GetPackageRoot() + TEXT("/");
	AssetFolders.AddAllowListItem(GrantOwner, Fixture.GetMountPoint() + TEXT("/"));
	TestTrue(TEXT("Real asset visibility permits the project root"), AssetFolders.PassesStartsWithFilter(ProjectPythonPath));
	Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
	if (bDynamicLifecycle)
	{
		TestEqual(TEXT("Dynamic lifecycle accepts the legacy asset-folder grant"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
		TestEqual(TEXT("Legacy grant announces the content module"), Recorder.LoadedCount, 1);
		Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
		TestEqual(TEXT("Repeated legacy grants do not repeat startup"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);

		const FString StartupScript = Fixture.GetPythonDir() / TEXT("init_unreal.py");
		AssetFolders.AddDenyListItem(GrantOwner, ProjectPythonPath);
		TestFalse(TEXT("Legacy asset-folder denies still take precedence"), PythonPlugin.IsStartupScriptPermitted(StartupScript, PythonPlugin.BuildStartupScriptPermissionList()));
		AssetFolders = FPathPermissionList();
		TestFalse(TEXT("Legacy unrelated allow paths do not grant project access"), PythonPlugin.IsStartupScriptPermitted(StartupScript, PythonPlugin.BuildStartupScriptPermissionList()));
		TestTrue(TEXT("Legacy empty lists retain their previous behavior"), PythonPlugin.IsStartupScriptPermitted(StartupScript, FPathPermissionList()));
		DynamicLifecycleCVar->ReplaceCurrentPriorityAndTag(false);
		TestFalse(TEXT("Boot-time lifecycle still denies empty Python grants"), PythonPlugin.IsStartupScriptPermitted(StartupScript, FPathPermissionList()));
		return true;
	}

	TestEqual(TEXT("Unrelated permission refresh cannot run an asset-visible startup"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 0);
	TestEqual(TEXT("Asset-visible scope is not announced as loaded"), Recorder.LoadedCount, 0);

	Python->AddStartupScriptAllowPath(GrantOwner, ProjectPythonPath);
	TestEqual(TEXT("Explicit Python consent runs startup"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Consented scope loaded once"), Recorder.LoadedCount, 1);
	Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
	TestEqual(TEXT("Refresh after enabling does not repeat startup"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);

	Python->RemoveStartupScriptAllowPath(GrantOwner);
	Python->UnloadPythonContentModule(Fixture.GetContentModuleName());
	Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
	TestTrue(TEXT("Disabled scope can register again while still mounted"), Python->LoadPythonContentModule(Fixture.GetContentModuleName()));
	Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
	TestEqual(TEXT("Disable and refresh do not restart asset-visible scripts"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Disabled scope remains pending"), Recorder.LoadedCount, 1);

	Fixture.Unmount();
	TestTrue(TEXT("Disabled scope remounted with asset visibility retained"), Fixture.Mount(false));
	Python->AddStartupScriptAllowPaths(GrantOwner, UnrelatedPaths);
	TestEqual(TEXT("Remount and refresh still require Python consent"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Remounted scope remains pending"), Recorder.LoadedCount, 1);
	TestTrue(TEXT("Asset visibility was retained throughout revocation"), AssetFolders.PassesStartsWithFilter(ProjectPythonPath));

	Python->AddStartupScriptAllowPath(GrantOwner, ProjectPythonPath);
	TestEqual(TEXT("Renewed consent runs the remounted startup once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 2);
	TestEqual(TEXT("Renewed consent announces the remounted scope"), Recorder.LoadedCount, 2);
	return true;
}
#endif	// WITH_EDITOR

bool FPythonContentModuleLifecycleTestBase::RunContentModuleBatchedPermission(
	PythonContentModuleLifecycleTests::FContentModuleFixture& First,
	PythonContentModuleLifecycleTests::FContentModuleFixture& Second)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	First.WriteScripts(EFixtureResources::PythonOnly);
	Second.WriteScripts(EFixtureResources::PythonOnly);
	const FString CrossImport = FString::Printf(TEXT("import %s\nimport %s\n%s.state['init_ran'] += 1\n"), *Second.GetModuleName(), *First.GetModuleName(), *First.GetModuleName());
	if (!TestTrue(TEXT("Cross-import startup written"), FFileHelper::SaveStringToFile(CrossImport, *(First.GetPythonDir() / TEXT("init_unreal.py")))))
	{
		return false;
	}
	const FString SitePath = First.GetPythonDir() / PyUtil::GetSitePackageSubdirs()[0];
	if (!TestTrue(TEXT("Cross-import site-packages directory created"), IFileManager::Get().MakeDirectory(*SitePath, true))
		|| !TestTrue(TEXT("Cross-import .pth file written"), FFileHelper::SaveStringToFile(
			FString::Printf(TEXT("import %s\n"), *Second.GetModuleName()), *(SitePath / TEXT("cross_import.pth")))))
	{
		return false;
	}
	FContentModuleEventRecorder FirstRecorder(*Python, First);
	FContentModuleEventRecorder SecondRecorder(*Python, Second);
	TestTrue(TEXT("First pending content module mounted"), First.Mount(false));
	TestTrue(TEXT("Second pending content module mounted"), Second.Mount(false));
	TestEqual(TEXT("First startup waits for permission"), FirstRecorder.LoadedCount, 0);
	TestEqual(TEXT("Second startup waits for permission"), SecondRecorder.LoadedCount, 0);

	const FName AllowOwner(*(First.GetTag() + TEXT("Grant")));
	const FDelegateHandle Handle = Python->OnPythonContentModuleLoaded().AddLambda([this, Python, &First, &Second, &SecondRecorder](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == First.GetContentModuleName())
		{
			// The second path must already be allowed before the first loaded callback can re-enter loading.
			TestTrue(TEXT("Second content module load accepted during first callback"), Python->LoadPythonContentModule(Second.GetContentModuleName()));
			TestEqual(TEXT("Whole permission batch installed before the first loaded callback"), SecondRecorder.LoadedCount, 1);
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleLoaded().Remove(Handle);
	};

	const TArray<FString> Paths = { First.GetPackageRoot() + TEXT("/"), Second.GetPackageRoot() + TEXT("/") };
	Python->AddStartupScriptAllowPaths(AllowOwner, TConstArrayView<FString>());
	TestEqual(TEXT("Empty batch leaves first startup pending"), FirstRecorder.LoadedCount, 0);
	TestEqual(TEXT("Empty batch leaves second startup pending"), SecondRecorder.LoadedCount, 0);
	Python->AddStartupScriptAllowPaths(AllowOwner, Paths);
	TestEqual(TEXT("First content module loaded once"), FirstRecorder.LoadedCount, 1);
	TestEqual(TEXT("Second content module loaded once"), SecondRecorder.LoadedCount, 1);
	Python->AddStartupScriptAllowPaths(AllowOwner, Paths);
	TestEqual(TEXT("Repeated batch does not rerun first startup"), EvalInt(*this, *Python, First.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Repeated batch does not rerun second startup"), EvalInt(*this, *Python, Second.StateEntry(TEXT("init_ran"))), 1);
	Python->SetStartupScriptAllowPaths(AllowOwner, Paths);
	TestEqual(TEXT("Replacing a batch leaves both generations loaded"), FirstRecorder.LoadedCount + SecondRecorder.LoadedCount, 2);
	const FName OverrideOwner(*(First.GetTag() + TEXT("Override")));
	Python->RegisterPythonContentAllowAllOverride(OverrideOwner);
	Python->SetStartupScriptAllowPaths(AllowOwner, {});
	TestEqual(TEXT("Override keeps both modules admitted after path revocation"), FirstRecorder.UnloadingCount + SecondRecorder.UnloadingCount, 0);
	Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
	TestEqual(TEXT("Removing the last effective permission unloads both modules"), FirstRecorder.UnloadingCount + SecondRecorder.UnloadingCount, 2);
	return true;
}

#if WITH_EDITOR
bool FPythonContentModuleLifecycleTestBase::RunStartupOverrideWithdrawal(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycle = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode cvar exists"), RestrictiveMode)
		|| !TestNotNull(TEXT("Dynamic lifecycle cvar exists"), DynamicLifecycle))
	{
		return false;
	}
	FPythonScriptPlugin& Implementation = *FPythonScriptPlugin::Get();
	FScopedContentModulePermissions Permissions(Implementation, *RestrictiveMode, *DynamicLifecycle);
	FContentModuleFixture First(TEXT("StartupWithdraw"));
	FContentModuleFixture Later(TEXT("StartupDenied"));
	Permissions.AddContentModule(First.GetContentModuleName());
	Permissions.AddContentModule(Later.GetContentModuleName());
	const FName OverrideOwner(*First.GetTag());
	const bool bUsePathGrants = Parameters.Contains(TEXT("PathGrants"));
	const bool bWithdrawFromSitePackages = Parameters.Contains(TEXT("SitePackages"));
	const FString NativeName = TEXT("_") + First.GetTag();
	const FString SettingsFilename = Later.GetPythonDir() / TEXT("settings_canary.py");
	int32 FirstRuns = 0;
	FNativeContentModuleTestCallback Native;
	Native.Callback = [&Implementation, OverrideOwner, &FirstRuns, bUsePathGrants]()
	{
		++FirstRuns;
		if (bUsePathGrants)
		{
			Implementation.SetStartupScriptAllowPaths(OverrideOwner, {});
		}
		else
		{
			Implementation.UnregisterPythonContentAllowAllOverride(OverrideOwner);
		}
	};
	if (!TestTrue(TEXT("Withdrawal callback installed"), InstallNativeContentModuleTestCallback(NativeName, Native)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		RemoveNativeContentModuleTestCallback(NativeName);
		Implementation.RemoveStartupScriptAllowPath(OverrideOwner);
		Implementation.UnregisterPythonContentAllowAllOverride(OverrideOwner);
	};
	if (!Exec(*this, *Python, FString::Printf(TEXT("__import__('builtins')._pycontenttest_%s = {'path_runs': 0, 'settings_runs': 0}\n"), *First.GetTag()))
		|| !TestTrue(TEXT("Withdrawing startup written"), FFileHelper::SaveStringToFile(
			FString::Printf(TEXT("__import__('builtins').%s()\n"), *NativeName), *(First.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Later path startup written"), FFileHelper::SaveStringToFile(
			First.StateEntry(TEXT("path_runs")) + TEXT(" += 1\n"), *(Later.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Settings startup written"), FFileHelper::SaveStringToFile(
			First.StateEntry(TEXT("settings_runs")) + TEXT(" += 1\n"), *SettingsFilename)))
	{
		return false;
	}
	if (bWithdrawFromSitePackages)
	{
		const FString SitePath = First.GetPythonDir() / PyUtil::GetSitePackageSubdirs()[0];
		if (!TestTrue(TEXT("Withdrawal site-packages directory created"), IFileManager::Get().MakeDirectory(*SitePath, true))
			|| !TestTrue(TEXT("Withdrawing .pth file written"), FFileHelper::SaveStringToFile(
				FString::Printf(TEXT("import builtins; builtins.%s()\n"), *NativeName), *(SitePath / TEXT("withdraw.pth")))))
		{
			return false;
		}
	}

	{
		FPyScopedGIL GIL;
		FPyObjectPtr SavedSystemPath = FPyObjectPtr::NewReference(PySys_GetObject("path"));
		FPyObjectPtr StartupPaths = FPyObjectPtr::StealReference(Py_BuildValue("[ss]", TCHAR_TO_UTF8(*First.GetPythonDir()), TCHAR_TO_UTF8(*Later.GetPythonDir())));
		if (!SavedSystemPath || !StartupPaths)
		{
			PyUtil::LogPythonError();
			return false;
		}
		ON_SCOPE_EXIT
		{
			if (PySys_SetObject("path", SavedSystemPath) != 0)
			{
				PyUtil::LogPythonError();
			}
		};
		if (PySys_SetObject("path", StartupPaths) != 0)
		{
			PyUtil::LogPythonError();
			return false;
		}

		UPythonScriptPluginSettings* Settings = GetMutableDefault<UPythonScriptPluginSettings>();
		TArray<FString> SavedStartupScripts = MoveTemp(Settings->StartupScripts);
		TArray<FString> SavedDeferredCommands = MoveTemp(Implementation.DeferredCommands);
		FSimpleMulticastDelegate SavedInitializedDelegate = MoveTemp(Implementation.OnPythonInitializedDelegate);
		ON_SCOPE_EXIT
		{
			Settings->StartupScripts = MoveTemp(SavedStartupScripts);
			Implementation.DeferredCommands = MoveTemp(SavedDeferredCommands);
			Implementation.OnPythonInitializedDelegate = MoveTemp(SavedInitializedDelegate);
		};
		Settings->StartupScripts = { SettingsFilename };
		Implementation.DeferredCommands.Reset();
		Implementation.OnPythonInitializedDelegate.Clear();
		TGuardValue<bool> Initializing(Implementation.bIsFullyInitialized, false);
		TestTrue(TEXT("First content mounted before interpreter startup"), First.Mount(false));
		TestTrue(TEXT("Later content mounted before interpreter startup"), Later.Mount(false));
		if (bUsePathGrants)
		{
			const TArray<FString> Paths = { First.GetPackageRoot() + TEXT("/"), Later.GetPackageRoot() + TEXT("/") };
			Implementation.SetStartupScriptAllowPaths(OverrideOwner, Paths);
		}
		else
		{
			Implementation.RegisterPythonContentAllowAllOverride(OverrideOwner);
		}
		Implementation.RunStartupScripts();

		TestEqual(TEXT("First initialization withdrew permission"), FirstRuns, 1);
		TestTrue(TEXT("No startup override owner remains"), Implementation.StartupScriptAllowAllOwners.IsEmpty());
		TestEqual(TEXT("Later content startup was denied"), EvalInt(*this, *Python, First.StateEntry(TEXT("path_runs"))), 0);
		TestEqual(TEXT("Later settings startup was denied"), EvalInt(*this, *Python, First.StateEntry(TEXT("settings_runs"))), 0);
		TestFalse(TEXT("Startup withdrawal is reconciled before initialization returns"), Implementation.bPendingContentModulePermissionReconciliation);
		TestFalse(TEXT("Startup withdrawal removes the admitted content path"), PyUtil::GetSystemPaths().Contains(First.GetPythonDir()));
		TestTrue(TEXT("Startup withdrawal purges the startup module"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'_ue_content_init_%s' not in __import__('sys').modules"), *First.GetContentModuleName())));
	}
	return !HasAnyErrors();
}
#endif // WITH_EDITOR

bool FPythonContentModuleLifecycleTestBase::RunContentModuleAllowAllOverride(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	IConsoleVariable* RestrictiveModeCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycleCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode cvar exists"), RestrictiveModeCVar)
		|| !TestNotNull(TEXT("Dynamic lifecycle cvar exists"), DynamicLifecycleCVar))
	{
		return false;
	}
	FScopedContentModulePermissions Permissions(*FPythonScriptPlugin::Get(), *RestrictiveModeCVar, *DynamicLifecycleCVar);

	// One content module the allow paths deny and one they permit, so the override can be seen to touch only the first
	FContentModuleFixture DeniedFixture(TEXT("O"));
	Permissions.AddContentModule(DeniedFixture.GetContentModuleName());
	DeniedFixture.WriteScripts(EFixtureResources::ClassOnly);
	FContentModuleEventRecorder DeniedRecorder(*Python, DeniedFixture);
	TestTrue(TEXT("Denied fixture mounted"), DeniedFixture.Mount(/*bAllowStartupScriptInRestrictiveMode*/false));
	TestEqual(TEXT("Denied content module stays pending under the allow paths alone"), DeniedRecorder.LoadedCount, 0);

	FContentModuleFixture PermittedFixture(TEXT("Q"));
	Permissions.AddContentModule(PermittedFixture.GetContentModuleName());
	if (!WriteDualCallbackScripts(*this, PermittedFixture, DeniedFixture))
	{
		return false;
	}
	FContentModuleEventRecorder PermittedRecorder(*Python, PermittedFixture);
	TestTrue(TEXT("Permitted fixture mounted"), PermittedFixture.Mount());
	TestEqual(TEXT("Permitted content module loaded on mount"), PermittedRecorder.LoadedCount, 1);

	const FName OverrideOwner(*(DeniedFixture.GetTag() + TEXT("AllowAll")));
	ON_SCOPE_EXIT
	{
		Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
	};

	Python->RegisterPythonContentAllowAllOverride(OverrideOwner);
	TestEqual(TEXT("Override ran the denied content module's start-up script"), DeniedRecorder.LoadedCount, 1);
	TestEqual(TEXT("Denied content module's start-up script ran once"), EvalInt(*this, *Python, DeniedFixture.StateEntry(TEXT("init_ran"))), 1);
	TestNotNull(TEXT("Denied content module's generated class exists while the override is held"), FindObject<UClass>(nullptr, *DeniedFixture.GeneratedTypePath(TEXT("Object"))));

	const TRefCountPtr<UE::PackageName::IMountPoint> OriginalMount = FPackageName::FindMountPointByRootPackageName(DeniedFixture.GetMountPoint() + TEXT("/"));
	Exec(*this, *Python, FString::Printf(TEXT("import %s\n%s.register_dual('%s', 'dual')\n"), *PermittedFixture.GetModuleName(), *PermittedFixture.GetModuleName(), *DeniedFixture.GetContentModuleName()));
	Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
	TestEqual(TEXT("Temporary unload consumes the dual registration"), Eval(*this, *Python, PermittedFixture.StateEntry(TEXT("dual_calls"))), FString(TEXT("['dual']")));
	TestEqual(TEXT("Permission callback saw both dependencies alive"), Eval(*this, *Python, PermittedFixture.StateEntry(TEXT("dual_resources"))), FString(TEXT("[True]")));
	TestTrue(TEXT("Temporary unload preserves the original content mount"), OriginalMount && OriginalMount->IsMounted()
		&& OriginalMount == FPackageName::FindMountPointByRootPackageName(DeniedFixture.GetMountPoint() + TEXT("/")));
	TestEqual(TEXT("Withdrawing the override unloaded the denied content module"), DeniedRecorder.UnloadingCount, 1);
	TestNull(TEXT("Denied content module's generated class is gone"), FindObject<UClass>(nullptr, *DeniedFixture.GeneratedTypePath(TEXT("Object"))));
	TestFalse(TEXT("Denied content module's module is gone from sys.modules"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *DeniedFixture.GetModuleName())));
	{
		TArray<FPythonContentModuleInfo> ContentModules;
		Python->GetPythonContentModules(ContentModules);
		TestFalse(TEXT("Denied Python Content Module is no longer listed as loaded"), ContentModules.ContainsByPredicate([&DeniedFixture](const FPythonContentModuleInfo& InContentModule) { return InContentModule.Name == DeniedFixture.GetContentModuleName(); }));
		TestTrue(TEXT("Permitted Python Content Module is still listed as loaded"), ContentModules.ContainsByPredicate([&PermittedFixture](const FPythonContentModuleInfo& InContentModule) { return InContentModule.Name == PermittedFixture.GetContentModuleName(); }));
	}

	// The unloaded content module went back to pending, so a second hold runs it again. A grant that lands while the override
	// is held makes it permitted in its own right, so this time withdrawing the override must leave it loaded.
	Python->RegisterPythonContentAllowAllOverride(OverrideOwner);
	TestEqual(TEXT("Second hold ran the denied content module's start-up script again"), DeniedRecorder.LoadedCount, 2);
	TestNotNull(TEXT("Reload recreates the denied content module's generated class"), FindObject<UClass>(nullptr, *DeniedFixture.GeneratedTypePath(TEXT("Object"))));
	TestEqual(TEXT("Denied content module's start-up script ran once on the second hold"), EvalInt(*this, *Python, DeniedFixture.StateEntry(TEXT("init_ran"))), 1);
	const FName GrantOwner(*(DeniedFixture.GetTag() + TEXT("Allow")));
	Python->AddStartupScriptAllowPath(GrantOwner, DeniedFixture.GetPackageRoot() + TEXT("/"));
	ON_SCOPE_EXIT
	{
		Python->RemoveStartupScriptAllowPath(GrantOwner);
	};
	Python->UnregisterPythonContentAllowAllOverride(OverrideOwner);
	TestEqual(TEXT("ContentModule granted while the override was held stays loaded when the override goes"), DeniedRecorder.UnloadingCount, 1);

	TestEqual(TEXT("Permitted content module loaded exactly once throughout"), PermittedRecorder.LoadedCount, 1);
	TestEqual(TEXT("Permitted content module was never unloaded"), PermittedRecorder.UnloadingCount, 0);
	FContentModuleFixture* Fixtures[] = { &DeniedFixture, &PermittedFixture };
	UnmountFixtures(*Python, Fixtures);
	TestEqual(TEXT("Neither reload nor the second dependency revives the registration"), Eval(*this, *Python, PermittedFixture.StateEntry(TEXT("dual_calls"))), FString(TEXT("['dual']")));
	TestTrue(TEXT("Consumed permission callback retains no callable"), EvalBool(*this, *Python, PermittedFixture.StateEntry(TEXT("dual_refs")) + TEXT("['dual']() is None")));
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunAdditionalPathRemoval(
	IPythonScriptPlugin& Python,
	const PythonContentModuleLifecycleTests::FContentModuleFixture& Mounted,
	const PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder)
{
	using namespace PythonContentModuleLifecycleTests;
	FContentModuleFixture Additional(TEXT("NamedExtra"));
	const FName Owner(*Additional.GetTag());
	IPythonAdditionalPaths& Paths = Python.GetAdditionalPathsInterface();
	ON_SCOPE_EXIT
	{
		Paths.RemoveAdditionalPaths(Owner);
	};
	TestTrue(TEXT("A naming root can match an active engine mount"), Paths.AddAdditionalPath(Additional.GetPythonDir(), Owner, Mounted.GetMountPoint()));
	TestTrue(TEXT("Native additional-path removal succeeds"), Paths.RemoveAdditionalPath(Additional.GetPythonDir(), Owner));
	TestTrue(TEXT("Path can be added again"), Paths.AddAdditionalPath(Additional.GetPythonDir(), Owner, Mounted.GetMountPoint()));
	TestTrue(TEXT("Native bulk removal succeeds"), Paths.RemoveAdditionalPaths(Owner));
	TestEqual(TEXT("Matching naming roots never trigger content module teardown"), Recorder.UnloadingCount, 0);
	TestNotNull(TEXT("Mounted content module's generated type survived"), FindObject<UClass>(nullptr, *Mounted.GeneratedTypePath(TEXT("Object"))));
	return true;
}


bool FPythonContentModuleLifecycleTestBase::RunAdditionalPathNaming(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture First(TEXT("Naming"));
	FContentModuleFixture Second(TEXT("NamingSibling"));
	const FString ChildPath = First.GetPythonDir() / TEXT("Child");
	TestTrue(TEXT("Nested directory created"), IFileManager::Get().MakeDirectory(*ChildPath, true));
	const FString NamingRoot = TEXT("/Engine/") + First.GetTag();
	const FName Owner(*First.GetTag());
	const FName OtherOwner(*Second.GetTag());
	IPythonAdditionalPaths& Paths = Python->GetAdditionalPathsInterface();
	ON_SCOPE_EXIT
	{
		Paths.RemoveAdditionalPaths(Owner);
		Paths.RemoveAdditionalPaths(OtherOwner);
	};
	TestTrue(TEXT("First naming root registered"), Paths.AddAdditionalPath(First.GetPythonDir(), Owner, NamingRoot));
	TestTrue(TEXT("A second directory can share the naming root"), Paths.AddAdditionalPath(Second.GetPythonDir(), Owner, NamingRoot));
	TestTrue(TEXT("Nested directories and naming roots are allowed"), Paths.AddAdditionalPath(ChildPath + TEXT("//Ignored/../."), OtherOwner, NamingRoot / TEXT("Nested")));
	TestFalse(TEXT("An existing sys.path entry cannot acquire another owner"), Paths.AddAdditionalPath(First.GetPythonDir(), OtherOwner, NamingRoot / TEXT("Other")));
	FString Converted;
	TestTrue(TEXT("Nested conversion succeeded"), Paths.TryConvertFilenameToAdditionalPathMountPoint(ChildPath / TEXT("tool.py"), Converted));
	TestEqual(TEXT("Longest directory match controls naming"), Converted, NamingRoot / TEXT("Nested/tool"));
	TestTrue(TEXT("Nested path removed"), Paths.RemoveAdditionalPaths(OtherOwner));
	Converted.Reset();
	TestTrue(TEXT("Parent mapping remains"), Paths.TryConvertFilenameToAdditionalPathMountPoint(ChildPath / TEXT("tool.py"), Converted));
	TestEqual(TEXT("Conversion falls back to parent mapping"), Converted, NamingRoot / TEXT("Child/tool"));
	TestNull(TEXT("Naming paths are not managed content modules"), FPythonScriptPlugin::Get()->FindContentModuleForFilename(ChildPath / TEXT("tool.py")));
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleOverlappingContentPaths(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	FContentModuleFixture ParentFixture(TEXT("OverlapParent"));
	FContentModuleFixture ChildFixture(TEXT("OverlapChild"), ParentFixture.GetPythonDir());
	ChildFixture.WriteScripts(EFixtureResources::ClassOnly);
	FContentModuleEventRecorder ChildRecorder(*Python, ChildFixture);
	if (!TestTrue(TEXT("Child content module mounted first"), ChildFixture.Mount()))
	{
		return false;
	}
	const FString ParentMountPoint = TEXT("/Engine/") + ParentFixture.GetTag();
	const FString ParentContentPath = FPaths::GetPath(ParentFixture.GetPythonDir()) + TEXT("/");
	const FName ParentAllowOwner(*ParentFixture.GetTag());
	Python->AddStartupScriptAllowPath(ParentAllowOwner, ParentMountPoint / TEXT("Python/"));
	TArray<FString> SystemPathsBefore;
	{
		FPyScopedGIL GIL;
		SystemPathsBefore = PyUtil::GetSystemPaths();
	}
	FPackageName::RegisterMountPoint(ParentMountPoint + TEXT("/"), ParentContentPath);
	bool bParentMounted = true;
	ON_SCOPE_EXIT
	{
		if (bParentMounted)
		{
			FPackageName::UnRegisterMountPoint(ParentMountPoint + TEXT("/"), ParentContentPath);
		}
		Python->RemoveStartupScriptAllowPath(ParentAllowOwner);
	};
	TestFalse(TEXT("Explicit load also rejects an overlapping content module"), Python->LoadPythonContentModule(ParentMountPoint.RightChop(1)));
	{
		FPyScopedGIL GIL;
		TestTrue(TEXT("Rejected content module did not add search paths"), SystemPathsBefore == PyUtil::GetSystemPaths());
	}
	FPackageName::UnRegisterMountPoint(ParentMountPoint + TEXT("/"), ParentContentPath);
	bParentMounted = false;
	TestEqual(TEXT("Dismounting rejected parent did not unload child"), ChildRecorder.UnloadingCount, 0);
	TestNotNull(TEXT("Child class survived rejected parent dismount"), FindObject<UClass>(nullptr, *ChildFixture.GeneratedTypePath(TEXT("Object"))));
	TestTrue(TEXT("Child module survived rejected parent dismount"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *ChildFixture.GetModuleName())));
	{
		FPyScopedGIL GIL;
		TestTrue(TEXT("Dismounting rejected parent preserved child search paths"), SystemPathsBefore == PyUtil::GetSystemPaths());
	}
	ChildFixture.Unmount();

	FPackageName::RegisterMountPoint(ParentMountPoint + TEXT("/"), ParentContentPath);
	bParentMounted = true;
	TestTrue(TEXT("Parent can load once the child owner is removed"), Python->LoadPythonContentModule(ParentMountPoint.RightChop(1)));
	{
		TArray<FPythonContentModuleInfo> ContentModules;
		Python->GetPythonContentModules(ContentModules);
		if (!TestTrue(TEXT("Parent completed loading before testing teardown"), ContentModules.ContainsByPredicate([&ParentMountPoint](const FPythonContentModuleInfo& ContentModule)
		{
			return ContentModule.Name == ParentMountPoint.RightChop(1);
		})))
		{
			return false;
		}
	}
	const FString ChildMountPoint = TEXT("/") + ChildFixture.GetTag();
	const FString ChildContentPath = FPaths::GetPath(ChildFixture.GetPythonDir()) + TEXT("/");
	FPackageName::RegisterMountPoint(ChildMountPoint + TEXT("/"), ChildContentPath);
	TestFalse(TEXT("Child content module rejected when parent was first"), Python->LoadPythonContentModule(ChildMountPoint.RightChop(1)));
	FPackageName::UnRegisterMountPoint(ChildMountPoint + TEXT("/"), ChildContentPath);

	bool bCheckedDuringUnload = false;
	const FDelegateHandle Handle = Python->OnPythonContentModuleUnloading().AddLambda([this, Python, &ChildContentPath, &ChildMountPoint, &ParentMountPoint, &bCheckedDuringUnload](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == ParentMountPoint.RightChop(1))
		{
			bCheckedDuringUnload = true;
			FPackageName::RegisterMountPoint(ChildMountPoint + TEXT("/"), ChildContentPath);
			TestFalse(TEXT("Unloading parent still excludes nested directories"), Python->LoadPythonContentModule(ChildMountPoint.RightChop(1)));
			FPackageName::UnRegisterMountPoint(ChildMountPoint + TEXT("/"), ChildContentPath);
		}
	});
	FPackageName::UnRegisterMountPoint(ParentMountPoint + TEXT("/"), ParentContentPath);
	bParentMounted = false;
	Python->OnPythonContentModuleUnloading().Remove(Handle);
	TestTrue(TEXT("Checked nested registration during content teardown"), bCheckedDuringUnload);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleRemovedProducerRestore(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	IConsoleVariable* RestrictiveMode = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonInRestrictiveMode"));
	IConsoleVariable* DynamicLifecycle = IConsoleManager::Get().FindConsoleVariable(TEXT("Engine.Python.IsPythonLifeCycleDynamic"));
	if (!TestNotNull(TEXT("Restrictive mode exists"), RestrictiveMode)
		|| !TestNotNull(TEXT("Dynamic lifecycle cvar exists"), DynamicLifecycle))
	{
		return false;
	}
	FScopedContentModulePermissions Permissions(*FPythonScriptPlugin::Get(), *RestrictiveMode, *DynamicLifecycle);

	FContentModuleFixture SelfRemovedContent(TEXT("SelfRemovedContent"));
	FContentModuleFixture RemovedContent(TEXT("RemovedContent"));
	FContentModuleFixture OtherRetainedContent(TEXT("OtherRetainedContent"));
	FContentModuleFixture RemappedContent(TEXT("RemappedContent"));
	FContentModuleFixture RetainedContent(TEXT("RetainedContent"));
	FContentModuleFixture ReplacementContent(TEXT("ReplacementContent"));
	FContentModuleFixture* Fixtures[] = { &SelfRemovedContent, &RemovedContent, &OtherRetainedContent, &RemappedContent, &RetainedContent };
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		Permissions.AddContentModule(Fixture->GetContentModuleName());
		const FString Script = FString::Printf(TEXT("import builtins\nbuiltins.__dict__.setdefault('_pycontenttest_%s', {'init_ran': 0})['init_ran'] += 1\n"), *Fixture->GetTag());
		if (!TestTrue(TEXT("Startup counter written"), FFileHelper::SaveStringToFile(Script, *(Fixture->GetPythonDir() / TEXT("init_unreal.py")))))
		{
			return false;
		}
		if (!TestTrue(TEXT("Fixture registered"), Fixture->Mount()))
		{
			return false;
		}
	}

	const FString SelfRemovedContentMount = SelfRemovedContent.GetMountPoint();
	const FString RemappedMount = RemappedContent.GetMountPoint();
	const FString ReplacementContentPath = FPaths::GetPath(ReplacementContent.GetPythonDir()) + TEXT("/");
	const FString ReplacementScript = FString::Printf(TEXT("import builtins\nbuiltins.__dict__.setdefault('_pycontenttest_%s', {'init_ran': 0})['init_ran'] += 1\n"), *ReplacementContent.GetTag());
	if (!TestTrue(TEXT("Replacement startup counter written"), FFileHelper::SaveStringToFile(ReplacementScript, *(ReplacementContent.GetPythonDir() / TEXT("init_unreal.py")))))
	{
		return false;
	}
	const TRefCountPtr<UE::PackageName::IMountPoint> OriginalMount = FPackageName::FindMountPointByRootPackageName(RemappedMount + TEXT("/"));
	if (!TestTrue(TEXT("Original content mount exists"), OriginalMount && OriginalMount->IsMounted()))
	{
		return false;
	}

	bool bReplacementMounted = false;
	const FName GrantOwner(*(SelfRemovedContent.GetTag() + TEXT("Grant")));
	ON_SCOPE_EXIT
	{
		UnmountFixtures(*Python, Fixtures);
		Python->RemoveStartupScriptAllowPath(GrantOwner);
		if (bReplacementMounted)
		{
			FPackageName::UnRegisterMountPoint(RemappedMount + TEXT("/"), ReplacementContentPath);
		}
	};

	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		TestEqual(TEXT("Fixture started once"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("init_ran"))), 1);
	}

	// Exercise the restoration path without enabling allow-all for unrelated project scripts.
	TArray<FString> ContentModuleNames;
	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		ContentModuleNames.Add(Fixture->GetContentModuleName());
		Python->RemoveStartupScriptAllowPath(FName(*Fixture->GetTag()));
	}

	const FDelegateHandle Handle = Python->OnPythonContentModuleUnloading().AddLambda(
		[&SelfRemovedContent, &RemovedContent, &RemappedContent, &RetainedContent, &SelfRemovedContentMount, &RemappedMount, &ReplacementContentPath, &bReplacementMounted](const FPythonContentModuleInfo& ContentModule)
		{
			if (ContentModule.Name == SelfRemovedContentMount.RightChop(1))
			{
				SelfRemovedContent.Unmount();
			}
			else if (ContentModule.Name == RetainedContent.GetContentModuleName())
			{
				// A later content module can invalidate an earlier content module's producer in the same batch.
				RemovedContent.Unmount();
			}
			else if (ContentModule.Name == RemappedMount.RightChop(1))
			{
				RemappedContent.Unmount();
				FPackageName::RegisterMountPoint(RemappedMount + TEXT("/"), ReplacementContentPath);
				bReplacementMounted = true;
			}
		});
	FPythonScriptPlugin* PythonImplementation = FPythonScriptPlugin::Get();
	const int32 RetainedContentModuleIndex = PythonImplementation->FindPythonContentModuleIndex(RetainedContent.GetContentModuleName());
	if (!TestTrue(TEXT("Retained fixture is registered before permission teardown"), RetainedContentModuleIndex != INDEX_NONE))
	{
		Python->OnPythonContentModuleUnloading().Remove(Handle);
		return false;
	}
	const uint64 RetainedGeneration = PythonImplementation->PythonContentModules[RetainedContentModuleIndex].Generation;
	{
		FScopedContentLifecycleFailure Failure("_ue_block_imports");
		if (!TestTrue(TEXT("Import-blocker failure installed"), Failure.IsInstalled()))
		{
			Python->OnPythonContentModuleUnloading().Remove(Handle);
			return false;
		}
		AddExpectedError(TEXT("Injected content lifecycle failure"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		IgnoreTracebackMarkerLines(*this);
		AddExpectedError(TEXT("File \"<string>\", line 2, in fail"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("failed to block imports from closing roots"), EAutomationExpectedErrorFlags::Contains, 1);
		PythonImplementation->UnloadPythonContentModulesToPending(ContentModuleNames);
	}
	Python->OnPythonContentModuleUnloading().Remove(Handle);
	TestTrue(TEXT("Failed permission teardown stays pending"), PythonImplementation->IsPythonContentModuleUnloadPending(RetainedContent.GetContentModuleName()));
	const int32 ContentModuleIndex = PythonImplementation->FindPythonContentModuleIndex(RetainedContent.GetContentModuleName());
	if (TestTrue(TEXT("Failed permission teardown remains tracked"), ContentModuleIndex != INDEX_NONE))
	{
		TestEqual(TEXT("Failed permission teardown does not re-register content"), PythonImplementation->PythonContentModules[ContentModuleIndex].Generation, RetainedGeneration);
	}
	TestNull(TEXT("Replacement mount waits for failed cleanup"), PythonImplementation->FindContentModuleForFilename(ReplacementContent.GetPythonDir() / TEXT("init_unreal.py")));
	{
		FScopedContentLifecycleFailure Failure("_ue_purge_modules");
		if (!TestTrue(TEXT("Module-purge failure installed"), Failure.IsInstalled()))
		{
			return false;
		}
		AddExpectedError(TEXT("Injected content lifecycle failure"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
		IgnoreTracebackMarkerLines(*this);
		AddExpectedError(TEXT("File \"<string>\", line 2, in fail"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Cannot finish purging Python content modules"), EAutomationExpectedErrorFlags::Contains, 1);
		PythonImplementation->NextDeferredContentModuleCheckTime = 0.0;
		PythonImplementation->ProcessDeferredContentModuleUnloads();
	}
	TestTrue(TEXT("Failed deferred purge stays pending"), PythonImplementation->IsPythonContentModuleUnloadPending(RetainedContent.GetContentModuleName()));
	PythonImplementation->NextDeferredContentModuleCheckTime = 0.0;
	PythonImplementation->ProcessDeferredContentModuleUnloads();
	TestFalse(TEXT("Successful retry clears pending unload"), PythonImplementation->IsPythonContentModuleUnloadPending(RetainedContent.GetContentModuleName()));

	TestTrue(TEXT("Permission-driven teardown leaves retained content mounted"), FPackageName::MountPointExists(RetainedContent.GetMountPoint()));
	TestTrue(TEXT("Other retained content remains mounted"), FPackageName::MountPointExists(OtherRetainedContent.GetMountPoint()));
	TestTrue(TEXT("Callback replaced the effective content mount"), bReplacementMounted);
	TestFalse(TEXT("Original mount was unmounted before replacement"), OriginalMount->IsMounted());
	TestTrue(TEXT("Effective mount is a different producer"), FPackageName::FindMountPointByRootPackageName(RemappedMount + TEXT("/")) != OriginalMount);
	{
		FPyScopedGIL GIL;
		const TArray<FString> SystemPaths = PyUtil::GetSystemPaths();
		TestFalse(TEXT("Removed content path was not restored"), SystemPaths.Contains(SelfRemovedContent.GetPythonDir()));
		TestFalse(TEXT("Dismounted content path was not restored"), SystemPaths.Contains(RemovedContent.GetPythonDir()));
		TestFalse(TEXT("Superseded content path was not restored"), SystemPaths.Contains(RemappedContent.GetPythonDir()));
		TestFalse(TEXT("Replacement content path remains hidden until permission is granted"), SystemPaths.Contains(ReplacementContent.GetPythonDir()));
		TestFalse(TEXT("Surviving content path remains hidden while pending permission"), SystemPaths.Contains(OtherRetainedContent.GetPythonDir()));
		TestFalse(TEXT("Surviving content path remains hidden while pending permission"), SystemPaths.Contains(RetainedContent.GetPythonDir()));
	}

	TestNull(TEXT("Removed content producer left no pending content module"), PythonImplementation->FindContentModuleForFilename(SelfRemovedContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestNull(TEXT("Removed content producer left no pending content module"), PythonImplementation->FindContentModuleForFilename(RemovedContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestNull(TEXT("Superseded content producer left no pending content module"), PythonImplementation->FindContentModuleForFilename(RemappedContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestNotNull(TEXT("Replacement content producer is tracked"), PythonImplementation->FindContentModuleForFilename(ReplacementContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestNotNull(TEXT("Surviving content producer remains tracked while denied"), PythonImplementation->FindContentModuleForFilename(OtherRetainedContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestNotNull(TEXT("Surviving content producer remains tracked while denied"), PythonImplementation->FindContentModuleForFilename(RetainedContent.GetPythonDir() / TEXT("init_unreal.py")));
	TestFalse(TEXT("Replacement startup still requires permission"), EvalBool(*this, *Python, FString::Printf(TEXT("hasattr(__import__('builtins'), '_pycontenttest_%s')"), *ReplacementContent.GetTag())));
	TestEqual(TEXT("Other retained startup still requires permission"), EvalInt(*this, *Python, OtherRetainedContent.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Retained startup still requires permission"), EvalInt(*this, *Python, RetainedContent.StateEntry(TEXT("init_ran"))), 1);
	TArray<FString> StartupScriptPaths;
	StartupScriptPaths.Reserve(UE_ARRAY_COUNT(Fixtures));
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		StartupScriptPaths.Add(Fixture->GetPackageRoot() + TEXT("/"));
	}
	Python->AddStartupScriptAllowPaths(GrantOwner, StartupScriptPaths);
	TestEqual(TEXT("A later grant cannot restart removed content scripts"), EvalInt(*this, *Python, SelfRemovedContent.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("A later grant cannot restart dismounted content scripts"), EvalInt(*this, *Python, RemovedContent.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("A later grant cannot restart superseded content scripts"), EvalInt(*this, *Python, RemappedContent.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("A later grant starts the replacement scripts once"), EvalInt(*this, *Python, ReplacementContent.StateEntry(TEXT("init_ran"))), 1);
	TestEqual(TEXT("Surviving content module can still restart"), EvalInt(*this, *Python, OtherRetainedContent.StateEntry(TEXT("init_ran"))), 2);
	TestEqual(TEXT("Surviving content module can still restart"), EvalInt(*this, *Python, RetainedContent.StateEntry(TEXT("init_ran"))), 2);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleDeferredMount(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	enum class EReplacementState
	{
		Mounted,
		Removed,
		Superseded,
	};
	struct FReplacementCase
	{
		explicit FReplacementCase(EReplacementState InState)
			: State(InState)
		{
		}

		EReplacementState State;
		FContentModuleFixture Original{TEXT("DeferredMountOriginal")};
		FContentModuleFixture Replacement{TEXT("DeferredMountReplacement")};
		FContentModuleFixture Latest{TEXT("DeferredMountLatest")};
		FString MountPoint;
		FName GrantOwner;
	};
	FReplacementCase Cases[] = { FReplacementCase(EReplacementState::Mounted), FReplacementCase(EReplacementState::Removed), FReplacementCase(EReplacementState::Superseded) };
	TArray<FString> ContentModuleNames;
	ON_SCOPE_EXIT
	{
		// Replacements retain the original names, so their final cleanup can share one teardown too.
		Python->UnloadPythonContentModules(ContentModuleNames);
		for (FReplacementCase& Case : Cases)
		{
			Case.Original.Unmount();
			if (!Case.MountPoint.IsEmpty())
			{
				if (Case.State == EReplacementState::Mounted)
				{
					FPackageName::UnRegisterMountPoint(Case.MountPoint, FPaths::GetPath(Case.Replacement.GetPythonDir()) + TEXT("/"));
				}
				else if (Case.State == EReplacementState::Superseded)
				{
					FPackageName::UnRegisterMountPoint(Case.MountPoint, FPaths::GetPath(Case.Latest.GetPythonDir()) + TEXT("/"));
				}
				Python->RemoveStartupScriptAllowPath(Case.GrantOwner);
			}
		}
	};
	for (FReplacementCase& Case : Cases)
	{
		for (const FContentModuleFixture* Fixture : { &Case.Original, &Case.Replacement, &Case.Latest })
		{
			const FString Script = FString::Printf(TEXT("import builtins\nbuiltins.__dict__.setdefault('_pycontenttest_%s', {'init_ran': 0})['init_ran'] += 1\n"), *Fixture->GetTag());
			if (!TestTrue(TEXT("Startup counter written"), FFileHelper::SaveStringToFile(Script, *(Fixture->GetPythonDir() / TEXT("init_unreal.py")))))
			{
				return false;
			}
		}
		Case.Original.Mount();
		Case.MountPoint = Case.Original.GetMountPoint() + TEXT("/");
		Case.GrantOwner = FName(*(Case.Original.GetTag() + TEXT("ReplacementGrant")));
		Python->AddStartupScriptAllowPath(Case.GrantOwner, Case.Original.GetPackageRoot() + TEXT("/"));
		ContentModuleNames.Add(Case.Original.GetContentModuleName());
	}

	const FDelegateHandle Handle = Python->OnPythonContentModuleUnloading().AddLambda([this, Python, &Cases](const FPythonContentModuleInfo& ContentModule)
	{
		for (FReplacementCase& Case : Cases)
		{
			if (ContentModule.Name != Case.Original.GetContentModuleName())
			{
				continue;
			}
			const FString ReplacementPath = FPaths::GetPath(Case.Replacement.GetPythonDir()) + TEXT("/");
			Case.Original.Unmount();
			FPackageName::RegisterMountPoint(Case.MountPoint, ReplacementPath);
			TestFalse(TEXT("Replacement cannot initialize during old teardown"), EvalBool(*this, *Python, FString::Printf(TEXT("hasattr(__import__('builtins'), '_pycontenttest_%s')"), *Case.Replacement.GetTag())));
			if (Case.State != EReplacementState::Mounted)
			{
				FPackageName::UnRegisterMountPoint(Case.MountPoint, ReplacementPath);
			}
			if (Case.State == EReplacementState::Superseded)
			{
				// Avoid overlapping mounts: Asset Registry tracks one watcher per package root.
				FPackageName::RegisterMountPoint(Case.MountPoint, FPaths::GetPath(Case.Latest.GetPythonDir()) + TEXT("/"));
			}
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(Handle);
	};
	TestEqual(TEXT("All original Python content unloaded in one batch"), Python->UnloadPythonContentModules(ContentModuleNames), int32(UE_ARRAY_COUNT(Cases)));
	for (const FReplacementCase& Case : Cases)
	{
		{
			FPyScopedGIL GIL;
			const TArray<FString> SystemPaths = PyUtil::GetSystemPaths();
			TestFalse(TEXT("Old Python path stays removed"), SystemPaths.Contains(Case.Original.GetPythonDir()));
			TestEqual(TEXT("Only an effective replacement gets its Python path"), SystemPaths.Contains(Case.Replacement.GetPythonDir()), Case.State == EReplacementState::Mounted);
			TestEqual(TEXT("Latest producer gets its Python path"), SystemPaths.Contains(Case.Latest.GetPythonDir()), Case.State == EReplacementState::Superseded);
		}
		for (const FContentModuleFixture* Fixture : { &Case.Original, &Case.Replacement, &Case.Latest })
		{
			const int32 ExpectedStarts = Fixture == &Case.Original
				|| (Fixture == &Case.Replacement && Case.State == EReplacementState::Mounted)
				|| (Fixture == &Case.Latest && Case.State == EReplacementState::Superseded) ? 1 : 0;
			const FString Counter = FString::Printf(TEXT("__import__('builtins').__dict__.get('_pycontenttest_%s', {}).get('init_ran', 0)"), *Fixture->GetTag());
			TestEqual(TEXT("Only the effective producer starts, exactly once"), EvalInt(*this, *Python, Counter), ExpectedStarts);
		}
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleScriptRemovalGuard(
	IPythonScriptPlugin& Python,
	PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
	const PythonContentModuleLifecycleTests::FContentModuleEventRecorder& Recorder)
{
	using namespace PythonContentModuleLifecycleTests;
	FString NetworkPath = TEXT("//server/share/Root//Ignored/../Child/.");
	TestTrue(TEXT("UNC path normalized"), PyUtil::NormalizePythonPath(NetworkPath));
	TestEqual(TEXT("UNC prefix preserved"), NetworkPath, FString(TEXT("//server/share/Root/Child")));
	Fixture.WriteScripts(EFixtureResources::ClassOnly);
	const FName Owner(*Fixture.GetTag());
	TestTrue(TEXT("Additional owner registered before the content mount"), Python.GetAdditionalPathsInterface().AddAdditionalPath(Fixture.GetPythonDir(), Owner));
	const FString SitePath = Fixture.GetPythonDir() / PyUtil::GetSitePackageSubdirs()[0];
	TestTrue(TEXT("Site-package directory created"), IFileManager::Get().MakeDirectory(*SitePath, true));
	TestTrue(TEXT("Additional site-package path registered before the content mount"), Python.GetAdditionalPathsInterface().AddAdditionalPath(SitePath, Owner));
	const FString ChildPath = Fixture.GetPythonDir() / TEXT("SiteChild");
	const FString ChildMountPoint = TEXT("/Engine/") + Fixture.GetTag() + TEXT("Child");
	const FName ChildOwner(*(Fixture.GetTag() + TEXT("Site")));
	const FString CounterName = TEXT("_") + Fixture.GetTag().ToLower() + TEXT("_site");
	ON_SCOPE_EXIT
	{
		Python.GetAdditionalPathsInterface().RemoveAdditionalPaths(Owner);
		Python.GetAdditionalPathsInterface().RemoveAdditionalPaths(ChildOwner);
		Python.ExecPythonCommand(*FString::Printf(TEXT("__import__('builtins').__dict__.pop('%s', None)"), *CounterName));
	};
	const FString SiteScript = FString::Printf(TEXT("import unreal, builtins; builtins.%s = unreal.PythonScriptLibrary.add_additional_path(r'%s', '%s', '%s')\n"), *CounterName, *ChildPath, *ChildOwner.ToString(), *ChildMountPoint);
	if (!TestTrue(TEXT("Site child directory created"), IFileManager::Get().MakeDirectory(*ChildPath, true))
		|| !TestTrue(TEXT("Site initialization script written"), FFileHelper::SaveStringToFile(SiteScript, *(SitePath / TEXT("content_module_reservation.pth")))))
	{
		return false;
	}
	TestTrue(TEXT("Managed fixture registered"), Fixture.Mount());
	TestEqual(TEXT("Site-package code can add an ordinary nested path"), Eval(*this, Python, FString::Printf(TEXT("getattr(__import__('builtins'), '%s', None)"), *CounterName)), FString(TEXT("True")));
	TArray<FString> ChildPaths;
	TestTrue(TEXT("Site initialization acquired additional-path ownership"), Python.GetAdditionalPathsInterface().GetAdditionalPaths(ChildOwner, ChildPaths));
	{
		FPyScopedGIL GIL;
		TestTrue(TEXT("Site initialization added the ordinary path"), PyUtil::GetSystemPaths().Contains(ChildPath));
	}
	TArray<FPythonContentModuleInfo> ContentModules;
	Python.GetPythonContentModules(ContentModules);
	TestFalse(TEXT("Named extra path did not become an independent content module"), ContentModules.ContainsByPredicate([&ChildMountPoint](const FPythonContentModuleInfo& ContentModule) { return ContentModule.Name == ChildMountPoint.RightChop(1); }));
	const FString LoosePath = Fixture.GetPythonDir() / TEXT("Loose");
	TestTrue(TEXT("Ordinary path directory created"), IFileManager::Get().MakeDirectory(*LoosePath, true));
	TestTrue(TEXT("Ordinary path added for same owner"), Python.GetAdditionalPathsInterface().AddAdditionalPath(LoosePath, Owner));

	Exec(*this, Python, FString::Printf(TEXT(
		"import unreal\n"
		"state = %s\n"
		"state['single_rejected'] = False\n"
		"state['bulk_rejected'] = False\n"
		"try:\n"
		"    unreal.PythonScriptLibrary.remove_additional_path(r'%s', '%s')\n"
		"except RuntimeError:\n"
		"    state['single_rejected'] = True\n"
		"try:\n"
		"    unreal.PythonScriptLibrary.remove_additional_paths('%s')\n"
		"except RuntimeError:\n"
		"    state['bulk_rejected'] = True\n"), *Fixture.State(), *Fixture.GetPythonDir(), *Owner.ToString(), *Owner.ToString()));
	TestTrue(TEXT("Single script removal raised RuntimeError"), EvalBool(*this, Python, Fixture.StateEntry(TEXT("single_rejected"))));
	TestTrue(TEXT("Bulk script removal raised RuntimeError"), EvalBool(*this, Python, Fixture.StateEntry(TEXT("bulk_rejected"))));
	TArray<FString> OwnedPaths;
	Python.GetAdditionalPathsInterface().GetAdditionalPaths(Owner, OwnedPaths);
	TestEqual(TEXT("Rejected bulk removal did not partially modify ownership"), OwnedPaths.Num(), 3);
	TestEqual(TEXT("ContentModule never entered teardown"), Recorder.UnloadingCount, 0);
	TestNotNull(TEXT("Generated class remains alive"), FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))));
	TestTrue(TEXT("Script can still remove its ordinary path"), EvalBool(*this, Python, FString::Printf(TEXT("__import__('unreal').PythonScriptLibrary.remove_additional_path(r'%s', '%s')"), *LoosePath, *Owner.ToString())));
	TestTrue(TEXT("Native owner can release its main-path registration"), Python.GetAdditionalPathsInterface().RemoveAdditionalPath(Fixture.GetPythonDir(), Owner));
	TestTrue(TEXT("Native owner can release its remaining registrations"), Python.GetAdditionalPathsInterface().RemoveAdditionalPaths(Owner));
	{
		FPyScopedGIL GIL;
		const TArray<FString> SystemPaths = PyUtil::GetSystemPaths();
		TestTrue(TEXT("Main search path remains owned by the mount"), SystemPaths.Contains(Fixture.GetPythonDir()));
		TestTrue(TEXT("Site-package search path remains owned by the mount"), SystemPaths.Contains(SitePath));
	}
	TestEqual(TEXT("Native registration release did not unload the content module"), Recorder.UnloadingCount, 0);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModulePendingUnloadMount(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FPythonScriptPlugin* Implementation = FPythonScriptPlugin::Get();
	FContentModuleFixture Original(TEXT("PendingMountOriginal"));
	FContentModuleFixture Latest(TEXT("PendingMountLatest"));
	for (const FContentModuleFixture* Fixture : { &Original, &Latest })
	{
		const FString Script = FString::Printf(TEXT("import builtins\nbuiltins.__dict__.setdefault('_pycontenttest_%s', {'init_ran': 0})['init_ran'] += 1\n"), *Fixture->GetTag());
		if (!TestTrue(TEXT("Startup counter written"), FFileHelper::SaveStringToFile(Script, *(Fixture->GetPythonDir() / TEXT("init_unreal.py")))))
		{
			return false;
		}
	}
	FContentModuleEventRecorder Recorder(*Python, Original);
	Original.Mount();
	const FString MountPoint = Original.GetMountPoint() + TEXT("/");
	const FString OriginalPath = FPaths::GetPath(Original.GetPythonDir()) + TEXT("/");
	const FString LatestPath = FPaths::GetPath(Latest.GetPythonDir()) + TEXT("/");
	const FName GrantOwner(*(Original.GetTag() + TEXT("RemountGrant")));
	Python->AddStartupScriptAllowPath(GrantOwner, Original.GetPackageRoot() + TEXT("/"));
	const bool bRemoved = Parameters == TEXT("Removed");
	const bool bSuperseded = Parameters == TEXT("Superseded");
	const FString CallbackName = TEXT("_") + Original.GetTag().ToLower() + TEXT("_remount");
	int32 CallbackCount = 0;
	FNativeContentModuleTestCallback Context;
	Context.Callback = [this, Implementation, &Original, &MountPoint, &OriginalPath, &LatestPath, &Recorder, &CallbackCount, bRemoved, bSuperseded]()
	{
		++CallbackCount;
		Original.Unmount();
		TestTrue(TEXT("Unmount waits for the fixture's executing Python frame"), Implementation->IsPythonContentModuleUnloadPending(Original.GetContentModuleName()));
		FPackageName::RegisterMountPoint(MountPoint, OriginalPath);
		const TRefCountPtr<UE::PackageName::IMountPoint> Producer = FPackageName::FindMountPointByRootPackageName(MountPoint);
		TestTrue(TEXT("Same-name remount is queued before teardown starts"), Implementation->DeferredPythonContentMounts.Contains(Producer));

		// Exercise replay while the old frame still blocks teardown, not just the successful next tick.
		for (int32 Retry = 0; Retry < 2; ++Retry)
		{
			Implementation->NextDeferredContentModuleCheckTime = 0.0;
			Implementation->ProcessDeferredContentModuleUnloads();
			Implementation->ProcessDeferredPythonContentMounts();
			TestTrue(TEXT("Busy retry retains the mount"), Implementation->DeferredPythonContentMounts.Contains(Producer));
		}
		TestEqual(TEXT("Teardown has not run beneath the executing frame"), Recorder.UnloadingCount, 0);
		TestEqual(TEXT("Remount has not initialized beneath the executing frame"), Recorder.LoadedCount, 1);
		if (bRemoved || bSuperseded)
		{
			FPackageName::UnRegisterMountPoint(MountPoint, OriginalPath);
		}
		if (bSuperseded)
		{
			FPackageName::RegisterMountPoint(MountPoint, LatestPath);
		}
	};
	ON_SCOPE_EXIT
	{
		FPackageName::UnRegisterMountPoint(MountPoint, bSuperseded ? LatestPath : OriginalPath);
		Original.Unmount();
		Python->RemoveStartupScriptAllowPath(GrantOwner);
		Implementation->NextDeferredContentModuleCheckTime = 0.0;
		Implementation->ProcessDeferredContentModuleUnloads();
		Implementation->ProcessDeferredPythonContentMounts();
	};
	if (!TestTrue(TEXT("Native remount callback installed"), InstallNativeContentModuleTestCallback(CallbackName, Context)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		RemoveNativeContentModuleTestCallback(CallbackName);
	};
	const FString Filename = Original.GetPythonDir() / TEXT("runtime_remount.py");
	const FString Script = FString::Printf(TEXT(
		"import builtins\n"
		"try:\n"
		"    builtins.%s()\n"
		"    for index in range(1024):\n"
		"        pass\n"
		"except KeyboardInterrupt:\n"
		"    %s['interrupted'] = True\n"), *CallbackName, *Original.State());
	if (!TestTrue(TEXT("Runtime remount script written"), FFileHelper::SaveStringToFile(Script, *Filename)))
	{
		return false;
	}
	FPythonCommandEx Command;
	Command.Command = Filename;
	Command.Flags = EPythonCommandFlags::Unattended;
	TestTrue(TEXT("Fixture script catches cancellation and unwinds"), Python->ExecPythonCommandEx(Command));
	TestEqual(TEXT("Remount requested once from the fixture's script"), CallbackCount, 1);
	TestTrue(TEXT("Unload interrupted the executing fixture"), EvalBool(*this, *Python, Original.StateEntry(TEXT("interrupted"))));

	Implementation->NextDeferredContentModuleCheckTime = 0.0;
	Implementation->Tick(0.0f);
	Implementation->Tick(0.0f);
	TestFalse(TEXT("Old unload request has completed"), Implementation->IsPythonContentModuleUnloadPending(Original.GetContentModuleName()));
	TestEqual(TEXT("Old generation unloaded exactly once"), Recorder.UnloadingCount, 1);
	TestEqual(TEXT("Only an effective mount initializes again"), Recorder.LoadedCount, bRemoved ? 1 : 2);
	TestEqual(TEXT("Original restarts only while its remount remains effective"), EvalInt(*this, *Python, Original.StateEntry(TEXT("init_ran"))), bRemoved || bSuperseded ? 1 : 2);
	const FString LatestStarts = FString::Printf(TEXT("__import__('builtins').__dict__.get('_pycontenttest_%s', {}).get('init_ran', 0)"), *Latest.GetTag());
	TestEqual(TEXT("Only the latest producer starts after supersession"), EvalInt(*this, *Python, LatestStarts), bSuperseded ? 1 : 0);
	{
		FPyScopedGIL GIL;
		const TArray<FString> SystemPaths = PyUtil::GetSystemPaths();
		TestEqual(TEXT("Original path belongs only to an effective remount"), SystemPaths.Contains(Original.GetPythonDir()), !bRemoved && !bSuperseded);
		TestEqual(TEXT("Latest path belongs only to the superseding producer"), SystemPaths.Contains(Latest.GetPythonDir()), bSuperseded);
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleEditorCancellation(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	// A different, live owner keeps the explicit-name check independent of the caller's unload guard, including during startup.
	FContentModuleFixture RegistrationFixture(TEXT("CancellationRegistration"));
	const FString RegistrationScript = TEXT(
		"import unreal\n"
		"def register(content_module):\n"
		"    return unreal.register_python_shutdown_callback(lambda: None, content_module=content_module)\n");
	if (!TestTrue(TEXT("Explicit registration helper written"), FFileHelper::SaveStringToFile(RegistrationScript, *(RegistrationFixture.GetPythonDir() / (RegistrationFixture.GetModuleName() + TEXT(".py")))))
		|| !TestTrue(TEXT("Explicit registration helper mounted"), RegistrationFixture.Mount()))
	{
		return false;
	}
	FContentModuleFixture Runtime(TEXT("RuntimeCancellation"));
	FContentModuleFixture ReloadBeforeFlush(TEXT("ReloadCancellation"));
	FContentModuleFixture DuringStartup(TEXT("StartupCancellation"));
	FContentModuleFixture* Fixtures[] = { &Runtime, &ReloadBeforeFlush, &DuringStartup, &RegistrationFixture };
	const TCHAR* Cases[] = { TEXT("Runtime"), TEXT("ReloadBeforeFlush"), TEXT("DuringStartup") };
	ON_SCOPE_EXIT
	{
		UnmountFixtures(*Python, Fixtures);
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cases); ++Index)
	{
		RunPhase(Cases[Index], [this, &Fixtures, &RegistrationFixture, &Cases, Index]()
		{
			return RunEditorCancellationCase(*Fixtures[Index], RegistrationFixture, Cases[Index]);
		});
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunEditorCancellationCase(
	PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture,
	const PythonContentModuleLifecycleTests::FContentModuleFixture& RegistrationFixture,
	const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	FPythonScriptPlugin* Implementation = FPythonScriptPlugin::Get();
	AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	IgnoreTracebackMarkerLines(*this);

	const bool bDuringStartup = Parameters == TEXT("DuringStartup");
	const bool bReloadBeforeFlush = Parameters == TEXT("ReloadBeforeFlush");
	// Runtime cancellation covers type lifetime; startup and stale-request cases exercise the same purge path.
	const bool bWithTypes = !bDuringStartup && !bReloadBeforeFlush;
	if (!TestTrue(TEXT("Cancellation callback fixture setup"), Fixture.WriteCallbackScripts(bWithTypes)))
	{
		return false;
	}
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	const FString CallbackName = TEXT("_") + Fixture.GetTag().ToLower() + TEXT("_native");
	int32 CallbackCount = 0;
	FNativeContentModuleTestCallback Context;
	Context.Callback = [this, Python, Implementation, &Fixture, &CallbackCount, bWithTypes]()
	{
		if (++CallbackCount == 1)
		{
			TestFalse(TEXT("Editor unload deferred while Python is running"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
		}
		else
		{
			Implementation->ProcessDeferredContentModuleUnloads();
		}
		{
			// Do not execute another Python command while cancellation is pending.
			FPyScopedGIL GIL;
			TestNotNull(TEXT("Module stays alive while the Python frame unwinds"),
				PyDict_GetItemString(PyImport_GetModuleDict(), TCHAR_TO_UTF8(*Fixture.GetModuleName())));
		}
		if (bWithTypes)
		{
			TestNotNull(TEXT("Generated class stays alive while the Python frame unwinds"), FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))));
		}
	};
	if (!TestTrue(TEXT("Native editor callback installed"), InstallNativeContentModuleTestCallback(CallbackName, Context)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		RemoveNativeContentModuleTestCallback(CallbackName);
	};

	const FString Body = FString::Printf(TEXT(
		"import builtins\n"
		"state = %s\n"
		"state['after_cancel'] = False\n"
		"state['finally_ran'] = False\n"
		"try:\n"
		"    builtins.%s()\n"
		"    for index in range(1024):\n"
		"        pass\n"
		"    state['after_cancel'] = True\n"
		"finally:\n"
		"    state['finally_ran'] = True\n"
		"    state['late_implicit_rejected'] = False\n"
		"    state['late_explicit_rejected'] = False\n"
		"    state['late_handles'] = []\n"
		"    try:\n"
		"        state['late_handles'].append(__import__('unreal').register_python_shutdown_callback(lambda: None))\n"
		"    except RuntimeError:\n"
		"        state['late_implicit_rejected'] = True\n"
		"    try:\n"
		"        state['late_handles'].append(__import__('%s').register('%s'))\n"
		"    except RuntimeError:\n"
		"        state['late_explicit_rejected'] = True\n"
		"    builtins.%s()\n"), *Fixture.State(), *CallbackName, *RegistrationFixture.GetModuleName(), *Fixture.GetContentModuleName(), *CallbackName);
	if (bDuringStartup)
	{
		const FString InitScript = FString::Printf(TEXT("import %s\n%s.state['init_ran'] += 1\n"), *Fixture.GetModuleName(), *Fixture.GetModuleName()) + Body;
		TestTrue(TEXT("Cancelling startup script written"), FFileHelper::SaveStringToFile(InitScript, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))));
	}
	else
	{
		TestTrue(TEXT("Fixture loaded"), Fixture.Mount());
	}
	AddExpectedError(TEXT("KeyboardInterrupt"), EAutomationExpectedErrorFlags::Contains, 1);
	const FString TraceFilename = Fixture.GetPythonDir() / (bDuringStartup ? TEXT("init_unreal.py") : TEXT("runtime_cancel.py"));
	AddExpectedMessage(FString::Printf(TEXT("File \"%s\""), *TraceFilename), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	AddExpectedMessage(FString::Printf(TEXT("builtins.%s()"), *CallbackName), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	if (bDuringStartup)
	{
		TestTrue(TEXT("Content mount registered"), Fixture.Mount());
	}
	else
	{
		const FString Filename = Fixture.GetPythonDir() / TEXT("runtime_cancel.py");
		TestTrue(TEXT("Runtime script written"), FFileHelper::SaveStringToFile(Body, *Filename));
		FPythonCommandEx Command;
		Command.Command = Filename;
		Command.Flags = EPythonCommandFlags::Unattended;
		TestFalse(TEXT("ContentModule-owned runtime execution was interrupted"), Python->ExecPythonCommandEx(Command));
	}
	TestTrue(TEXT("Implicit owner registration rejected while unload is deferred"), EvalBool(*this, *Python, Fixture.StateEntry(TEXT("late_implicit_rejected"))));
	TestTrue(TEXT("Explicit name registration from a live owner rejected while unload is deferred"), EvalBool(*this, *Python, Fixture.StateEntry(TEXT("late_explicit_rejected"))));
	Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['late_handles']:\n    __import__('unreal').unregister_python_shutdown_callback(handle)\n"), *Fixture.State()));
	TestEqual(TEXT("Finally ran before teardown"), CallbackCount, 2);
	TestFalse(TEXT("Cancellation stopped the script body"), EvalBool(*this, *Python, Fixture.StateEntry(TEXT("after_cancel"))));
	TestTrue(TEXT("Python finally completed safely"), EvalBool(*this, *Python, Fixture.StateEntry(TEXT("finally_ran"))));
	TestEqual(TEXT("No content module unloading callback ran under the executing frame"), Recorder.UnloadingCount, 0);
	if (bDuringStartup)
	{
		TestEqual(TEXT("Cancelled initialization did not announce a loaded content module"), Recorder.LoadedCount, 0);
	}

	if (bReloadBeforeFlush)
	{
		TestTrue(TEXT("ContentModule can finish unloading once Python returned"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
		TestTrue(TEXT("ContentModule can reload before the old queued request is serviced"), Python->LoadPythonContentModule(Fixture.GetContentModuleName()));
	}
	Implementation->NextDeferredContentModuleCheckTime = 0.0;
	Implementation->ProcessDeferredContentModuleUnloads();
	if (bReloadBeforeFlush)
	{
		TestTrue(TEXT("Stale queued request left the new module and state intact"), EvalBool(*this, *Python,
			FString::Printf(TEXT("__import__('sys').modules.get('%s').state is %s"), *Fixture.GetModuleName(), *Fixture.State())));
		TestEqual(TEXT("Reloaded generation initialized once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("init_ran"))), 1);
		TestEqual(TEXT("Reloaded generation was not torn down"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("torn_down"))), 0);
		TestFalse(TEXT("Reload replaced the cancelled generation's state"), EvalBool(*this, *Python, Fixture.State() + TEXT(".get('finally_ran', False)")));
		TestEqual(TEXT("Only the old generation unloaded"), Recorder.UnloadingCount, 1);
		TestEqual(TEXT("Stale request did not reload the new generation"), Recorder.LoadedCount, 2);
	}
	else
	{
		TestFalse(TEXT("Module was purged after the frame returned"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture.GetModuleName())));
		TestEqual(TEXT("Only fully loaded generations announce unloading"), Recorder.UnloadingCount, bDuringStartup ? 0 : 1);
		TestEqual(TEXT("Deferred generation was torn down once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("torn_down"))), 1);
		if (bWithTypes)
		{
			TestNull(TEXT("ContentModule types were purged after the frame returned"), FindObject<UClass>(nullptr, *Fixture.GeneratedTypePath(TEXT("Object"))));
		}
	}
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleLateCallback(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}

	FContentModuleFixture First(TEXT("LateCallbackFirst"));
	FContentModuleFixture Second(TEXT("LateCallbackSecond"));
	FContentModuleFixture Survivor(TEXT("LateCallbackSurvivor"));
	Survivor.WriteScripts(EFixtureResources::PythonOnly);
	if (!TestTrue(TEXT("Surviving fixture loaded"), Survivor.Mount()))
	{
		return false;
	}
	FContentModuleFixture* Fixtures[] = { &First, &Second };
	for (FContentModuleFixture* Fixture : Fixtures)
	{
		const FContentModuleFixture& Other = Fixture == &First ? Second : First;
		if (!WriteDualCallbackScripts(*this, *Fixture, Other))
		{
			return false;
		}
		const FString OtherContentModuleName = Fixture == &First ? Second.GetTag() : First.GetTag();
		const FString ModuleFilename = Fixture->GetPythonDir() / Fixture->GetModuleName() + TEXT(".py");
		FString Module;
		if (!TestTrue(TEXT("Fixture module read"), FFileHelper::LoadFileToString(Module, *ModuleFilename)))
		{
			return false;
		}
		Module += FString::Printf(TEXT(
			"import weakref\n"
			"state.update(late_rejected=[], late_handles=[], late_refs=[], late_called=0, after_error=False)\n"
			"def _probe_late_callbacks():\n"
			"    for kwargs in ({}, {'content_module': '%s'}, {'content_module': '%s'}, {'content_module': '%s'}, {'content_module': None}, {'content_module': ''}):\n"
			"        def late():\n"
			"            state['late_called'] += 1\n"
			"        state['late_refs'].append(weakref.ref(late))\n"
			"        try:\n"
			"            state['late_handles'].append(unreal.register_python_shutdown_callback(late, **kwargs))\n"
			"        except RuntimeError as error:\n"
			"            state['late_rejected'].append(str(error))\n"
			"    del late\n"
			"unreal.register_python_shutdown_callback(_probe_late_callbacks)\n"), *Fixture->GetTag(), *OtherContentModuleName, *Survivor.GetContentModuleName());
		if (Fixture == &First)
		{
			Module += TEXT(
				"def _uncaught_late_callback():\n"
				"    unreal.register_python_shutdown_callback(_uncaught_late_callback)\n"
				"    state['after_error'] = True\n"
				"unreal.register_python_shutdown_callback(_uncaught_late_callback)\n");
		}
		if (!TestTrue(TEXT("Late-callback fixture written"), FFileHelper::SaveStringToFile(Module, *ModuleFilename))
			|| !TestTrue(TEXT("Late-callback fixture loaded"), Fixture->Mount()))
		{
			return false;
		}
	}

	int32 UnloadingEvents = 0;
	const FDelegateHandle UnloadingHandle = Python->OnPythonContentModuleUnloading().AddLambda([this, Python, &First, &Survivor, &UnloadingEvents](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == First.GetContentModuleName())
		{
			++UnloadingEvents;
			TestTrue(TEXT("ContentModule is closing before native unloading listeners run"), FPythonScriptPlugin::Get()->IsPythonContentModuleUnloading(ContentModule.Name));
			Exec(*this, *Python, FString::Printf(TEXT(
				"import unreal\n"
				"state = %s\n"
				"state['listener_rejected'] = False\n"
				"try:\n"
				"    state['late_handles'].append(unreal.register_python_shutdown_callback(lambda: None, content_module='%s'))\n"
				"except RuntimeError:\n"
				"    state['listener_rejected'] = True\n"
				"unreal.register_python_shutdown_callback(lambda state=%s: state.__setitem__('from_other_content_module', state.get('from_other_content_module', 0) + 1), content_module='%s')\n"),
				*First.State(), *First.GetContentModuleName(), *Survivor.State(), *Survivor.GetContentModuleName()));
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(UnloadingHandle);
	};

	AddExpectedError(FString::Printf(TEXT("Cannot register a teardown callback for Python Content Module '%s' because it is unloading."), *First.GetContentModuleName()), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedMessage(TEXT("Traceback (most recent call last):"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	IgnoreTracebackMarkerLines(*this);
	AddExpectedMessage(FString::Printf(TEXT("%s.py\", line"), *First.GetModuleName()), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	AddExpectedMessage(TEXT("unreal.register_python_shutdown_callback(_uncaught_late_callback)"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1, false);
	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		const FContentModuleFixture& Other = Fixture == &First ? Second : First;
		Exec(*this, *Python, FString::Printf(TEXT("import %s\n%s.register_dual('%s', 'dual')\n"), *Fixture->GetModuleName(), *Fixture->GetModuleName(), *Other.GetContentModuleName()));
	}
	const FString ContentModuleNames[] = { First.GetContentModuleName(), Second.GetContentModuleName() };
	TestEqual(TEXT("Both content modules unloaded despite the uncaught callback error"), Python->UnloadPythonContentModules(ContentModuleNames), 2);
	TestFalse(TEXT("Uncaught RuntimeError stopped the offending callback"), EvalBool(*this, *Python, First.StateEntry(TEXT("after_error"))));
	TestTrue(TEXT("Native unloading listener also saw the guard"), EvalBool(*this, *Python, First.StateEntry(TEXT("listener_rejected"))));
	for (const FContentModuleFixture* Fixture : Fixtures)
	{
		TestEqual(TEXT("A callback owned by both batch members runs only once"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_calls"))), FString(TEXT("['dual']")));
		TestEqual(TEXT("Batch callback saw both modules and generated classes alive"), Eval(*this, *Python, Fixture->StateEntry(TEXT("dual_resources"))), FString(TEXT("[True]")));
		TestTrue(TEXT("Batch consumed the dual callback reference"), EvalBool(*this, *Python, Fixture->StateEntry(TEXT("dual_refs")) + TEXT("['dual']() is None")));
		TestEqual(TEXT("Closing registering content module rejects every additional-content module variant"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['late_rejected'])"), *Fixture->State())), 6);
		TestTrue(TEXT("Every rejection explains the unloading state"), EvalBool(*this, *Python, FString::Printf(TEXT("all('because it is unloading' in error for error in %s['late_rejected'])"), *Fixture->State())));
		TestTrue(TEXT("Rejected callbacks retain no references"), EvalBool(*this, *Python, FString::Printf(TEXT("all(ref() is None for ref in %s['late_refs'])"), *Fixture->State())));
		TestEqual(TEXT("No late callback ran"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("late_called"))), 0);
		TestEqual(TEXT("Remaining teardown callbacks ran once"), EvalInt(*this, *Python, Fixture->StateEntry(TEXT("shutdown_cb"))), 1);
		TestNull(TEXT("Generated types were still purged"), FindObject<UClass>(nullptr, *Fixture->GeneratedTypePath(TEXT("Object"))));
		TestFalse(TEXT("Module was still purged"), EvalBool(*this, *Python, FString::Printf(TEXT("'%s' in __import__('sys').modules"), *Fixture->GetModuleName())));
		Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['late_handles']:\n    __import__('unreal').unregister_python_shutdown_callback(handle)\n"), *Fixture->State()));
	}
	TestEqual(TEXT("Batch reached teardown once"), UnloadingEvents, 1);
	TestTrue(TEXT("Unrelated content module unloads normally"), Python->UnloadPythonContentModule(Survivor.GetContentModuleName()));
	TestEqual(TEXT("Registrations targeting the surviving content module stayed valid"), EvalInt(*this, *Python, Survivor.StateEntry(TEXT("from_other_content_module"))), 1);
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunShutdownCallbackGuard(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return true;
	}
	FContentModuleFixture Fixture(TEXT("ShutdownRegistration"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, unreal, weakref\n"
		"state = builtins._pycontenttest_%s = {'rejected': [], 'handles': [], 'refs': [], 'ticker_rejected': [], 'ticker_handles': [], 'ticker_refs': [], 'teardown': 0}\n"
		"def probe():\n"
		"    for kwargs in ({}, {'content_module': ''}, {'content_module': '%s'}):\n"
		"        callback = lambda: None\n"
		"        state['refs'].append(weakref.ref(callback))\n"
		"        try:\n"
		"            state['handles'].append(unreal.register_python_shutdown_callback(callback, **kwargs))\n"
		"        except RuntimeError as error:\n"
		"            state['rejected'].append(str(error))\n"
		"    callback = lambda dt: True\n"
		"    state['ticker_refs'].append(weakref.ref(callback))\n"
		"    try:\n"
		"        state['ticker_handles'].append(unreal.register_ticker_callback(callback))\n"
		"    except RuntimeError as error:\n"
		"        state['ticker_rejected'].append(str(error))\n"
		"    state['teardown'] += 1\n"
		"unreal.register_python_shutdown_callback(probe)\n"), *Fixture.GetTag(), *Fixture.GetTag());
	if (!TestTrue(TEXT("Shutdown fixture written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Shutdown fixture loaded"), Fixture.Mount()))
	{
		return false;
	}
	FContentModuleFixture LateMount(TEXT("ShutdownLateMount"));
	LateMount.WriteScripts(EFixtureResources::PythonOnly);
	FContentModuleEventRecorder LateRecorder(*Python, LateMount);
	const FDelegateHandle MountListener = Python->OnPythonContentModuleUnloading().AddLambda([&Fixture, &LateMount](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == Fixture.GetContentModuleName())
		{
			LateMount.Mount();
		}
	});
	ON_SCOPE_EXIT
	{
		Python->OnPythonContentModuleUnloading().Remove(MountListener);
	};
	{
		// Exercise shutdown registration policy without shutting down unrelated editor content modules.
		FPyScopedGIL GIL;
		TGuardValue<bool> ShuttingDownGuard(FPythonScriptPlugin::Get()->bIsShuttingDown, true);
		Exec(*this, *Python, FString::Printf(TEXT(
			"import unreal, weakref\n"
			"try:\n"
			"    %s['handles'].append(unreal.register_python_shutdown_callback(lambda: None))\n"
			"except RuntimeError as error:\n"
			"    %s['rejected'].append(str(error))\n"
			"callback = lambda dt: True\n"
			"%s['ticker_refs'].append(weakref.ref(callback))\n"
			"try:\n"
			"    %s['ticker_handles'].append(unreal.register_ticker_callback(callback))\n"
			"except RuntimeError as error:\n"
			"    %s['ticker_rejected'].append(str(error))\n"
			"del callback\n"), *Fixture.State(), *Fixture.State(), *Fixture.State(), *Fixture.State(), *Fixture.State()));
		TestTrue(TEXT("Fixture teardown runs with shutdown registration closed"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
		TestNull(TEXT("Shutdown mount does not register a content module"), FPythonScriptPlugin::Get()->FindContentModuleForPythonPath(LateMount.GetPythonDir()));
		TestFalse(TEXT("Shutdown mount does not add a search path"), EvalBool(*this, *Python,
			FString::Printf(TEXT("'%s' in __import__('sys').path"), *LateMount.GetPythonDir())));
	}
	TestEqual(TEXT("Shutdown mount never broadcasts Loaded"), LateRecorder.LoadedCount, 0);
	TestEqual(TEXT("Shutdown mount never executes startup"), EvalInt(*this, *Python,
		FString::Printf(TEXT("getattr(__import__('builtins'), '_pycontenttest_%s', {}).get('init_ran', 0)"), *LateMount.GetTag())), 0);
	TestEqual(TEXT("Global, inferred, explicit and empty-content module registrations all rejected"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['rejected'])"), *Fixture.State())), 4);
	TestTrue(TEXT("Shutdown errors explain the rejection"), EvalBool(*this, *Python, FString::Printf(TEXT("all('Python is shutting down' in error for error in %s['rejected'])"), *Fixture.State())));
	TestTrue(TEXT("Rejected shutdown callbacks retain no references"), EvalBool(*this, *Python, FString::Printf(TEXT("all(ref() is None for ref in %s['refs'])"), *Fixture.State())));
	TestEqual(TEXT("Global and content-module ticker registrations rejected during shutdown"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['ticker_rejected'])"), *Fixture.State())), 2);
	TestTrue(TEXT("Ticker errors explain shutdown"), EvalBool(*this, *Python, FString::Printf(TEXT("all('Python is shutting down' in error for error in %s['ticker_rejected'])"), *Fixture.State())));
	TestTrue(TEXT("Rejected shutdown tickers retain no callables"), EvalBool(*this, *Python, FString::Printf(TEXT("len(%s['ticker_refs']) == 2 and all(ref() is None for ref in %s['ticker_refs'])"), *Fixture.State(), *Fixture.State())));
	TestEqual(TEXT("Shutdown created no ticker handles"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['ticker_handles'])"), *Fixture.State())), 0);
	TestEqual(TEXT("Existing callback still ran once"), EvalInt(*this, *Python, Fixture.StateEntry(TEXT("teardown"))), 1);
	Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['handles']:\n    __import__('unreal').unregister_python_shutdown_callback(handle)\n"), *Fixture.State()));
	Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['ticker_handles']:\n    __import__('unreal').unregister_ticker_callback(handle)\n"), *Fixture.State()));
	Exec(*this, *Python, TEXT("import unreal\nunreal.unregister_python_shutdown_callback(unreal.register_python_shutdown_callback(lambda: None))\n"));
	Exec(*this, *Python, TEXT("import unreal\nunreal.unregister_ticker_callback(unreal.register_ticker_callback(lambda dt: True))\n"));
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModulePathIndex(const FString& Parameters)
{
	const TArray<FString> Roots = { TEXT("/A"), TEXT("//Host/Share"), TEXT("D:/A"), TEXT("Relative/A"), TEXT("/"), TEXT("//"), TEXT("D:/"), TEXT("D:") };
	const TArray<FString> Queries = {
		TEXT(""), TEXT("/"), TEXT("//"), TEXT("///"), TEXT("/a/"), TEXT("/A/B"), TEXT("/AB"), TEXT("/A//B"),
		TEXT("/A/../B"), TEXT("/B"), TEXT("//Host"), TEXT("//host/share/Child"), TEXT("/Host/Share"),
		TEXT("D:"), TEXT("D:/"), TEXT("d:/a"), TEXT("D:/AB"), TEXT("D:/A/B"), TEXT("E:/A"),
		TEXT("Relative"), TEXT("relative/a/b"), TEXT("\\A\\B"), TEXT("\\\\Host\\Share\\Child")
	};
	for (const FString& Root : Roots)
	{
		FPythonScriptPlugin::FContentModulePathIndex Index;
		Index.Add(Root, TEXT("Owner"));
		for (const FString& Query : Queries)
		{
			TestEqual(FString::Printf(TEXT("Indexed overlap agrees with path rules: %s / %s"), *Root, *Query),
				Index.Overlaps(Query), FPathViews::IsParentPathOf(Root, Query) || FPathViews::IsParentPathOf(Query, Root));
		}
		Index.Remove(Root);
		TestTrue(TEXT("Removing a root clears its ancestor counts"), Index.AncestorCounts.IsEmpty());
	}

	FPythonScriptPlugin::FContentModulePathIndex Index;
	TArray<FString> Paths;
	for (int32 RootIndex = 0; RootIndex < 1024; ++RootIndex)
	{
		const FString Path = FString::Printf(TEXT("/Indexed/Root%d/Python"), RootIndex);
		TestFalse(TEXT("Sibling roots do not conflict"), Index.Overlaps(Path));
		Index.Add(Path, FString::FromInt(RootIndex));
		Paths.Add(Path);
	}
	TestTrue(TEXT("A parent conflicts with its indexed children"), Index.Overlaps(TEXT("/Indexed")));
	for (int32 RootIndex = 0; RootIndex < Paths.Num(); ++RootIndex)
	{
		TestTrue(TEXT("A child conflicts with its indexed parent"), Index.Overlaps(Paths[RootIndex] / TEXT("Nested")));
		Index.Remove(Paths[RootIndex]);
		TestFalse(TEXT("A removed root is reusable"), Index.Overlaps(Paths[RootIndex]));
		TestEqual(TEXT("Shared ancestors remain until the last child is removed"), Index.Overlaps(TEXT("/Indexed")), RootIndex + 1 < Paths.Num());
	}
	TestTrue(TEXT("All root owners are released"), Index.RootOwners.IsEmpty());
	TestTrue(TEXT("All ancestor counts are released"), Index.AncestorCounts.IsEmpty());
	return true;
}

bool FPythonContentModuleLifecycleTestBase::RunContentModuleNaming(
	IPythonScriptPlugin& Python,
	const PythonContentModuleLifecycleTests::FContentModuleFixture& Fixture)
{
	using namespace PythonContentModuleLifecycleTests;
	FContentModuleFixture Other(TEXT("ReservedOther"));
	FPythonScriptPlugin* Implementation = FPythonScriptPlugin::Get();
	const FPythonContentModuleInfo Duplicate = { Fixture.GetContentModuleName(), Fixture.GetPackageRoot(), Other.GetPythonDir() };
	const FPythonContentModuleInfo Nested = { Other.GetTag(), Fixture.GetPackageRoot() / TEXT("Nested"), Other.GetPythonDir() };
	{
		FPyScopedGIL GIL;
		const FPythonContentModuleInfo ActiveOnly = { Other.GetContentModuleName(), Other.GetPackageRoot(), Other.GetPythonDir() };
		Implementation->ReservePythonContentModule(ActiveOnly);
		Implementation->ReservePythonContentModule(ActiveOnly);
		Implementation->ReleasePythonContentModule(ActiveOnly);
		Implementation->ActiveContentModuleStack.Add(ActiveOnly);
		TestNotNull(TEXT("Filename lookup includes active-only content"), Implementation->FindContentModuleForFilename(ActiveOnly.PythonPath / TEXT("module.py")));
		TestEqual(TEXT("Startup lookup excludes active-only content"), Implementation->FindPythonContentModuleIndexForStartupPath(ActiveOnly.PythonPath), INDEX_NONE);
		Implementation->ActiveContentModuleStack.Pop();
		TestFalse(TEXT("An active scope retains the last root reservation"), Implementation->CanRegisterPythonContentModule(ActiveOnly));
		TestNull(TEXT("An active-only reservation is not a registered search path"), Implementation->FindContentModuleForPythonPath(ActiveOnly.PythonPath));
		Implementation->ReleasePythonContentModule(ActiveOnly);
		TestTrue(TEXT("The last scope releases its root reservation"), Implementation->CanRegisterPythonContentModule(ActiveOnly));
	}
	TArray<FString> SearchPaths = { Fixture.GetPythonDir(), Fixture.GetPythonDir().ToUpper() + TEXT("///"), Fixture.GetPythonDir() + TEXT("Sibling"), Fixture.GetPythonDir() / TEXT("arbitrary") };
	for (const FString& SiteDirectory : PyUtil::GetSitePackageSubdirs())
	{
		SearchPaths.Add(Fixture.GetPythonDir() / SiteDirectory);
		SearchPaths.Add(Fixture.GetPythonDir() + TEXT("///") + SiteDirectory + TEXT("/"));
		SearchPaths.Add((Fixture.GetPythonDir() / SiteDirectory).Replace(TEXT("/"), TEXT("\\")));
		SearchPaths.Add(Fixture.GetPythonDir() / SiteDirectory / TEXT("Nested"));
	}
	for (const FString& SearchPath : SearchPaths)
	{
		FStringView RelativePath;
		const bool bExpected = FPathViews::Equals(SearchPath, Fixture.GetPythonDir())
			|| (FPathViews::TryMakeChildPathRelativeTo(SearchPath, Fixture.GetPythonDir(), RelativePath)
				&& PyUtil::GetSitePackageSubdirs().ContainsByPredicate([RelativePath](const FString& SiteDirectory) { return FPathViews::Equals(RelativePath, SiteDirectory); }));
		const FPythonContentModuleInfo* Owner = Implementation->FindContentModuleForPythonPath(SearchPath);
		TestEqual(FString::Printf(TEXT("Indexed search path preserves ownership for %s"), *SearchPath), Owner && Owner->Name == Fixture.GetContentModuleName(), bExpected);
		TestEqual(FString::Printf(TEXT("Startup path matches only the exact content root for %s"), *SearchPath),
			Implementation->FindPythonContentModuleIndexForStartupPath(SearchPath) != INDEX_NONE, FPaths::IsSamePath(SearchPath, Fixture.GetPythonDir()));
	}
	TestFalse(TEXT("Managed mount roots remain unique"), Implementation->CanRegisterPythonContentModule(Duplicate));
	TestFalse(TEXT("Managed package roots cannot overlap"), Implementation->CanRegisterPythonContentModule(Nested));
	bool bCheckedTeardown = false;
	const FDelegateHandle Handle = Python.OnPythonContentModuleUnloading().AddLambda([this, Implementation, &Fixture, &Duplicate, &Nested, &bCheckedTeardown](const FPythonContentModuleInfo& ContentModule)
	{
		if (ContentModule.Name == Fixture.GetContentModuleName())
		{
			bCheckedTeardown = true;
			TestNotNull(TEXT("Filename ownership remains indexed during teardown"), Implementation->FindContentModuleForFilename(Fixture.GetPythonDir() / TEXT("module.py")));
			TestEqual(TEXT("Startup lookup excludes unloading content"), Implementation->FindPythonContentModuleIndexForStartupPath(Fixture.GetPythonDir()), INDEX_NONE);
			TestNotNull(TEXT("Search path ownership remains indexed during teardown"), Implementation->FindContentModuleForPythonPath(Fixture.GetPythonDir()));
			TestFalse(TEXT("Duplicate root stays reserved during teardown"), Implementation->CanRegisterPythonContentModule(Duplicate));
			TestFalse(TEXT("Nested root stays reserved during teardown"), Implementation->CanRegisterPythonContentModule(Nested));
		}
	});
	ON_SCOPE_EXIT
	{
		Python.OnPythonContentModuleUnloading().Remove(Handle);
	};
	TArray<FPythonContentModuleInfo> ContentModules;
	Python.GetPythonContentModules(ContentModules);
	const FPythonContentModuleInfo* ContentModule = ContentModules.FindByPredicate([&Fixture](const FPythonContentModuleInfo& Candidate)
	{
		return Candidate.Name == Fixture.GetContentModuleName();
	});
	if (!TestNotNull(TEXT("The content module is listed by name"), ContentModule))
	{
		return false;
	}
	FString RelativeFilename = Fixture.GetPythonDir() / TEXT("module.py");
	TestTrue(TEXT("Can make a filename relative to the process base"), FPaths::MakePathRelativeTo(RelativeFilename, FPlatformProcess::BaseDir()));
	const TArray<FString> Filenames = {
		Fixture.GetPythonDir(),
		Fixture.GetPythonDir() / TEXT("module.py"),
		Fixture.GetPythonDir() / TEXT("nested/../module.py"),
		Fixture.GetPythonDir() / TEXT("../outside.py"),
		Fixture.GetPythonDir() + TEXT("Sibling/module.py"),
		Fixture.GetPythonDir().ToUpper() / TEXT("module.py"),
		(Fixture.GetPythonDir() / TEXT("module.py")).Replace(TEXT("/"), TEXT("\\")),
		RelativeFilename,
	};
	for (const FString& Filename : Filenames)
	{
		const FPythonContentModuleInfo* Owner = Implementation->FindContentModuleForFilename(Filename);
		// IsUnderDirectory treats a leading single backslash as relative on non-Windows platforms, so normalize first as ownership lookup does.
		FString NormalizedFilename = Filename;
		FPaths::NormalizeFilename(NormalizedFilename);
		TestEqual(FString::Printf(TEXT("Filename ownership preserves directory matching for %s"), *Filename),
			Owner && Owner->Name == Fixture.GetContentModuleName(), FPaths::IsUnderDirectory(NormalizedFilename, Fixture.GetPythonDir()));
	}
	TestNull(TEXT("An empty filename has no owner"), Implementation->FindContentModuleForFilename(FStringView()));
	FString RelativeRoot = Fixture.GetPythonDir();
	TestTrue(TEXT("Can make a startup root relative"), FPaths::MakePathRelativeTo(RelativeRoot, FPlatformProcess::BaseDir()));
	const TArray<FString> StartupPaths = {
		RelativeRoot, Fixture.GetPythonDir() / TEXT("nested/.."), Fixture.GetPythonDir() + TEXT("/"),
		Fixture.GetPythonDir().ToUpper(), Fixture.GetPythonDir().Replace(TEXT("/"), TEXT("//")),
	};
	for (const FString& StartupPath : StartupPaths)
	{
		TestEqual(FString::Printf(TEXT("Startup root normalization agrees with IsSamePath for %s"), *StartupPath),
			Implementation->FindPythonContentModuleIndexForStartupPath(StartupPath) != INDEX_NONE, FPaths::IsSamePath(StartupPath, Fixture.GetPythonDir()));
	}
	TestFalse(TEXT("Module names have no leading slash"), ContentModule->Name.StartsWith(TEXT("/")));
	TestEqual(TEXT("Generated package paths retain the mount root"), ContentModule->PackageRoot, Fixture.GetMountPoint() / TEXT("Python"));
	TestTrue(TEXT("Native load accepts a content module name"), Python.LoadPythonContentModule(Fixture.GetContentModuleName()));
	TestFalse(TEXT("Native load does not accept a mount path as a module name"), Python.LoadPythonContentModule(Fixture.GetMountPoint()));
	TestFalse(TEXT("Native unload does not accept a mount path as a module name"), Python.UnloadPythonContentModule(Fixture.GetMountPoint()));
	TestFalse(TEXT("Native unload does not trim a trailing slash"), Python.UnloadPythonContentModule(Fixture.GetContentModuleName() + TEXT("/")));
	Exec(*this, Python, FString::Printf(TEXT(
		"import %s, unreal, weakref\n"
		"state = %s\n"
		"state.update(module_name=unreal.get_python_content_module_for_file(%s.__file__), invalid_names=0, invalid_refs=[], named_callback=0)\n"
		"for name in ('/%s', '%s/'):\n"
		"    callback = lambda: None\n"
		"    state['invalid_refs'].append(weakref.ref(callback))\n"
		"    try:\n"
		"        unreal.register_python_shutdown_callback(callback, content_module=name)\n"
		"    except ValueError:\n"
		"        state['invalid_names'] += 1\n"
		"del callback\n"
		"unreal.register_python_shutdown_callback(lambda state=state: state.__setitem__('named_callback', state['named_callback'] + 1), content_module=state['module_name'])\n"),
		*Fixture.GetModuleName(), *Fixture.State(), *Fixture.GetModuleName(), *Fixture.GetContentModuleName(), *Fixture.GetContentModuleName()));
	TestEqual(TEXT("Python reports the same content module name"), EvalString(*this, Python, Fixture.StateEntry(TEXT("module_name"))), Fixture.GetContentModuleName());
	TestEqual(TEXT("Python rejects mount delimiters in module names"), EvalInt(*this, Python, Fixture.StateEntry(TEXT("invalid_names"))), 2);
	TestTrue(TEXT("Invalid names retain no callable references"), EvalBool(*this, Python, FString::Printf(TEXT("all(ref() is None for ref in %s)"), *Fixture.StateEntry(TEXT("invalid_refs")))));
	TestTrue(TEXT("Native unload accepts the content module name"), Python.UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestEqual(TEXT("Named Python callback runs at native module unload"), EvalInt(*this, Python, Fixture.StateEntry(TEXT("named_callback"))), 1);
	TestTrue(TEXT("Checked reservations during teardown"), bCheckedTeardown);
	TestNull(TEXT("Successful teardown removes indexed search path ownership"), Implementation->FindContentModuleForPythonPath(Fixture.GetPythonDir()));
	TestNull(TEXT("Successful teardown removes indexed filename ownership"), Implementation->FindContentModuleForFilename(Fixture.GetPythonDir() / TEXT("module.py")));
	TestTrue(TEXT("Unloaded root becomes reusable"), Implementation->CanRegisterPythonContentModule(Duplicate));
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonPluginUnmountTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.PluginUnmount", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonPluginUnmountTest::RunTest(const FString& Parameters)
{
	PluginCleanupRoots.Reset();
	ON_SCOPE_EXIT
	{
		if (!PluginCleanupRoots.IsEmpty())
		{
			FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPaths(PluginCleanupRoots);
			PluginCleanupRoots.Reset();
		}
	};
	RunPhase(TEXT("AdditionalPaths.PluginUnmount/SharedOwnershipCases"), &FPythonPluginUnmountTest::RunAdditionalPathPluginUnmount);
	if (!PluginCleanupRoots.IsEmpty())
	{
		PushContext(TEXT("ProtectedRootCleanup"));
		FPyReferenceCollector::Get().PurgeUnrealGeneratedTypesForPaths(PluginCleanupRoots);
		for (const FString& Survivor : PythonContentModuleLifecycleTests::FindObjectsUnderPackageRoots(PluginCleanupRoots))
		{
			AddError(FString::Printf(TEXT("Protected-root cleanup left an object: %s"), *Survivor));
		}
		PluginCleanupRoots.Reset();
		PopContext();
	}
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonCallbackOwnershipTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.CallbackOwnership", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonCallbackOwnershipTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("CallbackAttributionAndExplicitOwnership"), &FPythonCallbackOwnershipTest::RunContentModuleCallbackOwnership);
	RunPhase(TEXT("Unload.ReciprocalSequentialCallbacks"), &FPythonCallbackOwnershipTest::RunContentModuleDualCallback);
	RunPhase(TEXT("Unload.DualCallbackDefersNestedDependencyUnload/Callback.BothOwnershipDirections"), &FPythonCallbackOwnershipTest::RunContentModuleDualCallbackReentrancy, TEXT("Callback"));
	RunPhase(TEXT("Unload.DualCallbackDefersNestedDependencyUnload/Delegate.BothOwnershipDirections"), &FPythonCallbackOwnershipTest::RunContentModuleDualCallbackReentrancy, TEXT("Delegate"));
	RunPhase(TEXT("Unload.DualCallbackDefersNestedDependencyUnload/Dismount.BothOwnershipDirections"), &FPythonCallbackOwnershipTest::RunContentModuleDualCallbackReentrancy, TEXT("Dismount"));
	RunPhase(TEXT("Unload.BatchCallbacksAndLateRegistration"), &FPythonCallbackOwnershipTest::RunContentModuleLateCallback);
	RunPhase(TEXT("Unload.ShutdownRejectsCallbackRegistration"), &FPythonCallbackOwnershipTest::RunShutdownCallbackGuard);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonTeardownCallbackLifetimeTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.TeardownCallbackLifetime", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonTeardownCallbackLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	FContentModuleFixture Fixture(TEXT("TeardownLifetime"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, unreal, weakref\n"
		"state = builtins._pycontenttest_%s = {'handles': {}, 'refs': {}, 'calls': [], 'finalized': 0}\n"
		"def install():\n"
		"    class Finalizer:\n"
		"        def __call__(self):\n"
		"            state['calls'].append('removed')\n"
		"        def __del__(self):\n"
		"            state['finalized'] += 1\n"
		"            unreal.unregister_python_shutdown_callback(state['handles']['victim'])\n"
		"            for label in range(32):\n"
		"                callback = lambda label=label: state['calls'].append(label)\n"
		"                state['refs'][label] = weakref.ref(callback)\n"
		"                state['handles'][label] = unreal.register_python_shutdown_callback(callback)\n"
		"    for label, callback in [('finalizer', Finalizer()), ('victim', lambda: state['calls'].append('victim')), ('survivor', lambda: state['calls'].append('survivor'))]:\n"
		"        state['refs'][label] = weakref.ref(callback)\n"
		"        state['handles'][label] = unreal.register_python_shutdown_callback(callback)\n"
		"install()\n"
		"del install\n"), *Fixture.GetTag());
	const FString CancellationScript = TEXT(
		"cancellation_state = state['cancellation'] = {'handles': {}, 'refs': {}, 'calls': []}\n"
		"def install():\n"
		"    class Victim:\n"
		"        def __call__(self):\n"
		"            cancellation_state['calls'].append('victim')\n"
		"        def __del__(self):\n"
		"            cancellation_state['calls'].append('finalized')\n"
		"            unreal.unregister_python_shutdown_callback(cancellation_state['handles']['other'])\n"
		"    def cancel():\n"
		"        cancellation_state['calls'].append('cancel')\n"
		"        unreal.unregister_python_shutdown_callback(cancellation_state['handles']['victim'])\n"
		"        cancellation_state['released_during_dispatch'] = cancellation_state['refs']['victim']() is None and cancellation_state['refs']['other']() is None\n"
		"    for label, callback in [('other', lambda: cancellation_state['calls'].append('other')), ('victim', Victim()), ('survivor', lambda: cancellation_state['calls'].append('survivor')), ('cancel', cancel)]:\n"
		"        cancellation_state['refs'][label] = weakref.ref(callback)\n"
		"        cancellation_state['handles'][label] = unreal.register_python_shutdown_callback(callback)\n"
		"install()\n"
		"del install\n");
	if (!TestTrue(TEXT("Teardown startup script written"), FFileHelper::SaveStringToFile(Script + CancellationScript, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Teardown fixture mounted"), Fixture.Mount()))
	{
		return false;
	}

	const FString State = Fixture.State();
	if (!Exec(*this, *Python, FString::Printf(TEXT("unreal.unregister_python_shutdown_callback(%s['handles']['finalizer'])"), *State)))
	{
		return false;
	}
	TestEqual(TEXT("Unregister immediately runs the callable finalizer"), EvalInt(*this, *Python, State + TEXT("['finalized']")), 1);
	TestTrue(TEXT("Finalizer unregisters another callable immediately"), EvalBool(*this, *Python, State + TEXT("['refs']['victim']() is None")));
	TestTrue(TEXT("Unregistered callable has been released"), EvalBool(*this, *Python, State + TEXT("['refs']['finalizer']() is None")));
	TestEqual(TEXT("Finalizer registers replacement callbacks"), EvalInt(*this, *Python, FString::Printf(TEXT("len(%s['handles'])"), *State)), 35);
	Exec(*this, *Python, FString::Printf(TEXT("unreal.unregister_python_shutdown_callback(%s['handles']['finalizer'])"), *State));
	TestTrue(TEXT("Teardown fixture unloads"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestTrue(TEXT("Surviving callbacks retain reverse registration order"), EvalBool(*this, *Python, State + TEXT("['calls'] == list(reversed(range(32))) + ['survivor']")));
	TestTrue(TEXT("All teardown callables were released"), EvalBool(*this, *Python, FString::Printf(TEXT("all(ref() is None for ref in %s['refs'].values())"), *State)));

	const FString CancellationState = State + TEXT("['cancellation']");
	TestTrue(TEXT("Unregister cancels pending callbacks, including finalizer reentry"), EvalBool(*this, *Python,
		CancellationState + TEXT("['calls'] == ['cancel', 'finalized', 'survivor']")));
	TestTrue(TEXT("Cancellation releases pending callables immediately"), EvalBool(*this, *Python, CancellationState + TEXT("['released_during_dispatch']")));
	TestTrue(TEXT("Dispatch releases all callables"), EvalBool(*this, *Python,
		FString::Printf(TEXT("all(ref() is None for ref in %s['refs'].values())"), *CancellationState)));
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonTickerCallableLifetimeTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.TickerCallableLifetime", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonTickerCallableLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	FContentModuleFixture Fixture(TEXT("TickerLifetime"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, sys, unreal, weakref\n"
		"state = builtins._pycontenttest_%s = {'handles': {}, 'refs': {}, 'calls': {}, 'finalized': 0}\n"
		"state['module_ref'] = weakref.ref(sys.modules[__name__])\n"
		"def install():\n"
		"    def keep(delta):\n"
		"        state['calls']['keep'] = state['calls'].get('keep', 0) + 1\n"
		"        return True\n"
		"    def stop(delta):\n"
		"        state['calls']['stop'] = state['calls'].get('stop', 0) + 1\n"
		"        return False\n"
		"    def remove_self(delta):\n"
		"        state['calls']['self'] = state['calls'].get('self', 0) + 1\n"
		"        unreal.unregister_ticker_callback(state['handles']['self'])\n"
		"        state['handles']['child'] = unreal.register_ticker_callback(lambda dt: False)\n"
		"        return True\n"
		"    class Finalizer:\n"
		"        def __call__(self, delta):\n"
		"            return True\n"
		"        def __del__(self):\n"
		"            state['finalized'] += 1\n"
		"            unreal.unregister_ticker_callback(state['handles']['victim'])\n"
		"            state['handles']['replacement'] = unreal.register_ticker_callback(keep)\n"
		"    for name, callback, delay in [('delayed', lambda dt: True, 3600.0), ('victim', lambda dt: True, 0.0), ('stop', stop, 0.0), ('self', remove_self, 0.0), ('finalizer', Finalizer(), 0.0)]:\n"
		"        state['refs'][name] = weakref.ref(callback)\n"
		"        state['handles'][name] = unreal.register_ticker_callback(callback, delay)\n"
		"install()\n"
		"del install\n"), *Fixture.GetTag());
	if (!TestTrue(TEXT("Ticker startup script written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Ticker fixture mounted"), Fixture.Mount()))
	{
		return false;
	}

	const FString State = Fixture.State();
	TestTrue(TEXT("Registry owns every callable before ticking"), EvalBool(*this, *Python, State + TEXT("['refs'] and all(ref() is not None for ref in ") + State + TEXT("['refs'].values())")));
	Exec(*this, *Python, FString::Printf(TEXT("unreal.unregister_ticker_callback(%s['handles']['finalizer'])"), *State));
	TestEqual(TEXT("Unregister releases the callable before a tick"), EvalInt(*this, *Python, State + TEXT("['finalized']")), 1);
	TestTrue(TEXT("Finalizer can unregister another callable immediately"), EvalBool(*this, *Python, State + TEXT("['refs']['victim']() is None")));
	Exec(*this, *Python, FString::Printf(TEXT("unreal.unregister_ticker_callback(%s['handles']['victim'])"), *State));

	PyCore::TickTickerCallbacks(0.0f);
	TestTrue(TEXT("Returning false releases the callable"), EvalBool(*this, *Python, State + TEXT("['refs']['stop']() is None")));
	TestTrue(TEXT("Self-unregister releases the callable when invocation returns"), EvalBool(*this, *Python, State + TEXT("['refs']['self']() is None")));
	TestTrue(TEXT("A delayed callback remains owned"), EvalBool(*this, *Python, State + TEXT("['refs']['delayed']() is not None")));
	TestEqual(TEXT("Finalizer's replacement callback runs"), EvalInt(*this, *Python, State + TEXT("['calls']['keep']")), 1);
	PyCore::TickTickerCallbacks(0.0f);
	TestEqual(TEXT("Callback returning false runs only once"), EvalInt(*this, *Python, State + TEXT("['calls']['stop']")), 1);
	TestEqual(TEXT("Self-unregistered callback returning true runs only once"), EvalInt(*this, *Python, State + TEXT("['calls']['self']")), 1);
	TestEqual(TEXT("Replacement continues after registry mutations"), EvalInt(*this, *Python, State + TEXT("['calls']['keep']")), 2);

	TestTrue(TEXT("Ticker fixture unloads"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestTrue(TEXT("Unload releases a delayed callable without ticking"), EvalBool(*this, *Python, State + TEXT("['refs']['delayed']() is None")));
	TestTrue(TEXT("Unload collects the ticker's module without ticking"), EvalBool(*this, *Python, State + TEXT("['module_ref']() is None")));
	PyCore::TickTickerCallbacks(0.0f);
	TestEqual(TEXT("Unloaded ticker never executes again"), EvalInt(*this, *Python, State + TEXT("['calls']['keep']")), 2);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonSlateTickCallbackOwnershipTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.SlateTickCallbackOwnership", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonSlateTickCallbackOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is not initialized, so Python cannot register Slate tick callbacks."));
		return true;
	}

	FContentModuleFixture Fixture(TEXT("SlateTickOwnership"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, sys, unreal, weakref\n"
		"__all__ = []  # Keep the fixture's names out of the shared console namespace.\n"
		"state = builtins._pycontenttest_%s = {'handles': {}, 'refs': {}, 'calls': {'pre': 0, 'post': 0}, 'late_registration': None}\n"
		"state['module_ref'] = weakref.ref(sys.modules[__name__])\n"
		"def pre_tick(delta):\n"
		"    state['calls']['pre'] += 1\n"
		"def post_tick(delta):\n"
		"    state['calls']['post'] += 1\n"
		"def teardown():\n"
		"    try:\n"
		"        state['handles']['late'] = unreal.register_slate_post_tick_callback(post_tick)\n"
		"        state['late_registration'] = 'registered'\n"
		"    except RuntimeError as error:\n"
		"        state['late_registration'] = str(error)\n"
		"state['refs']['pre'] = weakref.ref(pre_tick)\n"
		"state['refs']['post'] = weakref.ref(post_tick)\n"
		"state['handles']['pre'] = unreal.register_slate_pre_tick_callback(pre_tick)\n"
		"state['handles']['post'] = unreal.register_slate_post_tick_callback(post_tick)\n"
		"unreal.register_python_shutdown_callback(teardown)\n"), *Fixture.GetTag());
	if (!TestTrue(TEXT("Slate tick startup script written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Slate tick fixture mounted"), Fixture.Mount()))
	{
		return false;
	}

	const FString State = Fixture.State();
	FSlateApplication& SlateApplication = FSlateApplication::Get();
	SlateApplication.OnPreTick().Broadcast(0.0f);
	SlateApplication.OnPostTick().Broadcast(0.0f);
	TestEqual(TEXT("Pre-tick callback runs while its content module is loaded"), EvalInt(*this, *Python, State + TEXT("['calls']['pre']")), 1);
	TestEqual(TEXT("Post-tick callback runs while its content module is loaded"), EvalInt(*this, *Python, State + TEXT("['calls']['post']")), 1);

	TestTrue(TEXT("Slate tick fixture unloads"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestTrue(TEXT("Unload releases the pre-tick callable"), EvalBool(*this, *Python, State + TEXT("['refs']['pre']() is None")));
	TestTrue(TEXT("Unload releases the post-tick callable"), EvalBool(*this, *Python, State + TEXT("['refs']['post']() is None")));
	TestTrue(TEXT("Unload collects the module that registered the Slate callbacks"), EvalBool(*this, *Python, State + TEXT("['module_ref']() is None")));
	TestTrue(TEXT("Registering a Slate callback for an unloading content module is refused"),
		EvalString(*this, *Python, FString::Printf(TEXT("str(%s['late_registration'])"), *State)).Contains(TEXT("unloading")));

	SlateApplication.OnPreTick().Broadcast(0.0f);
	SlateApplication.OnPostTick().Broadcast(0.0f);
	TestEqual(TEXT("Unloaded pre-tick callback never runs again"), EvalInt(*this, *Python, State + TEXT("['calls']['pre']")), 1);
	TestEqual(TEXT("Unloaded post-tick callback never runs again"), EvalInt(*this, *Python, State + TEXT("['calls']['post']")), 1);

	// Scripts commonly unregister their handles in their own teardown; a handle the unload already released must stay a no-op.
	Exec(*this, *Python, FString::Printf(TEXT(
		"import unreal\n"
		"unreal.unregister_slate_pre_tick_callback(%s['handles']['pre'])\n"
		"unreal.unregister_slate_post_tick_callback(%s['handles']['post'])\n"), *State, *State));
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonLostTickCallbackHandleTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.LostTickCallbackHandle", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonLostTickCallbackHandleTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("Slate is not initialized, so Python cannot register Slate tick callbacks."));
		return true;
	}

	ON_SCOPE_EXIT
	{
		Python->ExecPythonCommand(TEXT(
			"def _pylosttickhandle_cleanup():\n"
			"    import builtins, unreal\n"
			"    for module_name in ('pylosttickhandle_mod', 'pylosttickhandle_other'):\n"
			"        unreal.unregister_tick_callbacks_for_module(module_name)\n"
			"    builtins.__dict__.pop('_pylosttickhandle', None)\n"
			"_pylosttickhandle_cleanup()\n"
			"del _pylosttickhandle_cleanup\n"));
	};

	// Snippets run in the shared console namespace, so each one keeps its names inside a function.
	// Re-running a module's source in its own namespace is what importlib.reload does: the dict holding the handles is replaced.
	// A callback from another module must survive unregistering the reloaded module's callbacks.
	TestTrue(TEXT("Callbacks registered, then their handles lost"), Exec(*this, *Python, TEXT(
		"def _pylosttickhandle_step():\n"
		"    import builtins, types, unreal\n"
		"    source = (\n"
		"        'import builtins, unreal\\n'\n"
		"        'HANDLES = {}\\n'\n"
		"        'def on_pre_tick(delta):\\n    builtins._pylosttickhandle[\"pre\"] += 1\\n'\n"
		"        'def on_post_tick(delta):\\n    builtins._pylosttickhandle[\"post\"] += 1\\n'\n"
		"        'def on_ticker(delta):\\n    builtins._pylosttickhandle[\"ticker\"] += 1\\n    return True\\n'\n"
		"        'def start():\\n'\n"
		"        '    HANDLES[\"pre\"] = unreal.register_slate_pre_tick_callback(on_pre_tick)\\n'\n"
		"        '    HANDLES[\"post\"] = unreal.register_slate_post_tick_callback(on_post_tick)\\n'\n"
		"        '    HANDLES[\"ticker\"] = unreal.register_ticker_callback(on_ticker)\\n'\n"
		"    )\n"
		"    builtins._pylosttickhandle = {'pre': 0, 'post': 0, 'ticker': 0, 'other_module': 0}\n"
		"    module = types.ModuleType('pylosttickhandle_mod')\n"
		"    exec(source, module.__dict__)\n"
		"    module.start()\n"
		"    exec(source, module.__dict__)\n"
		"    builtins._pylosttickhandle['module'] = module\n"
		"    other = types.ModuleType('pylosttickhandle_other')\n"
		"    exec('import builtins\\ndef on_post_tick(delta):\\n    builtins._pylosttickhandle[\"other_module\"] += 1\\n', other.__dict__)\n"
		"    builtins._pylosttickhandle['other_handle'] = unreal.register_slate_post_tick_callback(other.on_post_tick)\n"
		"_pylosttickhandle_step()\n"
		"del _pylosttickhandle_step\n")));
	TestFalse(TEXT("The handles are gone after the reload"), EvalBool(*this, *Python, TEXT("bool(__import__('builtins')._pylosttickhandle['module'].HANDLES)")));

	FSlateApplication& SlateApplication = FSlateApplication::Get();
	const auto TickAll = [&SlateApplication]()
	{
		SlateApplication.OnPreTick().Broadcast(0.0f);
		SlateApplication.OnPostTick().Broadcast(0.0f);
		PyCore::TickTickerCallbacks(0.0f);
	};
	TickAll();
	TestEqual(TEXT("The orphaned pre-tick callback still runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['pre']")), 1);
	TestEqual(TEXT("The orphaned post-tick callback still runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['post']")), 1);
	TestEqual(TEXT("The orphaned ticker callback still runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['ticker']")), 1);

	// Unregister the orphans by the module that defined them.
	TestEqual(TEXT("Every callback of the reloaded module is unregistered"), EvalInt(*this, *Python, TEXT("__import__('unreal').unregister_tick_callbacks_for_module('pylosttickhandle_mod')")), 3);
	TickAll();
	TestEqual(TEXT("Unregistered pre-tick callback no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['pre']")), 1);
	TestEqual(TEXT("Unregistered post-tick callback no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['post']")), 1);
	TestEqual(TEXT("Unregistered ticker callback no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['ticker']")), 1);
	TestEqual(TEXT("Another module's callback keeps running"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['other_module']")), 2);
	TestEqual(TEXT("Nothing of the reloaded module is left to unregister"), EvalInt(*this, *Python, TEXT("__import__('unreal').unregister_tick_callbacks_for_module('pylosttickhandle_mod')")), 0);

	// Unregistering by callable removes every registration of an equal callable; bound methods are recreated on each access, so equality, not identity, must match.
	TestTrue(TEXT("Callbacks unregistered by callable"), Exec(*this, *Python, TEXT(
		"def _pylosttickhandle_step():\n"
		"    import builtins, unreal\n"
		"    state = builtins._pylosttickhandle\n"
		"    class Owner:\n"
		"        def on_post_tick(self, delta):\n"
		"            __import__('builtins')._pylosttickhandle['post'] += 1\n"
		"        def on_ticker(self, delta):\n"
		"            __import__('builtins')._pylosttickhandle['ticker'] += 1\n"
		"            return True\n"
		"    def other_post_tick(delta):\n"
		"        calls = __import__('builtins')._pylosttickhandle\n"
		"        calls['other'] = calls.get('other', 0) + 1\n"
		"    # A function takes __module__ from the globals it is defined in, not from its class, so set it on each function to be matched by module.\n"
		"    for function in (Owner.on_post_tick, Owner.on_ticker, other_post_tick):\n"
		"        function.__module__ = 'pylosttickhandle_mod'\n"
		"    owner = state['owner'] = Owner()\n"
		"    state['handles'] = [unreal.register_slate_post_tick_callback(owner.on_post_tick), unreal.register_slate_post_tick_callback(owner.on_post_tick), unreal.register_ticker_callback(owner.on_ticker), unreal.register_ticker_callback(owner.on_ticker)]\n"
		"    unreal.register_slate_post_tick_callback(other_post_tick)\n"
		"    unreal.unregister_slate_post_tick_callback(owner.on_post_tick)\n"
		"    unreal.unregister_ticker_callback(owner.on_ticker)\n"
		"    unreal.unregister_slate_post_tick_callback(state['handles'][0])\n"
		"    unreal.unregister_ticker_callback(state['handles'][2])\n"
		"    errors = []\n"
		"    for unregister in (unreal.unregister_slate_pre_tick_callback, unreal.unregister_slate_post_tick_callback, unreal.unregister_ticker_callback, unreal.unregister_tick_callbacks_for_module):\n"
		"        try:\n"
		"            unregister(42)\n"
		"        except TypeError:\n"
		"            errors.append(unregister.__name__)\n"
		"    state['type_errors'] = len(errors)\n"
		"_pylosttickhandle_step()\n"
		"del _pylosttickhandle_step\n")));
	TestEqual(TEXT("A non-callable, non-handle argument still raises TypeError"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['type_errors']")), 4);
	TickAll();
	TestEqual(TEXT("Post-tick bound method unregistered by callable no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['post']")), 1);
	TestEqual(TEXT("Ticker bound method unregistered by callable no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle['ticker']")), 1);
	TestEqual(TEXT("The other post-tick callable keeps running"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle.get('other', 0)")), 1);
	// Both equal bound-method registrations went, so only the other callable is left for the module.
	TestEqual(TEXT("Only the callable that was not unregistered is left"), EvalInt(*this, *Python, TEXT("__import__('unreal').unregister_tick_callbacks_for_module('pylosttickhandle_mod')")), 1);
	TickAll();
	TestEqual(TEXT("A callable unregistered by module no longer runs"), EvalInt(*this, *Python, TEXT("__import__('builtins')._pylosttickhandle.get('other', 0)")), 1);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonStartupWorkerOwnershipTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.StartupWorkerOwnership", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonStartupWorkerOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	FContentModuleFixture Fixture(TEXT("StartupWorkerOwnership"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, threading, unreal\n"
		"state = builtins._pycontenttest_%s = {'worker': {'ticks': 0, 'shutdowns': 0}, 'local': {'ticks': 0, 'shutdowns': 0}}\n"
		"code = \"def tick(dt):\\n    state['ticks'] += 1\\n    return True\\ndef shutdown():\\n    state['shutdowns'] += 1\\nstate['ticker'] = unreal.register_ticker_callback(tick, 0.0)\\nstate['shutdown'] = unreal.register_python_shutdown_callback(shutdown)\\n\"\n"
		"exec(code, {'state': state['local'], 'unreal': unreal})\n"
		"thread = threading.Thread(target=exec, args=(code, {'state': state['worker'], 'unreal': unreal}))\n"
		"thread.start()\n"
		"thread.join(5.0)\n"
		"state['finished_during_startup'] = not thread.is_alive()\n"), *Fixture.GetTag());
	if (!TestTrue(TEXT("Startup ownership script written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py")))))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Exec(*this, *Python, FString::Printf(TEXT(
			"for resource in %s.values():\n"
			"    if isinstance(resource, dict):\n"
			"        if 'ticker' in resource:\n"
			"            unreal.unregister_ticker_callback(resource['ticker'])\n"
			"        if 'shutdown' in resource:\n"
			"            unreal.unregister_python_shutdown_callback(resource['shutdown'])\n"), *Fixture.State()));
	};
	if (!TestTrue(TEXT("Startup ownership fixture mounted"), Fixture.Mount()))
	{
		return false;
	}
	TestTrue(TEXT("Filename-less worker completed while startup context was active"), EvalBool(*this, *Python, Fixture.StateEntry(TEXT("finished_during_startup"))));
	TestTrue(TEXT("Worker registered both callbacks"), EvalBool(*this, *Python, Fixture.State() + TEXT("['worker'].keys() >= {'ticker', 'shutdown'}")));
	PyCore::TickTickerCallbacks(0.0f);
	TestEqual(TEXT("Worker ticker runs before unload"), EvalInt(*this, *Python, Fixture.State() + TEXT("['worker']['ticks']")), 1);
	TestEqual(TEXT("Startup ticker runs before unload"), EvalInt(*this, *Python, Fixture.State() + TEXT("['local']['ticks']")), 1);
	TestTrue(TEXT("Starting content module unloads"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	TestEqual(TEXT("Filename-less startup callback belongs to the initializing module"), EvalInt(*this, *Python, Fixture.State() + TEXT("['local']['shutdowns']")), 1);
	TestEqual(TEXT("Unrelated worker callback survives module unload"), EvalInt(*this, *Python, Fixture.State() + TEXT("['worker']['shutdowns']")), 0);
	PyCore::TickTickerCallbacks(0.0f);
	TestEqual(TEXT("Unrelated worker ticker survives module unload"), EvalInt(*this, *Python, Fixture.State() + TEXT("['worker']['ticks']")), 2);
	TestEqual(TEXT("Startup ticker stops on module unload"), EvalInt(*this, *Python, Fixture.State() + TEXT("['local']['ticks']")), 1);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonWorkerCallbackRegistrationTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.WorkerCallbackRegistration", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonWorkerCallbackRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}

	FContentModuleFixture Fixture(TEXT("WorkerRegistration"));
	const FString Script = FString::Printf(TEXT(
		"import builtins, threading, unreal, weakref\n"
		"state = builtins._pycontenttest_%s = {'stop': threading.Event(), 'ready': threading.Event(), 'errors': [], 'iterations': 0, 'tickers': [], 'refs': [], 'calls': [], 'rejected': 0}\n"
		"def worker():\n"
		"    try:\n"
		"        for iteration in range(128):\n"
		"            if state['stop'].is_set():\n"
		"                break\n"
		"            assert unreal.get_python_content_module_for_file(__file__) == '%s'\n"
		"            callback = lambda dt: state['calls'].append(dt) or True\n"
		"            state['refs'].append(weakref.ref(callback))\n"
		"            ticker = unreal.register_ticker_callback(callback, 0.0)\n"
		"            del callback\n"
		"            state['tickers'].append(ticker)\n"
		"            try:\n"
		"                shutdown = unreal.register_python_shutdown_callback(lambda: None)\n"
		"                unreal.unregister_python_shutdown_callback(shutdown)\n"
		"            finally:\n"
		"                try:\n"
		"                    unreal.unregister_ticker_callback(ticker)\n"
		"                except RuntimeError as error:\n"
		"                    assert 'game thread' in str(error)\n"
		"                    state['rejected'] += 1\n"
		"                else:\n"
		"                    raise AssertionError('Worker ticker unregister must be rejected')\n"
		"            state['iterations'] += 1\n"
		"            state['ready'].set()\n"
		"            state['stop'].wait(0.001)\n"
		"    except BaseException as error:\n"
		"        state['errors'].append(repr(error))\n"
		"    finally:\n"
		"        state['ready'].set()\n"
		"state['thread'] = threading.Thread(target=worker)\n"
		"state['thread'].start()\n"), *Fixture.GetTag(), *Fixture.GetContentModuleName());
	if (!TestTrue(TEXT("Worker script written"), FFileHelper::SaveStringToFile(Script, *(Fixture.GetPythonDir() / TEXT("init_unreal.py"))))
		|| !TestTrue(TEXT("Worker fixture mounted"), Fixture.Mount()))
	{
		return false;
	}
	const FString State = Fixture.State();
	const auto StopWorker = [this, Python, &State]()
	{
		Exec(*this, *Python, FString::Printf(TEXT("%s['stop'].set()\n%s['thread'].join()\n"), *State, *State));
	};
	ON_SCOPE_EXIT
	{
		StopWorker();
	};
	TestTrue(TEXT("Worker registration started"), EvalBool(*this, *Python, State + TEXT("['ready'].wait(5.0)")));
	for (int32 Iteration = 0; Iteration < 8; ++Iteration)
	{
		// Worker lookups and registrations overlap native registry changes and callback removal.
		FContentModuleFixture Churn(TEXT("ConcurrentMount"));
		Churn.WriteScripts(EFixtureResources::PythonOnly);
		Churn.Mount();
		TestTrue(TEXT("Concurrent content module unloads"), Python->UnloadPythonContentModule(Churn.GetContentModuleName()));
	}
	StopWorker();
	TestTrue(TEXT("Worker completed registrations"), EvalInt(*this, *Python, State + TEXT("['iterations']")) > 0);
	TestEqual(TEXT("Worker registration raised no exceptions"), Eval(*this, *Python, State + TEXT("['errors']")), FString(TEXT("[]")));
	TestEqual(TEXT("Every worker ticker unregister raises RuntimeError"), EvalInt(*this, *Python, State + TEXT("['rejected']")), EvalInt(*this, *Python, State + TEXT("['iterations']")));
	TestTrue(TEXT("Rejected unregister retains the callables"), EvalBool(*this, *Python, TEXT("all(ref() is not None for ref in ") + State + TEXT("['refs'])")));
	PyCore::TickTickerCallbacks(0.0f);
	const int32 TickerCount = EvalInt(*this, *Python, TEXT("len(") + State + TEXT("['tickers'])"));
	TestEqual(TEXT("Rejected unregister leaves every ticker active"), EvalInt(*this, *Python, TEXT("len(") + State + TEXT("['calls'])")), TickerCount);
	Exec(*this, *Python, FString::Printf(TEXT("for handle in %s['tickers']:\n    unreal.unregister_ticker_callback(handle)\n"), *State));
	TestTrue(TEXT("Game-thread unregister releases the callables immediately"), EvalBool(*this, *Python, TEXT("all(ref() is None for ref in ") + State + TEXT("['refs'])")));
	PyCore::TickTickerCallbacks(0.0f);
	TestEqual(TEXT("Game-thread unregister stops further calls"), EvalInt(*this, *Python, TEXT("len(") + State + TEXT("['calls'])")), TickerCount);
	TestTrue(TEXT("Worker owner unloads after thread exit"), Python->UnloadPythonContentModule(Fixture.GetContentModuleName()));
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonResourceLifecycleTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.ResourceLifecycle", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonResourceLifecycleTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("ResourcesAndLeaks"), &FPythonResourceLifecycleTest::RunContentModuleResources);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonBatchAndDependencyUnloadTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.BatchAndDependencyUnload", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonBatchAndDependencyUnloadTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("Unload.SharedExplicitAndImplicitDependencyBatches"), &FPythonBatchAndDependencyUnloadTest::RunContentModuleBatchUnload);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonPermissionsTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.Permissions", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonPermissionsTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("RestrictiveMode.SharedModesAndSitePackagePermissions"), &FPythonPermissionsTest::RunContentModulePermissionModes);
#if WITH_EDITOR
	RunPhase(TEXT("RestrictiveMode.AssetVisibilityDoesNotAuthorizeStartup"), &FPythonPermissionsTest::RunContentModuleAssetVisibilityPermission);
	RunPhase(TEXT("RestrictiveMode.StartupWithdrawalDeniesLaterScripts"), &FPythonPermissionsTest::RunStartupOverrideWithdrawal);
	RunPhase(TEXT("RestrictiveMode.StartupPathRevocationDeniesLaterScripts"), &FPythonPermissionsTest::RunStartupOverrideWithdrawal, TEXT("PathGrants"));
	RunPhase(TEXT("RestrictiveMode.SitePackagesOverrideWithdrawal"), &FPythonPermissionsTest::RunStartupOverrideWithdrawal, TEXT("SitePackages"));
	RunPhase(TEXT("RestrictiveMode.SitePackagesPathRevocation"), &FPythonPermissionsTest::RunStartupOverrideWithdrawal, TEXT("SitePackages.PathGrants"));
	RunPhase(TEXT("RestrictiveMode.DynamicLifecycleStartupPermissions"), [this]()
	{
		return RunContentModuleAssetVisibilityPermission(TEXT("DynamicLifecycle"));
	});
#endif
	RunPhase(TEXT("RestrictiveMode.AllowAllAdmitsDeniedContentModulesAndWithdrawsThem"), &FPythonPermissionsTest::RunContentModuleAllowAllOverride);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonNamingAndPathsTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.NamingAndPaths", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonNamingAndPathsTest::RunTest(const FString& Parameters)
{
	using namespace PythonContentModuleLifecycleTests;
	RunPhase(TEXT("ContentRoot.IndexedPathReservations"), &FPythonNamingAndPathsTest::RunContentModulePathIndex);
	RunPhase(TEXT("AdditionalPaths.SearchAndNamingOnly"), &FPythonNamingAndPathsTest::RunAdditionalPathBehavior);
	RunPhase(TEXT("AdditionalPaths.PurgedStructContainers"), &FPythonNamingAndPathsTest::RunPurgedStructContainers);
	RunPhase(TEXT("AdditionalPaths.SharedAndNestedNamingRoots"), &FPythonNamingAndPathsTest::RunAdditionalPathNaming);
	RunPhase(TEXT("ContentRoot.ContentOverlapCannotPurgeAcceptedContentModule"), &FPythonNamingAndPathsTest::RunContentModuleOverlappingContentPaths);
	IPythonScriptPlugin* Python = GetInitializedPython(*this);
	if (!Python)
	{
		return false;
	}
	FContentModuleFixture Fixture(TEXT("NamingAndPaths"));
	FContentModuleEventRecorder Recorder(*Python, Fixture);
	// These checks preserve the loaded content module until the final native unload.
	if (RunPhase(TEXT("Unload.ScriptRemovalCannotTearDownManagedContentModules"), [this, Python, &Fixture, &Recorder]()
		{
			return RunContentModuleScriptRemovalGuard(*Python, Fixture, Recorder);
		}))
	{
		RunPhase(TEXT("AdditionalPaths.RemovalCannotUnloadNamedMount"), [this, Python, &Fixture, &Recorder]()
		{
			return RunAdditionalPathRemoval(*Python, Fixture, Recorder);
		});
		RunPhase(TEXT("ContentRoot.NamesAreNotMountPaths"), [this, Python, &Fixture]()
		{
			return RunContentModuleNaming(*Python, Fixture);
		});
		TestEqual(TEXT("Naming and path checks share one loaded lifetime"), Recorder.LoadedCount, 1);
		TestEqual(TEXT("Only the final naming check unloads the shared content module"), Recorder.UnloadingCount, 1);
	}
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonStartupNamespaceTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.StartupNamespace", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonStartupNamespaceTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("StartupNamespace/SharedErrorsReloadAndExportOrder"), &FPythonStartupNamespaceTest::RunContentModuleStartupNamespace);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonImportAndGlobalCleanupTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.ImportAndGlobalCleanup", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonImportAndGlobalCleanupTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("SharedImportAndGlobalCleanup"), &FPythonImportAndGlobalCleanupTest::RunContentModuleImportAndGlobalCleanup);
	RunPhase(TEXT("PurgeReportsReplacementModules"), &FPythonImportAndGlobalCleanupTest::RunModulePurgeReplacement);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonDeferredLifecycleTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.DeferredLifecycle", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonDeferredLifecycleTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("Unload.RestorePendingContentModulesRequiresOriginalProducer"), &FPythonDeferredLifecycleTest::RunContentModuleRemovedProducerRestore);
	RunPhase(TEXT("Unload.DeferredMountRevalidatesProducer"), &FPythonDeferredLifecycleTest::RunContentModuleDeferredMount);
	RunPhase(TEXT("Unload.MountWhileUnloadPending/Mounted"), &FPythonDeferredLifecycleTest::RunContentModulePendingUnloadMount, TEXT("Mounted"));
	RunPhase(TEXT("Unload.MountWhileUnloadPending/Removed"), &FPythonDeferredLifecycleTest::RunContentModulePendingUnloadMount, TEXT("Removed"));
	RunPhase(TEXT("Unload.MountWhileUnloadPending/Superseded"), &FPythonDeferredLifecycleTest::RunContentModulePendingUnloadMount, TEXT("Superseded"));
	RunPhase(TEXT("Unload.SharedEditorCancellation"), &FPythonDeferredLifecycleTest::RunContentModuleEditorCancellation);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonLoadedNotificationsTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.LoadedNotifications", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonLoadedNotificationsTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("ReplayReentrantAndSubsequentLoads"), &FPythonLoadedNotificationsTest::RunContentModuleLoadedNotifications);
	return !HasAnyErrors();
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPythonUnloadedNotificationsTest, FPythonContentModuleLifecycleTestBase, "System.Plugins.PythonScriptPlugin.ContentModuleLifecycle.UnloadedNotifications", PythonContentModuleLifecycleTests::TestFlags)
bool FPythonUnloadedNotificationsTest::RunTest(const FString& Parameters)
{
	RunPhase(TEXT("BatchReloadPendingAndDeferredCompletion"), &FPythonUnloadedNotificationsTest::RunContentModuleUnloadedNotifications);
	return !HasAnyErrors();
}

#endif	// WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON
