// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ObjectFunctionToolCall.h"

#include "Async/Async.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Misc/CoreMisc.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetJson.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "UObject/FieldIterator.h"
#include "UObject/SoftObjectPath.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultFutureHandler.h"
#include "ToolsetCore/WorldContextResolver.h"
#include "ToolsetRegistry/PropertyAccessors.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/ValueOrErrorFuture.h"

namespace UE::ToolsetRegistry
{
	using namespace UE::ToolsetRegistry::Internal;

	namespace
	{
		// Returns the input params as a JSON object, or a null pointer with OutError set if
		// non-empty input JSON text can't be parsed into a JSON object. Empty input means {}.
		TSharedPtr<FJsonObject> FunctionInputParamsJsonToValidJsonObject(
			const FString& FunctionName,
			const TOptional<FObjectFunctionToolCall::FFunctionInputParamsJson>&
				FunctionInputParamsJson,
			FString& OutError)
		{
			if (FunctionInputParamsJson.IsSet())
			{
				if (FunctionInputParamsJson->IsType<TSharedPtr<FJsonObject>>())
				{
					// Return a copy of the JSON object, since it may be altered, and we 
					// don't want to alter the original.
					const TSharedPtr<FJsonObject> OriginalJsonObject =
						FunctionInputParamsJson->Get<TSharedPtr<FJsonObject>>();
					return OriginalJsonObject
						? MakeShared<FJsonObject>(*OriginalJsonObject)
						: MakeShared<FJsonObject>();
				}
				else
				{
					const FString& JsonString = FunctionInputParamsJson->Get<FString>();
					if (JsonString.TrimStartAndEnd().IsEmpty())
					{
						return MakeShared<FJsonObject>();
					}

					// Unparseable text, or valid JSON that isn't an object (e.g. "[1,2]"), must
					// be reported instead of silently running with default params.
					TSharedPtr<FJsonObject> ParsedJsonObject = JsonStringToJsonObject(JsonString);
					if (!ParsedJsonObject.IsValid())
					{
						OutError = FString::Printf(
							TEXT("Function \"%s\": incoming function input params is not a valid "
								"JSON object.\nInput -\n%s"),
							*FunctionName, *JsonString);
					}
					return ParsedJsonObject;
				}
			}

			return MakeShared<FJsonObject>();
		}

		void MaybeSetWorldContextPropertyInFrameMemory(const UFunction* Function,
			uint8* FrameMemory, FName BakedWorldContextParamName)
		{
			const FName WorldContextParamName = BakedWorldContextParamName.IsNone()
				? FName(TEXT("WorldContextObject"))
				: BakedWorldContextParamName;

			if (FProperty* WorldContextProperty =
				Function->FindPropertyByName(WorldContextParamName))
			{
				UObject* WorldContextObject = UE::Toolset::ResolveWorldContext();
				FObjectPropertyBase* ObjectProperty =
					CastField<FObjectPropertyBase>(WorldContextProperty);
				if (ObjectProperty && WorldContextObject)
				{
					ObjectProperty->SetObjectPropertyValue_InContainer(FrameMemory, WorldContextObject);
				}
			}
		}

		/**
		  * Checks whether all the input parameters required by the function schema JSON are
		  * provided in the function input params JSON.
		  * @param FunctionDebugName Name of function, for debugging and error messages.
		  * @param FunctionInputParamsJsonObject The JSON option containing the function call
		  *     params.
		  * @param FunctionSchemaInputSchemaJsonObject The 'inputSchema' sub-JSON in the main
		  *     function schema JSON.
		  *	@param OutErrorString Output error string if a required param is missing, empty
		  *     otherwise.
		  *	@return Whether required params are all supplied.
		  */
		bool AreAllRequiredFunctionInputParamsProvided(
			const FString& FunctionDebugName,
			const TSharedRef<FJsonObject>& FunctionInputParamsJsonObject,
			const TSharedRef<FJsonObject>& FunctionSchemaInputSchemaJsonObject,
			FString* OutErrorString = nullptr)
		{
			// For each required param name, make sure we have a field for it in the function 
			// input params.
			{
				TArray<FString> RequiredParamNames;
				FunctionSchemaInputSchemaJsonObject->TryGetStringArrayField(
					TEXT("required"), RequiredParamNames);

				if (!RequiredParamNames.IsEmpty() &&
					FunctionInputParamsJsonObject->Values.IsEmpty())
				{
					// Caller error. Missing but expected params in incoming function 
					// input params JSON. 
					if (OutErrorString)
					{
						*OutErrorString = FString::Printf(TEXT(
							"Function \"%s\", "
							"input params are required by the function input schema Json, "
							"but incoming function input params Json is empty.\n"
							"Function schema Json -\n"
							"%s"),
							*FunctionDebugName,
							*JsonToString(FunctionSchemaInputSchemaJsonObject));
					}

					return false;
				}

				for (const FString& RequiredParamName : RequiredParamNames)
				{
					if (!FunctionInputParamsJsonObject->HasField(*RequiredParamName))
					{
						// Caller error. A missing but expected param in incoming function 
						// input params JSON.
						if (OutErrorString)
						{
							*OutErrorString = FString::Printf(TEXT(
								"Function \"%s\", "
								"input param \"%s\" is required by the function input schema "
								"Json, but is missing from the incoming function input params "
								"Json.\n"
								"Function schema Json -\n"
								"%s\n"
								"Function input params Json -\n"
								"%s"),
								*FunctionDebugName,
								*RequiredParamName,
								*JsonToString(FunctionSchemaInputSchemaJsonObject),
								*JsonToString(FunctionInputParamsJsonObject));
						}

						return false;
					}
				}
			}

			return true;
		}

