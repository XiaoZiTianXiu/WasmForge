// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DeformerGraphScriptingSubsystem.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "ComputeFramework/ComputeGraph.h"
#include "ComputeFramework/ComputeSource.h"
#include "Containers/Ticker.h"
#include "DeformerGraphScriptingReflection.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/Factory.h"
#include "HAL/PlatformTime.h"
#include "IAssetTools.h"
#include "IOptimusComponentBindingProvider.h"
#include "IOptimusNodeAdderPinProvider.h"
#include "IOptimusNodeGraphProvider.h"
#include "IOptimusNodeSubGraphReferencer.h"
#include "IOptimusShaderTextProvider.h"
#include "IOptimusValueProvider.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "OptimusActionStack.h"
#include "OptimusBindingTypes.h"
#include "OptimusComponentSource.h"
#include "OptimusComputeDataInterface.h"
#include "OptimusDataTypeRegistry.h"
#include "OptimusDeformer.h"
#include "OptimusDiagnostic.h"
#include "OptimusExecutionDomain.h"
#include "OptimusFunctionNodeGraph.h"
#include "OptimusFunctionNodeGraphHeaderWithGuid.h"
#include "OptimusNodeSubGraph.h"
#include "OptimusNode.h"
#include "OptimusNode_Comment.h"
#include "OptimusNodeGraph.h"
#include "OptimusNodeLink.h"
#include "OptimusNodePin.h"
#include "OptimusResourceDescription.h"
#include "OptimusValidatedName.h"
#include "OptimusValue.h"
#include "OptimusVariableDescription.h"
#include "ScopedTransaction.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DeformerGraphScriptingSubsystem)

#define LOCTEXT_NAMESPACE "DeformerGraphScriptingSubsystem"

DEFINE_LOG_CATEGORY_STATIC(LogOptimusScripting, Log, All);

namespace UE::OptimusScripting::Private
{
	namespace ErrorCode
	{
		static const TCHAR* InvalidArgument = TEXT("InvalidArgument");
		static const TCHAR* NotFound = TEXT("NotFound");
		static const TCHAR* ReadOnly = TEXT("ReadOnly");
		static const TCHAR* OperationFailed = TEXT("OperationFailed");
	}

	// Several node kinds live in OptimusCore's private headers, so they are only reachable through reflection.
	// FindMissingReflectedMembers checks each name below against OptimusCore: update it along with them.
	static const TCHAR* CustomKernelClassPath = TEXT("/Script/OptimusCore.OptimusNode_CustomComputeKernel");
	static const TCHAR* ComponentSourceNodeClassName = TEXT("OptimusNode_ComponentSource");
	static const TCHAR* FunctionReferenceNodeClassName = TEXT("OptimusNode_FunctionReference");
	static const TCHAR* ResourceNodeClassName = TEXT("OptimusNode_Resource");
	static const TCHAR* DataInterfaceNodeClassName = TEXT("OptimusNode_DataInterface");
	static const TCHAR* GetResourceNodeClassName = TEXT("OptimusNode_GetResource");
	static const TCHAR* SetResourceNodeClassName = TEXT("OptimusNode_SetResource");
	static const TCHAR* GraphTerminalNodeClassName = TEXT("OptimusNode_GraphTerminal");
	static const TCHAR* LoopTerminalNodeClassName = TEXT("OptimusNode_LoopTerminal");
	static const TCHAR* SubGraphReferenceNodeClassName = TEXT("OptimusNode_SubGraphReference");
	static const FName TerminalTypePropertyName(TEXT("TerminalType"));
	static const FName SecondaryInputBindingGroupsPropertyName(TEXT("SecondaryInputBindingGroups"));
	static const FName GroupNamePropertyName(TEXT("GroupName"));
	static const FName GroupBindingArrayPropertyName(TEXT("BindingArray"));
	static const FName LoopInfoPropertyName(TEXT("LoopInfo"));
	static const FName LoopCountPropertyName(TEXT("Count"));
	static const FName LoopBindingsPropertyName(TEXT("Bindings"));
	static const FName DataInterfaceClassPropertyName(TEXT("DataInterfaceClass"));
	static const FName DataInterfaceDataPropertyName(TEXT("DataInterfaceData"));
	static const FName ResourceDescPropertyName(TEXT("ResourceDesc"));
	static const FName KernelNamePropertyName(TEXT("KernelName"));
	static const FName ExecutionDomainPropertyName(TEXT("ExecutionDomain"));
	static const FName GroupSizePropertyName(TEXT("GroupSize"));
	static const FName AdditionalSourcesPropertyName(TEXT("AdditionalSources"));
	static const FName InputBindingArrayPropertyName(TEXT("InputBindingArray"));
	static const FName OutputBindingArrayPropertyName(TEXT("OutputBindingArray"));

	TArray<FString> FindMissingReflectedMembers()
	{
		TArray<FString> Missing;
		const auto FindClass = [&Missing](const TCHAR* ClassName, const UClass* ExpectedInterface = nullptr) -> const UClass*
		{
			const FString ClassPath = FString::Printf(TEXT("/Script/OptimusCore.%s"), ClassName);
			const UClass* Class = FindObject<UClass>(nullptr, *ClassPath);
			if (!Class || (ExpectedInterface && !Class->ImplementsInterface(ExpectedInterface)))
			{
				Missing.Add(ExpectedInterface ? FString::Printf(TEXT("class %s implementing %s"), *ClassPath, *ExpectedInterface->GetName()) : TEXT("class ") + ClassPath);
				return nullptr;
			}
			return Class;
		};
		// The code reading a property casts its value to the C++ type it expects, so a property of another type is as missing as an absent one.
		const auto FindProperty = [&Missing](const UStruct* Owner, FName Name, const FFieldClass* ExpectedType, const UScriptStruct* ExpectedStruct = nullptr) -> const FProperty*
		{
			if (!Owner)
			{
				return nullptr;
			}
			const FProperty* Property = FindFProperty<FProperty>(Owner, Name);
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			if (!Property || !Property->IsA(ExpectedType) || (ExpectedStruct && (!StructProperty || StructProperty->Struct != ExpectedStruct)))
			{
				Missing.Add(FString::Printf(TEXT("property %s.%s of type %s%s"), *Owner->GetName(), *Name.ToString(), *ExpectedType->GetName(),
					ExpectedStruct ? *FString::Printf(TEXT(" (%s)"), *ExpectedStruct->GetName()) : TEXT("")));
				return nullptr;
			}
			return Property;
		};

		const FString KernelClassName = FPackageName::ObjectPathToObjectName(FString(CustomKernelClassPath));
		if (const UClass* Kernel = FindClass(*KernelClassName))
		{
			FindProperty(Kernel, KernelNamePropertyName, FStructProperty::StaticClass(), FOptimusValidatedName::StaticStruct());
			FindProperty(Kernel, ExecutionDomainPropertyName, FStructProperty::StaticClass(), TBaseStructure<FOptimusExecutionDomain>::Get());
			FindProperty(Kernel, GroupSizePropertyName, FStructProperty::StaticClass(), TBaseStructure<FIntVector>::Get());
			FindProperty(Kernel, InputBindingArrayPropertyName, FStructProperty::StaticClass(), FOptimusParameterBindingArray::StaticStruct());
			FindProperty(Kernel, OutputBindingArrayPropertyName, FStructProperty::StaticClass(), FOptimusParameterBindingArray::StaticStruct());
			
			if (const FArrayProperty* Sources = CastField<FArrayProperty>(FindProperty(Kernel, AdditionalSourcesPropertyName, FArrayProperty::StaticClass())))
			{
				// Read and written as a TArray<TObjectPtr<UComputeSource>>
				const FObjectProperty* Source = CastField<FObjectProperty>(Sources->Inner);
				if (!Source || Source->PropertyClass != UComputeSource::StaticClass())
				{
					Missing.Add(FString::Printf(TEXT("property %s.%s holding ComputeSource objects"), *Kernel->GetName(), *AdditionalSourcesPropertyName.ToString()));
				}
			}
			
			if (const FArrayProperty* Groups = CastField<FArrayProperty>(FindProperty(Kernel, SecondaryInputBindingGroupsPropertyName, FArrayProperty::StaticClass())))
			{
				const FStructProperty* Group = CastField<FStructProperty>(Groups->Inner);
				if (!Group)
				{
					Missing.Add(FString::Printf(TEXT("property %s.%s holding structs"), *Kernel->GetName(), *SecondaryInputBindingGroupsPropertyName.ToString()));
				}
				else
				{
					FindProperty(Group->Struct, GroupNamePropertyName, FStructProperty::StaticClass(), FOptimusValidatedName::StaticStruct());
					FindProperty(Group->Struct, GroupBindingArrayPropertyName, FStructProperty::StaticClass(), FOptimusParameterBindingArray::StaticStruct());
				}
			}
		}

		const UClass* LoopTerminal = FindClass(LoopTerminalNodeClassName);
		FindProperty(LoopTerminal, TerminalTypePropertyName, FEnumProperty::StaticClass());
		if (const FStructProperty* LoopInfo = CastField<FStructProperty>(FindProperty(LoopTerminal, LoopInfoPropertyName, FStructProperty::StaticClass())))
		{
			FindProperty(LoopInfo->Struct, LoopCountPropertyName, FIntProperty::StaticClass());
			FindProperty(LoopInfo->Struct, LoopBindingsPropertyName, FStructProperty::StaticClass(), FOptimusParameterBindingArray::StaticStruct());
		}
		
		FindProperty(FindClass(GraphTerminalNodeClassName), TerminalTypePropertyName, FEnumProperty::StaticClass());

		const UClass* DataInterfaceNode = FindClass(DataInterfaceNodeClassName);
		FindProperty(DataInterfaceNode, DataInterfaceClassPropertyName, FObjectPropertyBase::StaticClass());
		FindProperty(DataInterfaceNode, DataInterfaceDataPropertyName, FObjectPropertyBase::StaticClass());
		for (const TCHAR* ResourceClassName : {ResourceNodeClassName, GetResourceNodeClassName, SetResourceNodeClassName})
		{
			FindProperty(FindClass(ResourceClassName), ResourceDescPropertyName, FObjectPropertyBase::StaticClass());
		}

		FindClass(ComponentSourceNodeClassName, UOptimusComponentBindingProvider::StaticClass());
		FindClass(FunctionReferenceNodeClassName, UOptimusNodeGraphProvider::StaticClass());
		FindClass(SubGraphReferenceNodeClassName, UOptimusNodeSubGraphReferencer::StaticClass());
		return Missing;
	}

	constexpr int32 MaxNamesInErrorMessage = 40;
	constexpr double ShaderCompileTimeoutSeconds = 600.0;

