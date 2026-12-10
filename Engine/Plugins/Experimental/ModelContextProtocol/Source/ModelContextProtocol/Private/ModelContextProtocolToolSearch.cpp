// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolToolSearch.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "IModelContextProtocolModule.h"
#include "Misc/ScopeExit.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolToolResults.h"
#include "ModelContextProtocolUtils.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::ModelContextProtocol::Private
{
	TSharedPtr<FJsonObject> MakeReadOnlyAnnotations()
	{
		TSharedPtr<FJsonObject> Annotations = MakeShared<FJsonObject>();
		Annotations->SetBoolField(TEXT("readOnlyHint"), true);
		return Annotations;
	}

	FModelContextProtocolToolResult MakeDescribeResult(const FDescribeResults& Results, const TCHAR* DescriptionsField)
	{
		const TSharedRef<FJsonObject> Descriptions = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Errors = MakeShared<FJsonObject>();
		for (const auto& [Name, Result] : Results)
		{
			if (Result.HasError())
			{
				Errors->SetStringField(Name, Result.GetError());
			}
			else if (!IsJsonObjectSerializable(Result.GetValue()))
			{
				Errors->SetStringField(Name, TEXT("The description cannot be serialized."));
			}
			else
			{
				Descriptions->SetObjectField(Name, Result.GetValue());
			}
		}
		const TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
		Response->SetObjectField(DescriptionsField, Descriptions);
		Response->SetObjectField(TEXT("errors"), Errors);
		// The response wrapper must not reduce the depth available to each independently checked description.
		if (!IsJsonObjectSerializable(Response, MaximumJsonContainerDepth + 2))
		{
			return MakeErrorResult(TEXT("The response exceeds the serialization work limit."));
		}
		FString ResponseText;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ResponseText);
		FJsonSerializer::Serialize(Response, Writer);
		return MakeTextResult(ResponseText);
	}
}

// -- FListToolsetsTool --

FListToolsetsTool::FListToolsetsTool(FListToolsetsDelegate InDelegate)
	: ListDelegate(MoveTemp(InDelegate))
{
}

TSharedPtr<FJsonObject> FListToolsetsTool::GetInputJsonSchema() const
{
	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());
	return Schema;
}

TSharedPtr<FJsonObject> FListToolsetsTool::GetAnnotations() const
{
	return UE::ModelContextProtocol::Private::MakeReadOnlyAnnotations();
}

FModelContextProtocolToolResult FListToolsetsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString Result = ListDelegate();
	return UE::ModelContextProtocol::MakeTextResult(Result);
}

// -- FDescribeToolsetsTool --

FDescribeToolsetsTool::FDescribeToolsetsTool(FDescribeToolsetsDelegate InDelegate)
	: DescribeDelegate(MoveTemp(InDelegate))
{
}

TSharedPtr<FJsonObject> FDescribeToolsetsTool::GetInputJsonSchema() const
{
	TSharedPtr<FJsonObject> ItemSchema = MakeShared<FJsonObject>();
	ItemSchema->SetStringField(TEXT("type"), TEXT("string"));

	TSharedPtr<FJsonObject> ToolsetNamesProp = MakeShared<FJsonObject>();
	ToolsetNamesProp->SetStringField(TEXT("type"), TEXT("array"));
	ToolsetNamesProp->SetObjectField(TEXT("items"), ItemSchema);
	ToolsetNamesProp->SetStringField(TEXT("description"), TEXT("Names of the toolsets to describe. Use list_toolsets to see available names."));

	TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
	Properties->SetObjectField(TEXT("toolset_names"), ToolsetNamesProp);
	TSharedPtr<FJsonObject> IncludeSchemasProperty = MakeShared<FJsonObject>();
	IncludeSchemasProperty->SetStringField(TEXT("type"), TEXT("boolean"));
	IncludeSchemasProperty->SetStringField(TEXT("description"), TEXT("Include input and output schemas. Defaults to false."));
	Properties->SetObjectField(TEXT("include_schemas"), IncludeSchemasProperty);

	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetObjectField(TEXT("properties"), Properties);
	TArray<TSharedPtr<FJsonValue>> RequiredArray;
	RequiredArray.Add(MakeShared<FJsonValueString>(TEXT("toolset_names")));
	Schema->SetArrayField(TEXT("required"), RequiredArray);
	return Schema;
}