		/**
		  * Checks that the conversion of the call's input params into the function's frame did not
		  * drop any key nested inside a parameter (e.g. "location" in a transform, which takes
		  * "translation"). FJsonObjectConverter and the param converters report such keys as
		  * UnmatchedKey diagnostics and otherwise ignore them, so without this check the call
		  * succeeds with the default value. Top-level keys are checked against the schema before
		  * conversion (AreAllFunctionInputParamsRecognized), so diagnostics on the function itself
		  * are skipped here.
		  * @param FunctionDebugName Name of function, for error messages.
		  * @param Function The function whose frame was converted into.
		  * @param Diagnostics The diagnostics collected by the conversion.
		  * @param OutErrorString Error naming each dropped key and the fields valid in its place.
		  * @return Whether no nested key was dropped.
		  */
		bool AreAllNestedFunctionInputKeysRecognized(
			const FString& FunctionDebugName,
			const UStruct* Function,
			const TArray<FJsonImportDiagnostic>& Diagnostics,
			FString* OutErrorString = nullptr)
		{
			TArray<const UStruct*> StructOrder;
			TMap<const UStruct*, TArray<FString>> KeysByStruct;

			for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
			{
				if (Diagnostic.Kind != EJsonImportDiagnosticKind::UnmatchedKey || Diagnostic.Struct == Function)
				{
					continue;
				}

				TArray<FString>& Group = KeysByStruct.FindOrAdd(Diagnostic.Struct);

				if (Group.IsEmpty())
				{
					StructOrder.Add(Diagnostic.Struct);
				}

				// The path says which parameter held the key; two structs of the same type would
				// otherwise collapse into one entry.
				Group.AddUnique(Diagnostic.Path.IsEmpty() ? Diagnostic.JsonKey : Diagnostic.Path);
			}

			if (StructOrder.IsEmpty())
			{
				return true;
			}

			if (OutErrorString)
			{
				TArray<FString> Lines;

				for (const UStruct* Struct : StructOrder)
				{
					Lines.Add(Internal::DescribeUnmatchedKeysOnStruct(Struct, KeysByStruct[Struct]));
				}

				*OutErrorString = FString::Printf(TEXT("Function \"%s\" was called with unrecognized key(s) inside its parameters, which would be ignored: %s. Retry with corrected key names."),
					*FunctionDebugName,
					*FString::Join(Lines, TEXT("; ")));
			}

			return false;
		}

		/**
		  * Checks that no value nested inside a parameter was the wrong shape for the property it
		  * landed on (e.g. an object where a number belongs). The converters report these as
		  * TypeMismatch diagnostics and leave the property at its default, so without this check the
		  * call succeeds having silently ignored the value.
		  * @param FunctionDebugName Name of function, for error messages.
		  * @param Diagnostics The diagnostics collected by the conversion.
		  * @param OutErrorString Error naming each refused value, its property and what arrived.
		  * @return Whether every nested value converted.
		  */
		bool AreAllNestedFunctionInputValuesConvertible(
			const FString& FunctionDebugName,
			const TArray<FJsonImportDiagnostic>& Diagnostics,
			FString* OutErrorString = nullptr)
		{
			TArray<FString> Lines;

			for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
			{
				if (Diagnostic.Kind != EJsonImportDiagnosticKind::TypeMismatch)
				{
					continue;
				}

				const FString Where = Diagnostic.Path.IsEmpty() ? TEXT("(unknown)") : Diagnostic.Path;
				const FString Expected = Diagnostic.Property ? Diagnostic.Property->GetCPPType() : TEXT("(unknown)");

				Lines.AddUnique(FString::Printf(TEXT("'%s' expects %s"), *Where, *Expected));
			}

			if (Lines.IsEmpty())
			{
				return true;
			}

			if (OutErrorString)
			{
				*OutErrorString = FString::Printf(TEXT("Function \"%s\" was called with value(s) inside its parameters that do not fit the property, which would be ignored: %s. Retry with corrected value types."),
					*FunctionDebugName,
					*FString::Join(Lines, TEXT("; ")));
			}

			return false;
		}