	/** Raises a script error prefixed with "[Code:Argument]", which Python gets as an exception and AI tools as an error result. */
	void RaiseError(const TCHAR* Code, const TCHAR* Argument, const FString& Message)
	{
		const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Message);
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(FullMessage);
		}
		else
		{
			// RaiseScriptError is silent without a script frame, which is the case when called from C++.
			UE_LOGF(LogOptimusScripting, Error, "%ls", *FullMessage);
		}
	}

	FString JoinNames(const TArray<FString>& Names)
	{
		if (Names.IsEmpty())
		{
			return TEXT("(none)");
		}
		
		if (Names.Num() > MaxNamesInErrorMessage)
		{
			TArray<FString> Truncated(Names.GetData(), MaxNamesInErrorMessage);
			return FString::Join(Truncated, TEXT(", ")) + FString::Printf(TEXT(", ... (%d more)"), Names.Num() - MaxNamesInErrorMessage);
		}
		
		return FString::Join(Names, TEXT(", "));
	}

	bool ValidateDeformer(const UOptimusDeformer* Deformer, bool bForWrite)
	{
		if (!Deformer)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("Deformer"), TEXT("Deformer is null."));
			return false;
		}

		// Transient deformers (e.g. in tests) have no folder, so the permission lists do not apply to them.
		if (!Deformer->IsAsset())
		{
			return true;
		}
		
		switch (AssetScriptingUtils::GetAssetAccess(*Deformer, bForWrite))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			RaiseError(ErrorCode::NotFound, TEXT("Deformer"), FString::Printf(TEXT("Deformer '%s' is not accessible."), *Deformer->GetPathName()));
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, TEXT("Deformer"), FString::Printf(TEXT("Deformer '%s' is read-only."), *Deformer->GetPathName()));
			return false;
		default:
			return true;
		}
	}

	/**
	 * The action stack only records undo steps when transaction functions are installed on it, which the Deformer Graph
	 * editor does when it opens the asset. Scripts edit assets that are not open, so install the same functions.
	 */
	void EnsureUndoable(UOptimusDeformer* Deformer)
	{
		Deformer->GetActionStack()->SetTransactionScopeFunctions(
			[](UObject* InTransactObject, const FString& InTitle) -> int32
			{
				int32 TransactionId = INDEX_NONE;
				if (GEditor && GEditor->Trans)
				{
					InTransactObject->SetFlags(RF_Transactional);
					TransactionId = GEditor->BeginTransaction(TEXT(""), FText::FromString(InTitle), InTransactObject);
					InTransactObject->Modify();
				}
				return TransactionId;
			},
			[](int32 InTransactionId)
			{
				if (GEditor && GEditor->Trans && InTransactionId >= 0)
				{
					GEditor->EndTransaction();
				}
			});
	}

	FString LexGraphType(EOptimusNodeGraphType GraphType)
	{
		switch (GraphType)
		{
		case EOptimusNodeGraphType::Setup:
			return TEXT("Setup");
		case EOptimusNodeGraphType::Update:
			return TEXT("Update");
		case EOptimusNodeGraphType::ExternalTrigger:
			return TEXT("Trigger");
		case EOptimusNodeGraphType::Function:
			return TEXT("Function");
		case EOptimusNodeGraphType::SubGraph:
			return TEXT("SubGraph");
		case EOptimusNodeGraphType::Transient:
			return TEXT("Transient");
		}
		return FString();
	}

	FString LexDeformerStatus(EOptimusDeformerStatus Status)
	{
		switch (Status)
		{
		case EOptimusDeformerStatus::Compiled:
			return TEXT("Compiled");
		case EOptimusDeformerStatus::CompiledWithWarnings:
			return TEXT("CompiledWithWarnings");
		case EOptimusDeformerStatus::Modified:
			return TEXT("Modified");
		case EOptimusDeformerStatus::HasErrors:
			return TEXT("HasErrors");
		}
		return FString();
	}

	FString LexDiagnosticLevel(EOptimusDiagnosticLevel Level)
	{
		switch (Level)
		{
		case EOptimusDiagnosticLevel::Error:
			return TEXT("Error");
		case EOptimusDiagnosticLevel::Warning:
			return TEXT("Warning");
		case EOptimusDiagnosticLevel::Info:
		case EOptimusDiagnosticLevel::None:
			return TEXT("Info");
		}
		return FString();
	}

	FString LexPinDirection(EOptimusNodePinDirection Direction)
	{
		switch (Direction)
		{
		case EOptimusNodePinDirection::Input:
			return TEXT("Input");
		case EOptimusNodePinDirection::Output:
			return TEXT("Output");
		case EOptimusNodePinDirection::Unknown:
			return FString();
		}
		return FString();
	}

	bool ParsePinDirection(const FString& Direction, EOptimusNodePinDirection& OutDirection)
	{
		if (Direction.Equals(TEXT("Input"), ESearchCase::IgnoreCase))
		{
			OutDirection = EOptimusNodePinDirection::Input;
			return true;
		}
		if (Direction.Equals(TEXT("Output"), ESearchCase::IgnoreCase))
		{
			OutDirection = EOptimusNodePinDirection::Output;
			return true;
		}
		RaiseError(ErrorCode::InvalidArgument, TEXT("Direction"), FString::Printf(TEXT("Direction must be \"Input\" or \"Output\", not '%s'."), *Direction));
		return false;
	}

	FString GetShaderTypeName(const FOptimusDataType& DataType)
	{
		return DataType.ShaderValueType.IsValid() ? DataType.ShaderValueType->ToString() : FString();
	}

	FString GetDataTypeName(const FOptimusDataTypeHandle& DataType)
	{
		return DataType.IsValid() ? DataType->TypeName.ToString() : FString();
	}

	FString LexUsage(EOptimusDataTypeUsageFlags Usage)
	{
		if (EnumHasAnyFlags(Usage, EOptimusDataTypeUsageFlags::Variable))
		{
			return TEXT("variables");
		}
		if (EnumHasAnyFlags(Usage, EOptimusDataTypeUsageFlags::Resource))
		{
			return TEXT("resources");
		}
		return TEXT("pins");
	}

	/** Finds a data type by type name, display name or HLSL type name, all case-insensitive. */
	FOptimusDataTypeHandle ResolveDataType(const FString& TypeName, EOptimusDataTypeUsageFlags RequiredUsage, const TCHAR* ArgumentName)
	{
		const FOptimusDataTypeRegistry& Registry = FOptimusDataTypeRegistry::Get();
		const FName TypeFName(*TypeName);
		FOptimusDataTypeHandle DataType = Registry.FindType(TypeFName);
		if (!DataType.IsValid())
		{
			for (const FOptimusDataTypeHandle& Candidate : Registry.GetAllTypes())
			{
				if (Candidate->TypeName == TypeFName ||
					Candidate->DisplayName.ToString().Equals(TypeName, ESearchCase::IgnoreCase) ||
					GetShaderTypeName(*Candidate).Equals(TypeName, ESearchCase::IgnoreCase))
				{
					if (EnumHasAnyFlags(Candidate->UsageFlags, RequiredUsage))
					{
						DataType = Candidate;
						break;
					}
					if (!DataType.IsValid())
					{
						DataType = Candidate;
					}
				}
			}
		}

		if (!DataType.IsValid())
		{
			TArray<FString> Names;
			for (const FOptimusDataTypeHandle& Candidate : Registry.GetAllTypes())
			{
				if (EnumHasAnyFlags(Candidate->UsageFlags, RequiredUsage))
				{
					Names.Add(Candidate->TypeName.ToString());
				}
			}
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Unknown data type '%s'. Types usable for %s: %s. See ListDataTypes."),
				*TypeName, *LexUsage(RequiredUsage), *JoinNames(Names)));
			return {};
		}

		if (!EnumHasAnyFlags(DataType->UsageFlags, RequiredUsage))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Data type '%s' cannot be used for %s. See ListDataTypes."),
				*DataType->TypeName.ToString(), *LexUsage(RequiredUsage)));
			return {};
		}

		return DataType;
	}

	TSet<FName> GetKnownDomainNames()
	{
		TSet<FName> DomainNames = UOptimusComponentSource::GetAllExecutionDomains();
		for (const TArray<FName>& Dimensions : UOptimusComputeDataInterface::GetUniqueDomainDimensions())
		{
			DomainNames.Append(Dimensions);
		}
		return DomainNames;
	}

	TArray<FString> ToStringArray(const TSet<FName>& Names)
	{
		TArray<FString> Result;
		for (FName Name : Names)
		{
			Result.Add(Name.ToString());
		}
		Result.Sort();
		return Result;
	}

	/** Formats a data domain in the syntax that ParseDataDomain accepts. */
	FString FormatDataDomain(const FOptimusDataDomain& DataDomain)
	{
		if (const TOptional<FString> Expression = (DataDomain.Type == EOptimusDataDomainType::Expression) ? DataDomain.AsExpression() : TOptional<FString>())
		{
			return FString::Printf(TEXT("'%s'"), *Expression.GetValue().TrimStartAndEnd());
		}
		if (DataDomain.IsSingleton())
		{
			return FString();
		}

		TArray<FString> Dimensions;
		for (FName DimensionName : DataDomain.DimensionNames)
		{
			Dimensions.Add(DimensionName.ToString());
		}
		FString Result = FString::Join(Dimensions, TEXT("."));
		if (DataDomain.Multiplier > 1)
		{
			Result += FString::Printf(TEXT(" x %d"), DataDomain.Multiplier);
		}
		return Result;
	}

	/** Parses "" / "Parameter", "Vertex", "Vertex.Bone", "Vertex x 2" and "'Triangle * 3'". */
	bool ParseDataDomain(const FString& Text, FOptimusDataDomain& OutDataDomain, const TCHAR* ArgumentName)
	{
		FString Domain = Text.TrimStartAndEnd();
		if (Domain.IsEmpty() || Domain.Equals(TEXT("Parameter"), ESearchCase::IgnoreCase))
		{
			OutDataDomain = FOptimusDataDomain();
			return true;
		}

		if (Domain.Len() >= 2 && Domain.StartsWith(TEXT("'")) && Domain.EndsWith(TEXT("'")))
		{
			FString Expression = Domain.Mid(1, Domain.Len() - 2).TrimStartAndEnd();
			if (Expression.IsEmpty())
			{
				RaiseError(ErrorCode::InvalidArgument, ArgumentName, TEXT("The data domain expression is empty."));
				return false;
			}
			OutDataDomain = FOptimusDataDomain(MoveTemp(Expression));
			return true;
		}

		int32 Multiplier = 1;
		FString DimensionsText = Domain;
		FString MultiplierText;
		if (Domain.Split(TEXT(" x "), &DimensionsText, &MultiplierText, ESearchCase::IgnoreCase, ESearchDir::FromEnd))
		{
			MultiplierText.TrimStartAndEndInline();
			if (!MultiplierText.IsNumeric() || FCString::Atoi(*MultiplierText) < 1)
			{
				RaiseError(ErrorCode::InvalidArgument, ArgumentName,
					FString::Printf(TEXT("Invalid multiplier '%s' in data domain '%s'. Expected a positive integer, e.g. \"Vertex x 2\"."),
						*MultiplierText, *Text));
				return false;
			}
			Multiplier = FCString::Atoi(*MultiplierText);
		}

		TArray<FString> DimensionStrings;
		constexpr bool bCullEmpty = false;
		DimensionsText.TrimStartAndEnd().ParseIntoArray(DimensionStrings, TEXT("."), bCullEmpty);

		const TSet<FName> KnownDomainNames = GetKnownDomainNames();
		TArray<FName> DimensionNames;
		for (const FString& DimensionString : DimensionStrings)
		{
			const FName DimensionName(*DimensionString.TrimStartAndEnd());
			if (DimensionName.IsNone() || !KnownDomainNames.Contains(DimensionName))
			{
				RaiseError(ErrorCode::InvalidArgument, ArgumentName,
					FString::Printf(TEXT("Unknown dimension '%s' in data domain '%s'. Known dimensions: %s. Expressions must be quoted, e.g. \"'Vertex * 2'\"."),
						*DimensionString, *Text, *JoinNames(ToStringArray(KnownDomainNames))));
				return false;
			}
			DimensionNames.Add(DimensionName);
		}

		if (Multiplier > 1 && DimensionNames.Num() > 1)
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName,
				FString::Printf(TEXT("A multiplier only applies to a one-dimensional data domain, not '%s'."),
					*Text));
			return false;
		}

		OutDataDomain = FOptimusDataDomain(DimensionNames, Multiplier);
		return true;
	}

	/** Parses an execution domain name, e.g. "Vertex", or a quoted expression, e.g. "'Vertex * 2'". */
	bool ParseExecutionDomain(const FString& Text, FOptimusExecutionDomain& OutExecutionDomain)
	{
		const FString Domain = Text.TrimStartAndEnd();
		if (Domain.Len() >= 2 && Domain.StartsWith(TEXT("'")) && Domain.EndsWith(TEXT("'")))
		{
			const FString Expression = Domain.Mid(1, Domain.Len() - 2).TrimStartAndEnd();
			if (Expression.IsEmpty())
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("ExecutionDomain"), TEXT("The execution domain expression is empty."));
				return false;
			}
			OutExecutionDomain = FOptimusExecutionDomain(Expression);
			return true;
		}

		const TSet<FName> ExecutionDomains = UOptimusComponentSource::GetAllExecutionDomains();
		if (!ExecutionDomains.Contains(FName(*Domain)))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("ExecutionDomain"),
				FString::Printf(TEXT("Unknown execution domain '%s'. Execution domains: %s. Expressions must be quoted, e.g. \"'1'\"."),
				*Text, *JoinNames(ToStringArray(ExecutionDomains))));
			return false;
		}
		OutExecutionDomain = FOptimusExecutionDomain(FName(*Domain));
		return true;
	}

	FString FormatExecutionDomain(const FOptimusExecutionDomain& ExecutionDomain)
	{
		const FString Expression = ExecutionDomain.AsExpression();
		if (Expression.IsEmpty() || UOptimusComponentSource::GetAllExecutionDomains().Contains(FName(*Expression)))
		{
			return Expression;
		}
		return FString::Printf(TEXT("'%s'"), *Expression);
	}

	/** Function graphs, and everything inside them, are read-only: they are edited as sub-graphs and converted. */
	bool ValidateGraphWritable(const UOptimusNodeGraph* Graph)
	{
		if (Graph->IsReadOnly())
		{
			RaiseError(ErrorCode::ReadOnly, TEXT("GraphPath"),
				FString::Printf(TEXT("Graph '%s' is read-only. Functions are built as a sub-graph, then converted with ConvertSubGraphToFunction."),
					*Graph->GetCollectionPath()));
			return false;
		}
		return true;
	}

	bool ValidateHlslName(const FString& Name, const TCHAR* ArgumentName)
	{
		FText Reason;
		if (!FOptimusValidatedName::IsValid(Name, &Reason, nullptr))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Invalid name '%s': %s"), *Name, *Reason.ToString()));
			return false;
		}
		return true;
	}

	void GatherGraphs(const TArray<UOptimusNodeGraph*>& Graphs, TArray<UOptimusNodeGraph*>& OutGraphs)
	{
		for (UOptimusNodeGraph* Graph : Graphs)
		{
			OutGraphs.Add(Graph);
			GatherGraphs(Graph->GetGraphs(), OutGraphs);
		}
	}

	TArray<UOptimusNodeGraph*> GetAllGraphs(const UOptimusDeformer* Deformer)
	{
		TArray<UOptimusNodeGraph*> Graphs;
		GatherGraphs(Deformer->GetGraphs(), Graphs);
		return Graphs;
	}

	UOptimusNodeGraph* ResolveGraph(UOptimusDeformer* Deformer, const FString& GraphPath)
	{
		if (UOptimusNodeGraph* Graph = Deformer->ResolveGraphPath(GraphPath))
		{
			return Graph;
		}

		TArray<FString> GraphPaths;
		for (const UOptimusNodeGraph* Graph : GetAllGraphs(Deformer))
		{
			GraphPaths.Add(Graph->GetCollectionPath());
		}
		
		RaiseError(ErrorCode::NotFound, TEXT("GraphPath"), FString::Printf(TEXT("No graph '%s'. Graphs: %s."), *GraphPath, *JoinNames(GraphPaths)));
		return nullptr;
	}

	UOptimusNode* ResolveNode(UOptimusDeformer* Deformer, const FString& NodePath, const TCHAR* ArgumentName)
	{
		if (UOptimusNode* Node = Deformer->ResolveNodePath(NodePath))
		{
			return Node;
		}

		FString GraphPath;
		FString NodeName;
		if (!NodePath.Split(TEXT("/"), &GraphPath, &NodeName, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName,
				FString::Printf(TEXT("'%s' is not a node path. Node paths are \"<GraphPath>/<NodeName>\", e.g. \"UpdateGraph/MyKernel\"."),
					*NodePath));
			return nullptr;
		}

		const UOptimusNodeGraph* Graph = Deformer->ResolveGraphPath(GraphPath);
		if (!Graph)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No graph '%s' in node path '%s'."), *GraphPath, *NodePath));
			return nullptr;
		}

		TArray<FString> NodeNames;
		for (const UOptimusNode* Node : Graph->GetAllNodes())
		{
			NodeNames.Add(Node->GetName());
		}
		RaiseError(ErrorCode::NotFound, ArgumentName,
			FString::Printf(TEXT("No node '%s' in graph '%s'. Nodes: %s."),
				*NodeName, *GraphPath, *JoinNames(NodeNames)));
		return nullptr;
	}

	UOptimusNodePin* ResolvePin(UOptimusDeformer* Deformer, const FString& PinPath, const TCHAR* ArgumentName)
	{
		if (UOptimusNodePin* Pin = Deformer->ResolvePinPath(PinPath))
		{
			return Pin;
		}

		int32 LastSlashIndex = INDEX_NONE;
		PinPath.FindLastChar(TEXT('/'), LastSlashIndex);
		const int32 DotIndex = PinPath.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromStart, LastSlashIndex + 1);
		if (DotIndex == INDEX_NONE)
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName,
				FString::Printf(TEXT("'%s' is not a pin path. Pin paths are \"<GraphPath>/<NodeName>.<PinName>\", e.g. \"UpdateGraph/MyKernel.Primary.Position\"."),
					*PinPath));
			return nullptr;
		}

		const UOptimusNode* Node = ResolveNode(Deformer, PinPath.Left(DotIndex), ArgumentName);
		if (!Node)
		{
			return nullptr;
		}

		TArray<FString> PinNames;
		constexpr bool bIncludeThisPin = true;
		for (const UOptimusNodePin* Pin : Node->GetPins())
		{
			for (const UOptimusNodePin* SubPin : Pin->GetSubPinsRecursively(bIncludeThisPin))
			{
				PinNames.Add(SubPin->GetUniqueName().ToString());
			}
		}
		RaiseError(ErrorCode::NotFound, ArgumentName,
			FString::Printf(TEXT("No pin '%s' on node '%s'. Pins: %s."), *PinPath.Mid(DotIndex + 1),
				*Node->GetNodePath(), *JoinNames(PinNames)));
		return nullptr;
	}

	UClass* GetCustomKernelClass()
	{
		return FindObject<UClass>(nullptr, CustomKernelClassPath);
	}

	bool IsCustomKernel(const UOptimusNode* Node)
	{
		const UClass* KernelClass = GetCustomKernelClass();
		return KernelClass && Node->IsA(KernelClass);
	}

	UOptimusNode* ResolveKernel(UOptimusDeformer* Deformer, const FString& NodePath)
	{
		UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
		if (Node && !IsCustomKernel(Node))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"),
				FString::Printf(TEXT("Node '%s' is not a custom compute kernel."),
					*NodePath));
			return nullptr;
		}
		return Node;
	}

	UObject* GetObjectPropertyValue(const UObject* Object, FName PropertyName)
	{
		if (const FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(Object->GetClass(), PropertyName))
		{
			return Property->GetObjectPropertyValue_InContainer(Object);
		}
		return nullptr;
	}

	FStructProperty* FindKernelStructProperty(const UOptimusNode* Kernel, FName PropertyName, const UScriptStruct* ExpectedStruct)
	{
		FStructProperty* Property = FindFProperty<FStructProperty>(Kernel->GetClass(), PropertyName);
		return (Property && Property->Struct == ExpectedStruct) ? Property : nullptr;
	}

	template<typename StructType>
	StructType* GetKernelStructValue(UOptimusNode* Kernel, FName PropertyName)
	{
		const FStructProperty* Property = FindKernelStructProperty(Kernel, PropertyName, TBaseStructure<StructType>::Get());
		return Property ? Property->ContainerPtrToValuePtr<StructType>(Kernel) : nullptr;
	}

	/**
	 * Edits a property of an object as the details panel does: kernels, loops and sub-graphs keep their pins and
	 * settings in sync with the change notifications it sends, which also make the edit undoable within the current
	 * transaction. The pre-change notification is sent on creation, the post-change one on destruction, through the
	 * engine's property access notifications.
	 */
	class FScopedPropertyEdit
	{
	public:
		UE_NONCOPYABLE(FScopedPropertyEdit);

		/**
		 * @param Object The object whose property is edited.
		 * @param PropertyChain From the member property of Object down to the edited property.
		 * @param ChangeType How the edited property changes.
		 * @param ElementIndices The index of the edited element in each container of the chain, by container property name.
		 */
		FScopedPropertyEdit(UObject* Object, TArrayView<FProperty* const> PropertyChain, EPropertyChangeType::Type ChangeType, const TMap<FString, int32>& ElementIndices = {})
		{
			check(Object && !PropertyChain.IsEmpty());
			ChangeNotify.ChangeType = ChangeType;
			ChangeNotify.ChangedObject = Object;
			ChangeNotify.NotifyMode = EPropertyAccessChangeNotifyMode::Always;
			ChangeNotify.ElementIndicesMap = ElementIndices;
			for (FProperty* Property : PropertyChain)
			{
				ChangeNotify.ChangedPropertyChain.AddTail(Property);
			}
			ChangeNotify.ChangedPropertyChain.SetActiveMemberPropertyNode(PropertyChain[0]);
			ChangeNotify.ChangedPropertyChain.SetActivePropertyNode(PropertyChain.Last());

			constexpr bool bIdenticalValue = false;
			PropertyAccessUtil::EmitPreChangeNotify(&ChangeNotify, bIdenticalValue);
		}

		~FScopedPropertyEdit()
		{
			constexpr bool bIdenticalValue = false;
			PropertyAccessUtil::EmitPostChangeNotify(&ChangeNotify, bIdenticalValue);
		}

	private:
		FPropertyAccessChangeNotify ChangeNotify;
	};

	FArrayProperty* GetBindingInnerArrayProperty()
	{
		return FindFProperty<FArrayProperty>(FOptimusParameterBindingArray::StaticStruct(), GET_MEMBER_NAME_CHECKED(FOptimusParameterBindingArray, InnerArray));
	}

	FProperty* GetParameterBindingProperty(FName MemberName)
	{
		return FOptimusParameterBinding::StaticStruct()->FindPropertyByName(MemberName);
	}

	/** The name inside binding and group names: editing it is how the details panel reports a rename. */
	FProperty* GetValidatedNameProperty()
	{
		return FOptimusValidatedName::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FOptimusValidatedName, Name));
	}

	/** "Entry" or "Return" for graph and loop terminal nodes, empty for other nodes. */
	FString GetTerminalTypeName(const UOptimusNode* Node)
	{
		if (const FEnumProperty* Property = FindFProperty<FEnumProperty>(Node->GetClass(), TerminalTypePropertyName))
		{
			const int64 Value = Property->GetUnderlyingProperty()->GetSignedIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Node));
			return Property->GetEnum()->GetNameStringByValue(Value);
		}
		return FString();
	}

	bool IsNodeOfClass(const UOptimusNode* Node, const TCHAR* ClassName)
	{
		return Node->GetClass()->GetName() == ClassName;
	}

	int32 FindParameterBinding(const FOptimusParameterBindingArray& Bindings, const FString& Name)
	{
		return Bindings.IndexOfByPredicate([Name = FName(*Name)](const FOptimusParameterBinding& Binding)
		{
			return Binding.Name.Name == Name;
		});
	}

	FDeformerGraphBindingInfo MakeBindingInfo(
		const FOptimusParameterBinding& Binding,
		EOptimusNodePinDirection Direction,
		const FString& Group,
		const UOptimusNodePin* Pin)
	{
		FDeformerGraphBindingInfo Info;
		Info.Name = Binding.Name.Name.ToString();
		Info.Direction = LexPinDirection(Direction);
		Info.DataType = Binding.DataType.TypeName.ToString();
		Info.DataDomain = FormatDataDomain(Binding.DataDomain);
		Info.Group = Group;
		Info.bSupportAtomic = Binding.bSupportAtomicIfCompatibleDataType;
		Info.bSupportRead = Binding.bSupportRead;
		if (Pin)
		{
			Info.PinPath = Pin->GetPinPath();
		}
		return Info;
	}

	UOptimusNodePin* FindNodePin(const UOptimusNode* Node, EOptimusNodePinDirection Direction, FName PinName)
	{
		constexpr bool bRecursive = true;
		for (UOptimusNodePin* Pin : Node->GetPinsByDirection(Direction, bRecursive))
		{
			if (!Pin->IsGroupingPin() && Pin->GetFName() == PinName)
			{
				return Pin;
			}
		}
		return nullptr;
	}

	// Secondary input groups of a kernel. Their struct type is private to OptimusCore, so they are reached through reflection.
	struct FKernelInputGroups
	{
		FArrayProperty* Property = nullptr;
		FStructProperty* NameProperty = nullptr;
		FStructProperty* BindingsProperty = nullptr;
		void* ArrayData = nullptr;

		bool IsValid() const
		{
			return Property && NameProperty && BindingsProperty && ArrayData;
		}

		int32 Num() const
		{
			FScriptArrayHelper Helper(Property, ArrayData);
			return Helper.Num();
		}

		FName GetName(int32 Index) const
		{
			FScriptArrayHelper Helper(Property, ArrayData);
			return NameProperty->ContainerPtrToValuePtr<FOptimusValidatedName>(Helper.GetRawPtr(Index))->Name;
		}

		FOptimusValidatedName& GetValidatedName(int32 Index) const
		{
			FScriptArrayHelper Helper(Property, ArrayData);
			return *NameProperty->ContainerPtrToValuePtr<FOptimusValidatedName>(Helper.GetRawPtr(Index));
		}

		FOptimusParameterBindingArray& GetBindings(int32 Index) const
		{
			FScriptArrayHelper Helper(Property, ArrayData);
			return *BindingsProperty->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(Helper.GetRawPtr(Index));
		}

		int32 Find(const FString& Name) const
		{
			const FName SearchedName(*Name, FNAME_Find);
			for (int32 Index = 0; Index < Num(); ++Index)
			{
				if (GetName(Index) == SearchedName)
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		TArray<FString> GetNames() const
		{
			TArray<FString> Names;
			for (int32 Index = 0; Index < Num(); ++Index)
			{
				Names.Add(GetName(Index).ToString());
			}
			return Names;
		}
	};

	FKernelInputGroups GetKernelInputGroups(UOptimusNode* Kernel)
	{
		FKernelInputGroups Groups;
		Groups.Property = FindFProperty<FArrayProperty>(Kernel->GetClass(), SecondaryInputBindingGroupsPropertyName);
		const FStructProperty* InnerProperty = Groups.Property ? CastField<FStructProperty>(Groups.Property->Inner) : nullptr;
		if (InnerProperty)
		{
			Groups.NameProperty = FindFProperty<FStructProperty>(InnerProperty->Struct, GroupNamePropertyName);
			Groups.BindingsProperty = FindFProperty<FStructProperty>(InnerProperty->Struct, GroupBindingArrayPropertyName);
			Groups.ArrayData = Groups.Property->ContainerPtrToValuePtr<void>(Kernel);
		}
		return Groups;
	}

	// Loop settings, also private to OptimusCore. They are edited on the entry node.
	struct FLoopSettings
	{
		UOptimusNode* EntryNode = nullptr;
		UOptimusNode* ReturnNode = nullptr;
		FStructProperty* Property = nullptr;
		int32* Count = nullptr;
		FProperty* CountProperty = nullptr;
		FStructProperty* BindingsProperty = nullptr;
		FOptimusParameterBindingArray* Bindings = nullptr;
	};

	bool ResolveLoop(UOptimusDeformer* Deformer, const FString& NodePath, FLoopSettings& OutLoop)
	{
		UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
		if (!Node)
		{
			return false;
		}
		if (!IsNodeOfClass(Node, LoopTerminalNodeClassName))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"), FString::Printf(TEXT("Node '%s' is not a loop entry or return node."), *NodePath));
			return false;
		}

		UOptimusNode* Counterpart = Node->GetOwningGraph()->GetNodeCounterpart(Node);
		const bool bIsEntry = GetTerminalTypeName(Node) == TEXT("Entry");
		OutLoop.EntryNode = bIsEntry ? Node : Counterpart;
		OutLoop.ReturnNode = bIsEntry ? Counterpart : Node;

		OutLoop.Property = OutLoop.EntryNode ? FindFProperty<FStructProperty>(OutLoop.EntryNode->GetClass(), LoopInfoPropertyName) : nullptr;
		FIntProperty* CountProperty = OutLoop.Property ? FindFProperty<FIntProperty>(OutLoop.Property->Struct, LoopCountPropertyName) : nullptr;
		FStructProperty* BindingsProperty = OutLoop.Property ? FindFProperty<FStructProperty>(OutLoop.Property->Struct, LoopBindingsPropertyName) : nullptr;
		if (!ensure(OutLoop.ReturnNode && CountProperty && BindingsProperty))
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The loop node layout is not the expected one."));
			return false;
		}

		void* LoopInfo = OutLoop.Property->ContainerPtrToValuePtr<void>(OutLoop.EntryNode);
		OutLoop.Count = CountProperty->ContainerPtrToValuePtr<int32>(LoopInfo);
		OutLoop.CountProperty = CountProperty;
		OutLoop.BindingsProperty = BindingsProperty;
		OutLoop.Bindings = BindingsProperty->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(LoopInfo);
		return true;
	}

	UOptimusNodeSubGraph* ResolveSubGraph(UOptimusDeformer* Deformer, const FString& GraphPath)
	{
		UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
		UOptimusNodeSubGraph* SubGraph = Cast<UOptimusNodeSubGraph>(Graph);
		if (Graph && !SubGraph)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("GraphPath"),
				FString::Printf(TEXT("Graph '%s' is not a function graph or a sub-graph."), *GraphPath));
		}
		return SubGraph;
	}

	/**
	 * Adds an entry to a binding array as the details panel does, so that its owner creates its pins. Returns its index.
	 * @param ArrayChain From the member property of Owner down to the binding array.
	 * @param ElementIndices The index of the binding array in each container of ArrayChain, e.g. the group of a kernel binding.
	 */
	int32 AddParameterBinding(
		UObject* Owner,
		TArray<FProperty*> ArrayChain,
		TMap<FString, int32> ElementIndices,
		FOptimusParameterBindingArray& Bindings,
		FName Name,
		const FOptimusDataTypeHandle& DataType,
		const FOptimusDataDomain& DataDomain)
	{
		FArrayProperty* InnerArrayProperty = GetBindingInnerArrayProperty();
		ArrayChain.Add(InnerArrayProperty);
		const int32 Index = Bindings.Num();
		ElementIndices.Add(InnerArrayProperty->GetName(), Index);

		// Adding creates a pin with default settings, setting the entry then updates its name, type and data domain.
		{
			FScopedPropertyEdit Edit(Owner, ArrayChain, EPropertyChangeType::ArrayAdd, ElementIndices);
			Bindings.InnerArray.AddDefaulted();
		}
		FScopedPropertyEdit Edit(Owner, ArrayChain, EPropertyChangeType::ValueSet, ElementIndices);
		FOptimusParameterBinding& Binding = Bindings.InnerArray[Index];
		Binding.Name.Name = Name;
		Binding.DataType = FOptimusDataTypeRef(DataType);
		Binding.DataDomain = DataDomain;
		return Index;
	}

	/** Removes an entry of a binding array as the details panel does, so that its owner removes its pins. */
	void RemoveParameterBinding(
		UObject* Owner,
		TArray<FProperty*> ArrayChain,
		TMap<FString, int32> ElementIndices,
		FOptimusParameterBindingArray& Bindings,
		int32 Index)
	{
		FArrayProperty* InnerArrayProperty = GetBindingInnerArrayProperty();
		ArrayChain.Add(InnerArrayProperty);
		ElementIndices.Add(InnerArrayProperty->GetName(), Index);
		FScopedPropertyEdit Edit(Owner, ArrayChain, EPropertyChangeType::ArrayRemove, ElementIndices);
		Bindings.InnerArray.RemoveAt(Index);
	}

	/** Index of a secondary input group of a kernel. */
	int32 ResolveKernelInputGroup(const FKernelInputGroups& Groups, const FString& NodePath, const FString& GroupName, const TCHAR* ArgumentName)
	{
		const int32 GroupIndex = Groups.IsValid() ? Groups.Find(GroupName) : INDEX_NONE;
		if (GroupIndex == INDEX_NONE)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Kernel '%s' has no input group '%s'. Groups: %s."),
				*NodePath, *GroupName, *JoinNames(Groups.IsValid() ? Groups.GetNames() : TArray<FString>())));
		}
		return GroupIndex;
	}

	/** A binding of a kernel, a loop or a sub-graph signature, with the object and the array that hold it. */
	struct FParameterBindingRef
	{
		UObject* Owner = nullptr;
		/** From the member property of Owner down to the binding array, and the index of the array in each container on the way. */
		TArray<FProperty*> ArrayChain;
		TMap<FString, int32> ElementIndices;
		FOptimusParameterBindingArray* Bindings = nullptr;
		int32 Index = INDEX_NONE;
		UOptimusNodePin* Pin = nullptr;
		const UOptimusNodeGraph* Graph = nullptr;
		/** Kernel outputs, sub-graph outputs and loop bindings hold a value per element. */
		bool bNeedsDataDomain = false;
	};

	/** Finds the binding a pin stands for, on a kernel, a loop node, a sub-graph entry or return node, or a node running a sub-graph. */
	bool ResolveParameterBinding(UOptimusDeformer* Deformer, const FString& PinPath, FParameterBindingRef& OutBinding)
	{
		UOptimusNodePin* Pin = ResolvePin(Deformer, PinPath, TEXT("PinPath"));
		if (!Pin)
		{
			return false;
		}
		UOptimusNode* Node = Pin->GetOwningNode();
		const UOptimusNodePin* ParentPin = Pin->GetParentPin();
		const bool bIsInput = Pin->GetDirection() == EOptimusNodePinDirection::Input;
		OutBinding.Pin = Pin;

		// A value sub-pin (e.g. X of a vector) is not a binding, even if a binding has its name.
		if (!ParentPin || ParentPin->IsGroupingPin())
		{
			if (IsCustomKernel(Node))
			{
				// Primary inputs are under the first pin of the kernel, secondary inputs under the pin of their group.
				const UOptimusNodePin* PrimaryGroupPin = Node->GetPins().IsEmpty() ? nullptr : Node->GetPins()[0];
				FStructProperty* ArrayProperty = nullptr;
				if (!bIsInput && !ParentPin)
				{
					ArrayProperty = FindKernelStructProperty(Node, OutputBindingArrayPropertyName, FOptimusParameterBindingArray::StaticStruct());
				}
				else if (bIsInput && ParentPin && ParentPin == PrimaryGroupPin)
				{
					ArrayProperty = FindKernelStructProperty(Node, InputBindingArrayPropertyName, FOptimusParameterBindingArray::StaticStruct());
				}
				else if (bIsInput && ParentPin)
				{
					const FKernelInputGroups Groups = GetKernelInputGroups(Node);
					const int32 GroupIndex = Groups.IsValid() ? Groups.Find(ParentPin->GetName()) : INDEX_NONE;
					if (GroupIndex != INDEX_NONE)
					{
						OutBinding.ArrayChain = {Groups.Property, Groups.BindingsProperty};
						OutBinding.ElementIndices.Add(Groups.Property->GetName(), GroupIndex);
						OutBinding.Bindings = &Groups.GetBindings(GroupIndex);
					}
				}
				if (ArrayProperty)
				{
					OutBinding.ArrayChain = {ArrayProperty};
					OutBinding.Bindings = ArrayProperty->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(Node);
				}
				OutBinding.Owner = Node;
				OutBinding.Graph = Node->GetOwningGraph();
				OutBinding.bNeedsDataDomain = !bIsInput;
			}
			else if (IsNodeOfClass(Node, LoopTerminalNodeClassName))
			{
				FLoopSettings Loop;
				if (!ResolveLoop(Deformer, Node->GetNodePath(), Loop))
				{
					return false;
				}
				OutBinding.Owner = Loop.EntryNode;
				OutBinding.ArrayChain = {Loop.Property, Loop.BindingsProperty};
				OutBinding.Bindings = Loop.Bindings;
				OutBinding.Graph = Loop.EntryNode->GetOwningGraph();
				OutBinding.bNeedsDataDomain = true;
			}
			else
			{
				UOptimusNodeSubGraph* SubGraph = nullptr;
				bool bIsSignatureInput = bIsInput;
				if (IsNodeOfClass(Node, GraphTerminalNodeClassName))
				{
					// The entry node outputs the inputs of the sub-graph, the return node takes its outputs.
					SubGraph = Cast<UOptimusNodeSubGraph>(Node->GetOwningGraph());
					bIsSignatureInput = !bIsInput;
				}
				else if (const IOptimusNodeSubGraphReferencer* Referencer = Cast<IOptimusNodeSubGraphReferencer>(Node))
				{
					SubGraph = Referencer->GetReferencedSubGraph();
				}
				FStructProperty* ArrayProperty = SubGraph ? FindFProperty<FStructProperty>(UOptimusNodeSubGraph::StaticClass(),
					bIsSignatureInput ? UOptimusNodeSubGraph::InputBindingsPropertyName : UOptimusNodeSubGraph::OutputBindingsPropertyName) : nullptr;
				if (ArrayProperty)
				{
					OutBinding.Owner = SubGraph;
					OutBinding.ArrayChain = {ArrayProperty};
					OutBinding.Bindings = bIsSignatureInput ? &SubGraph->InputBindings : &SubGraph->OutputBindings;
					OutBinding.Graph = SubGraph;
					OutBinding.bNeedsDataDomain = !bIsSignatureInput;
				}
			}
		}

		OutBinding.Index = OutBinding.Bindings ? FindParameterBinding(*OutBinding.Bindings, Pin->GetName()) : INDEX_NONE;
		if (OutBinding.Index == INDEX_NONE)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("PinPath"), FString::Printf(TEXT("Pin '%s' is not the pin of a kernel, loop or sub-graph binding. ")
				TEXT("See the PinPath of the bindings in GetKernelInfo, GetLoopInfo and GetGraphInfo."), *PinPath));
			return false;
		}
		return true;
	}

	/**
	 * Edits a binding the way the details panel does: its owner then renames, retypes or re-domains the pins of the
	 * binding in place, which keeps their links where they remain valid.
	 * @param EditedProperty From the binding's property down to the edited one, e.g. its name and the name inside it.
	 */
	void EditParameterBinding(const FParameterBindingRef& Binding, TArrayView<FProperty* const> EditedProperty, TFunctionRef<void(FOptimusParameterBinding&)> Edit)
	{
		FArrayProperty* InnerArrayProperty = GetBindingInnerArrayProperty();
		TArray<FProperty*> PropertyChain = Binding.ArrayChain;
		PropertyChain.Add(InnerArrayProperty);
		PropertyChain.Append(EditedProperty.GetData(), EditedProperty.Num());
		TMap<FString, int32> ElementIndices = Binding.ElementIndices;
		ElementIndices.Add(InnerArrayProperty->GetName(), Binding.Index);

		FScopedPropertyEdit ScopedEdit(Binding.Owner, PropertyChain, EPropertyChangeType::ValueSet, ElementIndices);
		Edit((*Binding.Bindings)[Binding.Index]);
	}

	UOptimusFunctionNodeGraph* ResolveFunctionGraph(UOptimusDeformer* Deformer, const FString& GraphPath)
	{
		UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
		UOptimusFunctionNodeGraph* FunctionGraph = Cast<UOptimusFunctionNodeGraph>(Graph);
		if (Graph && !FunctionGraph)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("GraphPath"), FString::Printf(TEXT("Graph '%s' is not a function graph."), *GraphPath));
		}
		return FunctionGraph;
	}

	UOptimusNode* FindTerminalNode(const UOptimusNodeGraph* Graph, const TCHAR* TerminalType)
	{
		for (UOptimusNode* Node : Graph->GetAllNodes())
		{
			if (IsNodeOfClass(Node, GraphTerminalNodeClassName) && GetTerminalTypeName(Node) == TerminalType)
			{
				return Node;
			}
		}
		return nullptr;
	}

	UOptimusComputeDataInterface* GetDataInterfaceData(const UOptimusNode* Node)
	{
		return Cast<UOptimusComputeDataInterface>(GetObjectPropertyValue(Node, DataInterfaceDataPropertyName));
	}

	bool IsDataInterfaceSetting(const FProperty* Property)
	{
		return Property->HasAnyPropertyFlags(CPF_Edit) && !Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated | CPF_EditConst);
	}

	TArray<FDeformerGraphSettingInfo> GetDataInterfaceSettings(const UOptimusComputeDataInterface* DataInterface)
	{
		TArray<FDeformerGraphSettingInfo> Settings;
		const UObject* Defaults = DataInterface->GetClass()->GetDefaultObject();
		for (TFieldIterator<FProperty> It(DataInterface->GetClass()); It; ++It)
		{
			if (!IsDataInterfaceSetting(*It))
			{
				continue;
			}
			FDeformerGraphSettingInfo& Info = Settings.AddDefaulted_GetRef();
			Info.Name = It->GetName();
			Info.DisplayName = It->GetDisplayNameText().ToString();
			Info.Type = It->GetCPPType();
			It->ExportTextItem_InContainer(Info.Value, DataInterface, nullptr, nullptr, PPF_None);
			Info.bIsModified = !It->Identical_InContainer(DataInterface, Defaults);
		}
		return Settings;
	}

	FString GetNodeTypeId(const UOptimusNode* Node)
	{
		const UClass* NodeClass = Node->GetClass();
		const FString NodeClassName = NodeClass->GetName();

		if (const IOptimusValueProvider* ValueProvider = Cast<IOptimusValueProvider>(Node))
		{
			const FOptimusValueIdentifier ValueIdentifier = ValueProvider->GetValueIdentifier();
			if (ValueIdentifier.Type == EOptimusValueType::Variable)
			{
				return TEXT("Variable/") + ValueIdentifier.Name.ToString();
			}
			if (ValueIdentifier.Type == EOptimusValueType::Constant)
			{
				return TEXT("Constant/") + ValueProvider->GetValueDataType().TypeName.ToString();
			}
		}

		if (NodeClassName == ComponentSourceNodeClassName)
		{
			if (const IOptimusComponentBindingProvider* BindingProvider = Cast<IOptimusComponentBindingProvider>(Node))
			{
				if (const UOptimusComponentSourceBinding* Binding = BindingProvider->GetComponentBinding({}))
				{
					return TEXT("ComponentBinding/") + Binding->BindingName.ToString();
				}
			}
		}

		if (const UClass* DataInterfaceClass = Cast<UClass>(GetObjectPropertyValue(Node, DataInterfaceClassPropertyName)))
		{
			return TEXT("DataInterface/") + DataInterfaceClass->GetName();
		}

		if (const UOptimusResourceDescription* Resource = Cast<UOptimusResourceDescription>(GetObjectPropertyValue(Node, ResourceDescPropertyName)))
		{
			const TCHAR* Kind = TEXT("Resource");
			if (NodeClassName == GetResourceNodeClassName)
			{
				Kind = TEXT("ResourceGet");
			}
			else if (NodeClassName == SetResourceNodeClassName)
			{
				Kind = TEXT("ResourceSet");
			}
			return FString::Printf(TEXT("%s/%s"), Kind, *Resource->ResourceName.ToString());
		}

		if (NodeClassName == FunctionReferenceNodeClassName)
		{
			// GetNodeGraphToShow only returns an existing graph, it is not const for other providers.
			if (IOptimusNodeGraphProvider* GraphProvider = Cast<IOptimusNodeGraphProvider>(const_cast<UOptimusNode*>(Node)))
			{
				if (const UOptimusNodeGraph* FunctionGraph = GraphProvider->GetNodeGraphToShow())
				{
					const bool bIsLocal = FunctionGraph->GetOutermost() == Node->GetOutermost();
					return TEXT("Function/") + (bIsLocal ? FunctionGraph->GetName() : FunctionGraph->GetPathName());
				}
			}
		}

		if (NodeClassName == SubGraphReferenceNodeClassName)
		{
			if (const IOptimusNodeSubGraphReferencer* Referencer = Cast<IOptimusNodeSubGraphReferencer>(Node))
			{
				if (const UOptimusNodeSubGraph* SubGraph = Referencer->GetReferencedSubGraph())
				{
					return TEXT("SubGraph/") + SubGraph->GetName();
				}
			}
		}

		if (NodeClassName == GraphTerminalNodeClassName)
		{
			return TEXT("GraphTerminal/") + GetTerminalTypeName(Node);
		}

		if (NodeClassName == LoopTerminalNodeClassName)
		{
			return TEXT("LoopTerminal/") + GetTerminalTypeName(Node);
		}

		return TEXT("Node/") + NodeClassName;
	}

	FDeformerGraphPinInfo MakePinInfo(const UOptimusNodePin* Pin)
	{
		FDeformerGraphPinInfo Info;
		Info.Path = Pin->GetPinPath();
		Info.Name = Pin->GetUniqueName().ToString();
		Info.DisplayName = Pin->GetDisplayName().ToString();
		Info.Direction = LexPinDirection(Pin->GetDirection());
		Info.bIsGroup = Pin->IsGroupingPin();
		if (!Info.bIsGroup)
		{
			Info.DataType = GetDataTypeName(Pin->GetDataType());
			Info.DataDomain = FormatDataDomain(Pin->GetDataDomain());
			Info.bHasValue = Pin->GetPropertyFromPin() != nullptr;
			if (Info.bHasValue)
			{
				Info.Value = Pin->GetValueAsString();
			}
		}
		for (const UOptimusNodePin* LinkedPin : Pin->GetConnectedPins())
		{
			Info.LinkedPinPaths.Add(LinkedPin->GetPinPath());
		}
		return Info;
	}

	FDeformerGraphNodeInfo MakeNodeInfo(const UOptimusNode* Node)
	{
		FDeformerGraphNodeInfo Info;
		Info.Path = Node->GetNodePath();
		Info.Name = Node->GetName();
		Info.DisplayName = Node->GetDisplayName().ToString();
		Info.NodeType = GetNodeTypeId(Node);
		Info.Category = Node->GetNodeCategory().ToString();
		Info.Position = Node->GetGraphPosition();
		Info.bIsKernel = IsCustomKernel(Node);
		if (const UOptimusNode_Comment* Comment = Cast<UOptimusNode_Comment>(Node))
		{
			Info.bIsComment = true;
			// GetComment is not const, but only returns the member.
			UOptimusNode_Comment* MutableComment = const_cast<UOptimusNode_Comment*>(Comment);
			Info.Comment = MutableComment->GetComment();
			Info.CommentSize = FVector2D(MutableComment->GetSize());
			Info.CommentColor = Comment->CommentColor;
		}
		if (const IOptimusNodeSubGraphReferencer* Referencer = Cast<IOptimusNodeSubGraphReferencer>(Node))
		{
			if (const UOptimusNodeSubGraph* SubGraph = Referencer->GetReferencedSubGraph())
			{
				Info.SubGraphPath = SubGraph->GetCollectionPath();
			}
		}
		if (IsNodeOfClass(Node, LoopTerminalNodeClassName))
		{
			if (const UOptimusNode* Counterpart = Node->GetOwningGraph()->GetNodeCounterpart(Node))
			{
				Info.PairedNodePath = Counterpart->GetNodePath();
			}
		}
		if (const UOptimusComputeDataInterface* DataInterface = GetDataInterfaceData(Node))
		{
			Info.Settings = GetDataInterfaceSettings(DataInterface);
		}

		// Sub-pins of values (e.g. the X, Y, Z of a vector) are left out: the value of their parent covers them.
		for (const UOptimusNodePin* Pin : Node->GetPins())
		{
			Info.Pins.Add(MakePinInfo(Pin));
			if (Pin->IsGroupingPin())
			{
				for (const UOptimusNodePin* SubPin : Pin->GetSubPins())
				{
					Info.Pins.Add(MakePinInfo(SubPin));
				}
			}
		}
		return Info;
	}

	FDeformerGraphGraphSummary MakeGraphSummary(const UOptimusNodeGraph* Graph)
	{
		FDeformerGraphGraphSummary Summary;
		Summary.Path = Graph->GetCollectionPath();
		Summary.Name = Graph->GetName();
		Summary.GraphType = LexGraphType(Graph->GetGraphType());
		Summary.NumNodes = Graph->GetAllNodes().Num();
		return Summary;
	}

	UFactory* CreateDeformerFactory()
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if (It->IsChildOf<UFactory>() && !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
			{
				const UFactory* Factory = It->GetDefaultObject<UFactory>();
				if (Factory->CanCreateNew() && Factory->GetSupportedClass() == UOptimusDeformer::StaticClass())
				{
					return NewObject<UFactory>(GetTransientPackage(), *It);
				}
			}
		}
		return nullptr;
	}

	FDeformerGraphDiagnostic MakeDiagnostic(const FOptimusCompilerDiagnostic& CompilerDiagnostic)
	{
		FDeformerGraphDiagnostic Diagnostic;
		Diagnostic.Level = LexDiagnosticLevel(CompilerDiagnostic.Level);
		Diagnostic.Message = CompilerDiagnostic.Message.ToString();
		Diagnostic.Line = CompilerDiagnostic.Line;
		Diagnostic.Column = CompilerDiagnostic.ColumnStart;

		// Diagnostics can be about a pin or a sub-object of a node, so look for the node among the outers.
		for (const UObject* Object = CompilerDiagnostic.Object.Get(); Object; Object = Object->GetOuter())
		{
			if (const UOptimusNode* Node = Cast<UOptimusNode>(Object))
			{
				Diagnostic.NodePath = Node->GetNodePath();
				break;
			}
		}
		return Diagnostic;
	}

	bool IsCompilingShaders(const UOptimusDeformer* Deformer)
	{
		bool bIsCompiling = false;
		ForEachObjectWithOuter(Deformer, [&bIsCompiling](UObject* Object)
		{
			if (const UComputeGraph* ComputeGraph = Cast<UComputeGraph>(Object))
			{
				bIsCompiling |= ComputeGraph->HasKernelResourcesPendingShaderCompilation();
			}
		}, EGetObjectsFlags::None);
		return bIsCompiling;
	}
	/** Loads an asset from a package path ("/Game/X/Name") or an object path ("/Game/X/Name.Name"), if the user can see it. */
	template<typename AssetType>
	AssetType* LoadVisibleAsset(const FString& Path, const TCHAR* ArgumentName)
	{
		AssetType* Asset = AssetScriptingUtils::LoadAccessibleObject<AssetType>(Path);
		if (!Asset)
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No %s asset at '%s'."), *AssetType::StaticClass()->GetName(), *Path));
		}
		return Asset;
	}

	/**
	 * Checks that the deformer may reference an asset, under the rules the editor's asset pickers follow (e.g. UEFN
	 * forbidding free content to reference paid content). A sub-object, such as a function graph, is checked as its asset.
	 */
	bool ValidateReference(const UOptimusDeformer* Deformer, const UObject* Object, const TCHAR* ArgumentName)
	{
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(Object);
		if (!Asset || Asset->GetPackage() == Deformer->GetPackage())
		{
			return true;
		}
		FText Reason;
		if (!AssetScriptingUtils::PassesAssetReferenceFilter(Deformer, FAssetData(Asset), &Reason))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Cannot reference '%s': %s"),
				*AssetScriptingUtils::ConvertToVirtualPath(*Asset), *Reason.ToString()));
			return false;
		}
		return true;
	}

	/** ValidateReference for each object a property value references, in nested structs and arrays too. */
	bool ValidateValueReferences(const UOptimusDeformer* Deformer, const FProperty* Property, const void* Value, const TCHAR* ArgumentName)
	{
		FText Reason;
		FAssetData RefusedAsset;
		if (Property && !AssetScriptingUtils::PassesAssetReferenceFilter(Deformer, *Property, Value, &Reason, &RefusedAsset))
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Cannot reference '%s': %s"),
				*AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString()), *Reason.ToString()));
			return false;
		}
		return true;
	}

	const UOptimusComponentSource* ResolveComponentSource(const FString& ComponentSource)
	{
		TArray<FString> SourceNames;
		for (const UOptimusComponentSource* Candidate : UOptimusComponentSource::GetAllSources())
		{
			const FString& SourceName = SourceNames.Add_GetRef(Candidate->GetClass()->GetName());
			if (SourceName.Equals(ComponentSource, ESearchCase::IgnoreCase) ||
				Candidate->GetDisplayName().ToString().Equals(ComponentSource, ESearchCase::IgnoreCase))
			{
				return Candidate;
			}
		}
		RaiseError(ErrorCode::NotFound, TEXT("ComponentSource"), FString::Printf(TEXT("Unknown component source '%s'. Sources: %s."),
			*ComponentSource, *JoinNames(SourceNames)));
		return nullptr;
	}

	UOptimusVariableDescription* ResolveVariable(UOptimusDeformer* Deformer, const FString& VariableName)
	{
		UOptimusVariableDescription* Variable = Deformer->ResolveVariable(FName(*VariableName));
		if (!Variable)
		{
			TArray<FString> Names;
			for (const UOptimusVariableDescription* Candidate : Deformer->GetVariables())
			{
				Names.Add(Candidate->VariableName.ToString());
			}
			RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("No variable '%s'. Variables: %s."),
				*VariableName, *JoinNames(Names)));
		}
		return Variable;
	}

	UOptimusResourceDescription* ResolveResource(UOptimusDeformer* Deformer, const FString& ResourceName)
	{
		UOptimusResourceDescription* Resource = Deformer->ResolveResource(FName(*ResourceName));
		if (!Resource)
		{
			TArray<FString> Names;
			for (const UOptimusResourceDescription* Candidate : Deformer->GetResources())
			{
				Names.Add(Candidate->ResourceName.ToString());
			}
			RaiseError(ErrorCode::NotFound, TEXT("ResourceName"), FString::Printf(TEXT("No resource '%s'. Resources: %s."),
				*ResourceName, *JoinNames(Names)));
		}
		return Resource;
	}

	UOptimusComponentSourceBinding* ResolveComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName)
	{
		UOptimusComponentSourceBinding* Binding = Deformer->ResolveComponentBinding(FName(*BindingName));
		if (!Binding)
		{
			TArray<FString> Names;
			for (const UOptimusComponentSourceBinding* Candidate : Deformer->GetComponentBindings())
			{
				Names.Add(Candidate->BindingName.ToString());
			}
			RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("No component binding '%s'. Bindings: %s."),
				*BindingName, *JoinNames(Names)));
		}
		return Binding;
	}

	UOptimusNode_Comment* ResolveComment(UOptimusDeformer* Deformer, const FString& NodePath)
	{
		UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
		UOptimusNode_Comment* Comment = Cast<UOptimusNode_Comment>(Node);
		if (Node && !Comment)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"), FString::Printf(TEXT("Node '%s' is not a comment."), *NodePath));
		}
		return Comment;
	}

	/** Sets a top-level property of a kernel node the way the details panel does, so that the node updates its pins. */
	template<typename ValueType>
	bool SetKernelProperty(UOptimusNode* Kernel, FName PropertyName, const ValueType& Value)
	{
		FStructProperty* Property = FindKernelStructProperty(Kernel, PropertyName, TBaseStructure<ValueType>::Get());
		if (!ensure(Property))
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
			return false;
		}

		FScopedPropertyEdit Edit(Kernel, {Property}, EPropertyChangeType::ValueSet);
		*Property->ContainerPtrToValuePtr<ValueType>(Kernel) = Value;
		return true;
	}
}


void UDeformerGraphScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UDeformerGraphScriptingSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* UDeformerGraphScriptingSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UDeformerGraphScriptingSubsystem>() : nullptr;
}

UOptimusDeformer* UDeformerGraphScriptingSubsystem::CreateDeformer(const FString& AssetPath)
{
	using namespace UE::OptimusScripting::Private;

	// Accept content browser virtual paths, such as the "/All/..." paths shown to UEFN users.
	FString InternalPath;
	FText Reason;
	const AssetScriptingUtils::ENewAssetPath PathCheck = AssetScriptingUtils::ResolveNewAssetPath(AssetPath, InternalPath, &Reason);
	const FString PackagePath = FPackageName::GetLongPackagePath(InternalPath);
	switch (PathCheck)
	{
	case AssetScriptingUtils::ENewAssetPath::Invalid:
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Invalid asset path '%s': %s"), *AssetPath, *Reason.ToString()));
		return nullptr;
	case AssetScriptingUtils::ENewAssetPath::AlreadyExists:
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("An asset already exists at '%s'."), *AssetPath));
		return nullptr;
	case AssetScriptingUtils::ENewAssetPath::ReadOnly:
		RaiseError(ErrorCode::ReadOnly, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is read-only."), *PackagePath));
		return nullptr;
	case AssetScriptingUtils::ENewAssetPath::NotVisible:
		RaiseError(ErrorCode::NotFound, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is not accessible."), *PackagePath));
		return nullptr;
	case AssetScriptingUtils::ENewAssetPath::PathNotAllowed:
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Asset path '%s' is not allowed in this editor."), *AssetPath));
		return nullptr;
	default:
		break;
	}

	IAssetTools& AssetTools = IAssetTools::Get();

	UFactory* Factory = CreateDeformerFactory();
	if (!Factory)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("AssetPath"), TEXT("No factory creates deformer graphs. Is the Deformer Graph editor module loaded?"));
		return nullptr;
	}

	UOptimusDeformer* Deformer = Cast<UOptimusDeformer>(AssetTools.CreateAsset(
		FPackageName::GetLongPackageAssetName(InternalPath), PackagePath, UOptimusDeformer::StaticClass(), Factory));
	if (!Deformer)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("AssetPath"), FString::Printf(TEXT("Failed to create a deformer graph at '%s'."), *AssetPath));
	}
	return Deformer;
}