TSharedPtr<FJsonObject> FDescribeToolsetsTool::GetAnnotations() const
{
	return UE::ModelContextProtocol::Private::MakeReadOnlyAnnotations();
}

FModelContextProtocolToolResult FDescribeToolsetsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing parameters."));
	}

	bool bIncludeSchemas = false;
	if (Params->HasField(TEXT("include_schemas")))
	{
		if (!Params->HasTypedField<EJson::Boolean>(TEXT("include_schemas")) || !Params->TryGetBoolField(TEXT("include_schemas"), bIncludeSchemas))
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected Boolean parameter: include_schemas"));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* ToolsetNames = nullptr;
	if (!Params->TryGetArrayField(TEXT("toolset_names"), ToolsetNames) || !ToolsetNames || ToolsetNames->IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected non-empty array parameter: toolset_names"));
	}

	TArray<FString> Names;
	Names.Reserve(ToolsetNames->Num());
	for (const TSharedPtr<FJsonValue>& NameValue : *ToolsetNames)
	{
		// TryGetString also converts numbers and booleans, so the type is checked first.
		FString ToolsetName;
		if (!NameValue.IsValid() || NameValue->Type != EJson::String || !NameValue->TryGetString(ToolsetName) || ToolsetName.IsEmpty())
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected toolset_names to contain only non-empty strings"));
		}
		Names.Add(MoveTemp(ToolsetName));
	}
	return UE::ModelContextProtocol::Private::MakeDescribeResult(DescribeDelegate(Names, bIncludeSchemas), TEXT("toolsets"));
}

FDescribeToolsTool::FDescribeToolsTool(FDescribeToolsDelegate InDelegate)
	: DescribeDelegate(MoveTemp(InDelegate))
{
}

TSharedPtr<FJsonObject> FDescribeToolsTool::GetInputJsonSchema() const
{
	TSharedRef<FJsonObject> ItemSchema = MakeShared<FJsonObject>();
	ItemSchema->SetStringField(TEXT("type"), TEXT("string"));
	ItemSchema->SetNumberField(TEXT("minLength"), 1);
	TSharedRef<FJsonObject> NamesProperty = MakeShared<FJsonObject>();
	NamesProperty->SetStringField(TEXT("type"), TEXT("array"));
	NamesProperty->SetObjectField(TEXT("items"), ItemSchema);
	NamesProperty->SetNumberField(TEXT("minItems"), 1);
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	Properties->SetObjectField(TEXT("tool_names"), NamesProperty);
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetObjectField(TEXT("properties"), Properties);
	Schema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("tool_names"))});
	return Schema;
}

TSharedPtr<FJsonObject> FDescribeToolsTool::GetAnnotations() const
{
	return UE::ModelContextProtocol::Private::MakeReadOnlyAnnotations();
}

FModelContextProtocolToolResult FDescribeToolsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing parameters."));
	}
	const TArray<TSharedPtr<FJsonValue>>* ToolNames = nullptr;
	if (!Params->TryGetArrayField(TEXT("tool_names"), ToolNames) || !ToolNames || ToolNames->IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected non-empty array parameter: tool_names"));
	}
	TArray<FString> Names;
	Names.Reserve(ToolNames->Num());
	for (const TSharedPtr<FJsonValue>& NameValue : *ToolNames)
	{
		if (!NameValue.IsValid() || NameValue->Type != EJson::String || NameValue->AsString().IsEmpty())
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected tool_names to contain only non-empty strings"));
		}
		Names.Add(NameValue->AsString());
	}
	return UE::ModelContextProtocol::Private::MakeDescribeResult(DescribeDelegate(Names), TEXT("tools"));
}

// -- FCallTool --