		/**
		  * Checks that every key in the call's input params names a property of the input schema.
		  * FJsonObjectConverter silently drops unknown keys, so this must run before conversion.
		  * Names match case-insensitively, like the converter: schema "inFloat" accepts "InFloat".
		  * @param FunctionDebugName Name of function, for error messages.
		  * @param FunctionInputParamsJsonObject The JSON object containing the function call
		  *     params.
		  * @param FunctionSchemaInputSchemaJsonObject The 'inputSchema' sub-JSON of the function
		  *     schema.
		  * @param OutErrorString Error naming the unrecognized and valid params, if any are
		  *     unrecognized.
		  * @return Whether every supplied param is recognized.
		  */
		bool AreAllFunctionInputParamsRecognized(
			const FString& FunctionDebugName,
			const TSharedRef<FJsonObject>& FunctionInputParamsJsonObject,
			const TSharedRef<FJsonObject>& FunctionSchemaInputSchemaJsonObject,
			FString* OutErrorString = nullptr)
		{
			TArray<FString> ValidParamNames;
			if (const TSharedPtr<FJsonObject>* InputPropertiesJsonObject;
				FunctionSchemaInputSchemaJsonObject->TryGetObjectField(
					TEXT("properties"), InputPropertiesJsonObject))
			{
				for (const auto& Pair : (*InputPropertiesJsonObject)->Values)
				{
					ValidParamNames.Add(FString(*Pair.Key));
				}
			}

			TArray<FString> UnrecognizedParamNames;
			for (const auto& Pair : FunctionInputParamsJsonObject->Values)
			{
				const FString ParamName(*Pair.Key);
				if (!ValidParamNames.ContainsByPredicate([&ParamName](const FString& ValidParamName)
					{
						return ValidParamName.Equals(ParamName, ESearchCase::IgnoreCase);
					}))
				{
					UnrecognizedParamNames.Add(ParamName);
				}
			}

			if (UnrecognizedParamNames.IsEmpty())
			{
				return true;
			}

			if (OutErrorString)
			{
				UnrecognizedParamNames.Sort();
				ValidParamNames.Sort();
				const FString Remedy = ValidParamNames.IsEmpty()
					? FString(TEXT("It takes no parameters. Retry with {}."))
					: FString::Printf(
						TEXT("Valid parameters: [%s]. Retry with corrected parameter names."),
						*FString::Join(ValidParamNames, TEXT(", ")));
				*OutErrorString = FString::Printf(
					TEXT("Function \"%s\" was called with unrecognized parameter(s) [%s]. %s"),
					*FunctionDebugName,
					*FString::Join(UnrecognizedParamNames, TEXT(", ")),
					*Remedy);
			}

			return false;
		}

		/**
		  * For each input schema property, if we don't have a field for it in the
		  * function input params, then add it to the function input params, and
		  * give it the same value as the default value of the corresponding function
		  * input schema property.
		  * (Note - Checked that we have all the required params first, so we know those
		  * will all be in the function input params JSON. Then this ends up only handling
		  * params that are both non-required and missing from the function input param
		  * JSON. To apply default values, we need a 'default' value to exist for each
		  * corresponding param object in the function input schema.)
		  * @param FunctionDebugName Name of the function, used for error message if needed.
		  * @param FunctionInputParamsJsonObject The JSON object containing the function call
		  *     params.
		  * @param FunctionSchemaInputSchemaJsonObject The 'inputSchema' sub-JSON in the main
		  *     function schema JSON.
		  * @param OutErrorString Error message, if function fails.
		  * @return Whether this function could provide defaults for all missing function input params.
		 */
		bool ProvideDefaultsForMissingFunctionInputParams(
			const FString& FunctionDebugName,
			const TSharedRef<FJsonObject>& FunctionInputParamsJsonObject,
			const TSharedRef<FJsonObject>& FunctionSchemaInputSchemaJsonObject,
			FString* OutErrorString = nullptr)
		{
			if (const TSharedPtr<FJsonObject>* InputPropertiesJsonObject;
				FunctionSchemaInputSchemaJsonObject->TryGetObjectField(
					TEXT("properties"), InputPropertiesJsonObject))
			{
				for (const auto& Pair : (*InputPropertiesJsonObject)->Values)
				{
					const auto& InputParamPropertyName = Pair.Key;

					const TSharedPtr<FJsonObject>& InputPropertyJsonObject =
						Pair.Value->AsObject();
					if (!InputPropertyJsonObject)
					{
						// Caller error. Missing but expected Json for an input param 
						// in incoming function input params JSON. 
						if (OutErrorString)
						{
							*OutErrorString = FString::Printf(TEXT(
								"Function \"%s\", "
								"input param \"%s\" has no Json object field in input params.\n"
								"Function input params Json -\n"
								"%s"),
								*FunctionDebugName,
								*InputParamPropertyName,
								*JsonToString(FunctionInputParamsJsonObject));
						}

						return false;
					}

					if (!FunctionInputParamsJsonObject->HasField(*InputParamPropertyName))
					{
						const TSharedPtr<FJsonValue> InputPropertyDefaultJsonValue =
							InputPropertyJsonObject->TryGetField(TEXT("default"));

						if (!InputPropertyDefaultJsonValue)
						{
							// Caller error. Missing but expected Json for an input param's
							// default in incoming function input params JSON.
							if (OutErrorString)
							{
								*OutErrorString = FString::Printf(TEXT(
									"Function \"%s\", "
									"input param \"%s\" needs a default value."
									"Function input params Json -\n"
									"%s"),
									*FunctionDebugName,
									*InputParamPropertyName,
									*JsonToString(FunctionInputParamsJsonObject));
							}

							return false;
						}

						FunctionInputParamsJsonObject->SetField(*InputParamPropertyName,
							InputPropertyDefaultJsonValue);
					}
				}
			}

			return true;
		}
	}