FDeformerGraphInfo UDeformerGraphScriptingSubsystem::GetDeformerInfo(UOptimusDeformer* Deformer)
{
	using namespace UE::OptimusScripting::Private;

	FDeformerGraphInfo Info;
	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return Info;
	}

	Info.AssetPath = AssetScriptingUtils::ConvertToVirtualPath(*Deformer); //-V522
	Info.Status = LexDeformerStatus(Deformer->GetStatus());
	if (const USkeletalMesh* PreviewMesh = Deformer->GetPreviewMesh())
	{
		Info.PreviewMesh = AssetScriptingUtils::ConvertToVirtualPath(*PreviewMesh);
	}

	for (const UOptimusNodeGraph* Graph : GetAllGraphs(Deformer))
	{
		Info.Graphs.Add(MakeGraphSummary(Graph));
	}

	for (const UOptimusVariableDescription* Variable : Deformer->GetVariables())
	{
		FDeformerGraphVariableInfo& VariableInfo = Info.Variables.AddDefaulted_GetRef();
		VariableInfo.Name = Variable->VariableName.ToString();
		VariableInfo.DataType = Variable->DataType.TypeName.ToString();
		VariableInfo.DefaultValue = Variable->DefaultValueStruct.GetValueAsString();
	}

	for (const UOptimusResourceDescription* Resource : Deformer->GetResources())
	{
		FDeformerGraphResourceInfo& ResourceInfo = Info.Resources.AddDefaulted_GetRef();
		ResourceInfo.Name = Resource->ResourceName.ToString();
		ResourceInfo.DataType = Resource->DataType.TypeName.ToString();
		ResourceInfo.DataDomain = FormatDataDomain(Resource->DataDomain);
		if (const UOptimusComponentSourceBinding* Binding = Resource->ComponentBinding.Get())
		{
			ResourceInfo.ComponentBinding = Binding->BindingName.ToString();
		}
	}

	for (const UOptimusComponentSourceBinding* Binding : Deformer->GetComponentBindings())
	{
		FDeformerGraphComponentBindingInfo& BindingInfo = Info.ComponentBindings.AddDefaulted_GetRef();
		BindingInfo.Name = Binding->BindingName.ToString();
		BindingInfo.bIsPrimary = Binding->IsPrimaryBinding();
		if (const UOptimusComponentSource* Source = Binding->GetComponentSource())
		{
			BindingInfo.ComponentSource = Source->GetClass()->GetName();
		}
	}

	return Info;
}


TArray<FDeformerGraphNodeTypeInfo> UDeformerGraphScriptingSubsystem::ListNodeTypes(UOptimusDeformer* Deformer, const FString& Filter)
{
	using namespace UE::OptimusScripting::Private;

	TArray<FDeformerGraphNodeTypeInfo> NodeTypes;
	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return NodeTypes;
	}

	auto AddNodeType = [&NodeTypes, &Filter](FString NodeType, FString DisplayName, FString Category)
	{
		if (Filter.IsEmpty() ||
			NodeType.Contains(Filter, ESearchCase::IgnoreCase) ||
			DisplayName.Contains(Filter, ESearchCase::IgnoreCase) ||
			Category.Contains(Filter, ESearchCase::IgnoreCase))
		{
			FDeformerGraphNodeTypeInfo& Info = NodeTypes.AddDefaulted_GetRef();
			Info.NodeType = MoveTemp(NodeType);
			Info.DisplayName = MoveTemp(DisplayName);
			Info.Category = MoveTemp(Category);
		}
	};

	for (UClass* NodeClass : UOptimusNode::GetAllNodeClasses())
	{
		// Constant nodes use one generated class per type, which the Constant entries below cover.
		const UOptimusNode* Node = Cast<UOptimusNode>(NodeClass->GetDefaultObject());
		if (Node && !Cast<IOptimusValueProvider>(Node))
		{
			AddNodeType(TEXT("Node/") + NodeClass->GetName(), Node->GetDisplayName().ToString(), Node->GetNodeCategory().ToString());
		}
	}

	for (const TSubclassOf<UOptimusComputeDataInterface>& DataInterfaceClass : UOptimusComputeDataInterface::GetAllComputeDataInterfaceClasses())
	{
		const UOptimusComputeDataInterface* DataInterface = DataInterfaceClass->GetDefaultObject<UOptimusComputeDataInterface>();
		AddNodeType(TEXT("DataInterface/") + DataInterfaceClass->GetName(), DataInterface->GetDisplayName(), DataInterface->GetCategory().ToString());
	}

	for (const FOptimusDataTypeHandle& DataType : FOptimusDataTypeRegistry::Get().GetAllTypes())
	{
		// Same filter as the graph editor node palette.
		if (DataType->CanCreateProperty() &&
			EnumHasAnyFlags(DataType->UsageFlags, EOptimusDataTypeUsageFlags::Resource | EOptimusDataTypeUsageFlags::Variable | EOptimusDataTypeUsageFlags::Property))
		{
			AddNodeType(TEXT("Constant/") + DataType->TypeName.ToString(), DataType->DisplayName.ToString() + TEXT(" Constant"), UOptimusNode::CategoryName::Values.ToString());
		}
	}

	for (const UOptimusVariableDescription* Variable : Deformer->GetVariables())
	{
		AddNodeType(TEXT("Variable/") + Variable->VariableName.ToString(), Variable->VariableName.ToString(), UOptimusNode::CategoryName::Variables.ToString());
	}

	const FString ResourceCategory = UOptimusNode::CategoryName::Resources.ToString();
	for (const UOptimusResourceDescription* Resource : Deformer->GetResources())
	{
		const FString ResourceName = Resource->ResourceName.ToString();
		AddNodeType(TEXT("Resource/") + ResourceName, ResourceName, FString(ResourceCategory));
		AddNodeType(TEXT("ResourceGet/") + ResourceName, TEXT("Get ") + ResourceName, FString(ResourceCategory));
		AddNodeType(TEXT("ResourceSet/") + ResourceName, TEXT("Set ") + ResourceName, FString(ResourceCategory));
	}

	for (const UOptimusComponentSourceBinding* Binding : Deformer->GetComponentBindings())
	{
		AddNodeType(TEXT("ComponentBinding/") + Binding->BindingName.ToString(), Binding->BindingName.ToString(), UOptimusNode::CategoryName::DataInterfaces.ToString());
	}

	for (const UOptimusFunctionNodeGraph* FunctionGraph : Deformer->GetFunctionGraphs())
	{
		AddNodeType(TEXT("Function/") + FunctionGraph->GetName(), FunctionGraph->GetName(), FunctionGraph->Category.ToString());
	}

	AddNodeType(TEXT("SubGraph/") + UOptimusNodeGraph::DefaultSubGraphName.ToString(), TEXT("Sub-graph"), FString());
	AddNodeType(TEXT("LoopTerminal/Entry"), TEXT("Loop"), FString());

	// Same source as the graph editor palette: deformers list their public functions in an asset registry tag.
	TArray<FAssetData> DeformerAssets;
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByClass(UOptimusDeformer::StaticClass()->GetClassPathName(), DeformerAssets);
	const IAssetTools& AssetTools = IAssetTools::Get();
	for (const FAssetData& AssetData : DeformerAssets)
	{
		const FString PublicFunctions = AssetData.GetTagValueRef<FString>(UOptimusDeformer::PublicFunctionsWithGuidAssetTagName);
		if (PublicFunctions.IsEmpty() || AssetData.PackageName == Deformer->GetOutermost()->GetFName() || !AssetTools.IsAssetVisible(AssetData))
		{
			continue;
		}

		FOptimusFunctionNodeGraphHeaderWithGuidArray Headers;
		FOptimusFunctionNodeGraphHeaderWithGuidArray::StaticStruct()->ImportText(*PublicFunctions, &Headers, nullptr, PPF_None, nullptr, FString());
		for (const FOptimusFunctionNodeGraphHeaderWithGuid& Header : Headers.Headers)
		{
			// Function graphs are named after their function, directly under the deformer.
			const FString FunctionGraphPath = AssetData.GetObjectPathString() + TEXT(":") + Header.FunctionName.ToString();
			AddNodeType(TEXT("Function/") + FunctionGraphPath, Header.FunctionName.ToString(), Header.Category.ToString());
		}
	}

	return NodeTypes;
}


TArray<FDeformerGraphDataTypeInfo> UDeformerGraphScriptingSubsystem::ListDataTypes()
{
	using namespace UE::OptimusScripting::Private;

	TArray<FDeformerGraphDataTypeInfo> DataTypes;
	for (const FOptimusDataTypeHandle& DataType : FOptimusDataTypeRegistry::Get().GetAllTypes())
	{
		FDeformerGraphDataTypeInfo& Info = DataTypes.AddDefaulted_GetRef();
		Info.Name = DataType->TypeName.ToString();
		Info.DisplayName = DataType->DisplayName.ToString();
		Info.ShaderType = GetShaderTypeName(*DataType);
		Info.bCanBeVariable = EnumHasAnyFlags(DataType->UsageFlags, EOptimusDataTypeUsageFlags::Variable | EOptimusDataTypeUsageFlags::Property);
		Info.bCanBeResource = EnumHasAnyFlags(DataType->UsageFlags, EOptimusDataTypeUsageFlags::Resource);
		Info.bCanBePin = EnumHasAnyFlags(DataType->UsageFlags, EOptimusDataTypeUsageFlags::PinType);
	}
	return DataTypes;
}


TArray<FDeformerGraphComponentSourceInfo> UDeformerGraphScriptingSubsystem::ListComponentSources()
{
	TArray<FDeformerGraphComponentSourceInfo> Sources;
	for (const UOptimusComponentSource* Source : UOptimusComponentSource::GetAllSources())
	{
		FDeformerGraphComponentSourceInfo& Info = Sources.AddDefaulted_GetRef();
		Info.Name = Source->GetClass()->GetName();
		Info.DisplayName = Source->GetDisplayName().ToString();
		for (FName ExecutionDomain : Source->GetExecutionDomains())
		{
			Info.ExecutionDomains.Add(ExecutionDomain.ToString());
		}
	}
	return Sources;
}


FDeformerGraphGraphInfo UDeformerGraphScriptingSubsystem::GetGraphInfo(UOptimusDeformer* Deformer, const FString& GraphPath)
{
	using namespace UE::OptimusScripting::Private;

	FDeformerGraphGraphInfo Info;
	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return Info;
	}

	const UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	if (!Graph)
	{
		return Info;
	}

	Info.Path = Graph->GetCollectionPath();
	Info.Name = Graph->GetName();
	Info.GraphType = LexGraphType(Graph->GetGraphType());

	if (const UOptimusNodeSubGraph* SubGraph = Cast<UOptimusNodeSubGraph>(Graph))
	{
		const UOptimusNode* EntryNode = FindTerminalNode(SubGraph, TEXT("Entry"));
		const UOptimusNode* ReturnNode = FindTerminalNode(SubGraph, TEXT("Return"));
		for (const FOptimusParameterBinding& Binding : SubGraph->InputBindings)
		{
			Info.Bindings.Add(MakeBindingInfo(Binding, EOptimusNodePinDirection::Input, FString(), EntryNode ? FindNodePin(EntryNode, EOptimusNodePinDirection::Output, Binding.Name.Name) : nullptr));
		}
		for (const FOptimusParameterBinding& Binding : SubGraph->OutputBindings)
		{
			Info.Bindings.Add(MakeBindingInfo(Binding, EOptimusNodePinDirection::Output, FString(), ReturnNode ? FindNodePin(ReturnNode, EOptimusNodePinDirection::Input, Binding.Name.Name) : nullptr));
		}
	}
	if (const UOptimusFunctionNodeGraph* FunctionGraph = Cast<UOptimusFunctionNodeGraph>(Graph))
	{
		Info.Category = FunctionGraph->Category.ToString();
		Info.bIsPublic = FunctionGraph->AccessSpecifier == UOptimusFunctionNodeGraph::AccessSpecifierPublicName;
	}

	for (const UOptimusNode* Node : Graph->GetAllNodes())
	{
		Info.Nodes.Add(MakeNodeInfo(Node));
	}
	for (const UOptimusNodeLink* Link : Graph->GetAllLinks())
	{
		FDeformerGraphLinkInfo& LinkInfo = Info.Links.AddDefaulted_GetRef();
		LinkInfo.OutputPinPath = Link->GetNodeOutputPin()->GetPinPath();
		LinkInfo.InputPinPath = Link->GetNodeInputPin()->GetPinPath();
	}
	return Info;
}


