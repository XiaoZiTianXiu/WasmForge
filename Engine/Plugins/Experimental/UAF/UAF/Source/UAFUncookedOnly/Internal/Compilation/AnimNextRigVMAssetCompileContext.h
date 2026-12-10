// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "Compilation/AnimNextProgrammaticFunctionHeader.h"
#include "Variables/AnimNextProgrammaticVariable.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "AnimNextFunctionReference.h"

#define UE_API UAFUNCOOKEDONLY_API

class URigVMGraph;
class UUAFRigVMAssetEditorData;

struct FUAFVariableId
{
	FUAFVariableId(FName InName, const FGuid& InGuid = FGuid())
		: Name(InName)
		, Guid(InGuid)
	{
	}

	FUAFVariableId(const IUAFRigVMVariableInterface& InVariable)
		: Name(InVariable.GetVariableName())
		, Guid(InVariable.GetGuid())
	{
	}

	FUAFVariableId(const FAnimNextProgrammaticVariable& InVariable)
		: Name(InVariable.Name)
		, Guid(InVariable.GetGuid())
	{
	}

	FName Name;
	FGuid Guid;
};

/**
 * Struct holding temporary compilation info for a single RigVM asset
 * 
 * Note: Sub compile contexts give limited access. But feel free to expand
 * the access of any particular sub context as needed.
 */
struct FAnimNextRigVMAssetCompileContext
{
public:

	FAnimNextRigVMAssetCompileContext(const UUAFRigVMAssetEditorData* InOwningAssetEditorData)
		: OwningAssetEditorData(InOwningAssetEditorData)
	{
	}

#if WITH_EDITOR
	template<typename... ArgTypes>
	void Error(UObject* Object, FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Error, Object, FText::Format(Format, Args...));
	}

	template<typename... ArgTypes>
	void Error(FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Error, OwningAssetEditorData, FText::Format(Format, Args...));
	}

	template<typename... ArgTypes>
	void Warning(UObject* Object, FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Warning, Object, FText::Format(Format, Args...));
	}

	template<typename... ArgTypes>
	void Warning(FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Warning, OwningAssetEditorData, FText::Format(Format, Args...));
	}

	template<typename... ArgTypes>
	void Info(UObject* Object, FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Info, Object, FText::Format(Format, Args...));
	}

	template<typename... ArgTypes>
	void Info(FTextFormat Format, ArgTypes... Args) const
	{
		Message(EMessageSeverity::Info, OwningAssetEditorData, FText::Format(Format, Args...));
	}
	
	UE_API void Message(TSharedRef<FTokenizedMessage> InMessage) const;

	// The variable's name leads the message as a clickable subject, so Format should continue it ("has unsupported variable type '{0}'").
	template<typename... ArgTypes>
	void VariableError(const FUAFVariableId& InVariable, FTextFormat Format, ArgTypes... Args) const
	{
		EmitVariableDiagnostic(EMessageSeverity::Error, InVariable, FormatVariableMessage(Format, Args...));
	}

	template<typename... ArgTypes>
	void VariableWarning(const FUAFVariableId& InVariable, FTextFormat Format, ArgTypes... Args) const
	{
		EmitVariableDiagnostic(EMessageSeverity::Warning, InVariable, FormatVariableMessage(Format, Args...));
	}

	template<typename... ArgTypes>
	void VariableInfo(const FUAFVariableId& InVariable, FTextFormat Format, ArgTypes... Args) const
	{
		EmitVariableDiagnostic(EMessageSeverity::Info, InVariable, FormatVariableMessage(Format, Args...));
	}

private:
	
	template<typename... ArgTypes>
	static FText FormatVariableMessage(const FTextFormat& InFormat, ArgTypes... Args)
	{
		// Sidestep ::Format static assert with zero-sized args (no-parameter messages)
		if constexpr (sizeof...(Args) == 0)
		{
			return InFormat.GetSourceText();
		}
		else
		{
			return FText::Format(InFormat, Args...);
		}
	}

	UE_API void Message(EMessageSeverity::Type Severity, UObject* Object, const FText& Message) const;

	UE_API void EmitVariableDiagnostic(EMessageSeverity::Type InSeverity, const FUAFVariableId& InVariable, const FText& InMessage) const;
#endif // WITH_EDITOR

public:
	void AddBoundFunction(const FAnimNextFunctionReference& InReference)
	{
		if (!InReference.IsNone())
		{
			BoundFunctions.AddUnique(InReference);
		}
	}

private:
	friend class UUAFRigVMAssetEditorData;
	friend struct FAnimNextGetFunctionHeaderCompileContext;
	friend struct FAnimNextGetVariableCompileContext;
	friend struct FAnimNextGetGraphCompileContext;
	friend struct FAnimNextProcessGraphCompileContext;

protected:

	/** Function Headers we should generate variables / graphs for */
	TMap<FGuid, FAnimNextProgrammaticFunctionHeader> FunctionHeaders;

	/** Bound function references collected during BuildFunctionHeadersContext. */
	TArray<FAnimNextFunctionReference> BoundFunctions;

	/** Programmtic variables generated during this compile */
	TArray<FAnimNextProgrammaticVariable> ProgrammaticVariables;

	/** Programmtic graphs generated during this compile */
	TArray<URigVMGraph*> ProgrammaticGraphs;

	/** All graphs compiled by this RigVM Asset */
	TArray<URigVMGraph*> AllGraphs;

	/** RigVM Asset Editor Data this compile context is designed for. Used to ensure we don't cross contexts. */
	const UUAFRigVMAssetEditorData* OwningAssetEditorData;
};

#undef UE_API // UAFUNCOOKEDONLY_API