	//
	// UE::ToolsetRegistry::FObjectFunctionToolCall
	//

	namespace
	{
		// Returns the return value's baked schema in builds that do not preserve FName case, otherwise null.
		TSharedPtr<FJsonObject> GetReturnValueSchema(const TSharedPtr<FJsonObject>& FunctionSchema)
		{
#if !WITH_CASE_PRESERVING_NAME
			// Result keys come from FName text, which here takes whichever casing the process registered
			// first (e.g. "mimetype" for MimeType). The baked schema has the declared casing, and
			// consumers may match keys exactly.
			const TSharedPtr<FJsonObject>* OutputSchema = nullptr;
			const TSharedPtr<FJsonObject>* OutputProperties = nullptr;
			const TSharedPtr<FJsonObject>* ReturnValueSchema = nullptr;
			if (FunctionSchema->TryGetObjectField(TEXT("outputSchema"), OutputSchema)
				&& (*OutputSchema)->TryGetObjectField(TEXT("properties"), OutputProperties)
				&& (*OutputProperties)->TryGetObjectField(TEXT("returnValue"), ReturnValueSchema))
			{
				return *ReturnValueSchema;
			}
#endif
			return nullptr;
		}

		// True only if the object is live and is the current version of its type.
		// TWeakObjectPtr::Get() handles destruction but happily returns the old
		// object while it lingers post-reinstance - invoking through it crashes
		// in the scripting runtime whose bindings have already been freed.
		bool IsLiveAndCurrent(const UObject* Obj)
		{
			if (!Obj || Obj->HasAnyFlags(RF_NewerVersionExists))
			{
				return false;
			}
			const UClass* RelevantClass = nullptr;
			if (const UFunction* AsFunc = Cast<UFunction>(Obj))
			{
				RelevantClass = AsFunc->GetOwnerClass();
			}
			else if (const UClass* AsClass = Cast<UClass>(Obj))
			{
				RelevantClass = AsClass;
			}
			else
			{
				RelevantClass = Obj->GetClass();
			}
			return !RelevantClass || !RelevantClass->HasAnyClassFlags(CLASS_NewerVersionExists);
		}