FString UDeformerGraphScriptingSubsystem::AddGraph(UOptimusDeformer* Deformer, const FString& GraphType, const FString& GraphName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	const bool bIsSetup = GraphType.Equals(TEXT("Setup"), ESearchCase::IgnoreCase);
	if (!bIsSetup && !GraphType.Equals(TEXT("Trigger"), ESearchCase::IgnoreCase))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("GraphType"), FString::Printf(TEXT("GraphType must be \"Setup\" or \"Trigger\", not '%s'."), *GraphType));
		return FString();
	}

	if (bIsSetup)
	{
		if (Deformer->FindGraphByName(UOptimusNodeGraph::SetupGraphName))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("GraphType"), TEXT("The deformer already has a setup graph."));
			return FString();
		}
	}
	else
	{
		FText Reason;
		if (!UOptimusNodeGraph::IsValidUserGraphName(GraphName, &Reason))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("GraphName"), FString::Printf(TEXT("Invalid graph name '%s': %s"), *GraphName, *Reason.ToString()));
			return FString();
		}
		if (Deformer->FindGraphByName(FName(*GraphName)))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("GraphName"), FString::Printf(TEXT("A graph named '%s' already exists."), *GraphName));
			return FString();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AddGraph", "Add Deformer Graph"));
	EnsureUndoable(Deformer);

	const UOptimusNodeGraph* Graph = bIsSetup ? Deformer->AddSetupGraph() : Deformer->AddTriggerGraph(GraphName);
	if (!Graph)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphType"), FString::Printf(TEXT("Failed to add a %s graph."), *GraphType));
		return FString();
	}
	return Graph->GetCollectionPath();
}


void UDeformerGraphScriptingSubsystem::RemoveGraph(UOptimusDeformer* Deformer, const FString& GraphPath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	if (!Graph)
	{
		return;
	}
	if (Graph->GetGraphType() == EOptimusNodeGraphType::Update)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("GraphPath"), TEXT("The update graph cannot be removed."));
		return;
	}
	if (const UOptimusNodeGraph* OwnerGraph = Cast<UOptimusNodeGraph>(Graph->GetCollectionOwner()); OwnerGraph && OwnerGraph->IsReadOnly())
	{
		RaiseError(ErrorCode::ReadOnly, TEXT("GraphPath"), FString::Printf(TEXT("Graph '%s' is part of a function, which is read-only."), *GraphPath));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveGraph", "Remove Deformer Graph"));
	EnsureUndoable(Deformer);

	if (!Deformer->RemoveGraph(Graph))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), FString::Printf(TEXT("Failed to remove graph '%s'."), *GraphPath));
	}
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::GetNodeInfo(UOptimusDeformer* Deformer, const FString& NodePath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	const UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
	return Node ? MakeNodeInfo(Node) : FDeformerGraphNodeInfo();
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::AddNode(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& NodeType, FVector2D Position)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	if (!Graph)
	{
		return {};
	}

	FString Kind;
	FString Name;
	if (!NodeType.Split(TEXT("/"), &Kind, &Name) || Name.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("'%s' is not a node type. Node types are \"<Kind>/<Name>\", e.g. \"DataInterface/OptimusSkinnedMeshDataInterface\". See ListNodeTypes."), *NodeType));
		return {};
	}

	// Resolve everything before opening the transaction, so that a failed call leaves no undo step behind.
	TFunction<UOptimusNode*()> CreateNode;
	if (Kind.Equals(TEXT("Node"), ESearchCase::IgnoreCase))
	{
		UClass* NodeClass = nullptr;
		const FName ClassName(*Name, FNAME_Find);
		for (UClass* Class : UOptimusNode::GetAllNodeClasses())
		{
			if (Class->GetFName() == ClassName)
			{
				NodeClass = Class;
				break;
			}
		}
		if (!NodeClass)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("Unknown node class '%s'. See ListNodeTypes."), *Name));
			return {};
		}
		CreateNode = [Graph, NodeClass, Position]() { return Graph->AddNode(NodeClass, Position); };
	}
	else if (Kind.Equals(TEXT("DataInterface"), ESearchCase::IgnoreCase))
	{
		TSubclassOf<UOptimusComputeDataInterface> DataInterfaceClass;
		const FName ClassName(*Name, FNAME_Find);
		for (const TSubclassOf<UOptimusComputeDataInterface>& Class : UOptimusComputeDataInterface::GetAllComputeDataInterfaceClasses())
		{
			if (Class->GetFName() == ClassName ||
				Class->GetDefaultObject<UOptimusComputeDataInterface>()->GetDisplayName().Equals(Name, ESearchCase::IgnoreCase))
			{
				DataInterfaceClass = Class;
				break;
			}
		}
		// Data interfaces hidden from the node palette still exist in content, so they can be added by class name.
		for (TObjectIterator<UClass> It; It && !DataInterfaceClass; ++It)
		{
			if (It->IsChildOf<UOptimusComputeDataInterface>() && !It->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated) && It->GetFName() == ClassName)
			{
				DataInterfaceClass = *It;
			}
		}
		if (!DataInterfaceClass)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("Unknown data interface '%s'. See ListNodeTypes."), *Name));
			return {};
		}
		CreateNode = [Graph, DataInterfaceClass, Position]() { return Graph->AddDataInterfaceNode(DataInterfaceClass, Position); };
	}
	else if (Kind.Equals(TEXT("Constant"), ESearchCase::IgnoreCase))
	{
		const FOptimusDataTypeHandle DataType = ResolveDataType(Name,
			EOptimusDataTypeUsageFlags::Resource | EOptimusDataTypeUsageFlags::Variable | EOptimusDataTypeUsageFlags::Property, TEXT("NodeType"));
		if (!DataType.IsValid())
		{
			return {};
		}
		CreateNode = [Graph, DataType, Position]() { return Graph->AddValueNode(FOptimusDataTypeRef(DataType), Position); };
	}
	else if (Kind.Equals(TEXT("Variable"), ESearchCase::IgnoreCase))
	{
		UOptimusVariableDescription* Variable = Deformer->ResolveVariable(FName(*Name));
		if (!Variable)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("No variable '%s'. Add it with AddVariable first."), *Name));
			return {};
		}
		CreateNode = [Graph, Variable, Position]() { return Graph->AddVariableGetNode(Variable, Position); };
	}
	else if (Kind.Equals(TEXT("Resource"), ESearchCase::IgnoreCase) ||
			 Kind.Equals(TEXT("ResourceGet"), ESearchCase::IgnoreCase) ||
			 Kind.Equals(TEXT("ResourceSet"), ESearchCase::IgnoreCase))
	{
		UOptimusResourceDescription* Resource = Deformer->ResolveResource(FName(*Name));
		if (!Resource)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("No resource '%s'. Add it with AddResource first."), *Name));
			return {};
		}
		if (Kind.Equals(TEXT("ResourceGet"), ESearchCase::IgnoreCase))
		{
			CreateNode = [Graph, Resource, Position]() { return Graph->AddResourceGetNode(Resource, Position); };
		}
		else if (Kind.Equals(TEXT("ResourceSet"), ESearchCase::IgnoreCase))
		{
			CreateNode = [Graph, Resource, Position]() { return Graph->AddResourceSetNode(Resource, Position); };
		}
		else
		{
			CreateNode = [Graph, Resource, Position]() { return Graph->AddResourceNode(Resource, Position); };
		}
	}
	else if (Kind.Equals(TEXT("ComponentBinding"), ESearchCase::IgnoreCase))
	{
		UOptimusComponentSourceBinding* Binding = Deformer->ResolveComponentBinding(FName(*Name));
		if (!Binding)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("No component binding '%s'. Add it with AddComponentBinding first."), *Name));
			return {};
		}
		CreateNode = [Graph, Binding, Position]() { return Graph->AddComponentBindingGetNode(Binding, Position); };
	}
	else if (Kind.Equals(TEXT("Function"), ESearchCase::IgnoreCase))
	{
		UOptimusFunctionNodeGraph* FunctionGraph = nullptr;
		if (Name.StartsWith(TEXT("/")))
		{
			FunctionGraph = LoadObject<UOptimusFunctionNodeGraph>(nullptr, *Name);
			const UOptimusDeformer* FunctionDeformer = FunctionGraph ? FunctionGraph->GetTypedOuter<UOptimusDeformer>() : nullptr;
			constexpr bool bRequireWritable = false;
			if (!FunctionGraph || (FunctionDeformer && FunctionDeformer->IsAsset()
				&& AssetScriptingUtils::GetAssetAccess(*FunctionDeformer, bRequireWritable) != AssetScriptingUtils::EAssetAccess::Allowed))
			{
				RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("No function graph '%s'. See ListNodeTypes."), *Name));
				return {};
			}
			if (FunctionDeformer != Deformer && FunctionGraph->AccessSpecifier != UOptimusFunctionNodeGraph::AccessSpecifierPublicName)
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("Function '%s' is private to its deformer."), *Name));
				return {};
			}
		}
		else
		{
			const FName GraphName(*Name, FNAME_Find);
			for (UOptimusFunctionNodeGraph* Candidate : Deformer->GetFunctionGraphs())
			{
				if (Candidate->GetFName() == GraphName)
				{
					FunctionGraph = Candidate;
					break;
				}
			}
		}
		if (!FunctionGraph)
		{
			RaiseError(ErrorCode::NotFound, TEXT("NodeType"), FString::Printf(TEXT("No function '%s' in this deformer. Functions of other deformers are \"Function/<function graph path>\". See ListNodeTypes."), *Name));
			return {};
		}
		if (!ValidateReference(Deformer, FunctionGraph, TEXT("NodeType")))
		{
			return {};
		}
		CreateNode = [Graph, FunctionGraph, Position]() { return Graph->AddFunctionReferenceNode(FunctionGraph, Position); };
	}
	else if (Kind.Equals(TEXT("SubGraph"), ESearchCase::IgnoreCase))
	{
		FText Reason;
		if (!UOptimusNodeGraph::IsValidUserGraphName(Name, &Reason))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("Invalid sub-graph name '%s': %s"), *Name, *Reason.ToString()));
			return {};
		}
		CreateNode = [Graph, Name, Position]() -> UOptimusNode*
		{
			UOptimusNode* Node = Graph->AddSubGraphReferenceNode(Position);
			const IOptimusNodeSubGraphReferencer* Referencer = Cast<IOptimusNodeSubGraphReferencer>(Node);
			UOptimusNodeSubGraph* SubGraph = Referencer ? Referencer->GetReferencedSubGraph() : nullptr;
			// The new sub-graph keeps its generated name when Name is taken; NodeInfo::SubGraphPath reports the final one.
			if (SubGraph && SubGraph->GetName() != Name && !Graph->FindGraphByName(FName(*Name)))
			{
				Graph->RenameGraph(SubGraph, Name);
			}
			return Node;
		};
	}
	else if (Kind.Equals(TEXT("LoopTerminal"), ESearchCase::IgnoreCase) && Name.Equals(TEXT("Entry"), ESearchCase::IgnoreCase))
	{
		CreateNode = [Graph, Position]() -> UOptimusNode*
		{
			const TArray<UOptimusNode*> Nodes = Graph->AddLoopTerminalNodes(Position);
			return Nodes.IsEmpty() ? nullptr : Nodes[0];
		};
	}
	else if (Kind.Equals(TEXT("GraphTerminal"), ESearchCase::IgnoreCase) || Kind.Equals(TEXT("LoopTerminal"), ESearchCase::IgnoreCase))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("'%s' nodes are created with their graph or loop: find them with GetGraphInfo, or the loop's return node with GetLoopInfo."), *NodeType));
		return {};
	}
	else
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("Unknown node kind '%s'. Kinds: Node, DataInterface, Constant, Variable, Resource, ResourceGet, ResourceSet, ComponentBinding, Function, SubGraph, LoopTerminal."), *Kind));
		return {};
	}

	if (!ValidateGraphWritable(Graph))
	{
		return {};
	}

	FScopedTransaction Transaction(LOCTEXT("AddNode", "Add Deformer Graph Node"));
	EnsureUndoable(Deformer);

	const UOptimusNode* Node = CreateNode();
	if (!Node)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodeType"), FString::Printf(TEXT("Failed to add a '%s' node to graph '%s'."), *NodeType, *GraphPath));
		return {};
	}
	return MakeNodeInfo(Node);
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::AddKernel(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& KernelName, const FString& ExecutionDomain, FVector2D Position)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	FOptimusExecutionDomain KernelExecutionDomain;
	if (!Graph || !ValidateHlslName(KernelName, TEXT("KernelName")) || !ParseExecutionDomain(ExecutionDomain, KernelExecutionDomain))
	{
		return {};
	}

	UClass* KernelClass = GetCustomKernelClass();
	if (!ensure(KernelClass))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("The custom compute kernel node class was not found."));
		return {};
	}

	if (!ValidateGraphWritable(Graph))
	{
		return {};
	}

	FScopedTransaction Transaction(LOCTEXT("AddKernel", "Add Deformer Graph Kernel"));
	EnsureUndoable(Deformer);

	UOptimusNode* Kernel = Graph->AddNode(KernelClass, Position);
	if (!Kernel)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), FString::Printf(TEXT("Failed to add a kernel to graph '%s'."), *GraphPath));
		return {};
	}

	FStructProperty* KernelNameProperty = FindKernelStructProperty(Kernel, KernelNamePropertyName, FOptimusValidatedName::StaticStruct());
	if (!ensure(KernelNameProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("KernelName"), TEXT("The kernel node layout is not the expected one."));
		return MakeNodeInfo(Kernel);
	}

	{
		FScopedPropertyEdit Edit(Kernel, {KernelNameProperty, GetValidatedNameProperty()}, EPropertyChangeType::ValueSet);
		KernelNameProperty->ContainerPtrToValuePtr<FOptimusValidatedName>(Kernel)->Name = FName(*KernelName);
	}

	SetKernelProperty(Kernel, ExecutionDomainPropertyName, KernelExecutionDomain);
	return MakeNodeInfo(Kernel);
}


void UDeformerGraphScriptingSubsystem::RemoveNodes(UOptimusDeformer* Deformer, const TArray<FString>& NodePaths)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	TMap<UOptimusNodeGraph*, TArray<UOptimusNode*>> NodesByGraph;
	for (const FString& NodePath : NodePaths)
	{
		UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePaths"));
		if (!Node)
		{
			return;
		}
		if (!Node->CanUserDeleteNode())
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodePaths"), FString::Printf(TEXT("Node '%s' cannot be removed."), *NodePath));
			return;
		}
		if (!ValidateGraphWritable(Node->GetOwningGraph()))
		{
			return;
		}
		NodesByGraph.FindOrAdd(Node->GetOwningGraph()).AddUnique(Node);
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveNodes", "Remove Deformer Graph Nodes"));
	EnsureUndoable(Deformer);

	for (const TPair<UOptimusNodeGraph*, TArray<UOptimusNode*>>& GraphNodes : NodesByGraph)
	{
		if (!GraphNodes.Key->RemoveNodes(GraphNodes.Value))
		{
			RaiseError(ErrorCode::OperationFailed, TEXT("NodePaths"), FString::Printf(TEXT("Failed to remove nodes from graph '%s'."), *GraphNodes.Key->GetCollectionPath()));
			return;
		}
	}
}


void UDeformerGraphScriptingSubsystem::SetNodePosition(UOptimusDeformer* Deformer, const FString& NodePath, FVector2D Position)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
	if (!Node)
	{
		return;
	}

	if (!ValidateGraphWritable(Node->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetNodePosition", "Move Deformer Graph Node"));
	EnsureUndoable(Deformer);

	// An unchanged position is not a failure.
	if (!Node->SetGraphPosition(Position) && !Node->GetGraphPosition().Equals(Position))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Position"), FString::Printf(TEXT("Invalid position (%f, %f)."), Position.X, Position.Y));
	}
}


void UDeformerGraphScriptingSubsystem::AddLink(UOptimusDeformer* Deformer, const FString& OutputPinPath, const FString& InputPinPath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNodePin* OutputPin = ResolvePin(Deformer, OutputPinPath, TEXT("OutputPinPath"));
	UOptimusNodePin* InputPin = OutputPin ? ResolvePin(Deformer, InputPinPath, TEXT("InputPinPath")) : nullptr;
	if (!OutputPin || !InputPin)
	{
		return;
	}
	if (OutputPin->GetDirection() != EOptimusNodePinDirection::Output)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("OutputPinPath"), FString::Printf(TEXT("Pin '%s' is not an output pin."), *OutputPinPath));
		return;
	}
	if (InputPin->GetDirection() != EOptimusNodePinDirection::Input)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("InputPinPath"), FString::Printf(TEXT("Pin '%s' is not an input pin."), *InputPinPath));
		return;
	}
	if (OutputPin->GetOwningNode()->GetOwningGraph() != InputPin->GetOwningNode()->GetOwningGraph())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("InputPinPath"), TEXT("Pins in different graphs cannot be linked."));
		return;
	}

	FString Reason;
	if (!OutputPin->CanCannect(InputPin, &Reason))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("InputPinPath"), FString::Printf(TEXT("Cannot link '%s' to '%s': %s"), *OutputPinPath, *InputPinPath, *Reason));
		return;
	}

	if (!ValidateGraphWritable(InputPin->GetOwningNode()->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("AddLink", "Add Deformer Graph Link"));
	EnsureUndoable(Deformer);

	if (!OutputPin->GetOwningNode()->GetOwningGraph()->AddLink(OutputPin, InputPin))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("InputPinPath"), FString::Printf(TEXT("Failed to link '%s' to '%s'."), *OutputPinPath, *InputPinPath));
	}
}


FString UDeformerGraphScriptingSubsystem::AddLinkWithNewPin(UOptimusDeformer* Deformer, const FString& SourcePinPath, const FString& TargetNodePath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNodePin* SourcePin = ResolvePin(Deformer, SourcePinPath, TEXT("SourcePinPath"));
	UOptimusNode* TargetNode = SourcePin ? ResolveNode(Deformer, TargetNodePath, TEXT("TargetNodePath")) : nullptr;
	if (!SourcePin || !TargetNode)
	{
		return FString();
	}

	UOptimusNodeGraph* Graph = TargetNode->GetOwningGraph();
	if (SourcePin->GetOwningNode()->GetOwningGraph() != Graph)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetNodePath"), TEXT("The source pin and the target node are in different graphs."));
		return FString();
	}

	IOptimusNodeAdderPinProvider* AdderPinProvider = Cast<IOptimusNodeAdderPinProvider>(TargetNode);
	if (!AdderPinProvider)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetNodePath"), FString::Printf(TEXT("Node '%s' does not support adding pins."), *TargetNodePath));
		return FString();
	}

	const EOptimusNodePinDirection NewPinDirection = SourcePin->GetDirection() == EOptimusNodePinDirection::Output ? EOptimusNodePinDirection::Input : EOptimusNodePinDirection::Output;
	FString Reason;
	const TArray<IOptimusNodeAdderPinProvider::FAdderPinAction> Actions = AdderPinProvider->GetAvailableAdderPinActions(SourcePin, NewPinDirection, &Reason);
	if (Actions.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("SourcePinPath"), FString::Printf(TEXT("Cannot add a pin for '%s' to '%s': %s"), *SourcePinPath, *TargetNodePath, *Reason));
		return FString();
	}

	TSet<const UOptimusNodePin*> ExistingPins;
	constexpr bool bRecursive = true;
	for (const UOptimusNodePin* Pin : TargetNode->GetPinsByDirection(NewPinDirection, bRecursive))
	{
		ExistingPins.Add(Pin);
	}

	if (!ValidateGraphWritable(Graph))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddLinkWithNewPin", "Add Deformer Graph Pin and Link"));
	EnsureUndoable(Deformer);

	// The first action targets the primary group of a kernel, which is what the graph editor does on drop.
	if (!Graph->ConnectAdderPin(AdderPinProvider, Actions[0], SourcePin))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("TargetNodePath"), FString::Printf(TEXT("Failed to add a pin for '%s' to '%s'."), *SourcePinPath, *TargetNodePath));
		return FString();
	}

	for (UOptimusNodePin* Pin : TargetNode->GetPinsByDirection(NewPinDirection, bRecursive))
	{
		// The value sub-pins of the new pin (e.g. X, Y, Z) are new too, so only accept a pin at the top of a binding.
		const UOptimusNodePin* ParentPin = Pin->GetParentPin();
		if (ExistingPins.Contains(Pin) || Pin->IsGroupingPin() || (ParentPin && !ParentPin->IsGroupingPin()))
		{
			continue;
		}

		// The graph does not link the new pin when the source input pin is already linked.
		if (!Pin->GetConnectedPins().Contains(SourcePin))
		{
			UOptimusNodePin* OutputPin = NewPinDirection == EOptimusNodePinDirection::Output ? Pin : SourcePin;
			UOptimusNodePin* InputPin = NewPinDirection == EOptimusNodePinDirection::Output ? SourcePin : Pin;
			Graph->AddLink(OutputPin, InputPin);
		}
		return Pin->GetPinPath();
	}

	RaiseError(ErrorCode::OperationFailed, TEXT("TargetNodePath"), TEXT("The new pin was not found after it was added."));
	return FString();
}


