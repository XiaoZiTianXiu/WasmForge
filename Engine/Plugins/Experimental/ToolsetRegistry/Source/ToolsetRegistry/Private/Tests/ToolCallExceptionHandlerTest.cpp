// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolCallExceptionHandlerTest.h"

#include "Internationalization/Text.h"
#include "Misc/AssertionMacros.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "UObject/Stack.h"

#include "Tests/ToolCallTestHelpers.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/ObjectFunctionToolCall.h"
#include "ToolsetRegistry/RaiseScriptError.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

BEGIN_DEFINE_SPEC(FToolCallExceptionHandlerSpec,
	"AIAssistant.ToolsetRegistry.ToolCallExceptionHandler",
	ToolsetRegistryTest::Flags)

	// Throw a blueprint exception without an error message.
	static void ThrowScriptException(EBlueprintExceptionType::Type ExceptionType)
	{
		FFrame* TopFrame = FFrame::GetThreadLocalTopStackFrame();
		check(TopFrame);
		FBlueprintCoreDelegates::ThrowScriptException(
			TopFrame->Object, *TopFrame,
			FBlueprintExceptionInfo(ExceptionType, FText()));
	}

	// Throw a blueprint exception carrying an error message.
	static void ThrowScriptExceptionWithMessage(
		EBlueprintExceptionType::Type ExceptionType, const FString& Message)
	{
		FFrame* TopFrame = FFrame::GetThreadLocalTopStackFrame();
		check(TopFrame);
		FBlueprintCoreDelegates::ThrowScriptException(
			TopFrame->Object, *TopFrame,
			FBlueprintExceptionInfo(ExceptionType, FText::FromString(Message)));
	}

END_DEFINE_SPEC(FToolCallExceptionHandlerSpec)

namespace
{
	// Every EBlueprintExceptionType value, independent of LexBlueprintExceptionType's own
	// classification, so these tests still catch a regression in that classification itself.
	const TArray<EBlueprintExceptionType::Type> AllExceptionTypes = {
		EBlueprintExceptionType::Breakpoint,
		EBlueprintExceptionType::Tracepoint,
		EBlueprintExceptionType::WireTracepoint,
		EBlueprintExceptionType::AccessViolation,
		EBlueprintExceptionType::InfiniteLoop,
		EBlueprintExceptionType::NonFatalError,
		EBlueprintExceptionType::FatalError,
		EBlueprintExceptionType::AbortExecution,
		EBlueprintExceptionType::UserRaisedError,
	};
}