FCallTool::FCallTool(FResolveToolsetToolDelegate InDelegate)
	: ResolveToolsetTool(MoveTemp(InDelegate))
{
}

TSharedPtr<FJsonObject> FCallTool::GetInputJsonSchema() const
{
	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));

	TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

	TSharedPtr<FJsonObject> ToolsetNameProp = MakeShared<FJsonObject>();
	ToolsetNameProp->SetStringField(TEXT("type"), TEXT("string"));
	ToolsetNameProp->SetStringField(TEXT("description"), TEXT("Optional. Name of the toolset containing the tool. Omit to call a top-level MCP tool. Use list_toolsets to discover toolset names."));
	Properties->SetObjectField(TEXT("toolset_name"), ToolsetNameProp);

	TSharedPtr<FJsonObject> ToolNameProp = MakeShared<FJsonObject>();
	ToolNameProp->SetStringField(TEXT("type"), TEXT("string"));
	ToolNameProp->SetStringField(TEXT("description"), TEXT("For a toolset tool named Toolset.Tool, pass toolset_name=Toolset and tool_name=Tool or tool_name=Toolset.Tool. For a top-level tool, use its complete name and omit toolset_name. Use describe_toolsets for tool names and describe_tools for input schemas."));
	Properties->SetObjectField(TEXT("tool_name"), ToolNameProp);

	TSharedPtr<FJsonObject> ArgumentsProp = MakeShared<FJsonObject>();
	ArgumentsProp->SetStringField(TEXT("type"), TEXT("object"));
	ArgumentsProp->SetStringField(TEXT("description"), TEXT("Arguments to pass to the tool. Must match the tool's input schema. Defaults to an empty object."));
	Properties->SetObjectField(TEXT("arguments"), ArgumentsProp);

	Schema->SetObjectField(TEXT("properties"), Properties);

	TArray<TSharedPtr<FJsonValue>> RequiredArray;
	RequiredArray.Add(MakeShared<FJsonValueString>(TEXT("tool_name")));
	Schema->SetArrayField(TEXT("required"), RequiredArray);

	return Schema;
}

void FCallTool::RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	DispatchToolAsync(RequestId, Params, {}, OnComplete);
}

void FCallTool::RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, UE::ModelContextProtocol::EProtocolVersion Version, const FResultCallback& OnComplete)
{
	DispatchToolAsync(RequestId, Params, Version, OnComplete);
}