void UDeformerGraphScriptingSubsystem::RemoveLink(UOptimusDeformer* Deformer, const FString& OutputPinPath, const FString& InputPinPath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNodePin* OutputPin = ResolvePin(Deformer, OutputPinPath, TEXT("OutputPinPath"));
	UOptimusNodePin* InputPin = OutputPin ? ResolvePin(Deformer, InputPinPath, TEXT("InputPinPath")) : nullptr;
	if (!OutputPin || !InputPin)
	{
		return;
	}
	if (!OutputPin->GetConnectedPins().Contains(InputPin))
	{
		RaiseError(ErrorCode::NotFound, TEXT("InputPinPath"), FString::Printf(TEXT("Pins '%s' and '%s' are not linked."), *OutputPinPath, *InputPinPath));
		return;
	}

	if (!ValidateGraphWritable(InputPin->GetOwningNode()->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveLink", "Remove Deformer Graph Link"));
	EnsureUndoable(Deformer);

	if (!OutputPin->GetOwningNode()->GetOwningGraph()->RemoveLink(OutputPin, InputPin))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("InputPinPath"), FString::Printf(TEXT("Failed to unlink '%s' from '%s'."), *OutputPinPath, *InputPinPath));
	}
}


int32 UDeformerGraphScriptingSubsystem::RemoveAllLinks(UOptimusDeformer* Deformer, const FString& PinPath)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return 0;
	}

	UOptimusNodePin* Pin = ResolvePin(Deformer, PinPath, TEXT("PinPath"));
	if (!Pin)
	{
		return 0;
	}

	const int32 NumLinks = Pin->GetConnectedPins().Num();
	if (NumLinks == 0)
	{
		return 0;
	}

	if (!ValidateGraphWritable(Pin->GetOwningNode()->GetOwningGraph()))
	{
		return 0;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveAllLinks", "Remove Deformer Graph Links"));
	EnsureUndoable(Deformer);

	if (!Pin->GetOwningNode()->GetOwningGraph()->RemoveAllLinks(Pin))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("PinPath"), FString::Printf(TEXT("Failed to remove the links of '%s'."), *PinPath));
		return 0;
	}
	return NumLinks;
}


void UDeformerGraphScriptingSubsystem::SetPinValue(UOptimusDeformer* Deformer, const FString& PinPath, const FString& Value)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNodePin* Pin = ResolvePin(Deformer, PinPath, TEXT("PinPath"));
	if (!Pin)
	{
		return;
	}
	if (!Pin->GetPropertyFromPin())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("PinPath"), FString::Printf(TEXT("Pin '%s' has no value to set. Link a value to it instead."), *PinPath));
		return;
	}

	if (!ValidateGraphWritable(Pin->GetOwningNode()->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPinValue", "Set Deformer Graph Pin Value"));
	EnsureUndoable(Deformer);

	// SetValueFromString also fails when the value is unchanged, which is not an error.
	if (!Pin->SetValueFromString(Value) && Pin->GetValueAsString() != Value)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Value"), FString::Printf(TEXT("'%s' is not a valid value for pin '%s' of type '%s'. Current value: %s"),
			*Value, *PinPath, *GetDataTypeName(Pin->GetDataType()), *Pin->GetValueAsString()));
	}
}


FDeformerGraphKernelInfo UDeformerGraphScriptingSubsystem::GetKernelInfo(UOptimusDeformer* Deformer, const FString& NodePath)
{
	using namespace UE::OptimusScripting::Private;

	FDeformerGraphKernelInfo Info;
	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return Info;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return Info;
	}

	Info.NodePath = Kernel->GetNodePath();
	if (const FOptimusValidatedName* KernelName = GetKernelStructValue<FOptimusValidatedName>(Kernel, KernelNamePropertyName))
	{
		Info.KernelName = KernelName->Name.ToString();
	}
	if (const FOptimusExecutionDomain* ExecutionDomain = GetKernelStructValue<FOptimusExecutionDomain>(Kernel, ExecutionDomainPropertyName))
	{
		Info.ExecutionDomain = FormatExecutionDomain(*ExecutionDomain);
	}
	if (const FIntVector* GroupSize = GetKernelStructValue<FIntVector>(Kernel, GroupSizePropertyName))
	{
		Info.GroupSize = *GroupSize;
	}

	// The first pin of a kernel groups its primary inputs; the grouping pins after its outputs are the secondary groups.
	const UOptimusNodePin* PrimaryGroupPin = Kernel->GetPins().IsEmpty() ? nullptr : Kernel->GetPins()[0];
	auto AddBindings = [&Info, Kernel, PrimaryGroupPin](const FOptimusParameterBindingArray& Bindings, EOptimusNodePinDirection Direction, const FString& Group)
	{
		constexpr bool bRecursive = true;
		const FName GroupPinName(*Group, FNAME_Find);
		for (const FOptimusParameterBinding& Binding : Bindings)
		{
			const UOptimusNodePin* Pin = nullptr;
			for (const UOptimusNodePin* Candidate : Kernel->GetPinsByDirection(Direction, bRecursive))
			{
				const UOptimusNodePin* ParentPin = Candidate->GetParentPin();
				const bool bInSecondaryGroup = ParentPin && ParentPin->IsGroupingPin() && ParentPin != PrimaryGroupPin;
				const bool bInGroup = bInSecondaryGroup ? ParentPin->GetFName() == GroupPinName : Group.IsEmpty();
				if (!Candidate->IsGroupingPin() && Candidate->GetFName() == Binding.Name.Name && bInGroup)
				{
					Pin = Candidate;
					break;
				}
			}
			Info.Bindings.Add(MakeBindingInfo(Binding, Direction, Group, Pin));
		}
	};

	if (const FOptimusParameterBindingArray* Bindings = GetKernelStructValue<FOptimusParameterBindingArray>(Kernel, InputBindingArrayPropertyName))
	{
		AddBindings(*Bindings, EOptimusNodePinDirection::Input, FString());
	}
	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	if (Groups.IsValid())
	{
		for (int32 GroupIndex = 0; GroupIndex < Groups.Num(); ++GroupIndex)
		{
			const FString GroupName = Groups.GetName(GroupIndex).ToString();
			Info.InputGroups.Add(GroupName);
			AddBindings(Groups.GetBindings(GroupIndex), EOptimusNodePinDirection::Input, GroupName);
		}
	}
	if (const FOptimusParameterBindingArray* Bindings = GetKernelStructValue<FOptimusParameterBindingArray>(Kernel, OutputBindingArrayPropertyName))
	{
		AddBindings(*Bindings, EOptimusNodePinDirection::Output, FString());
	}

	if (const IOptimusShaderTextProvider* ShaderTextProvider = Cast<IOptimusShaderTextProvider>(Kernel))
	{
		Info.Declarations = ShaderTextProvider->GetDeclarations();
		Info.Source = ShaderTextProvider->GetShaderText();
	}
	if (const FArrayProperty* SourcesProperty = FindFProperty<FArrayProperty>(Kernel->GetClass(), AdditionalSourcesPropertyName))
	{
		for (const TObjectPtr<UComputeSource>& Source : *SourcesProperty->ContainerPtrToValuePtr<TArray<TObjectPtr<UComputeSource>>>(Kernel))
		{
			Info.AdditionalSources.Add(Source ? AssetScriptingUtils::ConvertToVirtualPath(*Source) : FString());
		}
	}
	return Info;
}


void UDeformerGraphScriptingSubsystem::SetKernelSource(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Source)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	IOptimusShaderTextProvider* ShaderTextProvider = Cast<IOptimusShaderTextProvider>(Kernel);
	if (!ShaderTextProvider)
	{
		return;
	}
	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelSource", "Set Deformer Graph Kernel Source"));
	EnsureUndoable(Deformer);
	ShaderTextProvider->SetShaderText(Source);
}


void UDeformerGraphScriptingSubsystem::SetKernelExecutionDomain(UOptimusDeformer* Deformer, const FString& NodePath, const FString& ExecutionDomain)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	FOptimusExecutionDomain KernelExecutionDomain;
	if (!Kernel || !ParseExecutionDomain(ExecutionDomain, KernelExecutionDomain))
	{
		return;
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelExecutionDomain", "Set Deformer Graph Kernel Execution Domain"));
	EnsureUndoable(Deformer);
	SetKernelProperty(Kernel, ExecutionDomainPropertyName, KernelExecutionDomain);
}


FString UDeformerGraphScriptingSubsystem::AddKernelBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Direction, const FString& BindingName, const FString& DataType, const FString& DataDomain, const FString& Group)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	EOptimusNodePinDirection PinDirection = EOptimusNodePinDirection::Unknown;
	if (!Kernel || !ParsePinDirection(Direction, PinDirection) || !ValidateHlslName(BindingName, TEXT("BindingName")))
	{
		return FString();
	}

	const FOptimusDataTypeHandle BindingDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::PinType, TEXT("DataType"));
	FOptimusDataDomain BindingDataDomain;
	if (!BindingDataType.IsValid() || !ParseDataDomain(DataDomain, BindingDataDomain, TEXT("DataDomain")))
	{
		return FString();
	}
	if (PinDirection == EOptimusNodePinDirection::Output && BindingDataDomain.IsSingleton())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), TEXT("Output bindings need a data domain, e.g. \"Vertex\"."));
		return FString();
	}
	if (PinDirection == EOptimusNodePinDirection::Output && !Group.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Group"), TEXT("Only input bindings belong to a group."));
		return FString();
	}

	FStructProperty* MemberProperty = nullptr;
	FOptimusParameterBindingArray* Bindings = nullptr;
	if (Group.IsEmpty())
	{
		const FName ArrayPropertyName = PinDirection == EOptimusNodePinDirection::Input ? InputBindingArrayPropertyName : OutputBindingArrayPropertyName;
		MemberProperty = FindKernelStructProperty(Kernel, ArrayPropertyName, FOptimusParameterBindingArray::StaticStruct());
		Bindings = MemberProperty ? MemberProperty->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(Kernel) : nullptr;
	}

	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	int32 GroupIndex = INDEX_NONE;
	if (!Group.IsEmpty())
	{
		GroupIndex = ResolveKernelInputGroup(Groups, NodePath, Group, TEXT("Group"));
		if (GroupIndex == INDEX_NONE)
		{
			return FString();
		}
		Bindings = &Groups.GetBindings(GroupIndex);
	}
	if (!ensure(Bindings && (MemberProperty || Groups.IsValid())))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
		return FString();
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddKernelBinding", "Add Deformer Graph Kernel Binding"));
	EnsureUndoable(Deformer);

	// A secondary input is an element of its group's binding array, which is how the details panel reports it.
	const FName Name(*BindingName);
	const int32 BindingIndex = MemberProperty
		? AddParameterBinding(Kernel, {MemberProperty}, {}, *Bindings, Name, BindingDataType, BindingDataDomain)
		: AddParameterBinding(Kernel, {Groups.Property, Groups.BindingsProperty}, {{Groups.Property->GetName(), GroupIndex}}, *Bindings, Name, BindingDataType, BindingDataDomain);

	const FString FinalName = (*Bindings)[BindingIndex].Name.Name.ToString();
	const FString PinDirectionName = LexPinDirection(PinDirection);
	for (const FDeformerGraphBindingInfo& BindingInfo : GetKernelInfo(Deformer, NodePath).Bindings)
	{
		if (BindingInfo.Name == FinalName && BindingInfo.Group == Group && BindingInfo.Direction == PinDirectionName && !BindingInfo.PinPath.IsEmpty())
		{
			return BindingInfo.PinPath;
		}
	}

	RaiseError(ErrorCode::OperationFailed, TEXT("BindingName"), FString::Printf(TEXT("The pin of binding '%s' was not found after it was added."), *BindingName));
	return FString();
}


void UDeformerGraphScriptingSubsystem::RemoveKernelBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return;
	}

	TArray<FProperty*> ArrayChain;
	TMap<FString, int32> ElementIndices;
	FOptimusParameterBindingArray* Bindings = nullptr;
	int32 BindingIndex = INDEX_NONE;
	TArray<FString> BindingNames;
	auto Search = [&BindingName, &ArrayChain, &ElementIndices, &Bindings, &BindingIndex, &BindingNames](
		TArray<FProperty*> InArrayChain, TMap<FString, int32> InElementIndices, FOptimusParameterBindingArray& InBindings)
	{
		for (const FOptimusParameterBinding& Binding : InBindings)
		{
			BindingNames.Add(Binding.Name.Name.ToString());
		}
		const int32 Index = FindParameterBinding(InBindings, BindingName);
		if (BindingIndex == INDEX_NONE && Index != INDEX_NONE)
		{
			ArrayChain = MoveTemp(InArrayChain);
			ElementIndices = MoveTemp(InElementIndices);
			Bindings = &InBindings;
			BindingIndex = Index;
		}
	};

	for (FName PropertyName : {InputBindingArrayPropertyName, OutputBindingArrayPropertyName})
	{
		if (FStructProperty* Property = FindKernelStructProperty(Kernel, PropertyName, FOptimusParameterBindingArray::StaticStruct()))
		{
			Search({Property}, {}, *Property->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(Kernel));
		}
	}
	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	if (Groups.IsValid())
	{
		for (int32 GroupIndex = 0; GroupIndex < Groups.Num(); ++GroupIndex)
		{
			Search({Groups.Property, Groups.BindingsProperty}, {{Groups.Property->GetName(), GroupIndex}}, Groups.GetBindings(GroupIndex));
		}
	}

	if (!Bindings)
	{
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("Kernel '%s' has no binding '%s'. Bindings: %s."), *NodePath, *BindingName, *JoinNames(BindingNames)));
		return;
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveKernelBinding", "Remove Deformer Graph Kernel Binding"));
	EnsureUndoable(Deformer);
	RemoveParameterBinding(Kernel, MoveTemp(ArrayChain), MoveTemp(ElementIndices), *Bindings, BindingIndex);
}


FString UDeformerGraphScriptingSubsystem::AddVariable(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DataType, const FString& DefaultValue)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ValidateHlslName(VariableName, TEXT("VariableName")))
	{
		return FString();
	}

	const FOptimusDataTypeHandle VariableDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::Variable | EOptimusDataTypeUsageFlags::Property, TEXT("DataType"));
	if (!VariableDataType.IsValid())
	{
		return FString();
	}

	// the action applies the default value every time it is replayed, so validate it up front where we can still report a bad value
	FString ValidatedDefaultValue = DefaultValue;
	if (!ValidatedDefaultValue.IsEmpty())
	{
		FOptimusValueContainerStruct ValueContainer;
		ValueContainer.SetType(FOptimusDataTypeRef(VariableDataType));
		if (ValueContainer.Value.SetValueSerializedString(FOptimusValueContainerStruct::ValuePropertyName, ValidatedDefaultValue) != EPropertyBagResult::Success)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("DefaultValue"), FString::Printf(TEXT("'%s' is not a valid value of type '%s'. The variable was added with the type default."),
				*DefaultValue, *VariableDataType->TypeName.ToString()));
			ValidatedDefaultValue.Reset();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("AddVariable", "Add Deformer Graph Variable"));
	EnsureUndoable(Deformer);

	const UOptimusVariableDescription* Variable = Deformer->AddVariable(FOptimusDataTypeRef(VariableDataType), FName(*VariableName), ValidatedDefaultValue);
	if (!Variable)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("VariableName"), FString::Printf(TEXT("Failed to add variable '%s'."), *VariableName));
		return FString();
	}
	return Variable->VariableName.ToString();
}


void UDeformerGraphScriptingSubsystem::SetVariableDefaultValue(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DefaultValue)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusVariableDescription* Variable = Deformer->ResolveVariable(FName(*VariableName));
	if (!Variable)
	{
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("No variable '%s'."), *VariableName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetVariableDefaultValue", "Set Deformer Graph Variable Default Value"));
	EnsureUndoable(Deformer);

	// go through the deformer so the edit is recorded as an action resolved by name, otherwise undoing and
	// redoing the add that created the variable leaves the value on the old detached description (UE-414260)
	if (!Deformer->SetVariableDefaultValue(Variable, DefaultValue))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DefaultValue"), FString::Printf(TEXT("'%s' is not a valid value of type '%s'."), *DefaultValue, *Variable->DataType.TypeName.ToString()));
	}
}


void UDeformerGraphScriptingSubsystem::RemoveVariable(UOptimusDeformer* Deformer, const FString& VariableName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusVariableDescription* Variable = Deformer->ResolveVariable(FName(*VariableName));
	if (!Variable)
	{
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("No variable '%s'."), *VariableName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveVariable", "Remove Deformer Graph Variable"));
	EnsureUndoable(Deformer);

	if (!Deformer->RemoveVariable(Variable))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("VariableName"), FString::Printf(TEXT("Failed to remove variable '%s'."), *VariableName));
	}
}


FString UDeformerGraphScriptingSubsystem::AddResource(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataType, const FString& DataDomain)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ValidateHlslName(ResourceName, TEXT("ResourceName")))
	{
		return FString();
	}

	const FOptimusDataTypeHandle ResourceDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::Resource, TEXT("DataType"));
	FOptimusDataDomain ResourceDataDomain;
	if (!ResourceDataType.IsValid() || (!DataDomain.IsEmpty() && !ParseDataDomain(DataDomain, ResourceDataDomain, TEXT("DataDomain"))))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddResource", "Add Deformer Graph Resource"));
	EnsureUndoable(Deformer);

	UOptimusResourceDescription* Resource = Deformer->AddResource(FOptimusDataTypeRef(ResourceDataType), FName(*ResourceName));
	if (!Resource)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("ResourceName"), FString::Printf(TEXT("Failed to add resource '%s'."), *ResourceName));
		return FString();
	}

	if (!DataDomain.IsEmpty() && !Deformer->SetResourceDataDomain(Resource, ResourceDataDomain))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), FString::Printf(TEXT("Data domain '%s' is not valid for resource '%s'. The resource was added with the default domain."),
			*DataDomain, *Resource->ResourceName.ToString()));
	}
	return Resource->ResourceName.ToString();
}


void UDeformerGraphScriptingSubsystem::RemoveResource(UOptimusDeformer* Deformer, const FString& ResourceName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusResourceDescription* Resource = Deformer->ResolveResource(FName(*ResourceName));
	if (!Resource)
	{
		RaiseError(ErrorCode::NotFound, TEXT("ResourceName"), FString::Printf(TEXT("No resource '%s'."), *ResourceName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveResource", "Remove Deformer Graph Resource"));
	EnsureUndoable(Deformer);

	if (!Deformer->RemoveResource(Resource))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("ResourceName"), FString::Printf(TEXT("Failed to remove resource '%s'."), *ResourceName));
	}
}


FString UDeformerGraphScriptingSubsystem::AddComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName, const FString& ComponentSource)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}
	if (BindingName.TrimStartAndEnd().IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BindingName"), TEXT("The binding name is empty."));
		return FString();
	}

	const UOptimusComponentSource* Source = ResolveComponentSource(ComponentSource);
	if (!Source)
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddComponentBinding", "Add Deformer Graph Component Binding"));
	EnsureUndoable(Deformer);

	const UOptimusComponentSourceBinding* Binding = Deformer->AddComponentBinding(Source, FName(*BindingName));
	if (!Binding)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("BindingName"), FString::Printf(TEXT("Failed to add component binding '%s'."), *BindingName));
		return FString();
	}
	return Binding->BindingName.ToString();
}


void UDeformerGraphScriptingSubsystem::RemoveComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusComponentSourceBinding* Binding = Deformer->ResolveComponentBinding(FName(*BindingName));
	if (!Binding)
	{
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("No component binding '%s'."), *BindingName));
		return;
	}
	if (Binding->IsPrimaryBinding())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BindingName"), TEXT("The primary component binding cannot be removed."));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveComponentBinding", "Remove Deformer Graph Component Binding"));
	EnsureUndoable(Deformer);

	if (!Deformer->RemoveComponentBinding(Binding))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("BindingName"), FString::Printf(TEXT("Failed to remove component binding '%s'."), *BindingName));
	}
}


