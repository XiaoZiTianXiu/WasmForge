// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectFunctionToolCallTest.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#endif
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Tasks/Task.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "Tests/ToolCallTestHelpers.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "Tests/ToolCallAsyncResultTest.h"
#include "Tests/UntilFutureCommand.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ObjectFunctionToolCall.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"

PRAGMA_DISABLE_DEPRECATION_WARNINGS

#define DEBUG_PRINT_JSONS_TO_LOG 0

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::ToolsetRegistry
{
	namespace
	{
		void PrintJsonToLog(
			const TCHAR* Name, const TSharedPtr<FJsonObject>& JsonObject)
		{
			if (JsonObject)
			{
				FString JsonString =
					UE::ToolsetRegistry::Internal::JsonToString(JsonObject.ToSharedRef());
				UE_LOGF(LogToolsetRegistry, Display,
					"Json \"%ls\" is valid -\n%ls", Name, *JsonString);
			}
			else
			{
				UE_LOGF(LogToolsetRegistry, Error, "Json \"%ls\" is invalid.", Name);
			}
		}

		// Holds a strong reference to an object instance and an object function tool call.
		template<typename ObjectT>
		struct FStrongObjectFunctionToolCall
		{
			TStrongObjectPtr<ObjectT> InstanceObject;
			TSharedPtr<FObjectFunctionToolCall> ToolCall;
		};

		// Create an object function tool call that wraps a function.
		TSharedPtr<FObjectFunctionToolCall> TestCreateToolCall(
			FAutomationTestBase& Test, TObjectPtr<UObject> InstanceObject,
			const FString& FunctionName)
		{
			FToolsetToolManifestEntry ToolEntry =
				TestHelpers::BakeToolEntry(InstanceObject->GetClass(), FName(*FunctionName));
			auto ToolCall = FObjectFunctionToolCall::Create(
				InstanceObject.Get(), *FunctionName, ToolEntry);
			Test.TestTrue(
				FString::Printf(
					TEXT("Construct object function tool call for function %s of %s"),
					*FunctionName, *InstanceObject->GetName()),
				ToolCall.IsValid());
			return ToolCall;
		}

		// Create an object function tool call that wraps a function on an object instance of
		// type ObjectT.
		template<typename ObjectT>
		TOptional<FStrongObjectFunctionToolCall<ObjectT>> TestCreateToolCall(
			FAutomationTestBase& Test, const FString& FunctionName)
		{
			TOptional<FStrongObjectFunctionToolCall<ObjectT>> ToolCallReference;
			auto InstanceObject = NewObject<ObjectT>();
			if (Test.TestTrue(
				FString::Printf(TEXT("Constructed object %s"), *ObjectT::StaticClass()->GetName()),
				InstanceObject != nullptr))
			{
				auto ToolCall = TestCreateToolCall(Test, InstanceObject, FunctionName);
				if (ToolCall)
				{
					ToolCallReference.Emplace();
					ToolCallReference->ToolCall = ToolCall;
					ToolCallReference->InstanceObject = TStrongObjectPtr(InstanceObject);
				}
			}
			return ToolCallReference;
		}
		
		// Ensure a tool call result has no error.
		bool TestHasNoError(FAutomationTestBase& Test, FJsonValueOrError& Result)
		{
			const FString* Error = Result.TryGetError();
			return !Error ||
				Test.TestEqual(TEXT("Tool call result has no error."), *Error, TEXT(""));
		}

		// Ensure a tool call result has a valid value.
		TSharedPtr<FJsonObject> TestHasValue(
			FAutomationTestBase& Test, FJsonValueOrError& Result)
		{
			TSharedPtr<FJsonObject> JsonObject;
			if (TestHasNoError(Test, Result) &&
				Test.TestTrue(TEXT("Tool call result has value."), Result.HasValue()))
			{
				auto JsonValue = Result.GetValue();
				if (Test.TestTrue(TEXT("Tool call result has valid value."), JsonValue.IsValid()))
				{
					JsonObject = JsonValue->AsObject();
#if DEBUG_PRINT_JSONS_TO_LOG
					PrintJsonToLog(TEXT("Tool call result value"), JsonValue.ToSharedRef());
#endif  // DEBUG_PRINT_JSONS_TO_LOG
				}
			}
			return JsonObject;
		}

		// Ensure a tool call result JSON object has a returnValue field.
		const TSharedPtr<FJsonObject> TestHasReturnValueField(
			FAutomationTestBase& Test, FJsonValueOrError& Result, EJson JsonType)	
		{
			const TSharedPtr<FJsonObject> JsonObject = TestHasValue(Test, Result);
			if (JsonObject &&
				!Test.TestTrue(
					TEXT("Tool call result has returnValue."),
					JsonObject->HasTypedField(TEXT("returnValue"), JsonType)))
			{
				return TSharedPtr<FJsonObject>();
			}
			return JsonObject;
		}
	}
}