void FCallTool::DispatchToolAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, TOptional<UE::ModelContextProtocol::EProtocolVersion> Version, const FResultCallback& OnComplete)
{
	if (!Params.IsValid())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing parameters.")));
		return;
	}

	FString ToolName;
	if (!Params->HasTypedField<EJson::String>(TEXT("tool_name")) || !Params->TryGetStringField(TEXT("tool_name"), ToolName) || ToolName.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected non-empty string parameter: tool_name")));
		return;
	}

	if (Params->HasField(TEXT("toolset_name")) && !Params->HasTypedField<EJson::String>(TEXT("toolset_name")))
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected string parameter: toolset_name")));
		return;
	}

	FString ToolsetName;
	Params->TryGetStringField(TEXT("toolset_name"), ToolsetName);
	if (!ToolsetName.IsEmpty())
	{
		ToolName.RemoveFromStart(ToolsetName + TEXT("."), ESearchCase::IgnoreCase);
		if (ToolName.IsEmpty() || ToolName.Contains(TEXT(".")))
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected non-empty unqualified tool name after toolset prefix removal")));
			return;
		}
	}

	if (Params->HasField(TEXT("arguments")) && !Params->HasTypedField<EJson::Object>(TEXT("arguments")))
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Expected object parameter: arguments")));
		return;
	}

	const TSharedPtr<FJsonObject>* ArgumentsObject = nullptr;
	Params->TryGetObjectField(TEXT("arguments"), ArgumentsObject);
	TSharedPtr<FJsonObject> Arguments = (ArgumentsObject && ArgumentsObject->IsValid()) ? *ArgumentsObject : MakeShared<FJsonObject>();

	// Top-level self-dispatch through call_tool would recurse; reject explicitly. The toolset-qualified shape `(toolset_name=X, tool_name=call_tool)` is left to the toolset registry to reject as "tool not found", which preserves the freedom for a toolset to legitimately own a tool literally named `call_tool` should that ever happen.
	// `IModelContextProtocolModule::FindTool` is documented case-insensitive, so the guard matches its semantics: a mixed-case `Call_Tool` resolves to the meta-tool via FindTool and must therefore also be rejected here.
	if (ToolsetName.IsEmpty() && ToolName.Equals(UE::ModelContextProtocol::CallToolName, ESearchCase::IgnoreCase))
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("call_tool cannot dispatch to itself")));
		return;
	}

	IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
	if (!Module)
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("MCP module not available")));
		return;
	}

	const TSharedPtr<IModelContextProtocolTool> Tool = ToolsetName.IsEmpty() ? Module->FindTool(ToolName) : ResolveToolsetTool(ToolsetName, ToolName);
	if (!Tool.IsValid())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(FString::Printf(TEXT("Tool '%s' not found"), *ToolName)));
		return;
	}

	const FString ResolvedName = Tool->GetName();
	UE_LOGF(LogModelContextProtocol, Log, "Dispatching tool: '%ls'", *UE::ModelContextProtocol::EscapeControlCharactersForLog(ResolvedName));

	check(IsInGameThread());
	const TSharedRef<FActiveTool, ESPMode::ThreadSafe> ActiveTool = MakeShared<FActiveTool, ESPMode::ThreadSafe>(Tool);
	ActiveTools.Add(RequestId, ActiveTool);
	const TWeakPtr<FCallTool> WeakThis = StaticCastSharedRef<FCallTool>(AsShared());
	FResultCallback HandleInnerResult = [WeakThis, RequestId, OnComplete, ResolvedName, ActiveTool](const FModelContextProtocolToolResult& InnerResult)
	{
		// A worker can finish before the game thread removes its active entry.
		ActiveTool->CancellationAllowed.store(false);
		auto Complete = [WeakThis, RequestId, OnComplete, ResolvedName, InnerResult, ActiveTool]()
		{
			const TSharedPtr<FCallTool> CallTool = WeakThis.Pin();
			ON_SCOPE_EXIT
			{
				if (CallTool.IsValid())
				{
					CallTool->ActiveTools.Remove(RequestId);
				}
				// Retained callback copies must not keep the tool alive after game-thread completion.
				ActiveTool->Tool.Reset();
			};
			FModelContextProtocolToolResult ToolResult = InnerResult;
			// Annotate the inner target so the server emits a second `ToolCall` event for it;
			// without it, tool-search mode collapses every routed invocation onto the outer `call_tool` row.
			ToolResult.ResolvedInnerToolName = ResolvedName;
			OnComplete(ToolResult);
		};
		if (IsInGameThread())
		{
			Complete();
		}
		else
		{
			AsyncTask(ENamedThreads::GameThread, MoveTemp(Complete));
		}
	};
	if (Version.IsSet())
	{
		Tool->RunAsync(RequestId, Arguments, Version.GetValue(), HandleInnerResult);
	}
	else
	{
		Tool->RunAsync(RequestId, Arguments, HandleInnerResult);
	}
}

void FCallTool::CancelAsync(const FModelContextProtocolToolRequestId& RequestId)
{
	check(IsInGameThread());
	const TSharedRef<FActiveTool, ESPMode::ThreadSafe>* ActiveTool = ActiveTools.Find(RequestId);
	if (ActiveTool && (*ActiveTool)->CancellationAllowed.exchange(false))
	{
		const TSharedPtr<IModelContextProtocolTool> Tool = (*ActiveTool)->Tool;
		Tool->CancelAsync(RequestId);
	}
}

void FCallTool::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (const TPair<FModelContextProtocolToolRequestId, TSharedRef<FActiveTool, ESPMode::ThreadSafe>>& ActiveTool : ActiveTools)
	{
		ActiveTool.Value->Tool->AddReferencedObjects(Collector);
	}
}