		/**
		 * Resolves the object a tool runs on from its "instance" argument, given as a reference
		 * object ({"refPath": ...}) or a bare object path.
		 * @param FunctionInputParamsJsonObject The call's input params, which must hold "instance".
		 * @param LiveFunction The tool, whose owner class the object must be an instance of.
		 * @param OutError Why no object was resolved, when none was.
		 * @return The object to run the tool on, or null on failure.
		 */
		UObject* ResolveInstanceArgument(
			const FJsonObject& FunctionInputParamsJsonObject, const UFunction* LiveFunction, FString& OutError)
		{
			const UClass* OwnerClass = LiveFunction->GetOwnerClass();

			FString RefPath;
			if (const TSharedPtr<FJsonValue> InstanceValue = FunctionInputParamsJsonObject.TryGetField(InstanceArgumentName))
			{
				if (InstanceValue->Type == EJson::Object)
				{
					InstanceValue->AsObject()->TryGetStringField(TEXT("refPath"), RefPath);
				}
				else if (InstanceValue->Type == EJson::String)
				{
					RefPath = InstanceValue->AsString();
				}
			}
			if (RefPath.IsEmpty())
			{
				OutError = FString::Printf(
					TEXT("'%s' must name the %s to run %s on, as {\"refPath\": \"<object path>\"}"),
					InstanceArgumentName, *OwnerClass->GetName(), *LiveFunction->GetName());
				return nullptr;
			}

			const FSoftObjectPath ObjectPath(RefPath);
			UObject* Object = ObjectPath.ResolveObject();
			if (!Object)
			{
				// Only an asset of the tool's class is worth loading; anything else would stay loaded only to be refused.
				const FAssetData AssetData =
					FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetByObjectPath(ObjectPath);
				const UClass* AssetClass = AssetData.IsValid() ? AssetData.GetClass() : nullptr;
				if (AssetClass && AssetClass->IsChildOf(OwnerClass))
				{
					Object = ObjectPath.TryLoad();
				}
			}
			if (Object && !IsValid(Object))
			{
				OutError = FString::Printf(
					TEXT("%s has been destroyed and cannot be used as '%s'; query for a current object instead of reusing this path"),
					*RefPath, InstanceArgumentName);
				return nullptr;
			}
			if (Object && !IsLiveAndCurrent(Object))
			{
				OutError = FString::Printf(
					TEXT("%s was replaced by a newer version of its class and cannot be used as '%s'; query for a current object instead of reusing this path"),
					*RefPath, InstanceArgumentName);
				return nullptr;
			}
			// Templates (class default objects, archetypes and their subobjects) are not instances a tool should change.
			if (!Object || !Object->IsA(OwnerClass) || Object->IsTemplate())
			{
				OutError = FString::Printf(TEXT("%s is not a valid %s for '%s'"),
					*RefPath, *OwnerClass->GetName(), InstanceArgumentName);
				return nullptr;
			}
			return Object;
		}
	}

	FObjectFunctionToolCall::FObjectFunctionToolCall(
		TNotNull<UObject*> InInstanceObject, TNotNull<UFunction*> InFunction,
		const FToolsetToolManifestEntry& InToolEntry) :
		InstanceObject(InInstanceObject),
		Function(InFunction),
		FunctionName(InFunction->GetName()),
		WorldContextParamName(InToolEntry.WorldContextParamName),
		bTakesInstanceArgument(InToolEntry.bTakesInstanceArgument)
	{
		FunctionSchemaJsonObject = InToolEntry.JsonSchema.Get().GetJsonObject();
		if (!FunctionSchemaJsonObject)
		{
			FunctionSchemaJsonObject = MakeShared<FJsonObject>();
		}
	}

	const UFunction* FObjectFunctionToolCall::GetFunction() const
	{
		UFunction* F = Function.Get();
		return IsLiveAndCurrent(F) ? F : nullptr;
	}

	TSharedPtr<FObjectFunctionToolCall> FObjectFunctionToolCall::Create(
		TNotNull<UObject*> InInstanceObject, TNotNull<UFunction*> InFunction,
		const FToolsetToolManifestEntry& InToolEntry)
	{
		return MakeShared<FObjectFunctionToolCall>(
			InInstanceObject, InFunction, InToolEntry);
	}

	TSharedPtr<FObjectFunctionToolCall> FObjectFunctionToolCall::Create(
		TNotNull<UObject*> InInstanceObject, const FName& InFunctionName,
		const FToolsetToolManifestEntry& InToolEntry)
	{
		check(!InFunctionName.IsNone());
		UFunction* Function = InInstanceObject->GetClass()->FindFunctionByName(InFunctionName);
		check(Function);
		return Create(InInstanceObject, Function, InToolEntry);
	}