UDeformerGraphCompileAsyncResult* UDeformerGraphScriptingSubsystem::Compile(UOptimusDeformer* Deformer)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return nullptr;
	}
	if (CompilingDeformers.Contains(Deformer))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("Deformer"), TEXT("The deformer is still compiling. Await the result of the previous Compile first."));
		return nullptr;
	}

	struct FCompileState
	{
		FDeformerGraphCompileResult Result;
		FDelegateHandle MessageHandle;
		double StartTime = 0.0;
	};
	TSharedRef<FCompileState> State = MakeShared<FCompileState>();
	State->StartTime = FPlatformTime::Seconds();

	// Shader diagnostics arrive after UOptimusDeformer::Compile returns, so keep listening until shaders are done.
	State->MessageHandle = Deformer->GetCompileMessageDelegate().AddLambda([State](const FOptimusCompilerDiagnostic& Diagnostic)
	{
		State->Result.Diagnostics.Add(MakeDiagnostic(Diagnostic));
	});

	TStrongObjectPtr<UDeformerGraphCompileAsyncResult> AsyncResult(NewObject<UDeformerGraphCompileAsyncResult>());
	const TWeakObjectPtr<UOptimusDeformer> WeakDeformer(Deformer);

	auto Finish = [State, AsyncResult, WeakDeformer](bool bCompiled, bool bShadersCompiled)
	{
		if (UOptimusDeformer* FinishedDeformer = WeakDeformer.Get())
		{
			FinishedDeformer->GetCompileMessageDelegate().Remove(State->MessageHandle);
			State->Result.Status = LexDeformerStatus(FinishedDeformer->GetStatus());
		}
		State->Result.bShadersCompiled = bShadersCompiled;
		if (!bShadersCompiled)
		{
			FDeformerGraphDiagnostic& Diagnostic = State->Result.Diagnostics.AddDefaulted_GetRef();
			Diagnostic.Level = TEXT("Warning");
			Diagnostic.Message = FString::Printf(TEXT("Shader compilation did not finish within %.0f seconds. Shader errors, if any, are not included."), ShaderCompileTimeoutSeconds);
		}
		State->Result.bSucceeded = bCompiled && bShadersCompiled && !State->Result.Diagnostics.ContainsByPredicate([](const FDeformerGraphDiagnostic& Diagnostic)
		{
			return Diagnostic.Level == TEXT("Error");
		});
		AsyncResult->SetValue(MoveTemp(State->Result));
	};

	const bool bCompiled = Deformer->Compile();
	if (!bCompiled || !IsCompilingShaders(Deformer))
	{
		constexpr bool bShadersCompiled = true;
		Finish(bCompiled, bShadersCompiled);
		return AsyncResult.Get();
	}

	CompilingDeformers.Add(Deformer);
	auto EndCompile = [WeakThis = TWeakObjectPtr<UDeformerGraphScriptingSubsystem>(this), DeformerKey = TObjectKey<UOptimusDeformer>(Deformer)]()
	{
		if (UDeformerGraphScriptingSubsystem* Subsystem = WeakThis.Get())
		{
			Subsystem->CompilingDeformers.Remove(DeformerKey);
		}
	};

	FTSTicker::GetCoreTicker().AddTicker(TEXT("DeformerGraphCompile"), 0.0f, [State, AsyncResult, WeakDeformer, Finish, EndCompile](float)
	{
		UOptimusDeformer* TickedDeformer = WeakDeformer.Get();
		if (!TickedDeformer)
		{
			EndCompile();
			AsyncResult->SetError(TEXT("[OperationFailed:Deformer] The deformer was destroyed while its shaders were compiling."));
			return false;
		}
		if (AsyncResult->IsCanceled())
		{
			EndCompile();
			TickedDeformer->GetCompileMessageDelegate().Remove(State->MessageHandle);
			AsyncResult->SetError(TEXT("[OperationFailed:Deformer] Compilation was canceled before its shaders finished compiling."));
			return false;
		}

		const bool bTimedOut = FPlatformTime::Seconds() - State->StartTime > ShaderCompileTimeoutSeconds;
		if (IsCompilingShaders(TickedDeformer) && !bTimedOut)
		{
			return true;
		}
		EndCompile();
		// The ticker only runs once the deformer compiled
		constexpr bool bDeformerCompiled = true;
		const bool bShadersCompiled = !bTimedOut;
		Finish(bDeformerCompiled, bShadersCompiled);
		return false;
	});
	return AsyncResult.Get();
}


void UDeformerGraphScriptingSubsystem::SetPreviewMesh(UOptimusDeformer* Deformer, USkeletalMesh* PreviewMesh)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}
	constexpr bool bRequireWritable = false;
	if (PreviewMesh && PreviewMesh->IsAsset() && AssetScriptingUtils::GetAssetAccess(*PreviewMesh, bRequireWritable) != AssetScriptingUtils::EAssetAccess::Allowed)
	{
		RaiseError(ErrorCode::NotFound, TEXT("PreviewMesh"), FString::Printf(TEXT("Mesh '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*PreviewMesh)));
		return;
	}
	if (!ValidateReference(Deformer, PreviewMesh, TEXT("PreviewMesh")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPreviewMesh", "Set Deformer Graph Preview Mesh"));
	Deformer->Modify();
	constexpr bool bMarkAsDirty = true;
	Deformer->SetPreviewMesh(PreviewMesh, bMarkAsDirty);
}


FString UDeformerGraphScriptingSubsystem::RenameGraph(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	if (!Graph)
	{
		return FString();
	}
	const EOptimusNodeGraphType GraphType = Graph->GetGraphType();
	if (GraphType != EOptimusNodeGraphType::ExternalTrigger && GraphType != EOptimusNodeGraphType::Function && GraphType != EOptimusNodeGraphType::SubGraph)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("GraphPath"), FString::Printf(TEXT("The %s graph '%s' cannot be renamed."), *LexGraphType(GraphType), *GraphPath));
		return FString();
	}

	FText Reason;
	if (!UOptimusNodeGraph::IsValidUserGraphName(NewName, &Reason))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("Invalid graph name '%s': %s"), *NewName, *Reason.ToString()));
		return FString();
	}
	IOptimusNodeGraphCollectionOwner* Owner = Graph->GetCollectionOwner();
	if (!ensure(Owner))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("The graph has no owner."));
		return FString();
	}
	if (Graph->GetName() == NewName)
	{
		return Graph->GetCollectionPath();
	}
	if (Owner->FindGraphByName(FName(*NewName)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("A graph named '%s' already exists."), *NewName));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameGraph", "Rename Deformer Graph"));
	EnsureUndoable(Deformer);

	if (!Owner->RenameGraph(Graph, NewName))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename graph '%s' to '%s'."), *GraphPath, *NewName));
		return FString();
	}
	return Graph->GetCollectionPath();
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::AddComment(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Comment, FVector2D Position, FVector2D Size, FLinearColor Color)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	UOptimusNodeGraph* Graph = ResolveGraph(Deformer, GraphPath);
	if (!Graph)
	{
		return {};
	}
	if (Size.X <= 0.0 || Size.Y <= 0.0)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Size"), FString::Printf(TEXT("Size must be positive, not (%f, %f)."), Size.X, Size.Y));
		return {};
	}

	if (!ValidateGraphWritable(Graph))
	{
		return {};
	}

	FScopedTransaction Transaction(LOCTEXT("AddComment", "Add Deformer Graph Comment"));
	EnsureUndoable(Deformer);

	UOptimusNode_Comment* CommentNode = Cast<UOptimusNode_Comment>(Graph->AddCommentNode(Position, Size, Color));
	if (!CommentNode)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), FString::Printf(TEXT("Failed to add a comment to graph '%s'."), *GraphPath));
		return {};
	}
	if (CommentNode->GetComment() != Comment)
	{
		CommentNode->SetComment(Comment);
	}
	return MakeNodeInfo(CommentNode);
}


void UDeformerGraphScriptingSubsystem::SetComment(UOptimusDeformer* Deformer, const FString& NodePath, const FString& Comment)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode_Comment* CommentNode = ResolveComment(Deformer, NodePath);
	if (!CommentNode || CommentNode->GetComment() == Comment)
	{
		return;
	}

	if (!ValidateGraphWritable(CommentNode->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetComment", "Set Deformer Graph Comment"));
	CommentNode->SetComment(Comment);
}


void UDeformerGraphScriptingSubsystem::SetKernelName(UOptimusDeformer* Deformer, const FString& NodePath, const FString& KernelName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel || !ValidateHlslName(KernelName, TEXT("KernelName")))
	{
		return;
	}
	FStructProperty* KernelNameProperty = FindKernelStructProperty(Kernel, KernelNamePropertyName, FOptimusValidatedName::StaticStruct());
	if (!ensure(KernelNameProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
		return;
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelName", "Rename Deformer Graph Kernel"));
	EnsureUndoable(Deformer);

	// The node reacts to a change of the name inside the validated name struct, not of the struct as a whole.
	{
		FScopedPropertyEdit Edit(Kernel, {KernelNameProperty, GetValidatedNameProperty()}, EPropertyChangeType::ValueSet);
		KernelNameProperty->ContainerPtrToValuePtr<FOptimusValidatedName>(Kernel)->Name = FName(*KernelName);
	}
}


void UDeformerGraphScriptingSubsystem::SetKernelGroupSize(UOptimusDeformer* Deformer, const FString& NodePath, FIntVector GroupSize)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return;
	}
	if (GroupSize.X < 1 || GroupSize.Y < 1 || GroupSize.Z < 1)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("GroupSize"), FString::Printf(TEXT("Each group size component must be at least 1, not (%d, %d, %d)."), GroupSize.X, GroupSize.Y, GroupSize.Z));
		return;
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelGroupSize", "Set Deformer Graph Kernel Group Size"));
	EnsureUndoable(Deformer);
	SetKernelProperty(Kernel, GroupSizePropertyName, GroupSize);
}


FString UDeformerGraphScriptingSubsystem::RenameVariable(UOptimusDeformer* Deformer, const FString& VariableName, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusVariableDescription* Variable = ResolveVariable(Deformer, VariableName);
	if (!Variable || !ValidateHlslName(NewName, TEXT("NewName")))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameVariable", "Rename Deformer Graph Variable"));
	EnsureUndoable(Deformer);

	if (!Deformer->RenameVariable(Variable, FName(*NewName)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename variable '%s' to '%s'."), *VariableName, *NewName));
		return FString();
	}
	return Variable->VariableName.ToString();
}


void UDeformerGraphScriptingSubsystem::SetVariableDataType(UOptimusDeformer* Deformer, const FString& VariableName, const FString& DataType)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusVariableDescription* Variable = ResolveVariable(Deformer, VariableName);
	if (!Variable)
	{
		return;
	}
	const FOptimusDataTypeHandle VariableDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::Variable | EOptimusDataTypeUsageFlags::Property, TEXT("DataType"));
	if (!VariableDataType.IsValid())
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetVariableDataType", "Set Deformer Graph Variable Type"));
	EnsureUndoable(Deformer);

	if (!Deformer->SetVariableDataType(Variable, FOptimusDataTypeRef(VariableDataType)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("DataType"), FString::Printf(TEXT("Failed to set the type of variable '%s' to '%s'."), *VariableName, *DataType));
	}
}


FString UDeformerGraphScriptingSubsystem::RenameResource(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusResourceDescription* Resource = ResolveResource(Deformer, ResourceName);
	if (!Resource || !ValidateHlslName(NewName, TEXT("NewName")))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameResource", "Rename Deformer Graph Resource"));
	EnsureUndoable(Deformer);

	if (!Deformer->RenameResource(Resource, FName(*NewName)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename resource '%s' to '%s'."), *ResourceName, *NewName));
		return FString();
	}
	return Resource->ResourceName.ToString();
}


void UDeformerGraphScriptingSubsystem::SetResourceDataType(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataType)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusResourceDescription* Resource = ResolveResource(Deformer, ResourceName);
	if (!Resource)
	{
		return;
	}
	const FOptimusDataTypeHandle ResourceDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::Resource, TEXT("DataType"));
	if (!ResourceDataType.IsValid())
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetResourceDataType", "Set Deformer Graph Resource Type"));
	EnsureUndoable(Deformer);

	if (!Deformer->SetResourceDataType(Resource, FOptimusDataTypeRef(ResourceDataType)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("DataType"), FString::Printf(TEXT("Failed to set the type of resource '%s' to '%s'."), *ResourceName, *DataType));
	}
}


void UDeformerGraphScriptingSubsystem::SetResourceDataDomain(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& DataDomain)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusResourceDescription* Resource = ResolveResource(Deformer, ResourceName);
	FOptimusDataDomain ResourceDataDomain;
	if (!Resource || !ParseDataDomain(DataDomain, ResourceDataDomain, TEXT("DataDomain")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetResourceDataDomain", "Set Deformer Graph Resource Data Domain"));
	EnsureUndoable(Deformer);

	if (!Deformer->SetResourceDataDomain(Resource, ResourceDataDomain))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), FString::Printf(TEXT("Data domain '%s' is not valid for resource '%s'."), *DataDomain, *ResourceName));
	}
}


FString UDeformerGraphScriptingSubsystem::RenameComponentBinding(UOptimusDeformer* Deformer, const FString& BindingName, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusComponentSourceBinding* Binding = ResolveComponentBinding(Deformer, BindingName);
	if (!Binding)
	{
		return FString();
	}
	if (NewName.TrimStartAndEnd().IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), TEXT("The binding name is empty."));
		return FString();
	}
	if (Binding->IsPrimaryBinding())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BindingName"), TEXT("The primary component binding cannot be renamed."));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameComponentBinding", "Rename Deformer Graph Component Binding"));
	EnsureUndoable(Deformer);

	if (!Deformer->RenameComponentBinding(Binding, FName(*NewName)))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename component binding '%s' to '%s'."), *BindingName, *NewName));
		return FString();
	}
	return Binding->BindingName.ToString();
}


void UDeformerGraphScriptingSubsystem::SetComponentBindingSource(UOptimusDeformer* Deformer, const FString& BindingName, const FString& ComponentSource)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusComponentSourceBinding* Binding = ResolveComponentBinding(Deformer, BindingName);
	if (!Binding)
	{
		return;
	}
	const UOptimusComponentSource* Source = ResolveComponentSource(ComponentSource);
	if (!Source)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetComponentBindingSource", "Set Deformer Graph Component Binding Source"));
	EnsureUndoable(Deformer);

	if (!Deformer->SetComponentBindingSource(Binding, Source))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("ComponentSource"), FString::Printf(TEXT("Failed to set the source of component binding '%s' to '%s'."), *BindingName, *ComponentSource));
	}
}

void UDeformerGraphScriptingSubsystem::SetFunctionSettings(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Category, bool bIsPublic)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusFunctionNodeGraph* FunctionGraph = ResolveFunctionGraph(Deformer, GraphPath);
	if (!FunctionGraph)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetFunctionSettings", "Set Deformer Graph Function Settings"));
	FunctionGraph->Modify();
	FunctionGraph->Category = Category.IsEmpty() ? UOptimusNode::CategoryName::Deformers : FName(*Category);
	FunctionGraph->AccessSpecifier = bIsPublic ? UOptimusFunctionNodeGraph::AccessSpecifierPublicName : UOptimusFunctionNodeGraph::AccessSpecifierPrivateName;
	(void)FunctionGraph->MarkPackageDirty();
}


FString UDeformerGraphScriptingSubsystem::AddGraphBinding(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& Direction, const FString& BindingName, const FString& DataType, const FString& DataDomain)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNodeSubGraph* SubGraph = ResolveSubGraph(Deformer, GraphPath);
	EOptimusNodePinDirection PinDirection = EOptimusNodePinDirection::Unknown;
	if (!SubGraph || !ParsePinDirection(Direction, PinDirection) || !ValidateHlslName(BindingName, TEXT("BindingName")))
	{
		return FString();
	}

	const FOptimusDataTypeHandle BindingDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::PinType, TEXT("DataType"));
	FOptimusDataDomain BindingDataDomain;
	if (!BindingDataType.IsValid() || !ParseDataDomain(DataDomain, BindingDataDomain, TEXT("DataDomain")))
	{
		return FString();
	}
	// The sub-graph would silently replace a missing data domain with Vertex.
	if (PinDirection == EOptimusNodePinDirection::Output && BindingDataDomain.IsSingleton())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), TEXT("Sub-graph outputs need a data domain, e.g. \"Vertex\"."));
		return FString();
	}

	const bool bIsInput = PinDirection == EOptimusNodePinDirection::Input;
	FStructProperty* MemberProperty = FindFProperty<FStructProperty>(UOptimusNodeSubGraph::StaticClass(),
		bIsInput ? UOptimusNodeSubGraph::InputBindingsPropertyName : UOptimusNodeSubGraph::OutputBindingsPropertyName);
	if (!ensure(MemberProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("The sub-graph layout is not the expected one."));
		return FString();
	}
	FOptimusParameterBindingArray& Bindings = bIsInput ? SubGraph->InputBindings : SubGraph->OutputBindings;

	if (!ValidateGraphWritable(SubGraph))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddGraphBinding", "Add Deformer Graph Function Binding"));
	EnsureUndoable(Deformer);

	const int32 BindingIndex = AddParameterBinding(SubGraph, {MemberProperty}, {}, Bindings, FName(*BindingName), BindingDataType, BindingDataDomain);

	const UOptimusNode* TerminalNode = FindTerminalNode(SubGraph, bIsInput ? TEXT("Entry") : TEXT("Return"));
	const UOptimusNodePin* Pin = TerminalNode ? FindNodePin(TerminalNode, bIsInput ? EOptimusNodePinDirection::Output : EOptimusNodePinDirection::Input, Bindings[BindingIndex].Name.Name) : nullptr;
	if (!Pin)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("BindingName"), FString::Printf(TEXT("The pin of binding '%s' was not found after it was added."), *BindingName));
		return FString();
	}
	return Pin->GetPinPath();
}


void UDeformerGraphScriptingSubsystem::RemoveGraphBinding(UOptimusDeformer* Deformer, const FString& GraphPath, const FString& BindingName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNodeSubGraph* SubGraph = ResolveSubGraph(Deformer, GraphPath);
	if (!SubGraph)
	{
		return;
	}

	const int32 InputIndex = FindParameterBinding(SubGraph->InputBindings, BindingName);
	const int32 OutputIndex = InputIndex == INDEX_NONE ? FindParameterBinding(SubGraph->OutputBindings, BindingName) : INDEX_NONE;
	if (InputIndex == INDEX_NONE && OutputIndex == INDEX_NONE)
	{
		TArray<FString> Names;
		for (const FDeformerGraphBindingInfo& Binding : GetGraphInfo(Deformer, GraphPath).Bindings)
		{
			Names.Add(Binding.Name);
		}
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("Graph '%s' has no binding '%s'. Bindings: %s."), *GraphPath, *BindingName, *JoinNames(Names)));
		return;
	}

	const bool bIsInput = InputIndex != INDEX_NONE;
	FStructProperty* MemberProperty = FindFProperty<FStructProperty>(UOptimusNodeSubGraph::StaticClass(),
		bIsInput ? UOptimusNodeSubGraph::InputBindingsPropertyName : UOptimusNodeSubGraph::OutputBindingsPropertyName);
	if (!ensure(MemberProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("The sub-graph layout is not the expected one."));
		return;
	}

	if (!ValidateGraphWritable(SubGraph))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveGraphBinding", "Remove Deformer Graph Function Binding"));
	EnsureUndoable(Deformer);
	RemoveParameterBinding(SubGraph, {MemberProperty}, {}, bIsInput ? SubGraph->InputBindings : SubGraph->OutputBindings, bIsInput ? InputIndex : OutputIndex);
}