BEGIN_DEFINE_SPEC(FObjectFunctionToolCallTest, "AIAssistant.ToolsetRegistry.ObjectFunctionToolCall",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FObjectFunctionToolCallTest)

void FObjectFunctionToolCallTest::Define()
{
	using namespace UE::ToolsetRegistry;
	using namespace UE::ToolsetRegistry::Internal;

	Describe(TEXT("ExecuteToolCall"), [this]()
	{
		It(TEXT("should execute a function with a required parameter"), [this]()
		{
			static constexpr float ClassFloatValue = 20.0f;
			static constexpr float FunctionInputFloatValue = 3.0f;

			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithRequiredParam"));
			if (!ToolCallRef.IsSet()) return;
			ToolCallRef->InstanceObject->Float = ClassFloatValue;

			// Execute.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), 
							FString::Printf(
								TEXT(R"json({"InFloat": %f})json"), FunctionInputFloatValue))),
					[this, InstanceObject = ToolCallRef->InstanceObject](
						FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::Number);
						if (!JsonObject) return;
						TestNearlyEqual(
							TEXT("Tool call result value's returnValue"),
							static_cast<float>(JsonObject->GetNumberField(TEXT("returnValue"))),
							InstanceObject->TestFuncWithRequiredParam(FunctionInputFloatValue),
							0.0001f);
					}));
		});

		It(TEXT("should execute a function with an optional parameter"), [this]()
		{
			static constexpr float ClassFloatValue = 20.0f;

			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithOptionalParam"));
			if (!ToolCallRef.IsSet()) return;
			ToolCallRef->InstanceObject->Float = ClassFloatValue;

			// Execute.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(),
					[this, InstanceObject = ToolCallRef->InstanceObject](
						FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::Number);
						if (!JsonObject) return;

						TestNearlyEqual(
							TEXT("Tool call result value's returnValue"),
							static_cast<float>(JsonObject->GetNumberField(TEXT("returnValue"))),
							InstanceObject->TestFuncWithOptionalParam(),
							0.0001f);
					}));
		});

		It(TEXT("should pass an integer argument at the top of its type's range"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithIntParam"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"InInt": 2147483647})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::Number);
						if (!JsonObject) return;
						TestEqual(
							TEXT("Tool call result value's returnValue"),
							static_cast<int32>(JsonObject->GetNumberField(TEXT("returnValue"))), MAX_int32);
					}));
		});

		It(TEXT("should reject an integer argument its type can't hold instead of wrapping it"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithIntParam"));
			if (!ToolCallRef.IsSet()) return;
			UToolCallFakeClass::IntParamCallCount = 0;

			// 3000000000 wraps to -1294967296 in an int32.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"InInt": 3000000000})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestTrue(
							TEXT("Says the number doesn't fit"),
							ToolCallResult.GetError().Contains(TEXT("takes an integer that fits int32, got 3000000000")));
						TestEqual(TEXT("The function never ran"), UToolCallFakeClass::IntParamCallCount, 0);
					}));
		});

		It(TEXT("should reject an unrecognized parameter instead of running with defaults"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithOptionalParam"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"NotARealParam": 5.0})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestTrue(
							TEXT("Names the unrecognized param"),
							ToolCallResult.GetError().Contains(TEXT("[NotARealParam]")));
						TestTrue(
							TEXT("Lists the valid params"),
							ToolCallResult.GetError().Contains(TEXT("Valid parameters: [inFloat]")));
					}));
		});

		for (const TCHAR* MalformedJson : { TEXT("not json"), TEXT("{\"x\":"), TEXT("[1,2]") })
		{
			It(FString::Printf(
				TEXT("should reject malformed input '%s' instead of running with defaults"),
				MalformedJson),
			[this, MalformedJson]()
			{
				auto ToolCallRef =
					TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithOptionalParam"));
				if (!ToolCallRef.IsSet()) return;

				AddCommand(
					FUntilFutureCommand::Create<FJsonValueOrError>(
						ToolCallRef->ToolCall->Execute(
							FObjectFunctionToolCall::FFunctionInputParamsJson(
								TInPlaceType<FString>(), FString(MalformedJson))),
						[this](FJsonValueOrError&& ToolCallResult) -> void
						{
							if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
							TestTrue(
								TEXT("Says the input isn't a valid JSON object"),
								ToolCallResult.GetError().Contains(TEXT("not a valid JSON object")));
						}));
			});
		}

		It(TEXT("should treat empty or whitespace-only input as an empty object"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithOptionalParam"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT("  "))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						TestHasReturnValueField(*this, ToolCallResult, EJson::Number);
					}));
		});

		It(TEXT("should report a misspelled required parameter as unrecognized"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithRequiredParam"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"InFlaot": 3.0})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestTrue(
							TEXT("Names the misspelled param"),
							ToolCallResult.GetError().Contains(TEXT("unrecognized parameter(s) [InFlaot]")));
					}));
		});

		It(TEXT("should reject any parameter passed to a function that takes none"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncRecordingTheEditorsBuffer"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"Anything": 1})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestTrue(
							TEXT("Names the param and says the function takes none"),
							ToolCallResult.GetError().Contains(TEXT("[Anything]. It takes no parameters.")));
					}));
		});

		It(TEXT("should execute a function with a TOptional parameter without providing a value"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithTOptionalParam"));
			if (!ToolCallRef.IsSet()) return;

			// Execute without providing the TOptional param - it should remain unset (false).
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::Boolean);
						if (!JsonObject) return;
						TestEqual(
							TEXT("TOptional is unset when not provided"),
							JsonObject->GetBoolField(TEXT("returnValue")),
							false);
					}));
		});

		It(TEXT("should reject a partial vector for a TOptional parameter"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithTOptionalParam"));
			if (!ToolCallRef.IsSet()) return;

			// A parameter has no existing value to keep y and z from, so {"x": 2} must not become (2, 0, 0).
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"InOpt": {"x": 2}})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestTrue(
							TEXT("Names the missing member"),
							ToolCallResult.GetError().Contains(TEXT("Missing JSON value named")));
					}));
		});

		It(TEXT("should accept a complete vector for a TOptional parameter"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallFakeClass>(*this, TEXT("TestFuncWithTOptionalParam"));
			if (!ToolCallRef.IsSet()) return;

			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(), TEXT(R"json({"InOpt": {"x": 1, "y": 2, "z": 3}})json"))),
					[this](FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::Boolean);
						if (!JsonObject) return;
						TestEqual(TEXT("TOptional is set"), JsonObject->GetBoolField(TEXT("returnValue")), true);
					}));
		});

		It(TEXT("should execute an asynchronous function"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallAsyncResultReturnPropertyTest>(
					*this, TEXT("SlowGreeting"));
			if (!ToolCallRef.IsSet()) return;

			// Execute.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(),
							TEXT(R"json({"Subject": "world", "DelayInSeconds": 0.1})json"))),
					[this, InstanceObject = ToolCallRef->InstanceObject](
						FJsonValueOrError&& ToolCallResult) -> void
					{
						TSharedPtr<FJsonObject> JsonObject =
							TestHasReturnValueField(*this, ToolCallResult, EJson::String);
						if (!JsonObject) return;

						TestEqual(
							TEXT("Return value"),
							JsonObject->GetStringField(TEXT("returnValue")),
							TEXT("Hello world"));
					}));
		});

		It(TEXT("should execute an asynchronous function that returns an error"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallAsyncResultReturnPropertyTest>(
					*this, TEXT("SlowError"));
			if (!ToolCallRef.IsSet()) return;

			static FString ErrorMessage = TEXT("Failed");
			// Execute.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(
						FObjectFunctionToolCall::FFunctionInputParamsJson(
							TInPlaceType<FString>(),
							FString::Printf(
								TEXT(R"json({"Error": "%s", "DelayInSeconds": 0.1})json"),
								*ErrorMessage))),
					[this, InstanceObject = ToolCallRef->InstanceObject](
						FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestEqual(TEXT("Error Matches"), ToolCallResult.GetError(), ErrorMessage);
					}));
		});

		It(TEXT("should fail to execute an asynchronous function that returns null"), [this]()
		{
			auto ToolCallRef =
				TestCreateToolCall<UToolCallAsyncResultReturnPropertyTest>(
					*this, TEXT("Broken"));
			if (!ToolCallRef.IsSet()) return;

			// Execute.
			AddCommand(
				FUntilFutureCommand::Create<FJsonValueOrError>(
					ToolCallRef->ToolCall->Execute(),
					[this, InstanceObject = ToolCallRef->InstanceObject](
						FJsonValueOrError&& ToolCallResult) -> void
					{
						if (!TestTrue(TEXT("Has Error"), ToolCallResult.HasError())) return;
						TestEqual(
							TEXT("Error Matches"),
							ToolCallResult.GetError(),
							TEXT("Broken failed to return a UAsyncFunctionResult instance."));
					}));
		});
	});

	Describe(TEXT("Cancellation"), [this]()
	{
		It(TEXT("runs a synchronous tool to completion even when passed an already-canceled token"),
			[this]
		{
			TStrongObjectPtr<UToolCallFakeClass> Instance(NewObject<UToolCallFakeClass>());
			Instance->Float = 20.0f;
			const FName FunctionName(TEXT("TestFuncWithRequiredParam"));
			FToolsetToolManifestEntry Entry =
				TestHelpers::BakeToolEntry(Instance->GetClass(), FunctionName);
			TSharedPtr<FObjectFunctionToolCall> ToolCall =
				FObjectFunctionToolCall::Create(Instance.Get(), FunctionName, Entry);
			if (!TestTrue(TEXT("tool call created"), ToolCall.IsValid()))
			{
				return;
			}

			// A synchronous tool has no channel to read the token through - dispatch installs it
			// on the UAsyncFunctionResult an asynchronous tool returns, and this one returns a
			// float - so an already-canceled token must not change its behaviour.
			FToolCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			Source->Cancel();
			FToolCallContext Context;
			Context.CancellationToken = Source;
			FJsonValueOrError Result = ToolCall->Execute(
				FObjectFunctionToolCall::FFunctionInputParamsJson(
					TInPlaceType<FString>(), FString(TEXT(R"({"InFloat": 3.0})"))),
				nullptr,
				Context).Get();

			if (!TestTrue(TEXT("result has value"), Result.HasValue()))
			{
				return;
			}
			TSharedPtr<FJsonValue> Value = Result.GetValue();
			TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!TestTrue(TEXT("result is an object"), Object.IsValid()))
			{
				return;
			}
			double ReturnValue = 0.0;
			if (TestTrue(TEXT("has returnValue field"),
				Object->TryGetNumberField(TEXT("returnValue"), ReturnValue)))
			{
				// 100 (constant) + 20 (Float) + 3 (InFloat).
				TestEqual(TEXT("tool computed its normal result despite cancellation"),
					ReturnValue, 123.0);
			}
		});

		It(TEXT("installs the call's capture buffer for the span the tool is invoked"), [this]
		{
			// The dispatch bracket. A tool's edits have to land in the host's buffer while the
			// tool is actually running and nowhere else, so the tool records what the editor's
			// buffer was from inside its own invocation.
			if (!TestNotNull(TEXT("the editor is available"), GEditor)) return;

			TStrongObjectPtr<UTransBuffer> CaptureBuffer(
				NewObject<UTransBuffer>(GetTransientPackage()));
			CaptureBuffer->Initialize(1 * 1024 * 1024);
			UTransactor* const OriginalBuffer = GEditor->Trans;
			UToolCallFakeClass::BufferSeenDuringInvoke = nullptr;

			TStrongObjectPtr<UToolCallFakeClass> Instance(NewObject<UToolCallFakeClass>());
			const FName FunctionName(TEXT("TestFuncRecordingTheEditorsBuffer"));
			FToolsetToolManifestEntry Entry =
				TestHelpers::BakeToolEntry(Instance->GetClass(), FunctionName);
			TSharedPtr<FObjectFunctionToolCall> ToolCall =
				FObjectFunctionToolCall::Create(Instance.Get(), FunctionName, Entry);
			if (!TestTrue(TEXT("tool call created"), ToolCall.IsValid()))
			{
				return;
			}

			FToolCallContext Context;
			Context.ToolCallId = TEXT("call-1");
			Context.CaptureBuffer = CaptureBuffer.Get();
			TFuture<FJsonValueOrError> Done =
				ToolCall->Execute(TOptional<FObjectFunctionToolCall::FFunctionInputParamsJson>(),
					nullptr, Context);

			TestTrue(TEXT("the tool saw the call's capture buffer while it ran"),
				UToolCallFakeClass::BufferSeenDuringInvoke.Get()
					== static_cast<UTransactor*>(CaptureBuffer.Get()));
			TestTrue(TEXT("and the editor owns its own buffer again afterwards"),
				GEditor->Trans == OriginalBuffer);
			TestTrue(TEXT("the call completed"), Done.Get().HasValue());
		});

		It(TEXT("leaves the editor's buffer alone when the call carries no capture buffer"), [this]
		{
			// Hosts that supply no capture buffer must see no change at all, so bracketing
			// every invocation must be inert rather than merely harmless.
			if (!TestNotNull(TEXT("the editor is available"), GEditor)) return;

			UTransactor* const OriginalBuffer = GEditor->Trans;
			UToolCallFakeClass::BufferSeenDuringInvoke = nullptr;

			TStrongObjectPtr<UToolCallFakeClass> Instance(NewObject<UToolCallFakeClass>());
			const FName FunctionName(TEXT("TestFuncRecordingTheEditorsBuffer"));
			FToolsetToolManifestEntry Entry =
				TestHelpers::BakeToolEntry(Instance->GetClass(), FunctionName);
			TSharedPtr<FObjectFunctionToolCall> ToolCall =
				FObjectFunctionToolCall::Create(Instance.Get(), FunctionName, Entry);
			if (!TestTrue(TEXT("tool call created"), ToolCall.IsValid()))
			{
				return;
			}

			TFuture<FJsonValueOrError> Done =
				ToolCall->Execute(TOptional<FObjectFunctionToolCall::FFunctionInputParamsJson>(),
					nullptr, FToolCallContext{});

			TestTrue(TEXT("the tool saw the editor's own buffer"),
				UToolCallFakeClass::BufferSeenDuringInvoke.Get() == OriginalBuffer);
			TestTrue(TEXT("which is still installed afterwards"),
				GEditor->Trans == OriginalBuffer);
			TestTrue(TEXT("the call completed"), Done.Get().HasValue());
		});

		It(TEXT("installs the token on the async result an asynchronous tool returns"), [this]
		{
			// Without the install an async tool has no way to reach its token. Asserted through
			// the result's own IsCanceled(), because that is the API a tool actually polls.
			UToolCallFakeClass::LastPendingAsyncResult = nullptr;
			TStrongObjectPtr<UToolCallFakeClass> Instance(NewObject<UToolCallFakeClass>());
			const FName FunctionName(TEXT("TestFuncReturningPendingAsyncResult"));
			FToolsetToolManifestEntry Entry =
				TestHelpers::BakeToolEntry(Instance->GetClass(), FunctionName);
			TSharedPtr<FObjectFunctionToolCall> ToolCall =
				FObjectFunctionToolCall::Create(Instance.Get(), FunctionName, Entry);
			if (!TestTrue(TEXT("tool call created"), ToolCall.IsValid()))
			{
				return;
			}

			FToolCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			FToolCallContext Context;
			Context.CancellationToken = Source;
			// The tool returns a result it never completes, so this stays pending until the end.
			TFuture<FJsonValueOrError> Pending =
				ToolCall->Execute(TOptional<FObjectFunctionToolCall::FFunctionInputParamsJson>(),
					nullptr, Context);

			// Returning here does not abandon Pending: the only way this is null is that the tool
			// returned no result, which Execute answers with an already-fulfilled error future.
			UAsyncFunctionResultString* Result = UToolCallFakeClass::LastPendingAsyncResult.Get();
			if (!TestNotNull(TEXT("tool returned an async result"), Result))
			{
				return;
			}
			TestFalse(TEXT("not canceled before the source is canceled"), Result->IsCanceled());

			Source->Cancel();
			TestTrue(TEXT("the dispatch path installed the token on the result"),
				Result->IsCanceled());

			// Complete the result so the future resolves rather than being abandoned.
			Result->SetValue(TEXT("done"));
			TestTrue(TEXT("future resolved once the tool completed"), Pending.Get().HasValue());
		});
	});
}

#endif

PRAGMA_ENABLE_DEPRECATION_WARNINGS