	TFuture<FJsonValueOrError> FObjectFunctionToolCall::Execute(
		const TOptional<FFunctionInputParamsJson>& FunctionInputParamsJson,
		TSharedPtr<FToolCallExceptionHandler> ExceptionHandler,
		FToolCallContext Context) const
	{
		UFunction* LiveFunction = Function.Get();
		UObject* LiveInstance = InstanceObject.Get();
		if (!IsLiveAndCurrent(LiveFunction) || !IsLiveAndCurrent(LiveInstance))
		{
			return FJsonValueOrErrorFuture::MakeError(FString::Printf(
				TEXT("Function \"%s\" is no longer available."), *FunctionName));
		}

		// Get function input params JSON as a JSON object.
		TSharedPtr<FJsonObject> FunctionInputParamsJsonObject;
		FJsonValueOrError JsonValueOrError =
			BuildValidFunctionInputParamsJsonObject(FunctionInputParamsJson);
		if (JsonValueOrError.HasError())
		{
			return FJsonValueOrErrorFuture::Make(MoveTemp(JsonValueOrError));
		}
		FunctionInputParamsJsonObject = JsonValueOrError.GetValue()->AsObject();

		if (bTakesInstanceArgument)
		{
			FString InstanceError;
			LiveInstance = ResolveInstanceArgument(*FunctionInputParamsJsonObject, LiveFunction, InstanceError);
			if (!LiveInstance)
			{
				return FJsonValueOrErrorFuture::MakeError(
					FString::Printf(TEXT("Parameter error: %s."), *InstanceError));
			}
			// "instance" names the receiver, not a parameter, so the conversion below must not see it.
			FunctionInputParamsJsonObject->RemoveField(InstanceArgumentName);
		}

		// Allocate the frame memory.
		uint8* FrameMemory;
		{
			// Invoke must use properties size, because it's allocating locals,
			// i.e. for script functions.
			const int32 FrameSize = LiveFunction->PropertiesSize;
			FrameMemory = static_cast<uint8*>(FMemory_Alloca_Aligned(FrameSize,
				LiveFunction->GetMinAlignment()));
			FMemory::Memzero(FrameMemory, FrameSize);
		}

		// We need to manually allocate each property in the frame memory.
		for (TFieldIterator<FProperty> It(LiveFunction); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (const FProperty* ParameterProp = *It;
				!ParameterProp->HasAnyPropertyFlags(CPF_ZeroConstructor))
			{
				ParameterProp->InitializeValue_InContainer(FrameMemory);
			}
		}

		// When we exit, we need to manually destroy each property in the frame memory.
		ON_SCOPE_EXIT
		{
			// Invoke will destroy locals, but caller owns parameters. This should also
			// destroy the result parameter.
			for (TFieldIterator<FProperty> It(LiveFunction);
				It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				It->DestroyValue_InContainer(FrameMemory);
			}
		};

		// TODO: A lot of this logic is duplicated from ScriptCore and should be ported to use
		// existing function invocation logic.

		// StackFrame must be set up before calling JsonDataToStruct so that errors raised via
		// RaiseScriptError during input validation can be reliably detected for C++ tool calls (Python tool
		// calls get a stack frame set up by the scripting runtime).
		FFrame StackFrame(LiveInstance, LiveFunction, FrameMemory, nullptr,
			LiveFunction->ChildProperties);

		// Script errors engine code reports without a frame travel on FScriptExceptionHandler, which only
		// its top handler hears, so the tool call hooks it for the synchronous part of the call, like the
		// Python call site does. Scoped here so the pop stays in order with handlers pushed around us.
		TOptional<FScopedScriptExceptionHandler> ScriptMessageHandler;
		if (ExceptionHandler)
		{
			ScriptMessageHandler.Emplace(
				[ExceptionHandler](ELogVerbosity::Type Verbosity, const TCHAR* Message, const TCHAR* StackMessage)
				{
					ExceptionHandler->HandleScriptMessage(Verbosity, Message, StackMessage);
				});
		}

		// Convert JSON params into the function's frame memory. FrameMemory is null for
		// zero-parameter functions; with nothing to convert we shortcut to success.
		// A parameter is a fresh slot with no existing value to keep the missing members of a partial
		// immutable struct (FQuat, an optional's FVector, ...) from, so require them all.
		// Diagnostics are collected so the nested-key check below can see what conversion dropped.
		// A number an integer parameter can't hold is refused rather than narrowed (3000000000 for an int32
		// would arrive as -1294967296), and so is one outside the bounds the parameter declares.
		FText ConversionFailReason;
		TArray<FJsonImportDiagnostic> ConversionDiagnostics;
		const bool bJsonConversionOk = !FrameMemory ||
			ToolsetJson::JsonDataToStruct(
				FunctionInputParamsJsonObject.ToSharedRef(), LiveFunction, FrameMemory,
				&ConversionDiagnostics, /*Outer=*/nullptr,
				EJsonObjectImportFlags::StrictForImmutableStructs | EJsonObjectImportFlags::EnforceDeclaredBounds,
				&ConversionFailReason);

		// Prefer a script error raised during the conversion (specific, e.g. "X is not a valid Y for
		// property 'Z'") over the generic conversion-failure path below. A param converter that
		// rejects through the bool JsonDataToProperty raises its reason before returning false, so
		// the exception handler holds the actionable message in that case.
		if (ExceptionHandler && !ExceptionHandler->GetException().IsEmpty())
		{
			FString ErrorMessage = ExceptionHandler->GetException();
			return FJsonValueOrErrorFuture::MakeError(
					FString::Printf(TEXT("Parameter error: %s."), *ErrorMessage));
		}

		// Any other rejection with a reason (a converter's, or the default import's, such as a missing
		// member of a partial immutable struct) is reported the same way.
		if (!bJsonConversionOk && !ConversionFailReason.IsEmpty())
		{
			return FJsonValueOrErrorFuture::MakeError(
					FString::Printf(TEXT("Parameter error: %s."), *ConversionFailReason.ToString()));
		}

		if (!bJsonConversionOk)
		{
			// Caller error. Ill-formed incoming function input params JSON.
			return FJsonValueOrErrorFuture::MakeError(FString::Printf(TEXT(
				"Function \"%s\", "
				"could not convert incoming function input params Json to a UStruct. "
				"Incoming function input params Json may be incorrect or contain unsupported "
				"types.\n"
				"Function input params Json -\n"
				"%s"),
				*FunctionName,
				*JsonToString(FunctionInputParamsJsonObject.ToSharedRef())));
		}

		// A key dropped from inside a parameter would otherwise run on the default value.
		if (FString ErrorString;
			!AreAllNestedFunctionInputKeysRecognized(FunctionName, LiveFunction, ConversionDiagnostics, &ErrorString))
		{
			return FJsonValueOrErrorFuture::MakeError(MoveTemp(ErrorString));
		}

		// A nested value the converter refused would otherwise run on the property's default value.
		if (FString ErrorString;
			!AreAllNestedFunctionInputValuesConvertible(FunctionName, ConversionDiagnostics, &ErrorString))
		{
			return FJsonValueOrErrorFuture::MakeError(MoveTemp(ErrorString));
		}

		// In case this is a Blueprint function that has a world context object parameter,
		// give that parameter (in the frame memory) the World.
		MaybeSetWorldContextPropertyInFrameMemory(LiveFunction, FrameMemory, WorldContextParamName);

		// If the function has out parameters, fill the stack frame's out parameter info with the
		// info for those params.
		if (LiveFunction->HasAnyFunctionFlags(FUNC_HasOutParms))
		{
			FOutParmRec** LastOut = &StackFrame.OutParms;
			for (FProperty* Property = (FProperty*)(LiveFunction->ChildProperties);
				Property && (Property->PropertyFlags & (CPF_Parm)) == CPF_Parm;
				Property = (FProperty*)Property->Next)
			{
				// This is used for optional parameters - the destination address for out parameter
				// values is  the address of the calling function so we'll need to know which
				// address to use if we need to evaluate the default param value expression located
				// in the new function's bytecode.
				if (Property->HasAnyPropertyFlags(CPF_OutParm))
				{
					CA_SUPPRESS(6263)
					FOutParmRec* Out = (FOutParmRec*)FMemory_Alloca(sizeof(FOutParmRec));
					// set the address and property in the out param info
					// note that since C++ doesn't support "optional out" we can ignore that here
					Out->PropAddr = Property->ContainerPtrToValuePtr<uint8>(FrameMemory);
					Out->Property = Property;

					// add the new out param info to the stack frame's linked list
					if (*LastOut)
					{
						(*LastOut)->NextOutParm = Out;
						LastOut = &(*LastOut)->NextOutParm;
					}
					else
					{
						*LastOut = Out;
					}
				}
			}

			// set the next pointer of the last item to NULL to mark the end of the list
			if (*LastOut)
			{
				(*LastOut)->NextOutParm = NULL;
			}
		}

		const bool bHasReturnParam = (LiveFunction->ReturnValueOffset != MAX_uint16);
		uint8* ReturnValueAddress = (bHasReturnParam ?
			(FrameMemory + LiveFunction->ReturnValueOffset) : nullptr);
		{
			const TUniquePtr<UE::AsyncFunctionResult::ICaptureStep> CaptureStep =
				UE::AsyncFunctionResult::BeginCaptureStep(Context.CaptureBuffer.Get());
			LiveFunction->Invoke(LiveInstance, StackFrame, ReturnValueAddress);
		}

		// The synchronous invocation is done; any async phase (a returned UAsyncFunctionResult) starts next.
		ScriptMessageHandler.Reset();
		if (ExceptionHandler)
		{
			ExceptionHandler->StopCapturing();
		}

		FProperty* ReturnProperty = LiveFunction->GetReturnProperty();

		auto MaybeToolCallAsyncResult =
			ReturnProperty
			? PropertyValueAsObject<UAsyncFunctionResult>(ReturnProperty, ReturnValueAddress)
			: TOptional<TObjectPtr<UAsyncFunctionResult>>();
		// If the return value is an async result, return a future that completes when the result
		// completes.
		if (MaybeToolCallAsyncResult.IsSet())
		{
			if (!MaybeToolCallAsyncResult.GetValue())
			{
				return FJsonValueOrErrorFuture::MakeError(
					FString::Printf(
						TEXT("%s failed to return a UAsyncFunctionResult instance."),
						*FunctionName));
			}
			MaybeToolCallAsyncResult.GetValue()->SetToolCallContext(MoveTemp(Context));
			TStrongObjectPtr<UAsyncFunctionResultFutureHandler>
				ToolCallAsyncResultFutureHandler =
					UAsyncFunctionResultFutureHandler::Create(*MaybeToolCallAsyncResult);
			return ToolCallAsyncResultFutureHandler->GetValueAsJson().Next(
				[This = SharedThis(this), ToolCallAsyncResultFutureHandler](
					TValueOrError<TSharedPtr<FJsonValue>, FString>&& ValueOrError) -> FJsonValueOrError
				{
					// Async values are converted inside AsyncFunctionResult, which has no schema to pass.
					if (ValueOrError.HasValue())
					{
						ValueOrError.GetValue() = RestoreSchemaKeyCase(ValueOrError.GetValue(), GetReturnValueSchema(This->FunctionSchemaJsonObject));
					}
					return This->MakeResult(
						FJsonValueOrError::FromGenericValueOrError(MoveTemp(ValueOrError)));
				});
		}

		// Get the return value, if we have one.
		TSharedPtr<FJsonValue> ReturnJsonValue =
			ReturnProperty
			? ToolsetJson::PropertyToJsonData(ReturnProperty, ReturnValueAddress, GetReturnValueSchema(FunctionSchemaJsonObject))
			: MakeShared<FJsonValueNull>();
		return FJsonValueOrErrorFuture::Make(MakeResult(MakeValue(ReturnJsonValue)));
	}

