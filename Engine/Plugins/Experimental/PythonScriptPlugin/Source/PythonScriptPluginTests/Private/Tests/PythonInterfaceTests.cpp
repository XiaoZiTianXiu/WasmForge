// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "IPythonScriptPlugin.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "PythonScriptTypes.h"
#include "UObject/Interface.h"
#include "UObject/Package.h"
#include "UObject/ScriptInterface.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectGlobals.h"

#include "Tests/PythonInterfaceTestTypes.h"

#if WITH_AUTOMATION_TESTS

namespace UE::PythonScriptPlugin::Tests::Interfaces
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** Run Python source, and fail the test if it didn't succeed or fail as expected. */
	static bool RunPython(FAutomationTestBase& Test, const TCHAR* Description, const FString& Source, bool bExpectSuccess = true)
	{
		FPythonCommandEx Command;
		Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
		Command.Command = Source;

		const bool bRan = IPythonScriptPlugin::Get()->ExecPythonCommandEx(Command);
		return Test.TestEqual(FString::Printf(TEXT("%s [%s]"), Description, *Command.CommandResult), bRan, bExpectSuccess);
	}

	static bool IsPythonAvailable(FAutomationTestBase& Test)
	{
		IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
		if (Python == nullptr || !Python->IsPythonAvailable())
		{
			Test.AddInfo(TEXT("Python is not available."));
			return false;
		}
		return true;
	}

	static UClass* FindGeneratedClass(const TCHAR* ClassName)
	{
		return FindFirstObject<UClass>(ClassName, EFindFirstObjectOptions::None);
	}

	/** Expect the traceback lines Python logs as errors whenever it refuses to generate a class. */
	static void ExpectRefusalTracebacks(FAutomationTestBase& Test)
	{
		Test.AddExpectedError(TEXT("Traceback"), EAutomationExpectedErrorFlags::Contains, 0);
		Test.AddExpectedError(TEXT("File \""), EAutomationExpectedErrorFlags::Contains, 0);
		Test.AddExpectedError(TEXT("generate_class"), EAutomationExpectedErrorFlags::Contains, 0);
		// Python 3.13+ tracebacks can add a marker line (e.g. "    ~~~~^^^^") under a frame's source line; older versions never print it
		Test.AddExpectedMessage(TEXT("\\s*[~^]+\\s*"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Exact, -1, true);
	}

	static const TCHAR* ImplementerSource = TEXT(
		"import unreal\n"
		"\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestImplementer(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer, unreal.PyInterfaceTestName):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_answer(self, value):\n"
		"        return value * MULTIPLIER\n"
		"\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_name(self):\n"
		"        return 'py_interface_test'\n"
		"\n"
		"unreal.flush_generated_type_reinstancing()\n");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceClassesTest, "System.Plugins.PythonScriptPlugin.Interfaces.Classes", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceClassesTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this))
	{
		return true;
	}

	// A Python class that implements two C++ interfaces and overrides the event on each.
	if (!RunPython(*this, TEXT("A class with two interface bases is generated"), FString(TEXT("MULTIPLIER = 2\n")) + ImplementerSource))
	{
		return false;
	}

	UClass* ImplementerClass = FindGeneratedClass(TEXT("PyInterfaceTestImplementer"));
	if (!TestNotNull(TEXT("The generated class is found"), ImplementerClass))
	{
		return false;
	}

	TestTrue(TEXT("It derives from the one class it named"), ImplementerClass->IsChildOf(UPyInterfaceTestBase::StaticClass()));
	TestTrue(TEXT("It implements the first interface"), ImplementerClass->ImplementsInterface(UPyInterfaceTestAnswer::StaticClass()));
	TestTrue(TEXT("And the second"), ImplementerClass->ImplementsInterface(UPyInterfaceTestName::StaticClass()));

	UObject* Implementer = NewObject<UObject>(GetTransientPackage(), ImplementerClass);
	TestEqual(TEXT("C++ reaches the Python override of the first interface"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Implementer, 21), 42);
	TestEqual(TEXT("And of the second"), IPyInterfaceTestName::Execute_PyInterfaceTestName(Implementer), FString(TEXT("py_interface_test")));

	// Listing a child interface and its parent is allowed. Both lead to the same event, so one override answers it.
	if (RunPython(*this, TEXT("Listing a child interface and its parent is accepted"), TEXT(
			"import unreal\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestChildAndParent(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswerChild, unreal.PyInterfaceTestAnswer):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_answer(self, value):\n"
			"        return value + 5\n")))
	{
		if (UClass* ChildAndParentClass = FindGeneratedClass(TEXT("PyInterfaceTestChildAndParent")); TestNotNull(TEXT("The child-and-parent class is found"), ChildAndParentClass))
		{
			UObject* ChildAndParent = NewObject<UObject>(GetTransientPackage(), ChildAndParentClass);
			TestEqual(TEXT("It answers the shared event"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(ChildAndParent, 1), 6);
		}
	}

	// A subclass can list an interface its Python parent already implements, and override the parent's version.
	if (RunPython(*this, TEXT("Re-listing an interface the parent implements is accepted"), TEXT(
			"import unreal\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestRelistParent(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_answer(self, value):\n"
			"        return value\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestRelisted(PyInterfaceTestRelistParent, unreal.PyInterfaceTestAnswer):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_answer(self, value):\n"
			"        return -value\n")))
	{
		if (UClass* RelistedClass = FindGeneratedClass(TEXT("PyInterfaceTestRelisted")); TestNotNull(TEXT("The re-listing class is found"), RelistedClass))
		{
			UObject* Relisted = NewObject<UObject>(GetTransientPackage(), RelistedClass);
			TestEqual(TEXT("Its override answers"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Relisted, 4), -4);
		}
	}

	// Extra class bases are ignored rather than refused, so existing scripts that list them keep working.
	TestTrue(TEXT("An ancestor of the class listed again is accepted"), RunPython(*this, TEXT("Redundant ancestor base"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestRedundantBase(unreal.PyInterfaceTestBase, unreal.Object):\n"
		"    pass\n")));

	AddExpectedMessagePlain(TEXT("is ignored. A Python type derives from one Unreal class only"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestTrue(TEXT("An unrelated second class is ignored with a warning"), RunPython(*this, TEXT("Unrelated second class base"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestTwoClasses(unreal.PyInterfaceTestBase, unreal.Actor):\n"
		"    pass\n")));

	// Each of these classes is refused when it is defined, and each error message is expected exactly once.
	ExpectRefusalTracebacks(*this);
	AddExpectedError(TEXT("The first base of this Python type is an interface"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("a class cannot implement both"), EAutomationExpectedErrorFlags::Contains, 3);
	AddExpectedError(TEXT("but no method was found to override"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("but does not override it; decorate it with"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedError(TEXT("cannot be implemented outside C++"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedError(TEXT("does not allow its subclasses to implement interface"), EAutomationExpectedErrorFlags::Contains, 2);

	RunPython(*this, TEXT("An interface listed before the class is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestInterfaceFirst(unreal.PyInterfaceTestAnswer, unreal.PyInterfaceTestBase):\n"
		"    pass\n"), false);

	RunPython(*this, TEXT("A NotBlueprintable interface is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestNotBlueprintableUser(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestNotBlueprintable):\n"
		"    pass\n"), false);

	RunPython(*this, TEXT("A CannotImplementInterfaceInBlueprint interface is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestCppOnlyUser(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestCppOnly):\n"
		"    pass\n"), false);

	RunPython(*this, TEXT("One method answering two interfaces' events of the same name is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestClashUser(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer, unreal.PyInterfaceTestClash):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_answer(self, value):\n"
		"        return value\n"), false);

	RunPython(*this, TEXT("Overriding an event no interface declares is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestNoSuchEvent(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_answr(self, value):\n"
		"        return value\n"), false);

	// A method named like an interface event but missing @unreal.ufunction(override=True) is refused. Python would
	// otherwise keep it as a plain method that Unreal never calls.
	RunPython(*this, TEXT("A plain method named like an interface event is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestPlainMethod(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer):\n"
		"    def py_interface_test_answer(self, value):\n"
		"        return value\n"), false);

	// The same applies when the interface is one the parent already implements.
	RunPython(*this, TEXT("A plain method named like an event of a re-listed interface is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestRelistedPlainMethod(PyInterfaceTestRelistParent, unreal.PyInterfaceTestAnswer):\n"
		"    def py_interface_test_answer(self, value):\n"
		"        return value\n"), false);

	// Two interfaces with an event of the same Unreal name can't both be listed, even with no override. Unreal
	// would find the listed interface's event first, so calls to the other would reach it.
	RunPython(*this, TEXT("Listing two interfaces whose events share a name is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestClashNoOverride(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer, unreal.PyInterfaceTestClash):\n"
		"    pass\n"), false);

	RunPython(*this, TEXT("Listing an interface whose event shares a name with one the parent implements is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestClashWithParent(PyInterfaceTestRelistParent, unreal.PyInterfaceTestClash):\n"
		"    pass\n"), false);

	// ProhibitedInterfaces applies to every subclass, including through a Python class in between.
	RunPython(*this, TEXT("An interface the parent prohibits is refused"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestProhibitedDirect(unreal.PyInterfaceTestProhibitingBase, unreal.PyInterfaceTestName):\n"
		"    pass\n"), false);

	RunPython(*this, TEXT("An interface a C++ ancestor prohibits is refused through a Python parent"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestProhibitingMiddle(unreal.PyInterfaceTestProhibitingBase):\n"
		"    pass\n"
		"\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestProhibitedThroughPython(PyInterfaceTestProhibitingMiddle, unreal.PyInterfaceTestName):\n"
		"    pass\n"), false);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceNativeEventsTest, "System.Plugins.PythonScriptPlugin.Interfaces.NativeEvents", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceNativeEventsTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	UObject* CppImplementer = NewObject<UPyInterfaceTestNativeImplementer>(GetTransientPackage());
	TestEqual(TEXT("A C++ implementer answers through the interface's dispatch"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(CppImplementer, 2), 20);

	if (!IsPythonAvailable(*this))
	{
		return true;
	}

	if (!RunPython(*this, TEXT("Python classes of the native event are generated"), TEXT(
			"import unreal\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestNativePython(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestNative):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_native_answer(self, value):\n"
			"        return value * 100\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestNativeSilent(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestNative):\n"
			"    pass\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestNativeSubclass(unreal.PyInterfaceTestNativeImplementer, unreal.PyInterfaceTestNative):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_native_answer(self, value):\n"
			"        return value - 1\n")))
	{
		return false;
	}

	if (UClass* PythonClass = FindGeneratedClass(TEXT("PyInterfaceTestNativePython")); TestNotNull(TEXT("The overriding class is found"), PythonClass))
	{
		UObject* PythonImplementer = NewObject<UObject>(GetTransientPackage(), PythonClass);
		TestEqual(TEXT("A Python override answers through the same dispatch as C++"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(PythonImplementer, 3), 300);
	}

	// A class that lists the interface but doesn't override its native event. Calling the event returns the
	// default value from an empty stub instead of running the interface's C++ code.
	if (UClass* SilentClass = FindGeneratedClass(TEXT("PyInterfaceTestNativeSilent")); TestNotNull(TEXT("The silent class is found"), SilentClass))
	{
		UObject* Silent = NewObject<UObject>(GetTransientPackage(), SilentClass);
		TestTrue(TEXT("The silent class still lists the interface"), SilentClass->ImplementsInterface(UPyInterfaceTestNative::StaticClass()));
		TestEqual(TEXT("Calling its unoverridden native event returns the default"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(Silent, 3), 0);

		const UFunction* Stub = Silent->FindFunction(GET_FUNCTION_NAME_CHECKED(IPyInterfaceTestNative, PyInterfaceTestNativeAnswer));
		TestTrue(TEXT("The event resolves to an empty stub on the class, not the interface's native function"),
			Stub != nullptr && Stub->GetOwnerClass() == SilentClass && !Stub->HasAnyFunctionFlags(FUNC_Native) && Stub->Script.Num() == 0);

		// Calling the event from Python reaches the stub too, rather than the interface's C++ code.
		TestTrue(TEXT("Python calling the unoverridden native event gets the default"), RunPython(*this, TEXT("Call the native event from Python"), FString::Printf(TEXT(
			"import unreal\n"
			"silent = unreal.new_object(unreal.load_class(None, '%s'))\n"
			"assert silent.py_interface_test_native_answer(3) == 0\n"), *SilentClass->GetPathName())));
	}

	// A Python subclass of a C++ class that implements the interface can list it again and override the event.
	if (UClass* SubclassClass = FindGeneratedClass(TEXT("PyInterfaceTestNativeSubclass")); TestNotNull(TEXT("The Python subclass of the C++ implementer is found"), SubclassClass))
	{
		UObject* Subclass = NewObject<UObject>(GetTransientPackage(), SubclassClass);
		TestEqual(TEXT("Its Python override answers instead of the C++ one"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(Subclass, 3), 2);
	}

	// Redefining a Python parent class re-parents its Python subclasses. They should keep their interfaces and stubs.
	if (RunPython(*this, TEXT("A Python parent and a subclass listing interfaces are generated, then the parent re-defined"), TEXT(
			"import unreal\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestReparentBase(unreal.PyInterfaceTestBase):\n"
			"    pass\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestReparentChild(PyInterfaceTestReparentBase, unreal.PyInterfaceTestNative, unreal.PyInterfaceTestAnswer):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_answer(self, value):\n"
			"        return value * 7\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestReparentBase(unreal.PyInterfaceTestBase):\n"
			"    pass\n"
			"\n"
			"unreal.flush_generated_type_reinstancing()\n")))
	{
		if (UClass* ChildClass = FindGeneratedClass(TEXT("PyInterfaceTestReparentChild")); TestNotNull(TEXT("The re-parented subclass is found"), ChildClass))
		{
			TestFalse(TEXT("It is the current class, not the one replaced"), ChildClass->HasAnyClassFlags(CLASS_NewerVersionExists));
			TestTrue(TEXT("It keeps its interfaces"),
				ChildClass->ImplementsInterface(UPyInterfaceTestNative::StaticClass())
				&& ChildClass->ImplementsInterface(UPyInterfaceTestAnswer::StaticClass()));

			UObject* Child = NewObject<UObject>(GetTransientPackage(), ChildClass);
			TestEqual(TEXT("Its override still answers"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Child, 2), 14);
			TestEqual(TEXT("And its unoverridden native event still returns the default"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(Child, 2), 0);
		}
	}

	// A re-parented subclass finds its interfaces again against the new parent. When the parent now implements
	// one of them, the subclass doesn't list it a second time, and its override still answers.
	if (RunPython(*this, TEXT("A Python parent is re-defined to implement an interface its subclass lists"), TEXT(
			"import unreal\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestReparentBase(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer):\n"
			"    pass\n"
			"\n"
			"unreal.flush_generated_type_reinstancing()\n")))
	{
		if (UClass* ChildClass = FindGeneratedClass(TEXT("PyInterfaceTestReparentChild")); TestNotNull(TEXT("The subclass re-parented again is found"), ChildClass))
		{
			const int32 NumOwnAnswerEntries = ChildClass->Interfaces.FilterByPredicate([](const FImplementedInterface& Interface)
			{
				return Interface.Class == UPyInterfaceTestAnswer::StaticClass();
			}).Num();
			TestEqual(TEXT("It doesn't list the interface its new parent implements"), NumOwnAnswerEntries, 0);
			TestTrue(TEXT("It keeps the interface the parent doesn't implement"),
				ChildClass->Interfaces.ContainsByPredicate([](const FImplementedInterface& Interface) { return Interface.Class == UPyInterfaceTestNative::StaticClass(); }));

			UObject* Child = NewObject<UObject>(GetTransientPackage(), ChildClass);
			TestEqual(TEXT("Its override still answers"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Child, 3), 21);
		}
	}

	// A Python parent re-defined onto a base that prohibits an interface its subclass lists. The subclass is
	// re-parented without the interface, and the refusal and the way out are logged. Python can't rebase the
	// subclass's type onto a parent whose Unreal base changed, which logs its own warning.
	AddExpectedMessagePlain(TEXT("Could not rebase Python type 'PyInterfaceTestRefusedChild'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedError(TEXT("does not allow its subclasses to implement interface"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("'PyInterfaceTestRefusedChild' no longer implements interface 'PyInterfaceTestName'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	if (RunPython(*this, TEXT("A Python parent is re-defined onto a base that prohibits an interface its subclass lists"), TEXT(
			"import unreal\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestRefusedBase(unreal.PyInterfaceTestBase):\n"
			"    pass\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestRefusedChild(PyInterfaceTestRefusedBase, unreal.PyInterfaceTestName):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_name(self):\n"
			"        return 'refused'\n"
			"\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestRefusedBase(unreal.PyInterfaceTestProhibitingBase):\n"
			"    pass\n"
			"\n"
			"unreal.flush_generated_type_reinstancing()\n")))
	{
		UClass* BaseClass = FindGeneratedClass(TEXT("PyInterfaceTestRefusedBase"));
		TestTrue(TEXT("The parent is re-defined onto the prohibiting base"), BaseClass && BaseClass->IsChildOf(UPyInterfaceTestProhibitingBase::StaticClass()));

		if (UClass* ChildClass = FindGeneratedClass(TEXT("PyInterfaceTestRefusedChild")); TestNotNull(TEXT("The re-parented subclass is found"), ChildClass))
		{
			TestFalse(TEXT("It is the current class, not the one replaced"), ChildClass->HasAnyClassFlags(CLASS_NewerVersionExists));
			TestTrue(TEXT("It is re-parented onto the prohibiting base"), ChildClass->IsChildOf(UPyInterfaceTestProhibitingBase::StaticClass()));
			TestFalse(TEXT("It doesn't implement the prohibited interface"), ChildClass->ImplementsInterface(UPyInterfaceTestName::StaticClass()));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceScriptChecksTest, "System.Plugins.PythonScriptPlugin.Interfaces.ScriptChecks", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceScriptChecksTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this)
		|| !RunPython(*this, TEXT("The implementing class is generated"), FString(TEXT("MULTIPLIER = 2\n")) + ImplementerSource))
	{
		return true;
	}

	UClass* ImplementerClass = FindGeneratedClass(TEXT("PyInterfaceTestImplementer"));
	if (!TestNotNull(TEXT("The implementing class is found"), ImplementerClass))
	{
		return false;
	}
	UObject* Implementer = NewObject<UObject>(GetTransientPackage(), ImplementerClass);

	// The same check Blueprint's "Does Implement Interface" node makes.
	TestTrue(TEXT("Blueprint's implements-interface check sees the Python implementation"),
		UKismetSystemLibrary::DoesImplementInterface(Implementer, UPyInterfaceTestAnswer::StaticClass()));

	// Python implements the interface in script, not C++, so a TScriptInterface holds the object but no native
	// interface pointer.
	const TScriptInterface<IPyInterfaceTestAnswer> ScriptInterface(Implementer);
	TestTrue(TEXT("A script interface holds the object"), ScriptInterface.GetObject() == Implementer);
	TestNull(TEXT("With no native interface pointer, since Python implements it in script"), ScriptInterface.GetInterface());
	TestNull(TEXT("And casting to the C++ interface finds nothing to call directly"), Cast<IPyInterfaceTestAnswer>(Implementer));
	TestEqual(TEXT("Calling through the script interface's object reaches Python"),
		IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(ScriptInterface.GetObject(), 5), 10);

	// The same checks from Python.
	TestTrue(TEXT("Python sees an instance as its interface type"), RunPython(*this, TEXT("isinstance and SystemLibrary from Python"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestScriptCheck(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_answer(self, value):\n"
		"        return value * 2\n"
		"\n"
		"obj = PyInterfaceTestScriptCheck()\n"
		"assert isinstance(obj, unreal.PyInterfaceTestAnswer)\n"
		"assert unreal.SystemLibrary.does_implement_interface(obj, unreal.PyInterfaceTestAnswer)\n"
		"assert obj.py_interface_test_answer(4) == 8\n")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceBlueprintSubclassTest, "System.Plugins.PythonScriptPlugin.Interfaces.BlueprintSubclass", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceBlueprintSubclassTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this)
		|| !RunPython(*this, TEXT("A Python parent implementing interfaces is generated"), TEXT(
			"import unreal\n"
			"@unreal.uclass()\n"
			"class PyInterfaceTestBlueprintParent(unreal.PyInterfaceTestBase, unreal.PyInterfaceTestAnswer, unreal.PyInterfaceTestNative):\n"
			"    @unreal.ufunction(override=True)\n"
			"    def py_interface_test_answer(self, value):\n"
			"        return value * 3\n")))
	{
		return true;
	}

	UClass* ParentClass = FindGeneratedClass(TEXT("PyInterfaceTestBlueprintParent"));
	if (!TestNotNull(TEXT("The Python parent is found"), ParentClass))
	{
		return false;
	}

	UPackage* Package = CreatePackage(*MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/PyInterfaceTestBlueprint")).ToString());
	Package->SetFlags(RF_Transient);
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, Package, TEXT("PyInterfaceTestBlueprint"), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("A Blueprint of the Python class is created"), Blueprint) || !TestNotNull(TEXT("And compiled"), Blueprint->GeneratedClass.Get()))
	{
		return false;
	}

	UClass* BlueprintClass = Blueprint->GeneratedClass;
	TestTrue(TEXT("The Blueprint class inherits the interfaces"),
		BlueprintClass->ImplementsInterface(UPyInterfaceTestAnswer::StaticClass())
		&& BlueprintClass->ImplementsInterface(UPyInterfaceTestNative::StaticClass()));

	UObject* Instance = NewObject<UObject>(GetTransientPackage(), BlueprintClass);
	TestEqual(TEXT("It answers with the Python parent's override"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Instance, 2), 6);
	TestEqual(TEXT("And the parent's unoverridden native event returns the default"), IPyInterfaceTestNative::Execute_PyInterfaceTestNativeAnswer(Instance, 2), 0);

	Blueprint->MarkAsGarbage();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceReloadTest, "System.Plugins.PythonScriptPlugin.Interfaces.Reload", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceReloadTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this)
		|| !RunPython(*this, TEXT("The class is generated"), FString(TEXT("MULTIPLIER = 2\n")) + ImplementerSource))
	{
		return true;
	}

	UClass* OriginalClass = FindGeneratedClass(TEXT("PyInterfaceTestImplementer"));
	if (!TestNotNull(TEXT("The class is found"), OriginalClass))
	{
		return false;
	}

	// Create an object before the script is edited, and keep a reference to it in a property.
	TStrongObjectPtr<UPyInterfaceTestHolder> Holder(NewObject<UPyInterfaceTestHolder>(GetTransientPackage()));
	Holder->Held = NewObject<UObject>(GetTransientPackage(), OriginalClass);
	TestEqual(TEXT("Before the edit it answers with the old code"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Holder->Held, 21), 42);

	if (!RunPython(*this, TEXT("Re-running the edited script regenerates the class"), FString(TEXT("MULTIPLIER = 3\n")) + ImplementerSource))
	{
		return false;
	}

	UClass* ReloadedClass = FindGeneratedClass(TEXT("PyInterfaceTestImplementer"));
	if (TestNotNull(TEXT("The reloaded class is found"), ReloadedClass))
	{
		TestTrue(TEXT("The reloaded class still implements its interfaces"),
			ReloadedClass->ImplementsInterface(UPyInterfaceTestAnswer::StaticClass())
			&& ReloadedClass->ImplementsInterface(UPyInterfaceTestName::StaticClass()));

		UObject* Reloaded = NewObject<UObject>(GetTransientPackage(), ReloadedClass);
		TestEqual(TEXT("A new object answers with the edited code"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Reloaded, 21), 63);
	}

	// Reinstancing should replace the old object with one of the new class and update the property to point at it.
	if (TestNotNull(TEXT("The held object survives the reload"), Holder->Held.Get()))
	{
		TestFalse(TEXT("It was reinstanced onto the current class"), Holder->Held->GetClass()->HasAnyClassFlags(CLASS_NewerVersionExists));
		TestEqual(TEXT("And answers with the edited code"), IPyInterfaceTestAnswer::Execute_PyInterfaceTestAnswer(Holder->Held, 21), 63);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceParentEventWarningTest, "System.Plugins.PythonScriptPlugin.Interfaces.ParentEventWarning", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceParentEventWarningTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this))
	{
		return true;
	}

	// Of the three classes below, only the first should warn: its plain method takes the same parameters as a
	// C++ event. The second has different parameters, and the third replaces a Python parent's event.
	AddExpectedMessagePlain(TEXT("is named like event 'PyInterfaceTestParentEvent' of 'PyInterfaceTestBase' but does not override it"),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	TestTrue(TEXT("A plain method named like a C++ parent event is accepted, with a warning"), RunPython(*this, TEXT("Plain method over a C++ event"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestShadowsCppEvent(unreal.PyInterfaceTestBase):\n"
		"    def py_interface_test_parent_event(self, value):\n"
		"        return value\n")));

	TestTrue(TEXT("A helper sharing a C++ event's name but not its parameters is accepted without one"), RunPython(*this, TEXT("Helper with a different signature"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestHelperNamedLikeEvent(unreal.PyInterfaceTestBase):\n"
		"    def py_interface_test_parent_event(self, first, second, third):\n"
		"        return first\n")));

	TestTrue(TEXT("Replacing a Python parent's override with a plain method is accepted without one"), RunPython(*this, TEXT("Plain method over a Python override"), TEXT(
		"import unreal\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestOverridesCppEvent(unreal.PyInterfaceTestBase):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def py_interface_test_parent_event(self, value):\n"
		"        return value * 2\n"
		"\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestShadowsPythonEvent(PyInterfaceTestOverridesCppEvent):\n"
		"    def py_interface_test_parent_event(self, value):\n"
		"        return value * 3\n")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonInterfaceBlueprintInterfaceTest, "System.Plugins.PythonScriptPlugin.Interfaces.BlueprintInterface", UE::PythonScriptPlugin::Tests::Interfaces::TestFlags)
bool FPythonInterfaceBlueprintInterfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::PythonScriptPlugin::Tests::Interfaces;

	if (!IsPythonAvailable(*this))
	{
		return true;
	}

	// A Blueprint Interface with two events, Ping and Pong, that each return an integer Value. Its compiled
	// events carry script bytecode, unlike the events of a C++ interface.
	UPackage* Package = CreatePackage(*MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/PyInterfaceTestBPI")).ToString());
	Package->SetFlags(RF_Transient);
	UBlueprint* Interface = FKismetEditorUtilities::CreateBlueprint(UInterface::StaticClass(), Package, TEXT("PyInterfaceTestBPI"), BPTYPE_Interface,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("A Blueprint Interface is created"), Interface))
	{
		return false;
	}

	for (const TCHAR* EventName : { TEXT("Ping"), TEXT("Pong") })
	{
		UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Interface, EventName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Interface, Graph, /*bIsUserCreated*/true, nullptr);

		TArray<UK2Node_FunctionEntry*> EntryNodes;
		Graph->GetNodesOfClass(EntryNodes);
		if (!TestEqual(FString::Printf(TEXT("Event %s has one entry node"), EventName), EntryNodes.Num(), 1))
		{
			return false;
		}

		FEdGraphPinType IntPinType;
		IntPinType.PinCategory = UEdGraphSchema_K2::PC_Int;
		UK2Node_FunctionResult* ResultNode = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(EntryNodes[0]);
		ResultNode->CreateUserDefinedPin(TEXT("Value"), IntPinType, EGPD_Input);
	}

	FKismetEditorUtilities::CompileBlueprint(Interface);
	UClass* InterfaceClass = Interface->GeneratedClass;
	if (!TestNotNull(TEXT("The Blueprint Interface is compiled"), InterfaceClass))
	{
		return false;
	}

	// Python and C++ calls to Ping reach the Python override, and Pong, which isn't overridden, returns the default.
	const FString Source = FString::Printf(TEXT(
		"import unreal\n"
		"BPI = unreal.get_type_from_class(unreal.load_class(None, '%s'))\n"
		"\n"
		"@unreal.uclass()\n"
		"class PyInterfaceTestBPIImplementer(unreal.PyInterfaceTestBase, BPI):\n"
		"    @unreal.ufunction(override=True)\n"
		"    def ping(self):\n"
		"        return 7\n"
		"\n"
		"cdo = unreal.get_default_object(PyInterfaceTestBPIImplementer.static_class())\n"
		"assert cdo.call_method('Ping') == 7\n"
		"assert cdo.call_method('Pong') == 0\n"
		"assert cdo.ping() == 7\n"),
		*InterfaceClass->GetPathName());
	if (!RunPython(*this, TEXT("A class implementing a Blueprint Interface is generated and its events can be called from Python"), Source))
	{
		Interface->MarkAsGarbage();
		return false;
	}

	UClass* ImplementerClass = FindGeneratedClass(TEXT("PyInterfaceTestBPIImplementer"));
	if (TestNotNull(TEXT("The generated class is found"), ImplementerClass))
	{
		TestTrue(TEXT("It implements the Blueprint Interface"), ImplementerClass->ImplementsInterface(InterfaceClass));

		UObject* Implementer = NewObject<UObject>(GetTransientPackage(), ImplementerClass);
		UFunction* PingFunc = Implementer->FindFunction(TEXT("Ping"));
		if (TestNotNull(TEXT("The object has a Ping function"), PingFunc))
		{
			TestTrue(TEXT("Ping is the Python override, with no script of its own"), PingFunc->GetOwnerClass() == ImplementerClass && PingFunc->Script.IsEmpty());

			FStructOnScope Params(PingFunc);
			Implementer->ProcessEvent(PingFunc, Params.GetStructMemory());
			const FIntProperty* ValueProp = CastField<FIntProperty>(PingFunc->FindPropertyByName(TEXT("Value")));
			if (TestNotNull(TEXT("Ping has an integer Value output"), ValueProp))
			{
				TestEqual(TEXT("C++ reaches the Python override of Ping"), ValueProp->GetPropertyValue_InContainer(Params.GetStructMemory()), 7);
			}
		}
	}

	Interface->MarkAsGarbage();
	return true;
}

#endif // WITH_AUTOMATION_TESTS