void FToolCallExceptionHandlerSpec::Define()
{
	using namespace UE::ToolsetRegistry;

	Describe(TEXT("GetException"), [this]()
	{
		It(TEXT("Captures an error raised by a function"), [this]()
		{
			FString Error = TEXT("an error");
			FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn(
				[&Error]()
				{
					UE::ToolsetRegistry::RaiseScriptError(Error);
				});
			TestEqual(TEXT("Error matches"), Handler.GetException(), Error);
		});

		It(TEXT("Accumulates multiple errors and separates them with newlines"), [this]()
		{
			FString Error1 = TEXT("an error");
			FString Error2 = TEXT("another error");
			FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn(
				[&Error1, &Error2]()
				{
					UE::ToolsetRegistry::RaiseScriptError(Error1);
					UE::ToolsetRegistry::RaiseScriptError(Error2);
				});
			TestEqual(TEXT("Error matches"), Handler.GetException(), Error1 + TEXT("\n") + Error2);
		});

		It(TEXT("Names the executing frame on a VM-thrown exception carrying a message"), [this]()
		{
			// The handler captures every script exception raised under the call, including ones
			// thrown by the VM in code the tool never authored. Those arrive with no indication of
			// where they came from, so the frame is the only thing that locates them.
			const FString Message = TEXT("Accessed None trying to read (real) property Foo");
			FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn(
				[&Message]()
				{
					ThrowScriptExceptionWithMessage(
						EBlueprintExceptionType::AccessViolation, Message);
				});
			const FString ExceptionMessage = Handler.GetException();
			TestTrue(TEXT("Keeps the thrown text"), ExceptionMessage.Contains(Message));
			TestTrue(TEXT("Names the frame"), ExceptionMessage.Contains(TEXT(" (in ")));
		});

		It(TEXT("Leaves an error the tool raised itself verbatim"), [this]()
		{
			// The tool authored this text and the caller knows which tool it invoked, so naming the
			// frame would only add noise to a message that is already specific.
			const FString Message = TEXT("add_comment_box needs either nodes to wrap or a rect");
			FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn(
				[&Message]()
				{
					ThrowScriptExceptionWithMessage(
						EBlueprintExceptionType::UserRaisedError, Message);
				});
			TestEqual(TEXT("Undecorated"), Handler.GetException(), Message);
		});

		It(TEXT("Reports errors when no error message is provided"), [this]()
		{
			for (EBlueprintExceptionType::Type ExceptionType : AllExceptionTypes)
			{
				const TCHAR* TypeName = LexBlueprintExceptionType(ExceptionType);
				if (!TypeName)
				{
					continue;
				}
				FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn(
					[ExceptionType]()
					{
						ThrowScriptException(ExceptionType);
					});
				FString ExceptionMessage = Handler.GetException();
				TestNotEqual(
					*FString::Printf(TEXT("Error reported for '%s'"), TypeName),
					*ExceptionMessage, TEXT(""));
				TestTrue(
					*FString::Printf(TEXT("Error contains '%s'"), TypeName),
					ExceptionMessage.Contains(TypeName));
			}
		});

		It(TEXT("Doesn't report errors for ignored exceptions"), [this]()
		{
			for (EBlueprintExceptionType::Type ExceptionType : AllExceptionTypes)
			{
				if (LexBlueprintExceptionType(ExceptionType))
				{
					continue;
				}
				FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn(
					[ExceptionType]()
					{
						ThrowScriptException(ExceptionType);
					});
				TestEqual(TEXT("No error"), *Handler.GetException(), TEXT(""));
			}
		});

		It(TEXT("Doesn't catch errors outside of the object lifetime"), [this]()
		{
			auto HandlerCatchesNoErrors = [this]()
				{
					FToolCallExceptionHandler Handler;
					TestEqual(TEXT("No error"), *Handler.GetException(), TEXT(""));
				};
			HandlerCatchesNoErrors();
			FScopedScriptExceptionCapture::CallWithinScriptContext(
				[]()
				{
					UE::ToolsetRegistry::RaiseScriptError();
				});
			HandlerCatchesNoErrors();
		});
	});

	Describe(TEXT("ToolCalls"), [this]()
	{
		It(TEXT("Accumulates multiple parameter errors with newlines"), [this]()
		{
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject =
				NewObject<UToolCallExceptionHandlerTestObject>();

			// Pass two invalid references to trigger multiple RaiseScriptError calls
			FString InvalidJson = FString::Printf(
				TEXT(R"({"firstObject": {"refPath": "%s"}, "secondObject": {"refPath": "%s"}})"),
				*UObject::StaticClass()->GetPathName(),  // Wrong type for FirstObject
				*UClass::StaticClass()->GetPathName());  // Wrong type for SecondObject

			FJsonValueOrError Result = TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestMultipleRefs"), InvalidJson);

			if (!TestTrue(TEXT("Should have error"), Result.HasError())) return;

			FString ErrorMessage = Result.GetError();

			// Verify both errors are present
			TestTrue(TEXT("Contains first param type validation error"),
					 ErrorMessage.Contains(
						 TEXT("is not valid ToolCallExceptionHandlerTestObject for "
							 "property 'FirstObject'")));
			TestTrue(TEXT("Contains second param type validation error"),
					 ErrorMessage.Contains(
						 TEXT("is not valid ToolCallExceptionHandlerTestObject for "
							 "property 'SecondObject'")));

			// Verify errors are accumulated with newlines
			TestTrue(TEXT("Contains newline separator"),
					 ErrorMessage.Contains(TEXT("\n")));

			// Verify parameter error prefix
			TestTrue(TEXT("Contains parameter error prefix"),
					 ErrorMessage.Contains(TEXT("Parameter error")));
		});

		It(TEXT("Captures single parameter error correctly"), [this]()
		{
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject =
				NewObject<UToolCallExceptionHandlerTestObject>();

			// Pass one invalid reference
			FString InvalidJson = FString::Printf(
				TEXT(R"({"testObject": {"refPath": "%s"}})"),
				*UObject::StaticClass()->GetPathName());  // Wrong type

			FJsonValueOrError Result = TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSpecObjectParam"), InvalidJson);

			if (!TestTrue(TEXT("Should have error"), Result.HasError())) return;

			FString ErrorMessage = Result.GetError();

			// Verify error message format
			TestTrue(TEXT("Contains type validation error"),
					 ErrorMessage.Contains(
						 TEXT("is not valid ToolCallExceptionHandlerTestObject")));
			TestTrue(TEXT("Error has parameter prefix"),
					 ErrorMessage.Contains(TEXT("Parameter error")));
		});

		It(TEXT("Returns no error when all parameters are valid"), [this]()
		{
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject =
				NewObject<UToolCallExceptionHandlerTestObject>();
			TObjectPtr<UToolCallExceptionHandlerTestObject> ValidObject1 =
				NewObject<UToolCallExceptionHandlerTestObject>();
			TObjectPtr<UToolCallExceptionHandlerTestObject> ValidObject2 =
				NewObject<UToolCallExceptionHandlerTestObject>();

			// Pass valid references
			FString ValidJson = FString::Printf(
				TEXT(R"({"firstObject": {"refPath": "%s"}, "secondObject": {"refPath": "%s"}})"),
				*ValidObject1->GetPathName(),
				*ValidObject2->GetPathName());

			FJsonValueOrError Result = TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestMultipleRefs"), ValidJson);

			// Should succeed with no error
			TestFalse(TEXT("Should not have error"), Result.HasError());
		});

		It(TEXT("Reports a script handler Error as a tool error and stops once the call returns"), [this]()
		{
			// Once the call returns the default handler logs at Error again.
			AddExpectedErrorPlain(TEXT("a late script handler error"));
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject = NewObject<UToolCallExceptionHandlerTestObject>();

			UFunction* Function = TestObject->GetClass()->FindFunctionByName(TEXT("TestScriptHandlerError"));
			if (!TestNotNull(TEXT("Function exists"), Function))
			{
				return;
			}

			FToolsetToolManifestEntry ToolEntry = TestHelpers::BakeToolEntry(TestObject->GetClass(), Function->GetFName());
			auto ToolCall = MakeShared<FObjectFunctionToolCall>(TestObject, Function, MoveTemp(ToolEntry));
			TSharedPtr<FToolCallExceptionHandler> ExceptionHandler = MakeShared<FToolCallExceptionHandler>();

			ToolCall->Execute(
				FObjectFunctionToolCall::FFunctionInputParamsJson(TInPlaceType<FString>(), FString()),
				ExceptionHandler);
			TestEqual(TEXT("Error matches"), ExceptionHandler->GetException(), FString(TEXT("a script handler error")));

			FScriptExceptionHandler::Get().HandleException(ELogVerbosity::Error, TEXT("a late script handler error"), TEXT(""));
			TestEqual(TEXT("Not captured after the call"), ExceptionHandler->GetException(), FString(TEXT("a script handler error")));
		});

		It(TEXT("Logs a Warning script message without failing the tool"), [this]()
		{
			AddExpectedMessagePlain(TEXT("a script message warning"), ELogVerbosity::Warning);
			AddExpectedMessagePlain(TEXT("Script Msg called by"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject = NewObject<UToolCallExceptionHandlerTestObject>();

			FJsonValueOrError Result = TestHelpers::ExecuteToolCallWithJson(TestObject, TEXT("TestScriptMessageWarning"), TEXT("{}"));

			TestFalse(TEXT("Should not have error"), Result.HasError());
		});

		It(TEXT("Returns a fallback message when an empty error message is raised"), [this]()
		{
			TObjectPtr<UToolCallExceptionHandlerTestObject> TestObject =
				NewObject<UToolCallExceptionHandlerTestObject>();

			UFunction* Function = TestObject->GetClass()->FindFunctionByName(TEXT("TestEmptyError"));
			if (!TestNotNull(TEXT("Function exists"), Function)) return;

			FToolsetToolManifestEntry ToolEntry =
				TestHelpers::BakeToolEntry(TestObject->GetClass(), Function->GetFName());
			auto ToolCall = MakeShared<FObjectFunctionToolCall>(
				TestObject, Function, MoveTemp(ToolEntry));
			TSharedPtr<FToolCallExceptionHandler> ExceptionHandler =
				MakeShared<FToolCallExceptionHandler>();

			ToolCall->Execute(
				FObjectFunctionToolCall::FFunctionInputParamsJson(TInPlaceType<FString>(), FString()),
				ExceptionHandler);

			FString ErrorMessage = ExceptionHandler->GetException();

			if (!TestFalse(TEXT("Should have error"), ErrorMessage.IsEmpty())) return;

			// Verify error message format
			TestTrue(TEXT("Error has fallback format"),
				ErrorMessage.Contains(TEXT("UserRaisedError in ")));
		});
	});
}

#endif

PRAGMA_ENABLE_DEPRECATION_WARNINGS