	FJsonValueOrError FObjectFunctionToolCall::MakeResult(FJsonValueOrError&& ValueOrError) const
	{
		if (ValueOrError.HasError()) return MoveTemp(ValueOrError);
		
		// If the value to return is invalid, return an error message instead of the return object.
		TSharedPtr<FJsonValue> JsonValue = ValueOrError.GetValue();
		if (!JsonValue.IsValid())
		{
			return MakeError(
				FString::Printf(
					TEXT("Function \"%s\": could not convert return value to JSON."),
					*FunctionName));
		}

		// According to the output schema: all returned values are required to be wrapped in a
		// "returnValue" object.
		TSharedPtr<FJsonObject> ReturnJsonObject = MakeShared<FJsonObject>();
		ReturnJsonObject->SetField(TEXT("returnValue"), JsonValue);
		return MakeValue(MakeShared<FJsonValueObject>(ReturnJsonObject));
	}

	FJsonValueOrError FObjectFunctionToolCall::BuildValidFunctionInputParamsJsonObject(
		const TOptional<FFunctionInputParamsJson>& FunctionInputParamsJson) const
	{
		// Get incoming function params as JSON object.
		FString ParseErrorString;
		const TSharedPtr<FJsonObject> FunctionInputParamsJsonObjectPtr =
			FunctionInputParamsJsonToValidJsonObject(
				FunctionName, FunctionInputParamsJson, ParseErrorString);
		if (!FunctionInputParamsJsonObjectPtr.IsValid())
		{
			return MakeError(ParseErrorString);
		}
		const TSharedRef<FJsonObject> FunctionInputParamsJsonObject =
			FunctionInputParamsJsonObjectPtr.ToSharedRef();

		// With function schema JSON -
		// (1) Validate the function input JSON against the function schema's input schema JSON.
		// (2) Set any missing params in the function input params JSON to the defaults from 
		//		function schema's input schema JSON.
		if (const TSharedPtr<FJsonObject>* FunctionSchemaInputSchemaJsonObjectPtr;
			FunctionSchemaJsonObject->TryGetObjectField(
				TEXT("inputSchema"), FunctionSchemaInputSchemaJsonObjectPtr))
		{
			// TODO - We should ultimately be fully validating the function input params JSON
			// against the function schema's input schema JSON instead of this. This isn't
			// validating type compatibility, only checking existence of params.
			// Report unknown keys first so a misspelled required argument gets a diagnostic
			// naming the supplied key.
			if (FString ErrorString;
				!AreAllFunctionInputParamsRecognized(
					FunctionName,
					FunctionInputParamsJsonObject,
					FunctionSchemaInputSchemaJsonObjectPtr->ToSharedRef(),
					&ErrorString))
			{
				return MakeError(ErrorString);
			}

			if (FString ErrorString;
				!AreAllRequiredFunctionInputParamsProvided(
					FunctionName,
					FunctionInputParamsJsonObject,
					FunctionSchemaInputSchemaJsonObjectPtr->ToSharedRef(),
					&ErrorString))
			{
				return MakeError(ErrorString);
			}

			if (FString ErrorString;
				!ProvideDefaultsForMissingFunctionInputParams(
					FunctionName,
					FunctionInputParamsJsonObject,
					FunctionSchemaInputSchemaJsonObjectPtr->ToSharedRef(),
					&ErrorString))
			{
				return MakeError(ErrorString);
			}
		}

		return MakeValue(MakeShared<FJsonValueObject>(FunctionInputParamsJsonObject));
	}
}

