// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreGlobals.h"
#include "Editor.h"
#include "PCGEditorSubsystem.h"
#include "PCGGraph.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/Package.h"

namespace PCGEditorScriptingTest
{
	/** Routes editor-world operations to a transient world and restores the previous context on destruction. */
	class FScopedTestWorld
	{
	public:
		FScopedTestWorld();
		~FScopedTestWorld();

		UWorld* GetWorld() const { return World.Get(); }

	private:
		TStrongObjectPtr<UWorld> World;
		TStrongObjectPtr<UWorld> PreviousEditorWorld;
		TStrongObjectPtr<UWorld> PreviousGWorld;
	};

	inline UPCGEditorSubsystem& GetSubsystem()
	{
		UPCGEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UPCGEditorSubsystem>() : nullptr;
		checkf(Subsystem, TEXT("PCG editor scripting tests require the editor subsystem"));
		return *Subsystem;
	}

	// Default flags applied to every spec in this plugin.
	const auto Flags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	inline UPCGGraph* MakeTransientGraph(const FName Name = NAME_None)
	{
		return NewObject<UPCGGraph>(GetTransientPackage(), Name);
	}

}  // namespace PCGEditorScriptingTest

/* Drops the standard ExceptionHandler storage + assertion helpers into a BEGIN_DEFINE_SPEC
 * body. Use CaptureErrorsIn([&]{...}) then ExpectNoException / ExpectException /
 * ExpectExceptionContains to assert what fired. LogScript is not captured into the test log:
 * every script error also logs a LogScript warning, which the captured exception already covers.
 */
#define PCG_TEST_EXCEPTION_HELPERS()                                                       \
	virtual bool ShouldCaptureLogCategory(const FName& Category) const override            \
	{                                                                                      \
		return Category != LogScript.GetCategoryName();                                    \
	}                                                                                      \
	void ExpectNoException()                                                               \
	{                                                                                      \
		check(ExceptionHandler.IsValid());                                                 \
		TestEqual(TEXT("Error"), *ExceptionHandler->GetException(), TEXT(""));             \
		ExceptionHandler.Reset();                                                          \
	}                                                                                      \
	void ExpectException()                                                                 \
	{                                                                                      \
		check(ExceptionHandler.IsValid());                                                 \
		TestNotEqual(TEXT("Has Error"), *ExceptionHandler->GetException(), TEXT(""));      \
		ExceptionHandler.Reset();                                                          \
	}                                                                                      \
	void ExpectExceptionContains(const FString& ErrorMessage)                              \
	{                                                                                      \
		check(ExceptionHandler.IsValid());                                                 \
		TestTrue(                                                                          \
			*FString::Printf(TEXT("Error contains '%s'"), *ErrorMessage),                  \
			ExceptionHandler->GetException().Contains(ErrorMessage));                      \
		ExceptionHandler.Reset();                                                          \
	}                                                                                      \
	TUniquePtr<UE::ToolsetRegistry::FToolCallExceptionHandler> ExceptionHandler;

#endif  // WITH_DEV_AUTOMATION_TESTS