void UDeformerGraphScriptingSubsystem::SetKernelBindingOptions(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName, bool bSupportAtomic, bool bSupportRead)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	FStructProperty* MemberProperty = Kernel ? FindKernelStructProperty(Kernel, OutputBindingArrayPropertyName, FOptimusParameterBindingArray::StaticStruct()) : nullptr;
	if (!Kernel)
	{
		return;
	}
	if (!ensure(MemberProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
		return;
	}

	FOptimusParameterBindingArray& Bindings = *MemberProperty->ContainerPtrToValuePtr<FOptimusParameterBindingArray>(Kernel);
	const int32 BindingIndex = FindParameterBinding(Bindings, BindingName);
	if (BindingIndex == INDEX_NONE)
	{
		TArray<FString> Names;
		for (const FOptimusParameterBinding& Binding : Bindings)
		{
			Names.Add(Binding.Name.Name.ToString());
		}
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("Kernel '%s' has no output binding '%s'. Output bindings: %s."), *NodePath, *BindingName, *JoinNames(Names)));
		return;
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelBindingOptions", "Set Deformer Graph Kernel Binding Options"));
	EnsureUndoable(Deformer);

	FArrayProperty* InnerArrayProperty = GetBindingInnerArrayProperty();
	const TMap<FString, int32> ElementIndices = {{InnerArrayProperty->GetName(), BindingIndex}};
	FOptimusParameterBinding& Binding = Bindings[BindingIndex];
	{
		FScopedPropertyEdit Edit(Kernel, {MemberProperty, InnerArrayProperty, GetParameterBindingProperty(GET_MEMBER_NAME_CHECKED(FOptimusParameterBinding, bSupportAtomicIfCompatibleDataType))},
			EPropertyChangeType::ValueSet, ElementIndices);
		Binding.bSupportAtomicIfCompatibleDataType = bSupportAtomic;
	}
	{
		FScopedPropertyEdit Edit(Kernel, {MemberProperty, InnerArrayProperty, GetParameterBindingProperty(GET_MEMBER_NAME_CHECKED(FOptimusParameterBinding, bSupportRead))},
			EPropertyChangeType::ValueSet, ElementIndices);
		Binding.bSupportRead = bSupportRead;
	}
}


FString UDeformerGraphScriptingSubsystem::AddKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel || !ValidateHlslName(GroupName, TEXT("GroupName")))
	{
		return FString();
	}
	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	if (!ensure(Groups.IsValid()))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
		return FString();
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddKernelInputGroup", "Add Deformer Graph Kernel Input Group"));
	EnsureUndoable(Deformer);

	const int32 GroupIndex = Groups.Num();
	const TMap<FString, int32> ElementIndices = {{Groups.Property->GetName(), GroupIndex}};
	{
		FScopedPropertyEdit Edit(Kernel, {Groups.Property}, EPropertyChangeType::ArrayAdd, ElementIndices);
		FScriptArrayHelper Helper(Groups.Property, Groups.ArrayData);
		Helper.AddValue();
	}

	// The kernel names a new group itself; renaming it is reported as a change of the name inside the group.
	{
		FScopedPropertyEdit Edit(Kernel, {Groups.Property, Groups.NameProperty, GetValidatedNameProperty()}, EPropertyChangeType::ValueSet, ElementIndices);
		Groups.GetValidatedName(GroupIndex).Name = FName(*GroupName);
	}
	return Groups.GetName(GroupIndex).ToString();
}


void UDeformerGraphScriptingSubsystem::RemoveKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return;
	}
	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	const int32 GroupIndex = ResolveKernelInputGroup(Groups, NodePath, GroupName, TEXT("GroupName"));
	if (GroupIndex == INDEX_NONE || !ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveKernelInputGroup", "Remove Deformer Graph Kernel Input Group"));
	EnsureUndoable(Deformer);

	FScopedPropertyEdit Edit(Kernel, {Groups.Property}, EPropertyChangeType::ArrayRemove, {{Groups.Property->GetName(), GroupIndex}});
	FScriptArrayHelper Helper(Groups.Property, Groups.ArrayData);
	Helper.RemoveValues(GroupIndex);
}


FString UDeformerGraphScriptingSubsystem::RenameKernelInputGroup(UOptimusDeformer* Deformer, const FString& NodePath, const FString& GroupName, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return FString();
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return FString();
	}
	const FKernelInputGroups Groups = GetKernelInputGroups(Kernel);
	const int32 GroupIndex = ResolveKernelInputGroup(Groups, NodePath, GroupName, TEXT("GroupName"));
	if (GroupIndex == INDEX_NONE || !ValidateHlslName(NewName, TEXT("NewName")) || !ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameKernelInputGroup", "Rename Deformer Graph Kernel Input Group"));
	EnsureUndoable(Deformer);
	{
		FScopedPropertyEdit Edit(Kernel, {Groups.Property, Groups.NameProperty, GetValidatedNameProperty()}, EPropertyChangeType::ValueSet, {{Groups.Property->GetName(), GroupIndex}});
		Groups.GetValidatedName(GroupIndex).Name = FName(*NewName);
	}
	return Groups.GetName(GroupIndex).ToString();
}


void UDeformerGraphScriptingSubsystem::SetKernelAdditionalSources(UOptimusDeformer* Deformer, const FString& NodePath, const TArray<FString>& SourcePaths)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusNode* Kernel = ResolveKernel(Deformer, NodePath);
	if (!Kernel)
	{
		return;
	}
	FArrayProperty* SourcesProperty = FindFProperty<FArrayProperty>(Kernel->GetClass(), AdditionalSourcesPropertyName);
	if (!ensure(SourcesProperty))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The kernel node layout is not the expected one."));
		return;
	}

	TArray<TObjectPtr<UComputeSource>> Sources;
	for (const FString& SourcePath : SourcePaths)
	{
		UComputeSource* Source = LoadVisibleAsset<UComputeSource>(SourcePath, TEXT("SourcePaths"));
		if (!Source || !ValidateReference(Deformer, Source, TEXT("SourcePaths")))
		{
			return;
		}
		Sources.Add(Source);
	}

	if (!ValidateGraphWritable(Kernel->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetKernelAdditionalSources", "Set Deformer Graph Kernel Additional Sources"));
	EnsureUndoable(Deformer);

	{
		FScopedPropertyEdit Edit(Kernel, {SourcesProperty}, EPropertyChangeType::ValueSet);
		*SourcesProperty->ContainerPtrToValuePtr<TArray<TObjectPtr<UComputeSource>>>(Kernel) = MoveTemp(Sources);
	}
	(void)Kernel->MarkPackageDirty();
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::ConvertSubGraphToFunction(UOptimusDeformer* Deformer, const FString& NodePath, const FString& FunctionName, const FString& Category, bool bIsPublic)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
	if (!Node)
	{
		return {};
	}
	if (!IsNodeOfClass(Node, SubGraphReferenceNodeClassName))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"), FString::Printf(TEXT("Node '%s' is not a sub-graph node."), *NodePath));
		return {};
	}
	UOptimusNodeGraph* Graph = Node->GetOwningGraph();
	if (!ValidateGraphWritable(Graph))
	{
		return {};
	}

	FText Reason;
	if (!UOptimusNodeGraph::IsValidUserGraphName(FunctionName, &Reason))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("FunctionName"), FString::Printf(TEXT("Invalid function name '%s': %s"), *FunctionName, *Reason.ToString()));
		return {};
	}
	if (Deformer->FindGraphByName(FName(*FunctionName)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("FunctionName"), FString::Printf(TEXT("A graph named '%s' already exists."), *FunctionName));
		return {};
	}

	const TArray<UOptimusFunctionNodeGraph*> ExistingFunctions = Deformer->GetFunctionGraphs();
	const TArray<UOptimusNode*> ExistingNodes = Graph->GetAllNodes();
	const FVector2D Position = Node->GetGraphPosition();

	FScopedTransaction Transaction(LOCTEXT("ConvertSubGraphToFunction", "Convert Deformer Graph Sub-graph to Function"));
	EnsureUndoable(Deformer);

	if (!Graph->ConvertToFunction(Node))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), FString::Printf(TEXT("Failed to convert sub-graph node '%s' to a function."), *NodePath));
		return {};
	}

	UOptimusFunctionNodeGraph* FunctionGraph = nullptr;
	for (UOptimusFunctionNodeGraph* Candidate : Deformer->GetFunctionGraphs())
	{
		if (!ExistingFunctions.Contains(Candidate))
		{
			FunctionGraph = Candidate;
		}
	}
	const UOptimusNode* FunctionNode = nullptr;
	for (const UOptimusNode* Candidate : Graph->GetAllNodes())
	{
		if (!ExistingNodes.Contains(Candidate) && Candidate->GetGraphPosition().Equals(Position))
		{
			FunctionNode = Candidate;
		}
	}
	if (!FunctionGraph || !FunctionNode)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NodePath"), TEXT("The function or its node was not found after the conversion."));
		return {};
	}

	// The conversion names the function "NewFunction".
	if (FunctionGraph->GetName() != FunctionName && !Deformer->RenameGraph(FunctionGraph, FunctionName))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("FunctionName"), FString::Printf(TEXT("Failed to rename function '%s' to '%s'."), *FunctionGraph->GetName(), *FunctionName));
		return MakeNodeInfo(FunctionNode);
	}
	FunctionGraph->Modify();
	FunctionGraph->Category = Category.IsEmpty() ? UOptimusNode::CategoryName::Deformers : FName(*Category);
	FunctionGraph->AccessSpecifier = bIsPublic ? UOptimusFunctionNodeGraph::AccessSpecifierPublicName : UOptimusFunctionNodeGraph::AccessSpecifierPrivateName;
	return MakeNodeInfo(FunctionNode);
}


void UDeformerGraphScriptingSubsystem::SetResourceComponentBinding(UOptimusDeformer* Deformer, const FString& ResourceName, const FString& BindingName)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return;
	}

	UOptimusResourceDescription* Resource = ResolveResource(Deformer, ResourceName);
	UOptimusComponentSourceBinding* Binding = Resource ? ResolveComponentBinding(Deformer, BindingName) : nullptr;
	if (!Binding)
	{
		return;
	}
	FScopedTransaction Transaction(LOCTEXT("SetResourceComponentBinding", "Set Deformer Graph Resource Component Binding"));
	EnsureUndoable(Deformer);

	// go through the deformer so the edit is recorded as an action resolved by name, otherwise undoing and
	// redoing the add that created the resource leaves the binding on the old detached description (UE-414260)
	if (!Deformer->SetResourceComponentBinding(Resource, Binding))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("ResourceName"), FString::Printf(TEXT("Failed to set the component binding of resource '%s'."), *ResourceName));
	}
}


FDeformerGraphNodeInfo UDeformerGraphScriptingSubsystem::SetDataInterfaceSetting(UOptimusDeformer* Deformer, const FString& NodePath, const FString& SettingName, const FString& Value)
{
	using namespace UE::OptimusScripting::Private;

	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite))
	{
		return {};
	}

	UOptimusNode* Node = ResolveNode(Deformer, NodePath, TEXT("NodePath"));
	if (!Node || !ValidateGraphWritable(Node->GetOwningGraph()))
	{
		return {};
	}
	UOptimusComputeDataInterface* DataInterface = GetDataInterfaceData(Node);
	if (!DataInterface)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"), FString::Printf(TEXT("Node '%s' is not a data interface node."), *NodePath));
		return {};
	}

	FProperty* Property = FindFProperty<FProperty>(DataInterface->GetClass(), FName(*SettingName));
	if (!Property || !IsDataInterfaceSetting(Property))
	{
		TArray<FString> Names;
		for (const FDeformerGraphSettingInfo& Setting : GetDataInterfaceSettings(DataInterface))
		{
			Names.Add(Setting.Name);
		}
		RaiseError(ErrorCode::NotFound, TEXT("SettingName"), FString::Printf(TEXT("Data interface node '%s' has no setting '%s'. Settings: %s."), *NodePath, *SettingName, *JoinNames(Names)));
		return {};
	}

	// Import into a temporary value first, so that a bad value changes nothing.
	void* NewValue = FMemory::Malloc(Property->GetSize(), Property->GetMinAlignment());
	Property->InitializeValue(NewValue);
	ON_SCOPE_EXIT
	{
		Property->DestroyValue(NewValue);
		FMemory::Free(NewValue);
	};
	if (!Property->ImportText_Direct(*Value, NewValue, DataInterface, PPF_None))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Value"), FString::Printf(TEXT("'%s' is not a valid value for setting '%s' of type '%s'."), *Value, *SettingName, *Property->GetCPPType()));
		return {};
	}
	if (!ValidateValueReferences(Deformer, Property, NewValue, TEXT("Value")))
	{
		return {};
	}

	FScopedTransaction Transaction(LOCTEXT("SetDataInterfaceSetting", "Set Deformer Graph Data Interface Setting"));
	EnsureUndoable(Deformer);

	DataInterface->PreEditChange(Property);
	DataInterface->Modify();
	Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(DataInterface), NewValue);

	FEditPropertyChain PropertyChain;
	PropertyChain.AddHead(Property);
	PropertyChain.SetActivePropertyNode(Property);
	PropertyChain.SetActiveMemberPropertyNode(Property);
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	FPropertyChangedChainEvent ChainEvent(PropertyChain, Event);
	DataInterface->PostEditChangeChainProperty(ChainEvent);

	// Data interfaces only rebuild their pins for the change events their details customization sends, which
	// differ between them. Rebuilding here covers every one of them; links are kept on pins that still exist.
	if (DataInterface->CanPinDefinitionChange())
	{
		Node->RecreatePinsFromPinDefinitions();
	}
	Node->UpdateDisplayNameFromDataInterface();

	return MakeNodeInfo(Node);
}


FDeformerGraphLoopInfo UDeformerGraphScriptingSubsystem::GetLoopInfo(UOptimusDeformer* Deformer, const FString& NodePath)
{
	using namespace UE::OptimusScripting::Private;

	FDeformerGraphLoopInfo Info;
	FLoopSettings Loop;
	constexpr bool bForWrite = false;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveLoop(Deformer, NodePath, Loop))
	{
		return Info;
	}

	Info.EntryNodePath = Loop.EntryNode->GetNodePath();
	Info.ReturnNodePath = Loop.ReturnNode->GetNodePath();
	Info.Count = *Loop.Count;
	for (const FOptimusParameterBinding& Binding : *Loop.Bindings)
	{
		Info.Bindings.Add(MakeBindingInfo(Binding, EOptimusNodePinDirection::Input, FString(), FindNodePin(Loop.EntryNode, EOptimusNodePinDirection::Input, Binding.Name.Name)));
	}
	return Info;
}


void UDeformerGraphScriptingSubsystem::SetLoopCount(UOptimusDeformer* Deformer, const FString& NodePath, int32 Count)
{
	using namespace UE::OptimusScripting::Private;

	FLoopSettings Loop;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveLoop(Deformer, NodePath, Loop))
	{
		return;
	}
	if (Count < 1)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Count"), FString::Printf(TEXT("The loop count must be at least 1, not %d."), Count));
		return;
	}

	if (!ValidateGraphWritable(Loop.EntryNode->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetLoopCount", "Set Deformer Graph Loop Count"));
	EnsureUndoable(Deformer);

	FScopedPropertyEdit Edit(Loop.EntryNode, {Loop.Property, Loop.CountProperty}, EPropertyChangeType::ValueSet);
	*Loop.Count = Count;
}


FString UDeformerGraphScriptingSubsystem::AddLoopBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName, const FString& DataType, const FString& DataDomain)
{
	using namespace UE::OptimusScripting::Private;

	FLoopSettings Loop;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveLoop(Deformer, NodePath, Loop) || !ValidateHlslName(BindingName, TEXT("BindingName")))
	{
		return FString();
	}

	const FOptimusDataTypeHandle BindingDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::PinType, TEXT("DataType"));
	FOptimusDataDomain BindingDataDomain;
	if (!BindingDataType.IsValid() || !ParseDataDomain(DataDomain, BindingDataDomain, TEXT("DataDomain")))
	{
		return FString();
	}
	// The loop would silently replace a missing data domain with Vertex.
	if (BindingDataDomain.IsSingleton())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), TEXT("Loop bindings need a data domain, e.g. \"Vertex\": a loop carries a value per element."));
		return FString();
	}

	if (!ValidateGraphWritable(Loop.EntryNode->GetOwningGraph()))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddLoopBinding", "Add Deformer Graph Loop Binding"));
	EnsureUndoable(Deformer);

	const int32 BindingIndex = AddParameterBinding(Loop.EntryNode, {Loop.Property, Loop.BindingsProperty}, {}, *Loop.Bindings, FName(*BindingName), BindingDataType, BindingDataDomain);
	const UOptimusNodePin* Pin = FindNodePin(Loop.EntryNode, EOptimusNodePinDirection::Input, (*Loop.Bindings)[BindingIndex].Name.Name);
	if (!Pin)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("BindingName"), FString::Printf(TEXT("The pin of binding '%s' was not found after it was added."), *BindingName));
		return FString();
	}
	return Pin->GetPinPath();
}


void UDeformerGraphScriptingSubsystem::RemoveLoopBinding(UOptimusDeformer* Deformer, const FString& NodePath, const FString& BindingName)
{
	using namespace UE::OptimusScripting::Private;

	FLoopSettings Loop;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveLoop(Deformer, NodePath, Loop))
	{
		return;
	}

	const int32 BindingIndex = FindParameterBinding(*Loop.Bindings, BindingName);
	if (BindingIndex == INDEX_NONE)
	{
		TArray<FString> Names;
		for (const FOptimusParameterBinding& Binding : *Loop.Bindings)
		{
			Names.Add(Binding.Name.Name.ToString());
		}
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("The loop has no binding '%s'. Bindings: %s."), *BindingName, *JoinNames(Names)));
		return;
	}

	if (!ValidateGraphWritable(Loop.EntryNode->GetOwningGraph()))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveLoopBinding", "Remove Deformer Graph Loop Binding"));
	EnsureUndoable(Deformer);
	RemoveParameterBinding(Loop.EntryNode, {Loop.Property, Loop.BindingsProperty}, {}, *Loop.Bindings, BindingIndex);
}


FString UDeformerGraphScriptingSubsystem::RenameBinding(UOptimusDeformer* Deformer, const FString& PinPath, const FString& NewName)
{
	using namespace UE::OptimusScripting::Private;

	FParameterBindingRef Binding;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveParameterBinding(Deformer, PinPath, Binding)
		|| !ValidateHlslName(NewName, TEXT("NewName")) || !ValidateGraphWritable(Binding.Graph))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameBinding", "Rename Deformer Graph Binding"));
	EnsureUndoable(Deformer);
	EditParameterBinding(Binding, {GetParameterBindingProperty(GET_MEMBER_NAME_CHECKED(FOptimusParameterBinding, Name)), GetValidatedNameProperty()},
		[&NewName](FOptimusParameterBinding& Edited)
		{
			Edited.Name.Name = FName(*NewName);
		});
	return Binding.Pin->GetPinPath();
}


void UDeformerGraphScriptingSubsystem::SetBindingDataType(UOptimusDeformer* Deformer, const FString& PinPath, const FString& DataType)
{
	using namespace UE::OptimusScripting::Private;

	FParameterBindingRef Binding;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveParameterBinding(Deformer, PinPath, Binding))
	{
		return;
	}
	const FOptimusDataTypeHandle NewDataType = ResolveDataType(DataType, EOptimusDataTypeUsageFlags::PinType, TEXT("DataType"));
	if (!NewDataType.IsValid() || !ValidateGraphWritable(Binding.Graph))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBindingDataType", "Set Deformer Graph Binding Data Type"));
	EnsureUndoable(Deformer);
	EditParameterBinding(Binding, {GetParameterBindingProperty(GET_MEMBER_NAME_CHECKED(FOptimusParameterBinding, DataType)),
		FOptimusDataTypeRef::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FOptimusDataTypeRef, TypeName))},
		[&NewDataType](FOptimusParameterBinding& Edited)
		{
			Edited.DataType = FOptimusDataTypeRef(NewDataType);
		});
}


void UDeformerGraphScriptingSubsystem::SetBindingDataDomain(UOptimusDeformer* Deformer, const FString& PinPath, const FString& DataDomain)
{
	using namespace UE::OptimusScripting::Private;

	FParameterBindingRef Binding;
	FOptimusDataDomain NewDataDomain;
	constexpr bool bForWrite = true;
	if (!ValidateDeformer(Deformer, bForWrite) || !ResolveParameterBinding(Deformer, PinPath, Binding)
		|| !ParseDataDomain(DataDomain, NewDataDomain, TEXT("DataDomain")))
	{
		return;
	}
	// The owner would silently replace a missing data domain with Vertex.
	if (Binding.bNeedsDataDomain && NewDataDomain.IsSingleton())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataDomain"), TEXT("Kernel outputs, sub-graph outputs and loop bindings need a data domain, e.g. \"Vertex\"."));
		return;
	}
	if (!ValidateGraphWritable(Binding.Graph))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBindingDataDomain", "Set Deformer Graph Binding Data Domain"));
	EnsureUndoable(Deformer);
	EditParameterBinding(Binding, {GetParameterBindingProperty(GET_MEMBER_NAME_CHECKED(FOptimusParameterBinding, DataDomain))},
		[&NewDataDomain](FOptimusParameterBinding& Edited)
		{
			Edited.DataDomain = NewDataDomain;
		});
}

#undef LOCTEXT_NAMESPACE
