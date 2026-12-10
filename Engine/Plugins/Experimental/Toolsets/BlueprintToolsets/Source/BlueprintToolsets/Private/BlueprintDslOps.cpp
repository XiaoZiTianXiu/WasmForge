// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslOps.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslSupport.h"
#include "BlueprintProbeScope.h"
#include "BlueprintToolset.h"

#include "Algo/Compare.h"
#include "Algo/LevenshteinDistance.h"
#include "Algo/StableSort.h"
#include "Animation/AnimBlueprint.h"
#include "BlueprintEditorLibrary.h"
#include "BlueprintEditorLibrary/BlueprintGraphEditor.h"
#include "BlueprintEditorLibrary/BlueprintGraphPin.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintNodeBinder.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "BlueprintTypePromotion.h"
#include "K2Node.h"
#include "K2Node_AddComponent.h"
#include "K2Node_AddPinInterface.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CommutativeAssociativeBinaryOperator.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DoOnceMultiInput.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EditablePinBase.h"
#include "K2Node_FormatText.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeContainer.h"
#include "K2Node_Message.h"
#include "K2Node_Select.h"
#include "K2Node_StructOperation.h"
#include "K2Node_PromotableOperator.h"
#include "K2Node_Switch.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_SwitchName.h"
#include "K2Node_SwitchString.h"
#include "K2Node_Tunnel.h"
#include "Kismet2/WildcardNodeUtils.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Internationalization/Text.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/StructureEditorUtils.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/ITransaction.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringOutputDevice.h"
#include "Settings/BlueprintEditorProjectSettings.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Interface.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::BlueprintDsl
{
	UK2Node_CallFunction* TogglableCall(UEdGraphNode* Node)
	{
		UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
		return Call && !Call->IsA<UK2Node_Message>() ? Call : nullptr;
	}

	namespace
	{
		/** The editor's Show/Hide Exec pins action asks the node's CanToggleNodePurity, which is
		 *  protected; naming it through this class makes it callable, and the call stays virtual. */
		struct FCallPurityToggleAccess : UK2Node_CallFunction
		{
			using UK2Node_CallFunction::CanToggleNodePurity;
		};

		// Mirrors the base UK2Node_CallFunction::CanToggleNodePurity: what the function itself allows.
		bool FunctionAllowsPurityOverride(const UK2Node_CallFunction& Call)
		{
			bool bHasOutput = false;
			if (const UFunction* Function = Call.GetTargetFunction())
			{
				for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm) && !bHasOutput; ++It)
				{
					bHasOutput = It->HasAnyPropertyFlags(CPF_ReturnParm | CPF_OutParm);
				}
			}
			return bHasOutput && (Call.bDefaultsToPureFunc || GetDefault<UBlueprintEditorProjectSettings>()->bAllowImpureToPureNodeConversion);
		}

		bool CanToggleCallPurity(const UK2Node_CallFunction& Call)
		{
			return FunctionAllowsPurityOverride(Call) && !CallNodeRefusesPurityOverride(Call);
		}

		// Pin identity uses visible pins in declaration order.

		TArray<UEdGraphPin*> VisiblePins(const UEdGraphNode* Node, EEdGraphPinDirection Direction)
		{
			TArray<UEdGraphPin*> Result;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && !Pin->bHidden && Pin->Direction == Direction)
				{
					Result.Add(Pin);
				}
			}
			return Result;
		}

		// Hidden pins have no DSL reference.
		FBlueprintDslPinRef MakePinRef(UEdGraphPin* Pin)
		{
			FBlueprintDslPinRef Ref;
			/**
			 * Unchecked: a stale LinkedTo entry can reference a pin whose node is gone, and the
			 * checked getter asserts on exactly that; unowned reads as unset, like hidden.
			 */
			UEdGraphNode* Owner = Pin->GetOwningNodeUnchecked();
			if (!Owner || Pin->bHidden)
			{
				return Ref;
			}
			int32 LogicalIndex = 0;
			for (const UEdGraphPin* NodePin : Owner->Pins)
			{
				if (!NodePin || NodePin->bHidden || NodePin->Direction != Pin->Direction)
				{
					continue;
				}
				if (NodePin == Pin)
				{
					Ref.Node = Owner;
					Ref.IndexId = LogicalIndex;
					Ref.Direction = Pin->Direction;
					break;
				}
				++LogicalIndex;
			}
			return Ref;
		}

		FString PinTypeDisplay(const UEdGraphPin* Pin)
		{
			// Source string: the pin's spelling for :type output and diagnostics, never for classification.
			return UE::BlueprintReferences::PinTypeToText(Pin->PinType);
		}

		/** The pin's name as the dialect spells it. A dynamic cast names its result pin "As" plus
		 *  the target class's translated display name (AsPawn is spelled in Hangul in a Korean editor), so
		 *  the dialect rebuilds that name from the source display name instead. Pins are found by
		 *  index, so the spelling never has to match the engine's pin name. */
		FString DslPinName(const UEdGraphPin* Pin)
		{
			const UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Pin->GetOwningNodeUnchecked());
			if (CastNode && CastNode->TargetType && Pin == CastNode->GetCastResultPin())
			{
				return UEdGraphSchema_K2::PN_CastedValuePrefix + CastNode->TargetType->GetDisplayNameText().BuildSourceString();
			}
			return Pin->PinName.ToString();
		}

		// Convert the engine pin type into the dialect's structural type facts.
		FBpPinFacts PinFactsFor(const FEdGraphPinType& Type, bool bAutoCreateRefTerm)
		{
			static const TMap<FName, EBpPinCategory> Categories = {
				{ UEdGraphSchema_K2::PC_Exec, EBpPinCategory::Exec },
				{ UEdGraphSchema_K2::PC_Boolean, EBpPinCategory::Bool },
				{ UEdGraphSchema_K2::PC_Byte, EBpPinCategory::Byte },
				{ UEdGraphSchema_K2::PC_Int, EBpPinCategory::Int },
				{ UEdGraphSchema_K2::PC_Int64, EBpPinCategory::Int64 },
				{ UEdGraphSchema_K2::PC_Float, EBpPinCategory::Real },
				{ UEdGraphSchema_K2::PC_Double, EBpPinCategory::Real },
				{ UEdGraphSchema_K2::PC_Real, EBpPinCategory::Real },
				{ UEdGraphSchema_K2::PC_String, EBpPinCategory::String },
				{ UEdGraphSchema_K2::PC_Name, EBpPinCategory::Name },
				{ UEdGraphSchema_K2::PC_Text, EBpPinCategory::Text },
				{ UEdGraphSchema_K2::PC_Struct, EBpPinCategory::Struct },
				{ UEdGraphSchema_K2::PC_Object, EBpPinCategory::Object },
				{ UEdGraphSchema_K2::PC_Class, EBpPinCategory::Class },
				{ UEdGraphSchema_K2::PC_SoftObject, EBpPinCategory::SoftObject },
				{ UEdGraphSchema_K2::PC_SoftClass, EBpPinCategory::SoftClass },
				{ UEdGraphSchema_K2::PC_Interface, EBpPinCategory::Interface },
				{ UEdGraphSchema_K2::PC_Delegate, EBpPinCategory::Delegate },
				{ UEdGraphSchema_K2::PC_MCDelegate, EBpPinCategory::Delegate },
				{ UEdGraphSchema_K2::PC_Wildcard, EBpPinCategory::Wildcard },
			};
			FBpPinFacts Facts;
			if (const EBpPinCategory* Found = Categories.Find(Type.PinCategory))
			{
				Facts.Category = *Found;
			}
			switch (Type.ContainerType)
			{
			case EPinContainerType::Array: Facts.Container = EBpContainerKind::Array; break;
			case EPinContainerType::Set:   Facts.Container = EBpContainerKind::Set; break;
			case EPinContainerType::Map:   Facts.Container = EBpContainerKind::Map; break;
			default: Facts.Container = EBpContainerKind::None; break;
			}
			/** K2 accepts a default on an AutoCreateRefTerm parameter: IsPinDefaultValid skips the
			 * by-ref rejection for one. Reporting it as by-ref would make a read drop an authored
			 * value it is allowed to keep. */
			Facts.bIsReference = Type.bIsReference && !bAutoCreateRefTerm;
			if (Facts.Category == EBpPinCategory::Struct)
			{
				Facts.Struct = Cast<UScriptStruct>(Type.PinSubCategoryObject.Get());
			}
			return Facts;
		}

		FString StructImportRejection(const UEdGraphPin* Pin, const FString& Value);

		/** Returns the schema's reason for rejecting Value, or empty if accepted. TrySetDefaultValue
		 * otherwise leaves the old value silently, so callers must validate first. */
		FString PinValueRejection(UEdGraphPin* Pin, const FString& Value)
		{
			const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
			FString UseValue;
			TObjectPtr<UObject> UseObject;
			FText UseText;
			Schema->GetPinDefaultValuesFromString(Pin->PinType, Pin->GetOwningNodeUnchecked(),
				Value, UseValue, UseObject, UseText, /*bPreserveTextIdentity*/ false);
			const FString Rejection = Schema->IsPinDefaultValid(Pin, UseValue, UseObject, UseText);
			if (!Rejection.IsEmpty())
			{
				return Rejection;
			}
			return StructImportRejection(Pin, UseValue);
		}

		/** The schema accepts most struct defaults without parsing them. Import those values now so
		 * a write cannot succeed with a value the Blueprint compiler will reject. */
		FString StructImportRejection(const UEdGraphPin* Pin, const FString& Value)
		{
			if (Value.IsEmpty() || Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct
				|| Pin->PinType.IsContainer())
			{
				return FString();
			}
			UScriptStruct* StructType = Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get());
			if (StructType == nullptr)
			{
				return FString();
			}
			// The schema already validates the types K2 stores in its own text formats.
			if (HasK2PinTextFormat(*StructType))
			{
				return FString();
			}
			FStructOnScope Probe(StructType);
			FStringOutputDevice ImportErrors;
			ImportErrors.SetAutoEmitLineTerminator(false);
			const TCHAR* Consumed = StructType->ImportText(*Value, Probe.GetStructMemory(),
				/*OwnerObject*/ nullptr, PPF_None, &ImportErrors, StructType->GetName());
			if (Consumed != nullptr && ImportErrors.IsEmpty())
			{
				return FString();
			}
			return FString::Printf(TEXT("Invalid value for a %s%s%s"), *StructType->GetName(),
				ImportErrors.IsEmpty() ? TEXT("") : TEXT(": "), *ImportErrors);
		}

		/** The pin type a bare literal spells: a Bool, an Int at the default width, a Float as a
		 *  double. Text with no such reading has no single answer, so the caller leaves the pin as
		 *  it found it. */
		bool LiteralPinTypeFor(const FString& Value, FEdGraphPinType& OutType)
		{
			if (Value.Equals(TEXT("true"), ESearchCase::CaseSensitive) || Value.Equals(TEXT("false"), ESearchCase::CaseSensitive))
			{
				OutType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
				return true;
			}
			int32 AsInt = 0;
			if (FDefaultValueHelper::ParseInt(Value, AsInt))
			{
				OutType.PinCategory = UEdGraphSchema_K2::PC_Int;
				return true;
			}
			double AsDouble = 0.0;
			if (FDefaultValueHelper::ParseDouble(Value, AsDouble))
			{
				OutType.PinCategory = UEdGraphSchema_K2::PC_Real;
				OutType.PinSubCategory = UEdGraphSchema_K2::PC_Double;
				return true;
			}
			return false;
		}

		/** Whether `==` or `!=` over this comparison's operands lowers back to it. A Text comparison does
		 *  only when an operand types it Text: a wired one, or string-table text the read spells. An
		 *  unwired by-reference operand reads as _, which types nothing. */
		bool EqualityOperandsSelectCall(const UK2Node_CallFunction& Call)
		{
			bool bTextComparison = false;
			for (const UEdGraphPin* Pin : Call.Pins)
			{
				if (Pin->Direction != EGPD_Input || Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Text)
				{
					continue;
				}
				bTextComparison = true;
				const bool bTakesDefault = !Pin->PinType.bIsReference || UEdGraphSchema_K2::IsAutoCreateRefTerm(Pin);
				FName TableId;
				FString Key;
				if (!Pin->LinkedTo.IsEmpty() || (bTakesDefault && FTextInspector::GetTableIdAndKey(Pin->DefaultTextValue, TableId, Key)))
				{
					return true;
				}
			}
			return !bTextComparison;
		}

		/** Returns the generic type id a promotable operator's token lowers to. Its displayed overload
		 * names no creatable node; the operation name remains stable across operand types. */
		FString GenericOperatorTypeId(const UEdGraphNode* Node)
		{
			FName Operation = NAME_None;
			if (const UK2Node_PromotableOperator* Operator = Cast<UK2Node_PromotableOperator>(Node))
			{
				Operation = Operator->GetOperationName();
			}
			else if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node))
			{
				/** Promotion-ready function calls use the generic operator id because their concrete
				 *  overload title is not creatable. IsOperatorSpawnerRegistered is intentionally avoided:
				 *  that cache depends on action-database query and reload order. */
				const UFunction* Target = Call->GetTargetFunction();
				// `==` and `!=` lower String and Text operands to these calls, so they read back as the operator.
				if (const TCHAR* EqualityOp = Target ? CaseInsensitiveEqualityOp(*Target) : nullptr)
				{
					const FString* Generic = EqualityOperandsSelectCall(*Call) ? GenericTypeIdForOp(EqualityOp) : nullptr;
					return Generic ? *Generic : FString();
				}
				if (Target != nullptr && TypePromoDebug::IsTypePromoEnabled()
					&& FTypePromotion::IsFunctionPromotionReady(Target))
				{
					Operation = FTypePromotion::GetOpNameFromFunction(Target);
				}
			}
			if (Operation.IsNone())
			{
				return FString();
			}
			const FString OperationName = Operation.ToString();
			for (const FBpBinOpDesc& Desc : BinOpDescs())
			{
				if (*Desc.PromotionOp != TEXT('\0') && OperationName.Equals(Desc.PromotionOp, ESearchCase::CaseSensitive))
				{
					return Desc.GenericTypeId;
				}
			}
			return FString();
		}

		/** Returns the optional-pin records shared by several unrelated node classes. Reflection
		 *  avoids duplicating class-specific casts for their common ShowPinForProperties field. */
		TArray<FOptionalPinFromProperty>* OptionalPinRecords(UEdGraphNode* Node)
		{
			if (Node == nullptr)
			{
				return nullptr;
			}
			FArrayProperty* Array = CastField<FArrayProperty>(
				Node->GetClass()->FindPropertyByName(TEXT("ShowPinForProperties")));
			const FStructProperty* Element = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
			if (!Element || Element->Struct != FOptionalPinFromProperty::StaticStruct())
			{
				return nullptr;
			}
			return Array->ContainerPtrToValuePtr<TArray<FOptionalPinFromProperty>>(Node);
		}

		TArray<FName> CaseNameList(const TArray<FString>& CaseNames)
		{
			TArray<FName> Names;
			Names.Reserve(CaseNames.Num());
			for (const FString& Name : CaseNames)
			{
				Names.Add(FName(*Name));
			}
			return Names;
		}

		/** Imports gameplay-tag case text into the reflected case array that supplies pin names.
		 * Returns false without an error when the node has no supported case array. */
		bool SetSwitchCaseArray(UEdGraphNode* Node, const TArray<FString>& CaseNames, FString& OutError)
		{
			static const TCHAR* CaseArrayNames[] = { TEXT("PinTags"), TEXT("PinContainers") };
			FArrayProperty* CaseArray = nullptr;
			for (const TCHAR* Name : CaseArrayNames)
			{
				CaseArray = CastField<FArrayProperty>(Node->GetClass()->FindPropertyByName(FName(Name)));
				if (CaseArray != nullptr)
				{
					break;
				}
			}
			if (CaseArray == nullptr)
			{
				return false;
			}
			Node->Modify();
			FScriptArrayHelper Cases(CaseArray, CaseArray->ContainerPtrToValuePtr<void>(Node));
			Cases.Resize(CaseNames.Num());
			for (int32 Index = 0; Index < CaseNames.Num(); ++Index)
			{
				uint8* Element = Cases.GetRawPtr(Index);
				// Resize leaves a reused element holding the old case, so clear before importing.
				CaseArray->Inner->ClearValue(Element);
				FStringOutputDevice ImportErrors;
				ImportErrors.SetAutoEmitLineTerminator(false);
				if (CaseArray->Inner->ImportText_Direct(*CaseNames[Index], Element, Node, PPF_None, &ImportErrors) == nullptr
					|| !ImportErrors.IsEmpty())
				{
					OutError = FString::Printf(TEXT("Switch case \"%s\" could not be read as a %s%s%s"),
						*CaseNames[Index], *CaseArray->Inner->GetCPPType(),
						ImportErrors.IsEmpty() ? TEXT(".") : TEXT(": "), *ImportErrors);
					return false;
				}
			}
			Node->ReconstructNode();
			return true;
		}

		FString PinLabel(const UEdGraphPin* Pin, int32 IndexId)
		{
			return FString::Printf(TEXT("%s[%d] %s (%s)"),
				Pin->Direction == EGPD_Output ? TEXT("output") : TEXT("input"),
				IndexId, *Pin->PinName.ToString(), *PinTypeDisplay(Pin));
		}

		/** Lists Node's visible pins; both directions unless Only names one. */
		FString DescribeNodePins(const UEdGraphNode* Node, TOptional<EEdGraphPinDirection> Only = {})
		{
			TArray<FString> Labels;
			for (const EEdGraphPinDirection Direction : { EGPD_Input, EGPD_Output })
			{
				if (Only.IsSet() && Direction != Only.GetValue())
				{
					continue;
				}
				const TArray<UEdGraphPin*> Pins = VisiblePins(Node, Direction);
				for (int32 Index = 0; Index < Pins.Num(); ++Index)
				{
					Labels.Add(PinLabel(Pins[Index], Index));
				}
			}
			return FString::Join(Labels, TEXT(", "));
		}

		/** The class In needs when Out carries one of its superclasses, a connection only a cast makes; null otherwise. */
		const UClass* DowncastTarget(const UEdGraphPin* Out, const UEdGraphPin* In)
		{
			const auto ObjectClass = [](const UEdGraphPin* Pin) -> const UClass*
			{
				const FEdGraphPinType& Type = Pin->PinType;
				if (Type.IsContainer() || (Type.PinCategory != UEdGraphSchema_K2::PC_Object && Type.PinCategory != UEdGraphSchema_K2::PC_Interface))
				{
					return nullptr;
				}
				if (Type.PinSubCategory == UEdGraphSchema_K2::PSC_Self)
				{
					const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(Pin->GetOwningNode());
					return Blueprint ? (Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass.Get() : Blueprint->GeneratedClass.Get()) : nullptr;
				}
				return Cast<UClass>(Type.PinSubCategoryObject.Get());
			};
			const UClass* Produced = ObjectClass(Out);
			const UClass* Needed = ObjectClass(In);
			return Produced && Needed && Needed != Produced && Needed->IsChildOf(Produced) ? Needed : nullptr;
		}

		/** Rewrites the library's directions to call its own functions, which a Graph DSL writer cannot, as the forms that make the same node. */
		FString DslSpelling(const FString& LibraryError)
		{
			FString Message = LibraryError;
			const FString CreateEntryPointCall = GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateEntryPoint).ToString() + TEXT("(\"");
			const FString CreateNodeCall = GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateNodeFromReference).ToString() + TEXT("(\"");
			const FString EntryVerb = FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Entry)) + TEXT(" ");
			// "<lead> F(\"<spelling>\")" becomes "<replacement><form>", the spelling making the head of the form to write.
			struct FLead
			{
				const TCHAR* Lead;
				const TCHAR* Replacement;
			};
			const auto RewriteCall = [&Message](const FString& Call, TConstArrayView<FLead> Leads, TFunctionRef<FString(const FString&)> Form)
			{
				const int32 CallStart = Message.Find(Call, ESearchCase::CaseSensitive);
				const int32 SpellingStart = CallStart + Call.Len();
				const int32 SpellingEnd = CallStart == INDEX_NONE ? INDEX_NONE : Message.Find(TEXT("\")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, SpellingStart);
				if (SpellingEnd == INDEX_NONE)
				{
					return;
				}
				int32 ReplaceStart = CallStart;
				FString Replacement;
				for (const FLead& Lead : Leads)
				{
					const int32 LeadStart = CallStart - FCString::Strlen(Lead.Lead);
					if (LeadStart >= 0 && Message.Mid(LeadStart, CallStart - LeadStart).Equals(Lead.Lead, ESearchCase::CaseSensitive))
					{
						ReplaceStart = LeadStart;
						Replacement = Lead.Replacement;
						break;
					}
				}
				Message = Message.Left(ReplaceStart) + Replacement + Form(Message.Mid(SpellingStart, SpellingEnd - SpellingStart)) + Message.Mid(SpellingEnd + 2);
			};
			RewriteCall(CreateEntryPointCall, { { TEXT("create it with "), TEXT("write it as an entry: ") }, { TEXT(", with "), TEXT(" as an entry: ") } },
				[&EntryVerb](const FString& Spelling)
				{
					FString Body = Spelling;
					Body.RemoveFromStart(EntryVerb, ESearchCase::CaseSensitive);
					return FString::Printf(TEXT("(event `%s` ...)"), *Body);
				});
			RewriteCall(CreateNodeCall, { { TEXT("create the call with "), TEXT("call it as a statement inside an entry: ") } },
				[](const FString& Spelling)
				{
					return FString::Printf(TEXT("(%s ...)"), *Spelling);
				});
			const FString CreateNodeName = GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, CreateNodeFromReference).ToString();
			Message.ReplaceInline(*FString::Printf(TEXT("create it with %s."), *CreateNodeName), TEXT("write it as a call inside an entry's statements."), ESearchCase::CaseSensitive);
			Message.ReplaceInline(*FString::Printf(TEXT("Create it with %s."), *CreateNodeName), TEXT("Write it as a call inside an entry's statements."), ESearchCase::CaseSensitive);
			Message.ReplaceInline(*FString::Printf(TEXT("create a new function with %s."), *GET_FUNCTION_NAME_CHECKED(UBlueprintEditorLibrary, AddFunctionGraph).ToString()),
				TEXT("write a function's body with (fn `Name` ...)."), ESearchCase::CaseSensitive);
			return Message;
		}

		/** Own and inherited members resolve against the skeleton. Before the first compile, fall
		 *  back to the generated class. */
		UClass* SelfScope(UBlueprint* Blueprint)
		{
			UClass* Scope = Blueprint->SkeletonGeneratedClass;
			if (!Scope)
			{
				Scope = Blueprint->GeneratedClass;
			}
			return Scope;
		}


		/** Node configuration: the boolean UPROPERTYs input event nodes carry beside their pins,
		 *  spelled as entry keyword arguments. A row applies when the node's class declares the
		 *  property; defaults come from the class default object. */
		struct FBpNodeConfigRow
		{
			const TCHAR* Key;
			const TCHAR* Property;
		};
		static const FBpNodeConfigRow GNodeConfigRows[] = {
			{ TEXT("consume"), TEXT("bConsumeInput") },
			{ TEXT("paused"), TEXT("bExecuteWhenPaused") },
			{ TEXT("overrideparent"), TEXT("bOverrideParentBinding") },
		};

		/** Whether Node takes configuration: an entry whose class declares a row's property. Value
		 *  getters such as the input axis ones declare some of the same flags, and are not entries. */
		// The function-entry keyword that makes the function thread-safe, as the details panel's Thread Safe flag does.
		const TCHAR* ThreadSafeKey = TEXT("threadsafe");

		bool HasNodeConfig(const UEdGraphNode& Node, const FString& TypeId)
		{
			if (Node.IsA<UK2Node_FunctionEntry>())
			{
				return true;
			}
			if (!IsEntryTypeId(TypeId))
			{
				return false;
			}
			for (const FBpNodeConfigRow& Row : GNodeConfigRows)
			{
				if (FindFProperty<FBoolProperty>(Node.GetClass(), Row.Property))
				{
					return true;
				}
			}
			return false;
		}

		// The promotable row whose generic type id TypeId is, or null.
		const FBpBinOpDesc* PromotableOperatorFor(const FString& TypeId)
		{
			for (const FBpBinOpDesc& Desc : BinOpDescs())
			{
				if (*Desc.PromotionOp != TEXT('\0') && TypeId.Equals(Desc.GenericTypeId, ESearchCase::CaseSensitive))
				{
					return &Desc;
				}
			}
			return nullptr;
		}

		/** Places the editor's operator node for an operator token. No reference names it: its overload
		 *  follows its operands, and the operation's spawner is what the palette offers. */
		UEdGraphNode* AddPromotableOperatorNode(UEdGraph& Graph, const FBpBinOpDesc& Operator, FVector2D Location, FString& OutError)
		{
			const FName Operation(Operator.PromotionOp);
			UBlueprintFunctionNodeSpawner* Spawner = FTypePromotion::GetOperatorSpawner(Operation);
			if (!Spawner)
			{
				// The operation's spawner registers when the palette first lists one of its functions.
				TArray<UFunction*> Functions;
				FTypePromotion::GetAllFuncsForOp(Operation, Functions);
				Spawner = Functions.IsEmpty() ? nullptr : UBlueprintFunctionNodeSpawner::Create(Functions[0]);
			}
			UEdGraphNode* Node = Spawner ? Spawner->Invoke(&Graph, IBlueprintNodeBinder::FBindingSet(), Location) : nullptr;
			if (!Node)
			{
				OutError = FString::Printf(TEXT("(%s ...) found no operator node for the operation %s."), Operator.Op, Operator.PromotionOp);
				return nullptr;
			}
			UE::BlueprintReferences::FinishNodeSpawn(*Node);
			return Node;
		}

		/** A dispatcher of the Blueprint's own chain heads no entry by itself: its handler is a custom
		 *  event with a name of its own, which the refusal spells. Empty for any other identity. */
		FString DispatcherHandlerHint(UBlueprint& Blueprint, const FString& Identity)
		{
			FString Owner, Member, Ignored;
			UClass* Scope = SelfScope(&Blueprint);
			if (!Scope || !UE::BlueprintReferences::SplitMemberReference(Identity, Owner, Member, Ignored)
				|| !Owner.Equals(UE::BlueprintReferences::SelfOwner, ESearchCase::CaseSensitive)
				|| !UE::BlueprintReferences::CheckNameLength(Member, Ignored)
				|| !FindFProperty<FMulticastDelegateProperty>(Scope, FName(*Member)))
			{
				return FString();
			}
			return FString::Printf(TEXT(" A handler for the dispatcher carries its own name: write (event `<Name>` %s `%s` ...)."),
				Meta::SignatureToken, *Identity);
		}

		/** Whether two pin types agree on everything a type word spells. Const and weak flags have no
		 *  spelling, and a class reads back as its authoritative class, so neither ever retypes a pin. */
		bool IsSameSpelledType(const FEdGraphPinType& A, const FEdGraphPinType& B)
		{
			auto Authoritative = [](const UObject* Object) -> const UObject*
			{
				const UClass* Class = Cast<UClass>(Object);
				return Class ? Class->GetAuthoritativeClass() : Object;
			};
			const bool bSameTerminal = A.PinCategory == B.PinCategory && A.PinSubCategory == B.PinSubCategory
				&& Authoritative(A.PinSubCategoryObject.Get()) == Authoritative(B.PinSubCategoryObject.Get());
			const bool bSameValue = !A.IsMap()
				|| (A.PinValueType.TerminalCategory == B.PinValueType.TerminalCategory
					&& A.PinValueType.TerminalSubCategory == B.PinValueType.TerminalSubCategory
					&& Authoritative(A.PinValueType.TerminalSubCategoryObject.Get()) == Authoritative(B.PinValueType.TerminalSubCategoryObject.Get()));
			return bSameTerminal && bSameValue && A.ContainerType == B.ContainerType && A.bIsReference == B.bIsReference;
		}

		// The text of entry Key in string table TableId, loading an asset table the id names.
		bool StringTableText(const FString& TableId, const FString& Key, FText& OutText, FString& OutError)
		{
			FString TooLong;
			if (!UE::BlueprintReferences::CheckNameLength(TableId, TooLong))
			{
				OutError = FString::Printf(TEXT("The string table id %s Spell a registered table id or a string table asset's path"), *TooLong);
				return false;
			}
			FName TableName(*TableId);
			FStringTableConstPtr Table = FStringTableRegistry::Get().FindStringTable(TableName);
			if (!Table.IsValid() && IStringTableEngineBridge::CanFindOrLoadStringTableAsset())
			{
				// An asset table registers once loaded, under the id the load may redirect to.
				IStringTableEngineBridge::FullyLoadStringTableAsset(TableName);
				Table = FStringTableRegistry::Get().FindStringTable(TableName);
			}
			if (!Table.IsValid())
			{
				OutError = FString::Printf(TEXT("No string table \"%s\" is registered or loadable - spell a registered table id or a string table asset's path"), *TableId);
				return false;
			}
			if (!Table->FindEntry(FTextKey(Key)).IsValid())
			{
				OutError = FString::Printf(TEXT("String table \"%s\" has no key \"%s\" - add the entry to the table or spell an existing key"), *TableId, *Key);
				return false;
			}
			OutText = FText::FromStringTable(TableName, Key);
			return true;
		}

		// The skeleton's function for the entry's graph, which holds its parameters and locals as properties.
		UFunction* SkeletonFunction(const UBlueprint& Blueprint, const UK2Node_FunctionEntry& Entry)
		{
			const UEdGraph* Graph = Entry.GetGraph();
			return Graph && Blueprint.SkeletonGeneratedClass ? FindUField<UFunction>(Blueprint.SkeletonGeneratedClass, Graph->GetFName()) : nullptr;
		}

		FBlueprintDslBoolResult DeclareLocals(UBlueprint& Blueprint, UK2Node_EditablePinBase& EntryNode,
			TConstArrayView<FBlueprintDslDeclaration> Declarations)
		{
			FBlueprintDslBoolResult Result;
			UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(&EntryNode);
			UEdGraph* Graph = Entry ? Entry->GetGraph() : nullptr;
			if (!Graph || !FBlueprintEditorUtils::DoesSupportLocalVariables(Graph) || !SkeletonFunction(Blueprint, *Entry))
			{
				Result.Error = TEXT("Only a compiled function graph holds local variables.");
				return Result;
			}
			auto FindLocal = [Entry](FName Name)
			{
				return Entry->LocalVariables.FindByPredicate([Name](const FBPVariableDescription& Local) { return Local.VarName == Name; });
			};
			auto IsListed = [Declarations](FName Name)
			{
				return Declarations.ContainsByPredicate([Name](const FBlueprintDslDeclaration& Declaration) { return FName(*Declaration.Name) == Name; });
			};
			bool bChanged = false;
			TArray<FName> Unlisted;
			for (const FBPVariableDescription& Local : Entry->LocalVariables)
			{
				if (!IsListed(Local.VarName))
				{
					Unlisted.Add(Local.VarName);
				}
			}
			for (const FName Name : Unlisted)
			{
				Entry->Modify();
				// Each change regenerates the skeleton, so the scope is looked up afresh.
				FBlueprintEditorUtils::RemoveLocalVariable(&Blueprint, SkeletonFunction(Blueprint, *Entry), Name);
				bChanged = true;
			}
			for (const FBlueprintDslDeclaration& Declaration : Declarations)
			{
				const FName Name(*Declaration.Name);
				FBPVariableDescription* Local = FindLocal(Name);
				if (!Local)
				{
					if (!Declaration.Type.IsSet())
					{
						Result.Error = FString::Printf(TEXT("The new local \"%s\" has no type."), *Declaration.Name);
						return Result;
					}
					// A local sharing a parameter's, a member's or another local's name would not compile.
					if (FBlueprintEditorUtils::FindUniqueKismetName(&Blueprint, Declaration.Name, SkeletonFunction(Blueprint, *Entry)) != Name)
					{
						Result.Error = FString::Printf(TEXT("The local \"%s\" would share its name with a parameter or variable of %s - give it a name of its own."),
							*Declaration.Name, *Graph->GetName());
						return Result;
					}
					if (!FBlueprintEditorUtils::AddLocalVariable(&Blueprint, Graph, Name, *Declaration.Type))
					{
						Result.Error = FString::Printf(TEXT("The editor refused the local \"%s\"."), *Declaration.Name);
						return Result;
					}
					bChanged = true;
				}
				else if (Declaration.Type.IsSet() && !IsSameSpelledType(Local->VarType, *Declaration.Type))
				{
					UBlueprintToolset::RetypeLocalVariable(Blueprint, *Entry, *Local, SkeletonFunction(Blueprint, *Entry), *Declaration.Type);
					bChanged = true;
				}
			}
			// The section's order is the order the read lists the locals in.
			TArray<FBPVariableDescription> Ordered = Entry->LocalVariables;
			Algo::StableSortBy(Ordered, [Declarations](const FBPVariableDescription& Local)
			{
				return Declarations.IndexOfByPredicate([&Local](const FBlueprintDslDeclaration& Declaration) { return FName(*Declaration.Name) == Local.VarName; });
			});
			const bool bReordered = !Algo::Compare(Ordered, Entry->LocalVariables,
				[](const FBPVariableDescription& A, const FBPVariableDescription& B) { return A.VarGuid == B.VarGuid; });
			if (bReordered)
			{
				Entry->Modify();
				Entry->LocalVariables = MoveTemp(Ordered);
				bChanged = true;
			}
			Result.bValue = bChanged;
			Result.bSuccess = true;
			return Result;
		}

		// Sets a local's default as UBlueprintGraphEditor::SetLocalVariableDefaultValue does: only text its property imports.
		FBlueprintDslOpResult SetLocalDefault(UK2Node_FunctionEntry& Entry, const FString& Name, const FString& PinText,
			const FString& TableId, const FString& Key)
		{
			FBlueprintDslOpResult Result;
			UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(&Entry);
			FBPVariableDescription* Local = Entry.LocalVariables.FindByPredicate(
				[&Name](const FBPVariableDescription& Candidate) { return Candidate.VarName == FName(*Name); });
			const UFunction* Function = Blueprint ? SkeletonFunction(*Blueprint, Entry) : nullptr;
			const FProperty* Property = Function && Local ? FindFProperty<FProperty>(Function, Local->VarName) : nullptr;
			if (!Property)
			{
				Result.Error = FString::Printf(TEXT("The function has no compiled local \"%s\"."), *Name);
				return Result;
			}
			const FBpPinFacts Facts = PinFactsFor(Local->VarType, /*bAutoCreateRefTerm*/ false);
			FString VariableText;
			if (Facts.IsScalar(EBpPinCategory::Text))
			{
				FText Text;
				if (TableId.IsEmpty())
				{
					FText Current;
					FTextStringHelper::ReadFromBuffer(*Local->DefaultValue, Current);
					// As on a pin, plain text replaces a string-table entry rather than editing it in place.
					Text = Props::EditedText(Current.IsFromStringTable() ? FText::GetEmpty() : Current, PinText, &Entry);
				}
				else if (!StringTableText(TableId, Key, Text, Result.Error))
				{
					return Result;
				}
				FTextStringHelper::WriteToBuffer(VariableText, Text);
			}
			else if (!TableId.IsEmpty())
			{
				Result.Error = FString::Printf(TEXT("A string table entry is text, and the local \"%s\" is %s."), *Name,
					*UE::BlueprintReferences::PinTypeToText(Local->VarType));
				return Result;
			}
			else
			{
				VariableText = PinTextToVariableText(Facts, PinText);
			}
			void* Scratch = Property->AllocateAndInitializeValue();
			ON_SCOPE_EXIT
			{
				Property->DestroyAndFreeValue(Scratch);
			};
			FStringOutputDevice Errors;
			if (Property->ImportText_Direct(*VariableText, Scratch, nullptr, PPF_SerializedAsImportText, &Errors) == nullptr)
			{
				Result.Error = FString::Printf(TEXT("\"%s\" is not a %s value for the local \"%s\"."), *PinText,
					*UE::BlueprintReferences::PinTypeToText(Local->VarType), *Name);
				return Result;
			}
			Entry.Modify();
			Local->DefaultValue = VariableText;
			Result.bSuccess = true;
			return Result;
		}
	}

	bool CallNodeRefusesPurityOverride(const UK2Node_CallFunction& Call)
	{
		// A commutative operator offers the toggle, but its compile validation and expansion count the exec pins as operands.
		if (Call.IsA<UK2Node_CommutativeAssociativeBinaryOperator>())
		{
			return true;
		}
		return FunctionAllowsPurityOverride(Call) && !(Call.*(&FCallPurityToggleAccess::CanToggleNodePurity))();
	}

	// Graph operations

	TArray<FBlueprintDslGraphInfo> FBlueprintDslOps::GetGraphInfos(UObject* BlueprintAsset)
	{
		/**
		 * Only top-level graphs with a served schema are candidates (see HasServedGraphSchema).
		 * Function entries identify function graphs, including construction scripts. An exact
		 * K2Node_Tunnel identifies macro/composite boundaries; derived macro instances do not.
		 * Dispatcher signatures are excluded by name. The main event page sorts first.
		 */
		TArray<FBlueprintDslGraphInfo> Infos;
		UBlueprint* Blueprint = Cast<UBlueprint>(BlueprintAsset);
		if (!Blueprint || !UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()))
		{
			return Infos;
		}
		TSet<FName> DispatcherNames(UBlueprintEditorLibrary::ListEventDispatchers(Blueprint));
		const UEdGraph* MainEventGraph = UBlueprintEditorLibrary::FindEventGraph(Blueprint);
		TArray<UEdGraph*> Pages;
		TArray<UEdGraph*> Functions;
		for (UEdGraph* Graph : UE::BlueprintDsl::GetTopLevelGraphs(*Blueprint))
		{
			if (!UE::BlueprintDsl::HasServedGraphSchema(*Graph) || DispatcherNames.Contains(Graph->GetFName()))
			{
				continue;
			}
			bool bHasFunctionEntry = false;
			bool bHasBareTunnel = false;
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				if (!Node)
				{
					continue;
				}
				bHasFunctionEntry |= Node->IsA<UK2Node_FunctionEntry>();
				bHasBareTunnel |= Node->GetClass() == UK2Node_Tunnel::StaticClass();
			}
			if (bHasFunctionEntry)
			{
				Functions.Add(Graph);
			}
			else if (!bHasBareTunnel)
			{
				Pages.Add(Graph);
			}
		}
		Pages.Sort([MainEventGraph](const UEdGraph& A, const UEdGraph& B)
		{
			const bool bAMain = &A == MainEventGraph;
			const bool bBMain = &B == MainEventGraph;
			if (bAMain != bBMain)
			{
				return bAMain;
			}
			return A.GetName().ToLower() < B.GetName().ToLower();
		});
		Functions.Sort([](const UEdGraph& A, const UEdGraph& B)
		{
			return A.GetName().ToLower() < B.GetName().ToLower();
		});
		auto Append = [&Infos, MainEventGraph](const TArray<UEdGraph*>& Graphs, bool bFunctionGraph)
		{
			for (UEdGraph* Graph : Graphs)
			{
				FBlueprintDslGraphInfo Info;
				Info.Graph = Graph;
				Info.Name = Graph->GetName();
				Info.bFunctionGraph = bFunctionGraph;
				Info.bMainEventGraph = Graph == MainEventGraph;
				Infos.Add(MoveTemp(Info));
			}
		};
		Append(Pages, false);
		Append(Functions, true);

		// Macro graphs read as (macro ...) entries; a macro library holds nothing else.
		TArray<UEdGraph*> Macros;
		for (UEdGraph* Graph : Blueprint->MacroGraphs)
		{
			if (Graph && Graph->Schema == UEdGraphSchema_K2::StaticClass())
			{
				Macros.Add(Graph);
			}
		}
		Macros.Sort([](const UEdGraph& A, const UEdGraph& B)
		{
			return A.GetName().ToLower() < B.GetName().ToLower();
		});
		for (UEdGraph* Graph : Macros)
		{
			FBlueprintDslGraphInfo Info;
			Info.Graph = Graph;
			Info.Name = Graph->GetName();
			Info.bMacroGraph = true;
			Infos.Add(MoveTemp(Info));
		}

		// Collapsed graphs read as (collapsed ...) entries, each after the graph that holds its node.
		TArray<UEdGraph*> Holders;
		for (const FBlueprintDslGraphInfo& Info : Infos)
		{
			Holders.Add(Info.Graph);
		}
		TSet<const UEdGraph*> Seen(Holders);
		for (int32 Index = 0; Index < Holders.Num(); ++Index)
		{
			TArray<UEdGraph*> Collapsed;
			/** A pure collapsed graph reads inline in its holder, so it is no entry, but a collapsed graph with exec pins
			 *  inside it is one; the scan goes through pure collapsed graphs to find those. */
			TArray<const UEdGraph*> Scanned = { Holders[Index] };
			for (int32 ScanIndex = 0; ScanIndex < Scanned.Num(); ++ScanIndex)
			{
				for (const UEdGraphNode* Node : Scanned[ScanIndex]->Nodes)
				{
					UEdGraph* Bound = CollapsedGraphOf(Node);
					if (!Bound || Seen.Contains(Bound) || Bound->Schema != Holders[Index]->Schema)
					{
						continue;
					}
					Seen.Add(Bound);
					if (IsCollapsedAnchor(Node))
					{
						Collapsed.Add(Bound);
					}
					else
					{
						Scanned.Add(Bound);
					}
				}
			}
			for (UEdGraph* Bound : Collapsed)
			{
				FBlueprintDslGraphInfo Info;
				Info.Graph = Bound;
				Info.Name = Bound->GetName();
				Info.bCollapsedGraph = true;
				Infos.Add(MoveTemp(Info));
				Holders.Add(Bound);
			}
		}
		return Infos;
	}

	FBlueprintDslCompileResult FBlueprintDslOps::CompileBlueprint(UObject* BlueprintAsset)
	{
		FBlueprintDslCompileResult Result;
		UBlueprint* Blueprint = Cast<UBlueprint>(BlueprintAsset);
		if (!Blueprint)
		{
			Result.Error = TEXT("Asset is not a Blueprint.");
			return Result;
		}
		{
			/** Writes compile inside their transaction. Reinstancing records the replacement actors, and
			 *  undoing it would remove them from their level while the originals are already gone. */
			TGuardValue<ITransaction*> NoTransaction(GUndo, nullptr);
			UBlueprintEditorLibrary::CompileBlueprint(Blueprint);
		}
		for (UEdGraph* Graph : UBlueprintEditorLibrary::ListGraphs(Blueprint))
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const UK2Node* K2Node = Cast<UK2Node>(Node);
				if (!K2Node || !K2Node->bHasCompilerMessage || Node->ErrorMsg.IsEmpty()
					|| Node->ErrorType != EMessageSeverity::Error)
				{
					continue;
				}
				// Keep diagnostics single-line and identify their graph and node.
				TArray<FString> Words;
				Node->ErrorMsg.ParseIntoArrayWS(Words);
				Result.NodeErrors.Add(FString::Printf(TEXT("[%s] \"%s\": %s"),
					*Graph->GetName(),
					*Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(),
					*FString::Join(Words, TEXT(" "))));
			}
		}
		Result.bSuccess = true;
		return Result;
	}

	// Node operations

	TArray<UEdGraphNode*> FBlueprintDslOps::GetNodes(UEdGraph* Graph)
	{
		TArray<UEdGraphNode*> Result;
		if (!Graph)
		{
			return Result;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (Cast<UK2Node>(Node))
			{
				Result.Add(Node);
			}
		}
		return Result;
	}

	UEdGraphNode* FBlueprintDslOps::AdoptCollapsedEvent(UEdGraph* Graph, const FString& EventName)
	{
		TArray<UEdGraph*> Collapsed;
		Graph->GetAllChildrenGraphs(Collapsed);
		for (UEdGraph* Child : Collapsed)
		{
			for (UEdGraphNode* Node : Child->Nodes)
			{
				UK2Node_CustomEvent* Event = Cast<UK2Node_CustomEvent>(Node);
				if (!Event || !Event->CustomFunctionName.ToString().Equals(EventName, ESearchCase::IgnoreCase))
				{
					continue;
				}
				Child->Modify();
				Graph->Modify();
				Event->Modify();
				Event->BreakAllNodeLinks();
				Child->Nodes.Remove(Event);
				Event->Rename(nullptr, Graph, REN_DontCreateRedirectors);
				Graph->Nodes.Add(Event);
				Child->NotifyGraphChanged();
				Graph->NotifyGraphChanged();
				return Event;
			}
		}
		return nullptr;
	}

	FString FBlueprintDslOps::TypeIdForNode(UEdGraph* Graph, UBlueprint* Blueprint, UEdGraphNode* Node)
	{
		// Operators use the generic operation id because their resolved overload is not creatable.
		const FString GenericOperator = GenericOperatorTypeId(Node);
		if (!GenericOperator.IsEmpty())
		{
			return GenericOperator;
		}
		const FString Reference = UE::BlueprintReferences::GetNodeReference(*Node);
		if (!Reference.IsEmpty())
		{
			return Reference;
		}
		// A node the library cannot name reads as a bare-| marker: uncreatable by design, so a read refuses it as unresolved.
		return TEXT("|") + Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString();
	}

	FBlueprintDslNodeInfo FBlueprintDslOps::BuildNodeInfo(UEdGraphNode* Node)
	{
		FBlueprintDslNodeInfo Info;
		UEdGraph* Graph = Node->GetGraph();
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Graph || !Blueprint)
		{
			return Info;
		}
		Info.TypeId = TypeIdForNode(Graph, Blueprint, Node);
		Info.Node = Node;
		Info.NodeClass = Node->GetClass()->GetName();
		Info.Position = FIntPoint(Node->NodePosX, Node->NodePosY);
		// Source string: titles feed raised comment headers, which must not vary by locale.
		Info.Title = Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString();
		Info.Note = UBlueprintEditorLibrary::GetNodeComment(Node);
		Info.bNotePinned = UBlueprintEditorLibrary::IsNodeCommentPinned(Node);
		Info.bSwitchNode = Node->IsA<UK2Node_Switch>();
		const UK2Node_StructOperation* StructNode = Cast<UK2Node_StructOperation>(Node);
		const UUserDefinedStruct* UserStruct = StructNode ? Cast<UUserDefinedStruct>(StructNode->StructType) : nullptr;
		if (HasNodeConfig(*Node, Info.TypeId))
		{
			const UObject* Defaults = Node->GetClass()->GetDefaultObject();
			for (const FBpNodeConfigRow& Row : GNodeConfigRows)
			{
				const FBoolProperty* Property = FindFProperty<FBoolProperty>(Node->GetClass(), Row.Property);
				if (Property
					&& Property->GetPropertyValue_InContainer(Node) != Property->GetPropertyValue_InContainer(Defaults))
				{
					Info.Config.Emplace(Row.Key,
						Property->GetPropertyValue_InContainer(Node) ? TEXT("true") : TEXT("false"));
				}
			}
			const UK2Node_FunctionEntry* FunctionEntry = Cast<UK2Node_FunctionEntry>(Node);
			if (FunctionEntry && FunctionEntry->MetaData.bThreadSafe)
			{
				Info.Config.Emplace(ThreadSafeKey, TEXT("true"));
			}
		}
		/** The callee's world context pin. A Blueprint whose class has a world hides it (VisiblePins
		 *  drops it), so a pin that shows keeps out of the positions the hidden one never took. */
		FName WorldContextPin;
		if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node))
		{
			const UFunction* Function = Call->GetTargetFunction();
			const FString* WorldContextName = Function ? Function->FindMetaData(FBlueprintMetadata::MD_WorldContext) : nullptr;
			WorldContextPin = WorldContextName ? FName(**WorldContextName) : NAME_None;
		}
		for (const EEdGraphPinDirection Direction : { EGPD_Input, EGPD_Output })
		{
			TArray<FBlueprintDslPinInfo>& Bucket = Direction == EGPD_Input ? Info.InputPins : Info.OutputPins;
			const TArray<UEdGraphPin*> Pins = VisiblePins(Node, Direction);
			for (int32 Index = 0; Index < Pins.Num(); ++Index)
			{
				UEdGraphPin* Pin = Pins[Index];
				FBlueprintDslPinInfo PinInfo;
				PinInfo.Name = DslPinName(Pin);
				PinInfo.TypeId = PinTypeDisplay(Pin);
				PinInfo.Facts = PinFactsFor(Pin->PinType, UEdGraphSchema_K2::IsAutoCreateRefTerm(Pin));
				PinInfo.bWorldContext = Direction == EGPD_Input && !WorldContextPin.IsNone() && Pin->PinName == WorldContextPin;
				PinInfo.PinId.Node = Node;
				PinInfo.PinId.IndexId = Index;
				PinInfo.PinId.Direction = Direction;
				// Text reads as its source string; the write works out the localization key.
				const bool bText = Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Text;
				PinInfo.Value = bText ? Pin->DefaultTextValue.BuildSourceString() : Pin->GetDefaultAsString();
				FName TableId;
				if (bText && FTextInspector::GetTableIdAndKey(Pin->DefaultTextValue, TableId, PinInfo.StringTableKey))
				{
					PinInfo.StringTableId = TableId.ToString();
				}
				// A string-table entry whose string matches the autogenerated default is still not that default.
				PinInfo.bAtDefault = PinInfo.StringTableId.IsEmpty() && (PinInfo.Value.IsEmpty() || Pin->DoesDefaultValueMatchAutogenerated());
				if (const FProperty* Member = UserStruct ? UserStruct->FindPropertyByName(Pin->PinName) : nullptr)
				{
					PinInfo.Alias = FStructureEditorUtils::GetVariableFriendlyNameForProperty(UserStruct, Member);
				}
				/** A promotable operator conforms a wired operand pin to the wire's type and keeps its
				 *  overload, casting pin to parameter at compile time (an IntPoint pin on a Vector2D
				 *  parameter). That cast is recorded so a read can spell it, unless the parameter ranks
				 *  above the pin in the engine's promotion order (an int pin on a double or vector
				 *  parameter): the engine breaks overload ties by that order, so the operator settles
				 *  on the wider overload from the bare link itself. Two structs have no order. */
				const UK2Node_PromotableOperator* Operator = Direction == EGPD_Input && !Pin->LinkedTo.IsEmpty()
					? Cast<UK2Node_PromotableOperator>(Node) : nullptr;
				const UFunction* Overload = Operator ? Operator->GetTargetFunction() : nullptr;
				const FProperty* Param = Overload ? Overload->FindPropertyByName(Pin->PinName) : nullptr;
				const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
				FEdGraphPinType ParamType;
				if (Param && K2Schema->ConvertPropertyToPinType(Param, ParamType)
					&& !K2Schema->ArePinTypesCompatible(Pin->PinType, ParamType)
					&& FTypePromotion::GetHigherType(Pin->PinType, ParamType) != FTypePromotion::ETypeComparisonResult::TypeBHigher)
				{
					const TOptional<UEdGraphSchema_K2::FSearchForAutocastFunctionResults> Autocast =
						K2Schema->SearchForAutocastFunction(Pin->PinType, ParamType);
					const UFunction* Conversion = Autocast.IsSet() ? Autocast->FunctionOwner->FindFunctionByName(Autocast->TargetFunction) : nullptr;
					if (Conversion)
					{
						PinInfo.ImplicitConversion = UE::BlueprintReferences::GetMemberReference(*Conversion, Blueprint);
					}
				}
				for (UEdGraphPin* Linked : Pin->LinkedTo)
				{
					if (!Linked)
					{
						continue;
					}
					const FBlueprintDslPinRef Ref = MakePinRef(Linked);
					if (Ref.Node)
					{
						/**
						 * A far end that is hidden (or unowned) never lists the link either;
						 * the text model reads the wire consistently as no-connection.
						 */
						PinInfo.ConnectedPins.Add(Ref);
					}
				}
				Bucket.Add(MoveTemp(PinInfo));
			}
		}
		return Info;
	}

	TArray<FBlueprintDslNodeInfo> FBlueprintDslOps::GetNodeInfos(const TArray<UEdGraphNode*>& Nodes)
	{
		TArray<FBlueprintDslNodeInfo> Infos;
		Infos.Reserve(Nodes.Num());
		for (UEdGraphNode* Node : Nodes)
		{
			Infos.Add(Node ? BuildNodeInfo(Node) : FBlueprintDslNodeInfo());
		}
		return Infos;
	}

	UEdGraphNode* FBlueprintDslOps::RouteCreate(UEdGraph* Graph, UBlueprint* Blueprint, const FString& TypeId,
		FIntPoint Position, EBpMemberOpKind Kind, FString& OutError, UE::BlueprintReferences::ECreateRefusal* OutRefusal)
	{
		const FVector2D Location(static_cast<double>(Position.X), static_cast<double>(Position.Y));
		if (Kind == EBpMemberOpKind::CallOrGet)
		{
			if (const FBpBinOpDesc* Operator = PromotableOperatorFor(TypeId))
			{
				return AddPromotableOperatorNode(*Graph, *Operator, Location, OutError);
			}
		}
		if (Kind == EBpMemberOpKind::EntryPoint)
		{
			UEdGraphNode* Node = UE::BlueprintReferences::CreateEntryPoint(*Graph, TypeId, Location, OutError);
			if (!Node)
			{
				OutError = DslSpelling(OutError) + DispatcherHandlerHint(*Blueprint, TypeId);
			}
			return Node;
		}
		UEdGraphNode* Node = OutRefusal
			? UE::BlueprintReferences::CreateNodeFromReference(*Graph, ReferenceForForm(TypeId, Kind), Location, OutError, *OutRefusal)
			: UE::BlueprintReferences::CreateNodeFromReference(*Graph, ReferenceForForm(TypeId, Kind), Location, OutError);
		if (!Node)
		{
			OutError = DslSpelling(OutError);
		}
		return Node;
	}

	FString FBlueprintDslOps::ReferenceForForm(const FString& TypeId, EBpMemberOpKind Kind) const
	{
		if (Kind == EBpMemberOpKind::EntryPoint || (Kind == EBpMemberOpKind::CallOrGet && PromotableOperatorFor(TypeId)))
		{
			return FString();
		}
		return UE::BlueprintReferences::MakeReference(VerbForMemberOpKind(Kind), TypeId);
	}

	namespace
	{
		// Whether Node grows and sheds pins the way GrowNodePin adds them: elements, options, outputs, cases or arguments.
		bool HasDynamicPins(UEdGraphNode& Node)
		{
			return Node.IsA<UK2Node_Switch>() || Node.IsA<UK2Node_FormatText>() || Cast<IK2Node_AddPinInterface>(&Node) != nullptr;
		}
	}

	FBlueprintDslOpResult FBlueprintDslOps::ResetNodeForReuse(UEdGraphNode* Node)
	{
		FBlueprintDslOpResult Result;
		if (!Node)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		Node->Modify();
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		// Recombining reallocates pins, so each pass looks for a split top-level pin afresh.
		for (bool bRecombined = true; bRecombined;)
		{
			bRecombined = false;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && !Pin->ParentPin && !Pin->SubPins.IsEmpty())
				{
					Schema->RecombinePin(Pin->SubPins[0]);
					bRecombined = true;
					break;
				}
			}
		}
		/** A DoOnce MultiInput's own input removal leaves the paired output and renames the pins after it, so it goes back to a
		 *  fresh node's pins by rebuilding with no extra pair, which takes each extra input with its output. */
		if (UK2Node_DoOnceMultiInput* Once = Cast<UK2Node_DoOnceMultiInput>(Node))
		{
			if (Once->NumAdditionalInputs > 0)
			{
				const FName BasePins[] = { TEXT("A In"), TEXT("A Out"), TEXT("Reset In"), TEXT("Reset Out") };
				for (UEdGraphPin* Pin : Once->Pins)
				{
					if (Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec && !MakeArrayView(BasePins).Contains(Pin->PinName))
					{
						Pin->BreakAllPinLinks();
					}
				}
				Once->NumAdditionalInputs = 0;
				Once->ReconstructNode();
			}
		}
		/** Back to a fresh node's count of dynamic pins, so the text grows exactly the pins it writes and a pin deleted from the
		 *  text leaves the node. The last pin goes first; the text rewires the pins that remain, so later pins shift down. */
		else if (HasDynamicPins(*Node))
		{
			const FBlueprintDslNodeInfoResult Fresh = GetNodeTypePins(Node->GetGraph(), GetNodeInfo(Node).TypeId);
			UBlueprintGraphEditor* Editor = Fresh.bSuccess ? UBlueprintGraphEditor::GetGraphEditor(Node->GetGraph()) : nullptr;
			for (const EEdGraphPinDirection Direction : { EGPD_Input, EGPD_Output })
			{
				int32 FreshCount = (Direction == EGPD_Input ? Fresh.NodeInfo.InputPins : Fresh.NodeInfo.OutputPins).Num();
				// A fresh switch has its Default pin, so one whose Default pin is off keeps one output fewer.
				const UK2Node_Switch* Switch = Cast<UK2Node_Switch>(Node);
				if (Switch && Direction == EGPD_Output && !Switch->bHasDefaultPin)
				{
					FreshCount = FMath::Max(0, FreshCount - 1);
				}
				// Bounded by the pins the node has; each pass removes one or stops.
				for (int32 Pass = Node->Pins.Num(); Editor && Pass > 0; --Pass)
				{
					const FBlueprintDslNodeInfo Live = GetNodeInfo(Node);
					const TArray<FBlueprintDslPinInfo>& Pins = Direction == EGPD_Input ? Live.InputPins : Live.OutputPins;
					bool bRemoved = false;
					for (int32 Index = Pins.Num() - 1; Index >= 0 && Pins.Num() > FreshCount && !bRemoved; --Index)
					{
						UEdGraphPin* Pin = Node->FindPin(FName(*Pins[Index].Name), Direction);
						const int32 CountBefore = Node->Pins.Num();
						bRemoved = Pin && Editor->RemoveNodePin(Node, UBlueprintGraphPinLibrary::FromNativePin(Pin))
							&& Node->Pins.Num() < CountBefore;
					}
					if (!bRemoved)
					{
						break;
					}
				}
			}
		}
		/** Through the editor's default-change path, so an input that types the node (a class pin) retypes it as fresh creation
		 *  would. That path can reconstruct the node, so each pass looks afresh, and a pin is reset at most once. */
		TSet<FName> ResetPins;
		for (bool bReset = true; bReset;)
		{
			bReset = false;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				// A hidden input, such as a static call's self pin, holds what the node set itself and no text writes.
				if (Pin && Pin->Direction == EGPD_Input && !Pin->bHidden && Pin->LinkedTo.IsEmpty() && Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec
					&& !Pin->DoesDefaultValueMatchAutogenerated() && !ResetPins.Contains(Pin->PinName))
				{
					ResetPins.Add(Pin->PinName);
					Schema->ResetPinToAutogeneratedDefaultValue(Pin, /*bCallModifyCallbacks*/ true);
					bReset = true;
					break;
				}
			}
		}
		/** A Make container keeps the element type its old operands gave it. With no link and no default left, the
		 *  node's own last-link handling returns it to wildcard, so the form types it as a fresh node. */
		if (UK2Node_MakeContainer* Container = Cast<UK2Node_MakeContainer>(Node))
		{
			// Lowering only grows element pins, so the old operands' surplus goes back to a fresh node's one entry.
			for (;;)
			{
				TArray<UEdGraphPin*> KeyPins;
				TArray<UEdGraphPin*> ValuePins;
				Container->GetKeyAndValuePins(KeyPins, ValuePins);
				if (KeyPins.Num() <= 1)
				{
					break;
				}
				Container->RemoveInputPin(KeyPins.Last());
			}
			UEdGraphPin* OutputPin = Container->GetOutputPin();
			if (OutputPin && OutputPin->LinkedTo.IsEmpty())
			{
				Container->NotifyPinConnectionListChanged(OutputPin);
			}
		}
		// A validated getter's exec pins come from its form's continuations, which lowering adds back when the form has them.
		UK2Node_VariableGet* Getter = Cast<UK2Node_VariableGet>(Node);
		if (Getter && Getter->GetValuePin())
		{
			Getter->SetPurity(true);
		}
		UBlueprintEditorLibrary::SetNodeComment(Node, FString());
		UBlueprintEditorLibrary::SetNodeCommentPinned(Node, false);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::RetargetNodeClass(UEdGraphNode* Node, const FString& TypeId, EBpMemberOpKind Kind)
	{
		FBlueprintDslBoolResult Result;
		UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node);
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		Result.bSuccess = true;
		const bool bCastForm = Kind == EBpMemberOpKind::Cast || Kind == EBpMemberOpKind::ClassCast;
		if (!bCastForm || !CastNode || !Blueprint || !CastNode->TargetType)
		{
			return Result;
		}
		// The class the form names, read off the node it would create; the probe scope removes that node again.
		UClass* NewClass = nullptr;
		{
			UE::BlueprintToolsets::FBlueprintProbeScope ProbeScope(*Blueprint);
			FString Error;
			const UK2Node_DynamicCast* Probe = Cast<UK2Node_DynamicCast>(RouteCreate(Node->GetGraph(), Blueprint, TypeId, FIntPoint::ZeroValue, Kind, Error));
			NewClass = Probe && Probe->GetClass() == CastNode->GetClass() ? Probe->TargetType.Get() : nullptr;
		}
		if (!NewClass || NewClass == CastNode->TargetType)
		{
			return Result;
		}
		UBlueprintGraphEditor* Editor = UBlueprintGraphEditor::GetGraphEditor(Node->GetGraph());
		if (!Editor || !Editor->RetargetNodeClass(Node, CastNode->TargetType, NewClass))
		{
			Result.bSuccess = false;
			Result.Error = FString::Printf(TEXT("Could not move the cast to %s onto %s; delete the statement and write it again."),
				*CastNode->TargetType->GetName(), *NewClass->GetName());
			return Result;
		}
		Result.bValue = true;
		return Result;
	}

	FBlueprintDslNodeResult FBlueprintDslOps::CreateNode(UEdGraph* Graph, const FString& TypeId,
		FIntPoint Position)
	{
		return CreateMemberNode(Graph, TypeId, EBpMemberOpKind::CallOrGet, Position);
	}

	FBlueprintDslNodeResult FBlueprintDslOps::CreateMemberNode(UEdGraph* Graph, const FString& TypeId,
		EBpMemberOpKind Kind, FIntPoint Position)
	{
		FBlueprintDslNodeResult Result;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Graph has no owning Blueprint.");
			return Result;
		}
		FString Error;
		UE::BlueprintReferences::ECreateRefusal Refusal = UE::BlueprintReferences::ECreateRefusal::None;
		UEdGraphNode* Node = RouteCreate(Graph, Blueprint, TypeId, Position, Kind, Error, &Refusal);
		if (!Node)
		{
			Result.bPlacementRefused = Refusal == UE::BlueprintReferences::ECreateRefusal::Placement;
			Result.Error = Error.IsEmpty()
				? FString::Printf(TEXT("Could not create a node of type \"%s\"."), *TypeId) : Error;
			return Result;
		}
		Node->NodePosX = Position.X;
		Node->NodePosY = Position.Y;
		Result.Node = Node;
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::DeleteNode(UEdGraphNode* Node)
	{
		FBlueprintDslOpResult Result;
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Node has no owning Blueprint.");
			return Result;
		}
		if (!Node->CanUserDeleteNode())
		{
			Result.Error = FString::Printf(TEXT("node \"%s\" is not user-deletable"),
				*Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString());
			return Result;
		}
		/** Several add-component nodes can name one template, and a node's own destroy path removes the template it names.
		 *  While another node still uses the template, the deleted node lets go of it first, so the template stays. */
		if (UK2Node_AddComponent* AddComponent = Cast<UK2Node_AddComponent>(Node))
		{
			const UActorComponent* Template = AddComponent->GetTemplateFromNode();
			UEdGraphPin* TemplateNamePin = AddComponent->GetTemplateNamePin();
			TArray<UK2Node_AddComponent*> AddComponentNodes;
			FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, AddComponentNodes);
			const bool bShared = Template && AddComponentNodes.ContainsByPredicate([AddComponent, Template](const UK2Node_AddComponent* Other)
			{
				return Other != AddComponent && Other->GetTemplateFromNode() == Template;
			});
			if (bShared && TemplateNamePin)
			{
				AddComponent->Modify();
				TemplateNamePin->DefaultValue.Reset();
			}
		}
		/**
		 * NodeCausesStructuralBlueprintChange lives on UK2Node; a non-K2 node (a comment
		 * box routed here instead of RemoveCommentBox) is never structural.
		 */
		const UK2Node* K2Node = Cast<UK2Node>(Node);
		const bool bStructural = K2Node && K2Node->NodeCausesStructuralBlueprintChange();
		FBlueprintEditorUtils::RemoveNode(Blueprint, Node, /*bDontRecompile*/ true);
		if (bStructural)
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		}
		else
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::DeleteGraph(UEdGraph* Graph)
	{
		FBlueprintDslOpResult Result;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = FString::Printf(TEXT("graph \"%s\" has no owning Blueprint"),
				Graph ? *Graph->GetName() : TEXT("<null>"));
			return Result;
		}
		Blueprint->Modify();
		UBlueprintEditorLibrary::RemoveGraph(Blueprint, Graph);
		Result.bSuccess = true;
		return Result;
	}

	UEdGraphPin* FBlueprintDslOps::ResolvePin(const FBlueprintDslPinRef& Ref, FString& OutError) const
	{
		if (!Ref.Node)
		{
			OutError = TEXT("Pin reference has no node.");
			return nullptr;
		}
		const TArray<UEdGraphPin*> Pins = VisiblePins(Ref.Node, Ref.Direction);
		if (!Pins.IsValidIndex(Ref.IndexId))
		{
			const TCHAR* Tag = Ref.Direction == EGPD_Output ? TEXT("output") : TEXT("input");
			OutError = FString::Printf(
				TEXT("No %s pin at index %d on node \"%s\"; it has %d %s pin(s). Pins on this node: %s"),
				Tag, Ref.IndexId, *Ref.Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(),
				Pins.Num(), Tag, *DescribeNodePins(Ref.Node));
			return nullptr;
		}
		return Pins[Ref.IndexId];
	}

	namespace
	{
		/** The instance pins a macro's definition leaves wildcard, which resolve to one type
		 *  together: each tunnel pin with a wildcard terminal, found on the instance by name. */
		TArray<UEdGraphPin*> MacroWildcardPins(const UK2Node_MacroInstance& Macro)
		{
			TArray<UEdGraphPin*> Result;
			const UEdGraph* Definition = Macro.GetMacroGraph();
			for (int32 Index = 0; Definition && Index < Definition->Nodes.Num(); ++Index)
			{
				const UEdGraphNode* Node = Definition->Nodes[Index];
				if (Node == nullptr || Node->GetClass() != UK2Node_Tunnel::StaticClass())
				{
					continue;
				}
				for (const UEdGraphPin* TunnelPin : Node->Pins)
				{
					UEdGraphPin* Pin = FWildcardNodeUtils::HasAnyWildcards(TunnelPin)
						? Macro.FindPin(TunnelPin->PinName, UEdGraphPin::GetComplementaryDirection(TunnelPin->Direction))
						: nullptr;
					if (Pin != nullptr)
					{
						Result.Add(Pin);
					}
				}
			}
			return Result;
		}

		/** The pins a node's wildcard terminal types together: a Select's options and return pin,
		 *  one half of a Make container's element pins (the key half with the output pin), a macro
		 *  instance's pins its definition leaves wildcard. Empty for every other node. */
		TArray<UEdGraphPin*> TerminalPins(UEdGraphNode* Node, bool bValueHalf)
		{
			TArray<UEdGraphPin*> Pins;
			if (UK2Node_Select* Select = Cast<UK2Node_Select>(Node); Select && !bValueHalf)
			{
				Select->GetOptionPins(Pins);
				Pins.Add(Select->GetReturnValuePin());
			}
			else if (UK2Node_MakeContainer* Container = Cast<UK2Node_MakeContainer>(Node))
			{
				TArray<UEdGraphPin*> ValuePins;
				Container->GetKeyAndValuePins(Pins, ValuePins);
				if (bValueHalf)
				{
					Pins = MoveTemp(ValuePins);
				}
				else
				{
					Pins.Add(Container->GetOutputPin());
				}
			}
			else if (const UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Node); Macro && !bValueHalf)
			{
				Pins = MacroWildcardPins(*Macro);
			}
			return Pins;
		}

		/** A Select's wildcard stands for a whole value type, arrays included, so its terminal keeps
		 *  the container. A Make container's and a macro's pins take their containers from the node
		 *  itself, so their terminal is the element type alone. */
		bool TerminalKeepsContainer(const UEdGraphNode* Node)
		{
			return Node != nullptr && Node->IsA<UK2Node_Select>();
		}

		bool TerminalIsWildcard(UEdGraphNode* Node, bool bValueHalf)
		{
			return TerminalPins(Node, bValueHalf).ContainsByPredicate(
				[](const UEdGraphPin* Pin) { return Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Wildcard; });
		}

		/** Applies the wildcard-pin changes that the node would make for its first typed connection.
		 *  Returns the pins changed; Select reconstruction invalidates its returned pointers, while
		 *  macro and container pointers remain valid. Unwired inputs receive the new type's default.
		 *  Generic reconstruction cannot substitute: it resets an unwired terminal to wildcard. */
		TArray<UEdGraphPin*> ApplyTerminal(UEdGraphNode* Node, const FEdGraphPinType& Wanted, bool bValueHalf)
		{
			Node->Modify();
			const bool bKeepContainer = TerminalKeepsContainer(Node);
			TArray<UEdGraphPin*> Typed = TerminalPins(Node, bValueHalf);
			Typed.RemoveAll([](const UEdGraphPin* Pin) { return Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard; });
			for (UEdGraphPin* Pin : Typed)
			{
				Pin->PinType.PinCategory = Wanted.PinCategory;
				Pin->PinType.PinSubCategory = Wanted.PinSubCategory;
				Pin->PinType.PinSubCategoryObject = Wanted.PinSubCategoryObject;
				if (bKeepContainer)
				{
					Pin->PinType.ContainerType = Wanted.ContainerType;
					Pin->PinType.PinValueType = Wanted.PinValueType;
				}
			}
			if (UK2Node_Select* Select = Cast<UK2Node_Select>(Node))
			{
				// The node's type-change entry point conforms the options to the return pin.
				Select->ChangePinType(Select->GetReturnValuePin());
			}
			else if (UK2Node_MakeContainer* Container = Cast<UK2Node_MakeContainer>(Node); Container && bValueHalf)
			{
				Container->GetOutputPin()->PinType.PinValueType = FEdGraphTerminalType::FromPinType(Wanted);
			}
			else if (UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Node))
			{
				// The compiler's macro expansion reads the resolved type back.
				Macro->ResolvedWildcardType = Wanted;
			}
			for (UEdGraphPin* Pin : TerminalPins(Node, bValueHalf))
			{
				if (Pin->Direction == EGPD_Input && Pin->LinkedTo.IsEmpty())
				{
					GetDefault<UEdGraphSchema_K2>()->SetPinAutogeneratedDefaultValueBasedOnType(Pin);
				}
			}
			Node->GetGraph()->NotifyNodeChanged(Node);
			return Typed;
		}
	}

	namespace
	{
		/** Converts a promotable operator's pin to Wanted through the node's own conversion, which
		 *  reselects the overload and reshapes the node, so callers find the pin again by name. The
		 *  conversion may silently drop links the new overload cannot carry; any loss fails, naming
		 *  what the pin was converted to hold. */
		bool RetypePinTo(UK2Node_PromotableOperator* Operator, UEdGraphPin* Pin, const FEdGraphPinType& Wanted,
			const FString& Held, FString& OutError)
		{
			const FName PinName = Pin->PinName;
			TMap<FName, int32> LinksBefore;
			for (const UEdGraphPin* Other : Operator->Pins)
			{
				if (Other != nullptr && Other->LinkedTo.Num() > 0)
				{
					LinksBefore.Add(Other->PinName, Other->LinkedTo.Num());
				}
			}
			// ConvertPinType nests its transaction inside the current mutation.
			Operator->ConvertPinType(Pin, Wanted);
			for (const TPair<FName, int32>& Prior : LinksBefore)
			{
				const UEdGraphPin* Survivor = Operator->FindPin(Prior.Key);
				if (Survivor == nullptr || Survivor->LinkedTo.Num() < Prior.Value)
				{
					OutError = FString::Printf(
						TEXT("Retyping pin %s to hold \"%s\" disconnected pin %s on \"%s\". ")
						TEXT("The operand types have no overload that keeps both."),
						*PinName.ToString(), *Held, *Prior.Key.ToString(),
						*Operator->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString());
					return false;
				}
			}
			return true;
		}
	}

	FBlueprintDslOpResult FBlueprintDslOps::ConnectPins(const FBlueprintDslPinRef& OutputPin,
		const FBlueprintDslPinRef& InputPin)
	{
		FBlueprintDslOpResult Result;
		UEdGraphPin* Out = ResolvePin(OutputPin, Result.Error);
		UEdGraphPin* In = Out ? ResolvePin(InputPin, Result.Error) : nullptr;
		if (!Out || !In)
		{
			return Result;
		}
		/** A macro's wildcard pins take the type of the first typed pin wired to them here. Left
		 *  to the node, the connection clones and expands the macro to infer the type, which has
		 *  dropped a class pin's class and, for one macro library, never returned. */
		UK2Node_MacroInstance* PreTyped = nullptr;
		TArray<UEdGraphPin*> Typed;
		for (UEdGraphPin* Pin : { Out, In })
		{
			UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Pin->GetOwningNode());
			const UEdGraphPin* Other = Pin == Out ? In : Out;
			if (Macro != nullptr && FWildcardNodeUtils::IsWildcardPin(Pin) && !FWildcardNodeUtils::HasAnyWildcards(Other))
			{
				Typed = ApplyTerminal(Macro, Other->PinType, /*bValueHalf*/ false);
				PreTyped = Macro;
			}
		}
		/** A promotable operator re-evaluates its overload when its output lands on a pin typed
		 *  otherwise, and retypes itself to match. So an operator's output wired into another
		 *  operator's operand of a different type first converts that operand to the incoming type:
		 *  the link then carries no promotion and the producer keeps its type. */
		UK2Node_PromotableOperator* Consumer = Cast<UK2Node_PromotableOperator>(In->GetOwningNode());
		if (Consumer != nullptr && Out->GetOwningNode()->IsA<UK2Node_PromotableOperator>() && Consumer->CanConvertPinType(In)
			&& In->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard && Out->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard
			&& (In->PinType.PinCategory != Out->PinType.PinCategory || In->PinType.PinSubCategoryObject != Out->PinType.PinSubCategoryObject
				|| In->PinType.ContainerType != Out->PinType.ContainerType))
		{
			FEdGraphPinType Wanted = Out->PinType;
			Wanted.bIsReference = false;
			const FName InName = In->PinName;
			if (!RetypePinTo(Consumer, In, Wanted, UE::BlueprintReferences::PinTypeToText(Wanted), Result.Error))
			{
				return Result;
			}
			In = Consumer->FindPin(InName, EGPD_Input);
			if (In == nullptr)
			{
				Result.Error = FString::Printf(TEXT("Pin %s left \"%s\" when it was converted to %s."),
					*InName.ToString(), *Consumer->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *UE::BlueprintReferences::PinTypeToText(Wanted));
				return Result;
			}
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		const FEdGraphPinType Produced = Out->PinType;
		if (Schema->TryCreateConnection(Out, In))
		{
			/** A connection into an operand already typed can make the engine retype a promotable
			 *  producer to match it, which silently changes every other read of that producer. */
			const UK2Node_PromotableOperator* Producer = Cast<UK2Node_PromotableOperator>(Out->GetOwningNode());
			if (Producer != nullptr && Produced.PinCategory != UEdGraphSchema_K2::PC_Wildcard
				&& (Out->PinType.PinCategory != Produced.PinCategory || Out->PinType.PinSubCategoryObject != Produced.PinSubCategoryObject
					|| Out->PinType.ContainerType != Produced.ContainerType))
			{
				Result.Error = FString::Printf(TEXT("Connecting \"%s\".%s to \"%s\".%s retyped the operator that produces it from %s to %s."),
					*Producer->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(Out, OutputPin.IndexId),
					*In->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(In, InputPin.IndexId),
					*UE::BlueprintReferences::PinTypeToText(Produced), *UE::BlueprintReferences::PinTypeToText(Out->PinType));
				return Result;
			}
			Result.bSuccess = true;
			return Result;
		}
		// A refused connection leaves the macro wildcard, as it found it.
		for (UEdGraphPin* Pin : Typed)
		{
			Pin->PinType.PinCategory = UEdGraphSchema_K2::PC_Wildcard;
			Pin->PinType.PinSubCategory = NAME_None;
			Pin->PinType.PinSubCategoryObject = nullptr;
			Schema->ResetPinToAutogeneratedDefaultValue(Pin, /*bCallModify*/ false);
		}
		if (PreTyped != nullptr)
		{
			PreTyped->ResolvedWildcardType.ResetToDefaults();
		}
		// An object value of a parent class needs a downcast, which a connection never inserts.
		const UEdGraphNode* OutNode = Out->GetOwningNode();
		const UEdGraphNode* InNode = In->GetOwningNode();
		if (const UClass* Needed = DowncastTarget(Out, In))
		{
			const FString NeededReference = UE::BlueprintReferences::GetTypeReference(*Needed);
			Result.Error = FString::Printf(TEXT("Could not connect \"%s\".%s to \"%s\".%s: the value is %s, and the input needs a %s, a subclass of the value's class. ")
				TEXT("Cast the value first: (bind _value (cast `%s` value)), or (cast `%s` value :!pure true) for the pure cast without exec pins. ")
				TEXT("To choose between values of that class, use (select ...), which keeps their class."),
				*OutNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(Out, OutputPin.IndexId),
				*InNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(In, InputPin.IndexId),
				*PinTypeDisplay(Out), *NeededReference, *NeededReference, *NeededReference);
			return Result;
		}
		const bool bOutExec = Out->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
		const bool bInExec = In->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec;
		const TCHAR* Reason = bOutExec != bInExec
			? TEXT("One pin carries execution flow and the other carries data; execution pins connect only to ")
				TEXT("execution pins, and data pins only to data pins.")
			: TEXT("The pins exist but cannot be connected: their types are incompatible, or both pins are the ")
				TEXT("same direction (a connection needs one output and one input).");
		// With one output and one input, only the producer's outputs and the consumer's inputs are alternatives.
		const bool bDirected = Out->Direction == EGPD_Output && In->Direction == EGPD_Input;
		TArray<FString> Lines;
		Lines.Add(FString::Printf(TEXT("Could not connect \"%s\".%s to \"%s\".%s. %s"),
			*OutNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(Out, OutputPin.IndexId),
			*InNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(In, InputPin.IndexId), Reason));
		Lines.Add(FString::Printf(TEXT("Pins on \"%s\": %s"), *OutNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(),
			*DescribeNodePins(OutNode, bDirected ? TOptional<EEdGraphPinDirection>(EGPD_Output) : TOptional<EEdGraphPinDirection>())));
		if (InNode != OutNode || bDirected)
		{
			Lines.Add(FString::Printf(TEXT("Pins on \"%s\": %s"), *InNode->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(),
				*DescribeNodePins(InNode, bDirected ? TOptional<EEdGraphPinDirection>(EGPD_Input) : TOptional<EEdGraphPinDirection>())));
		}
		Result.Error = FString::Join(Lines, TEXT("\n"));
		return Result;
	}

	bool FBlueprintDslOps::AcceptsSeveralLinks(const FBlueprintDslPinRef& InputPin) const
	{
		FString Error;
		const UEdGraphPin* Pin = ResolvePin(InputPin, Error);
		const UK2Node* Node = Pin ? Cast<UK2Node>(Pin->GetOwningNode()) : nullptr;
		// Mirrors UEdGraphSchema_K2::DetermineConnectionResponseOfCompatibleTypedPins' multiple-self exception.
		return Node && Pin->Direction == EGPD_Input && GetDefault<UEdGraphSchema_K2>()->IsSelfPin(*Pin)
			&& Node->AllowMultipleSelfs(/*bInputAsArray*/ false) && !Pin->PinType.IsContainer();
	}

	FBlueprintDslOpResult FBlueprintDslOps::DisconnectPins(const FBlueprintDslPinRef& OutputPin,
		const FBlueprintDslPinRef& InputPin)
	{
		FBlueprintDslOpResult Result;
		UEdGraphPin* Out = ResolvePin(OutputPin, Result.Error);
		UEdGraphPin* In = Out ? ResolvePin(InputPin, Result.Error) : nullptr;
		if (!Out || !In)
		{
			return Result;
		}
		if (!Out->LinkedTo.Contains(In))
		{
			Result.Error = FString::Printf(TEXT("\"%s\".%s and \"%s\".%s are not connected."),
				*Out->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(Out, OutputPin.IndexId),
				*In->GetOwningNode()->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString(), *PinLabel(In, InputPin.IndexId));
			return Result;
		}
		GetDefault<UEdGraphSchema_K2>()->BreakSinglePinLink(Out, In);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SplitPin(const FBlueprintDslPinRef& Pin, TArray<FBlueprintDslPinRef>& OutLeaves)
	{
		FBlueprintDslOpResult Result;
		UEdGraphPin* NativePin = ResolvePin(Pin, Result.Error);
		if (!NativePin)
		{
			return Result;
		}
		if (NativePin->SubPins.IsEmpty())
		{
			GetDefault<UEdGraphSchema_K2>()->SplitPin(NativePin, /*bNotify*/ true);
		}
		if (NativePin->SubPins.IsEmpty())
		{
			Result.Error = FString::Printf(TEXT("Pin %s has no members to split into"), *NativePin->PinName.ToString());
			return Result;
		}
		const TArray<UEdGraphPin*> Visible = VisiblePins(Pin.Node, Pin.Direction);
		for (const UEdGraphPin* Leaf : NativePin->SubPins)
		{
			OutLeaves.Add({ Pin.Node, Visible.IndexOfByKey(Leaf), Pin.Direction });
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetPinValue(const FBlueprintDslPinRef& Pin, const FString& InValue)
	{
		FBlueprintDslOpResult Result;
		UEdGraphPin* NativePin = ResolvePin(Pin, Result.Error);
		if (!NativePin)
		{
			return Result;
		}
		/** Reference pins may store "0" or "None" while presenting an empty default. Normalize
		 *  those spellings because the editor refuses to set them directly. */
		FString Value = InValue;
		const FName Category = NativePin->PinType.PinCategory;
		const bool bReferencePin = Category == UEdGraphSchema_K2::PC_Object
			|| Category == UEdGraphSchema_K2::PC_Class
			|| Category == UEdGraphSchema_K2::PC_Interface
			|| Category == UEdGraphSchema_K2::PC_SoftObject
			|| Category == UEdGraphSchema_K2::PC_SoftClass
			|| Category == UEdGraphSchema_K2::PC_Delegate
			|| Category == UEdGraphSchema_K2::PC_MCDelegate;
		if (bReferencePin && (Value == TEXT("0") || Value == TEXT("None")))
		{
			Value.Reset();
		}
		const FString Invalid = PinValueRejection(NativePin, Value);
		if (!Invalid.IsEmpty())
		{
			Result.Error = FString::Printf(TEXT("Could not set value \"%s\" on pin %s: %s"),
				*Value, *NativePin->PinName.ToString(), *Invalid);
			return Result;
		}
		if (Category == UEdGraphSchema_K2::PC_Text)
		{
			/** A plain string writes text the pin owns, even over a string-table entry with the same
			 *  string, which editing in place would otherwise keep. */
			const FText& Current = NativePin->DefaultTextValue.IsFromStringTable() ? FText::GetEmpty() : NativePin->DefaultTextValue;
			GetDefault<UEdGraphSchema_K2>()->TrySetDefaultText(*NativePin, Props::EditedText(Current, Value, NativePin->GetOwningNode()), /*bMarkAsModified*/ false);
		}
		else
		{
			GetDefault<UEdGraphSchema_K2>()->TrySetDefaultValue(*NativePin, Value, /*bMarkAsModified*/ false);
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetPinStringTableText(const FBlueprintDslPinRef& Pin, const FString& TableId, const FString& Key)
	{
		FBlueprintDslOpResult Result;
		UEdGraphPin* NativePin = ResolvePin(Pin, Result.Error);
		if (!NativePin)
		{
			return Result;
		}
		FText Text;
		if (!StringTableText(TableId, Key, Text, Result.Error))
		{
			return Result;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		const FString Invalid = Schema->IsPinDefaultValid(NativePin, FString(), nullptr, Text);
		if (!Invalid.IsEmpty())
		{
			Result.Error = FString::Printf(TEXT("Could not set string-table text (loctable \"%s\" \"%s\") on pin %s: %s"),
				*TableId, *Key, *NativePin->PinName.ToString(), *Invalid);
			return Result;
		}
		Schema->TrySetDefaultText(*NativePin, Text, /*bMarkAsModified*/ false);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::RevalidateNodeDefaults(UEdGraphNode* Node)
	{
		FBlueprintDslOpResult Result;
		if (Node == nullptr)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		/** Retyping reshapes the node, so each successful repair restarts the scan. One pass per
		 * input plus one catches any unexpected conversion cycle. */
		int32 PassesLeft = VisiblePins(Node, EGPD_Input).Num() + 1;
		FString LastRejection;
		bool bRescan = true;
		while (bRescan)
		{
			if (PassesLeft-- <= 0)
			{
				Result.Error = FString::Printf(
					TEXT("Could not settle %s's pin types against its values; last rejection: %s"),
					*Node->GetNodeTitle(ENodeTitleType::ListView).ToString(), *LastRejection);
				return Result;
			}
			bRescan = false;
			for (UEdGraphPin* Pin : VisiblePins(Node, EGPD_Input))
			{
				/** Revalidate only authored defaults on unconnected pins. Autogenerated values may
				 * be schema-invalid by design, notably on unwired by-ref parameters. */
				const FString Current = Pin->GetDefaultAsString();
				if (Current.IsEmpty() || !Pin->LinkedTo.IsEmpty()
					|| Pin->DoesDefaultValueMatchAutogenerated())
				{
					continue;
				}
				const FString Rejection = PinValueRejection(Pin, Current);
				if (Rejection.IsEmpty())
				{
					continue;
				}
				LastRejection = Rejection;
				// Accepted when written, so the pin has been retyped since. Offer the conversion.
				const FName PinName = Pin->PinName;
				FBlueprintDslPinRef Ref;
				Ref.Node = Node;
				Ref.Direction = EGPD_Input;
				Ref.IndexId = VisiblePins(Node, EGPD_Input).IndexOfByKey(Pin);
				const FBlueprintDslBoolResult Retyped = RetypePinForValue(Ref, Current);
				if (!Retyped.bSuccess)
				{
					Result.Error = Retyped.Error;
					return Result;
				}
				UEdGraphPin* Settled = Node->FindPin(PinName, EGPD_Input);
				if (Settled == nullptr || !PinValueRejection(Settled, Current).IsEmpty())
				{
					Result.Error = FString::Printf(
						TEXT("Wiring this node left pin %s holding \"%s\", which its final type rejects: %s"),
						*PinName.ToString(), *Current, *Rejection);
					return Result;
				}
				Schema->TrySetDefaultValue(*Settled, Current, /*bMarkAsModified*/ false);
				bRescan = true;
				break;
			}
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::RetypePinForValue(const FBlueprintDslPinRef& Pin,
		const FString& Value, const UScriptStruct* Struct)
	{
		FBlueprintDslBoolResult Result;
		UEdGraphPin* NativePin = ResolvePin(Pin, Result.Error);
		if (!NativePin)
		{
			return Result;
		}
		UK2Node_PromotableOperator* Operator = Cast<UK2Node_PromotableOperator>(Pin.Node);
		if (!Operator || !Operator->CanConvertPinType(NativePin))
		{
			// Every other node keeps the pin types it was created with.
			Result.bSuccess = true;
			return Result;
		}
		FEdGraphPinType Wanted;
		if (Struct)
		{
			Wanted.PinCategory = UEdGraphSchema_K2::PC_Struct;
			Wanted.PinSubCategoryObject = const_cast<UScriptStruct*>(Struct);
		}
		if (NativePin->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard
			&& (Struct ? NativePin->PinType.PinSubCategoryObject == Struct : PinValueRejection(NativePin, Value).IsEmpty()))
		{
			// The type the operands promoted this pin to already holds the value.
			Result.bSuccess = true;
			Result.bValue = true;
			return Result;
		}
		if (!Struct && !LiteralPinTypeFor(Value, Wanted))
		{
			Result.bSuccess = true;
			return Result;
		}
		const FName PinName = NativePin->PinName;
		if (!RetypePinTo(Operator, NativePin, Wanted, Struct ? Struct->GetName() : Value, Result.Error))
		{
			return Result;
		}
		UEdGraphPin* Converted = Operator->FindPin(PinName, Pin.Direction);
		Result.bSuccess = true;
		Result.bValue = Converted != nullptr && PinValueRejection(Converted, Value).IsEmpty();
		return Result;
	}

	namespace
	{
		// The pin a reference names, or null when it names none. Silent where ResolvePin diagnoses.
		UEdGraphPin* PinForRef(const FBlueprintDslPinRef& Ref)
		{
			if (Ref.Node == nullptr)
			{
				return nullptr;
			}
			const TArray<UEdGraphPin*> Pins = VisiblePins(Ref.Node, Ref.Direction);
			return Pins.IsValidIndex(Ref.IndexId) ? Pins[Ref.IndexId] : nullptr;
		}

		// The class an object-typed pin names; a 'self' reference resolves against its own Blueprint.
		UClass* SourcePinClass(const UEdGraphPin& Pin)
		{
			if (Pin.PinType.PinSubCategory != UEdGraphSchema_K2::PSC_Self)
			{
				return Cast<UClass>(Pin.PinType.PinSubCategoryObject.Get());
			}
			UBlueprint* Owner = FBlueprintEditorUtils::FindBlueprintForNode(Pin.GetOwningNodeUnchecked());
			return Owner != nullptr ? SelfScope(Owner) : nullptr;
		}

		/** The type replaying these operand sources settles a wildcard terminal on. Two or more
		 *  object-like sources of one category settle on their most-derived common base when that
		 *  widens past the first source's class; otherwise the first decided source's own type, as
		 *  the node's first connection sets it. False when no wired source decides: literals or the
		 *  text's annotation must. Read and write share this so the read knows when to annotate. */
		bool ReplayedTerminalType(TConstArrayView<FBlueprintDslPinRef> Sources, FEdGraphPinType& OutType)
		{
			const UEdGraphPin* Leading = nullptr;
			FName Category;
			EPinContainerType Container = EPinContainerType::None;
			UClass* First = nullptr;
			UClass* Common = nullptr;
			int32 Decided = 0;
			for (const FBlueprintDslPinRef& Ref : Sources)
			{
				const UEdGraphPin* Source = PinForRef(Ref);
				if (Source == nullptr || Source->PinType.PinCategory == UEdGraphSchema_K2::PC_Wildcard)
				{
					continue; // a literal, a stale read, or a producer still wildcard: no vote
				}
				Leading = Leading ? Leading : Source;
				const FEdGraphPinType& Type = Source->PinType;
				const bool bObjectLike = Type.PinCategory == UEdGraphSchema_K2::PC_Object
					|| Type.PinCategory == UEdGraphSchema_K2::PC_Class
					|| Type.PinCategory == UEdGraphSchema_K2::PC_Interface;
				// Arrays and sets of objects widen by their element class; a map's two halves do not.
				UClass* SourceClass = bObjectLike && !Type.IsMap() ? SourcePinClass(*Source) : nullptr;
				if (SourceClass == nullptr || (Decided > 0 && (Type.PinCategory != Category || Type.ContainerType != Container)))
				{
					Common = nullptr;
					break;
				}
				if (Decided++ == 0)
				{
					Category = Type.PinCategory;
					Container = Type.ContainerType;
					First = SourceClass;
					Common = SourceClass;
					continue;
				}
				while (Common != nullptr && !SourceClass->IsChildOf(Common))
				{
					Common = Common->GetSuperClass();
				}
			}
			// An interface walk that only meets at UInterface found no usable pin type.
			if (Decided >= 2 && Common != nullptr && Common != First
				&& !(Category == UEdGraphSchema_K2::PC_Interface && Common == UInterface::StaticClass()))
			{
				OutType = FEdGraphPinType();
				OutType.PinCategory = Category;
				OutType.ContainerType = Container;
				OutType.PinSubCategoryObject = Common;
				return true;
			}
			if (Leading != nullptr)
			{
				// A source passed by reference still types the terminal by value.
				OutType = Leading->PinType;
				OutType.bIsReference = false;
				return true;
			}
			return false;
		}
	}

	TArray<FString> FBlueprintDslOps::TerminalInputNames(UEdGraphNode* Node, bool bValueHalf)
	{
		TArray<FString> Names;
		for (const UEdGraphPin* Pin : TerminalPins(Node, bValueHalf))
		{
			if (Pin->Direction == EGPD_Input)
			{
				Names.Add(Pin->PinName.ToString());
			}
		}
		return Names;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::ResolveWildcardTerminal(UEdGraphNode* Node,
		TConstArrayView<FBlueprintDslPinRef> KeySources, TConstArrayView<FBlueprintDslPinRef> ValueSources)
	{
		FBlueprintDslBoolResult Result;
		Result.bSuccess = true;
		FEdGraphPinType Replayed;
		for (const bool bValueHalf : { false, true })
		{
			if (TerminalIsWildcard(Node, bValueHalf) && ReplayedTerminalType(bValueHalf ? ValueSources : KeySources, Replayed))
			{
				ApplyTerminal(Node, Replayed, bValueHalf);
				Result.bValue = true;
			}
		}
		return Result;
	}

	namespace
	{
		// The terminal a pin type carries on Node: the type by value, and without its container where the node supplies it.
		FString TerminalText(FEdGraphPinType Type, const UEdGraphNode* Node)
		{
			Type.bIsReference = false;
			if (!TerminalKeepsContainer(Node))
			{
				Type.ContainerType = EPinContainerType::None;
				Type.PinValueType = FEdGraphTerminalType();
			}
			return UE::BlueprintReferences::PinTypeToText(Type);
		}
	}

	FString FBlueprintDslOps::ReplayedTerminalTypeText(const UEdGraphNode* Node, TConstArrayView<FBlueprintDslPinRef> Sources)
	{
		FEdGraphPinType Replayed;
		return ReplayedTerminalType(Sources, Replayed) ? TerminalText(Replayed, Node) : FString();
	}

	FString FBlueprintDslOps::PinTerminalTypeText(const FBlueprintDslPinRef& Pin)
	{
		const UEdGraphPin* Native = PinForRef(Pin);
		return Native != nullptr ? TerminalText(Native->PinType, Native->GetOwningNode()) : FString();
	}

	FBlueprintDslBoolResult FBlueprintDslOps::RetypeWildcardTerminal(UEdGraphNode* Node,
		const FString& TypeText, bool bValueHalf)
	{
		FBlueprintDslBoolResult Result;
		Result.bSuccess = true;
		FEdGraphPinType Wanted;
		FString Ignored;
		if (TerminalIsWildcard(Node, bValueHalf) && UE::BlueprintReferences::PinTypeFromText(TypeText, Wanted, Ignored))
		{
			ApplyTerminal(Node, Wanted, bValueHalf);
			Result.bValue = true;
		}
		return Result;
	}

	int32 FBlueprintDslOps::PromotableSeedOperand(UEdGraphNode* Node,
		TConstArrayView<FBlueprintDslPinRef> Sources)
	{
		UK2Node_PromotableOperator* Operator = Cast<UK2Node_PromotableOperator>(Node);
		if (Operator == nullptr || Sources.IsEmpty())
		{
			return INDEX_NONE;
		}
		// An operator whose operand pins already carry a type locks nothing in from its first wire.
		for (const UEdGraphPin* Pin : VisiblePins(Operator, EGPD_Input))
		{
			if (Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard)
			{
				return INDEX_NONE;
			}
		}
		// A source with no decided type does not vote: the caller's order already assumes it.
		auto DecidedSource = [](const FBlueprintDslPinRef& Ref) -> UEdGraphPin*
		{
			UEdGraphPin* Source = PinForRef(Ref);
			return Source != nullptr && !Source->PinType.IsContainer()
				&& Source->PinType.PinCategory != UEdGraphSchema_K2::PC_Wildcard ? Source : nullptr;
		};
		/** The same question the node asks when a source lands on a wildcard operand pin: does this
		 *  operation have any overload for that type? */
		auto HasOverload = [Operator](UEdGraphPin* Source)
		{
			return FTypePromotion::FindBestMatchingFunc(Operator->GetOperationName(), { Source }) != nullptr;
		};
		UEdGraphPin* Leading = DecidedSource(Sources[0]);
		if (Leading == nullptr || HasOverload(Leading))
		{
			return INDEX_NONE;
		}
		for (int32 Index = 1; Index < Sources.Num(); ++Index)
		{
			if (UEdGraphPin* Source = DecidedSource(Sources[Index]); Source != nullptr && HasOverload(Source))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	FString FBlueprintDslOps::SimilarReferencesHint(UEdGraph* Graph, const FString& Text)
	{
		if (!Graph)
		{
			return FString();
		}
		TArray<FString> Found;
		for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindNodeReferences(*Graph, Text))
		{
			Found.AddUnique(Match.Reference);
		}
		if (Found.IsEmpty())
		{
			/** A misspelling contains no reference, so look up each word of Text and keep the references within a few edits of it. */
			TArray<FString> Words;
			Text.Replace(TEXT("|"), TEXT(" ")).Replace(UE::BlueprintReferences::MemberSeparator, TEXT(" ")).ParseIntoArrayWS(Words);
			const FString LowerText = Text.ToLower();
			const int32 MaxDistance = FMath::Max(2, Text.Len() / 4);
			for (const FString& Word : Words)
			{
				if (Word.Len() < 3)
				{
					continue;
				}
				for (const FBlueprintNodeReferenceMatch& Match : UE::BlueprintReferences::FindNodeReferences(*Graph, Word))
				{
					if (Algo::LevenshteinDistance(Match.Reference.ToLower(), LowerText) <= MaxDistance)
					{
						Found.AddUnique(Match.Reference);
					}
				}
			}
			Algo::StableSort(Found, [&LowerText](const FString& A, const FString& B)
			{
				return Algo::LevenshteinDistance(A.ToLower(), LowerText) < Algo::LevenshteinDistance(B.ToLower(), LowerText);
			});
		}
		TArray<FString> References;
		for (int32 Index = 0; Index < FMath::Min(5, Found.Num()); ++Index)
		{
			References.Add(FString::Printf(TEXT("`%s`"), *Found[Index]));
		}
		return References.IsEmpty() ? FString() : FString::Printf(TEXT(" References like it here: %s."), *FString::Join(References, TEXT(", ")));
	}

	FBlueprintDslNodeInfoResult FBlueprintDslOps::GetNodeTypePins(UEdGraph* Graph, const FString& TypeId,
		EBpMemberOpKind Kind)
	{
		/** Discover a type's initial pins by creating a temporary instance the scope removes again. */
		FBlueprintDslNodeInfoResult Result;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Graph has no owning Blueprint.");
			return Result;
		}
		auto TemplateInfo = [this](UEdGraphNode* Node)
		{
			FBlueprintDslNodeInfo Info = BuildNodeInfo(Node);
			Info.Node = nullptr;
			Info.Title.Reset();
			Info.Note.Reset();
			Info.bNotePinned = false;
			return Info;
		};
		// A Blueprint holds one node per entry and creation refuses a second, so an existing entry answers for itself.
		if (Kind == EBpMemberOpKind::EntryPoint)
		{
			const FString Wanted = UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Entry, TypeId);
			TArray<UEdGraphNode*> Existing;
			FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, Existing);
			for (UEdGraphNode* Node : Existing)
			{
				if (UE::BlueprintReferences::GetNodeReference(*Node).Equals(Wanted, ESearchCase::IgnoreCase))
				{
					Result.NodeInfo = TemplateInfo(Node);
					Result.bSuccess = true;
					return Result;
				}
			}
		}
		UE::BlueprintToolsets::FBlueprintProbeScope ProbeScope(*Blueprint);
		FString Error;
		UEdGraphNode* Node = RouteCreate(Graph, Blueprint, TypeId, FIntPoint::ZeroValue, Kind, Error);
		if (Node)
		{
			Result.NodeInfo = TemplateInfo(Node);
			Result.bSuccess = true;
		}
		else
		{
			Result.Error = Error;
		}
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetNodeNote(UEdGraphNode* Node, const FString& Text)
	{
		FBlueprintDslOpResult Result;
		if (!Node)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		UBlueprintEditorLibrary::SetNodeComment(Node, Text);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetNodeNotePinned(UEdGraphNode* Node, bool bPinned)
	{
		FBlueprintDslOpResult Result;
		if (!Node)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		UBlueprintEditorLibrary::SetNodeCommentPinned(Node, bPinned);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::SetNodePurity(UEdGraphNode* Node, bool bPure)
	{
		/** Purity reshapes variable gets and dynamic casts. bValue reports whether the node supports
		 * it; callers re-read the pins on success. */
		FBlueprintDslBoolResult Result;
		Result.bSuccess = true;
		if (UK2Node_VariableGet* Getter = Cast<UK2Node_VariableGet>(Node))
		{
			Getter->SetPurity(bPure);
			Result.bValue = true;
		}
		else if (UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(Node))
		{
			// SetPurity reconstructs the node itself once it has pins.
			CastNode->SetPurity(bPure);
			Result.bValue = true;
		}
		else if (UK2Node_CallFunction* Call = TogglableCall(Node))
		{
			/** The function's own purity needs no override; the other one needs a function with an
			 *  output and, for an impure function, the project setting the editor's toggle checks. */
			const bool bIsPure = Call->IsNodePure();
			const bool bDefault = bPure == static_cast<bool>(Call->bDefaultsToPureFunc);
			Result.bValue = bIsPure == bPure || bDefault || CanToggleCallPurity(*Call);
			if (Result.bValue && bIsPure != bPure)
			{
				// The override is private to the node; the editor's own toggle opens a transaction of its own.
				const FEnumProperty* Override = FindFProperty<FEnumProperty>(UK2Node_CallFunction::StaticClass(), TEXT("NodePurityOverride"));
				if (!Override)
				{
					Result.bSuccess = false;
					Result.Error = FString::Printf(TEXT("Cannot change the purity of \"%s\": this engine's call node has no NodePurityOverride property."),
						*Call->GetNodeTitle(ENodeTitleType::ListView).ToString());
					return Result;
				}
				const ENodePurityOverride Value = bDefault ? ENodePurityOverride::Unset
					: bPure ? ENodePurityOverride::Pure : ENodePurityOverride::Impure;
				Call->Modify();
				Override->GetUnderlyingProperty()->SetIntPropertyValue(Override->ContainerPtrToValuePtr<void>(Call), static_cast<int64>(Value));
				Call->ReconstructNode();
			}
		}
		return Result;
	}

	FBlueprintDslStringsResult FBlueprintDslOps::OptionalPinNames(UEdGraphNode* Node)
	{
		FBlueprintDslStringsResult Result;
		Result.bSuccess = true;
		if (const TArray<FOptionalPinFromProperty>* Records = OptionalPinRecords(Node))
		{
			Result.Values.Reserve(Records->Num());
			for (const FOptionalPinFromProperty& Record : *Records)
			{
				Result.Values.Add(Record.PropertyName.ToString());
			}
		}
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::SetOptionalPinShown(UEdGraphNode* Node, const FString& MemberName, bool bShown)
	{
		FBlueprintDslBoolResult Result;
		Result.bSuccess = true;
		TArray<FOptionalPinFromProperty>* Records = OptionalPinRecords(Node);
		if (Records == nullptr)
		{
			return Result;
		}
		// A user-defined struct's member is also named by its authored name, the one text spells.
		const UK2Node_StructOperation* StructNode = Cast<UK2Node_StructOperation>(Node);
		const UUserDefinedStruct* UserStruct = StructNode ? Cast<UUserDefinedStruct>(StructNode->StructType) : nullptr;
		for (FOptionalPinFromProperty& Record : *Records)
		{
			const FProperty* Member = UserStruct ? UserStruct->FindPropertyByName(Record.PropertyName) : nullptr;
			if (!Record.PropertyName.ToString().Equals(MemberName, ESearchCase::IgnoreCase)
				&& !(Member && FStructureEditorUtils::GetVariableFriendlyNameForProperty(UserStruct, Member).Equals(MemberName, ESearchCase::IgnoreCase)))
			{
				continue;
			}
			Result.bValue = true;
			if (static_cast<bool>(Record.bShowPin) != bShown)
			{
				Node->Modify();
				Record.bShowPin = bShown;
				Node->ReconstructNode();
				if (UBlueprint* Blueprint = Node->GetTypedOuter<UBlueprint>())
				{
					FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
				}
			}
			return Result;
		}
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::GrowNodePin(UEdGraphNode* Node)
	{
		/**
		 * Select the engine's dynamic-pin API by node class. bValue reports whether this node
		 * supports adding a pin.
		 */
		FBlueprintDslBoolResult Result;
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		Result.bSuccess = true;
		UK2Node* K2Node = Cast<UK2Node>(Node);
		if (!K2Node)
		{
			return Result;
		}
		auto MarkPinChange = [Blueprint](UK2Node* Changed)
		{
			if (Changed->NodeCausesStructuralBlueprintChange())
			{
				FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			}
			else
			{
				FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
			}
		};
		// Honor CanAddPin() before class-specific paths so none can bypass a capacity limit.
		IK2Node_AddPinInterface* AddPinNode = Cast<IK2Node_AddPinInterface>(K2Node);
		if (AddPinNode && !AddPinNode->CanAddPin())
		{
			return Result;
		}
		if (UK2Node_Switch* SwitchNode = Cast<UK2Node_Switch>(K2Node))
		{
			SwitchNode->Modify();
			SwitchNode->AddPinToSwitchNode();
			MarkPinChange(SwitchNode);
			Result.bValue = true;
			return Result;
		}
		if (UK2Node_FormatText* FormatNode = Cast<UK2Node_FormatText>(K2Node))
		{
			// A literal format names the argument pins itself; only a wired one takes added pins, as in the editor.
			if (FormatNode->CanEditArguments())
			{
				FormatNode->Modify();
				FormatNode->AddArgumentPin();
				MarkPinChange(FormatNode);
				Result.bValue = true;
			}
			return Result;
		}
		/**
		 * Class-specific APIs take precedence because some classes only partially implement
		 * IK2Node_AddPinInterface.
		 */
		if (AddPinNode)
		{
			K2Node->Modify();
			AddPinNode->AddInputPin();
			MarkPinChange(K2Node);
			Result.bValue = true;
			return Result;
		}
		/** GameplayTags multi-compare nodes do not implement IK2Node_AddPinInterface. They grow
		 *  through the details-panel NumberOfPins property, whose change handler reconstructs the
		 *  node. Their module exports no symbols, so take the same route. This
		 *  keys on the property's name; a class giving an editable NumberOfPins another meaning
		 *  would be incremented here too. */
		if (FIntProperty* NumberOfPins = FindFProperty<FIntProperty>(K2Node->GetClass(), TEXT("NumberOfPins")))
		{
			if (NumberOfPins->HasAnyPropertyFlags(CPF_Edit))
			{
				K2Node->Modify();
				NumberOfPins->SetPropertyValue_InContainer(K2Node,
					NumberOfPins->GetPropertyValue_InContainer(K2Node) + 1);
				FPropertyChangedEvent Event(NumberOfPins);
				K2Node->PostEditChangeProperty(Event);
				MarkPinChange(K2Node);
				Result.bValue = true;
			}
		}
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::AddNamedArgumentPin(UEdGraphNode* Node, const FString& PinName)
	{
		FBlueprintDslBoolResult Result;
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		Result.bSuccess = true;
		UK2Node_FormatText* FormatNode = Cast<UK2Node_FormatText>(Node);
		if (!FormatNode || !FormatNode->CanEditArguments())
		{
			return Result;
		}
		if (!UE::BlueprintReferences::CheckNameLength(PinName, Result.Error))
		{
			Result.bSuccess = false;
			return Result;
		}
		FormatNode->Modify();
		FormatNode->AddArgumentPin();
		FormatNode->SetArgumentName(FormatNode->GetArgumentCount() - 1, FName(*PinName));
		Result.bValue = true;
		return Result;
	}

	FBlueprintDslBoolResult FBlueprintDslOps::ExposeAccessorTargetPin(UEdGraphNode* Node)
	{
		FBlueprintDslBoolResult Result;
		UK2Node_Variable* VarNode = Cast<UK2Node_Variable>(Node);
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		if (!VarNode || !Blueprint)
		{
			// Only variable accessors carry a target pin that can be hidden.
			Result.bSuccess = true;
			return Result;
		}
		/** Locals and function parameters have no target pin, although their properties still report
		 * an owning class. Re-pointing either reference would invalidate its member GUID. */
		if (VarNode->VariableReference.IsLocalScope())
		{
			Result.bSuccess = true;
			return Result;
		}
		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		if (const UEdGraphPin* Existing = Schema->FindSelfPin(*VarNode, EGPD_Input))
		{
			if (!Existing->bHidden)
			{
				Result.bSuccess = true;
				Result.bValue = true;
				return Result;
			}
		}
		FProperty* Property = VarNode->GetPropertyForVariable();
		UClass* Owner = Property ? Property->GetOwnerClass() : nullptr;
		if (!Owner)
		{
			// Nothing changed; let the caller report the document's arity error.
			Result.bSuccess = true;
			return Result;
		}
		/** Member references must not retain the transient skeleton class. Use the generated class
		 * for variables owned by this Blueprint. */
		if (Owner == Blueprint->SkeletonGeneratedClass && Blueprint->GeneratedClass)
		{
			Owner = Blueprint->GeneratedClass;
		}
		VarNode->Modify();
		/** A variable node hides its target only in self context. Re-recording the property as a
		 * non-self member exposes the pin. */
		VarNode->SetFromProperty(Property, /*bSelfContext*/ false, Owner);
		VarNode->ReconstructNode();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		const UEdGraphPin* SelfPin = Schema->FindSelfPin(*VarNode, EGPD_Input);
		Result.bSuccess = true;
		Result.bValue = SelfPin != nullptr && !SelfPin->bHidden;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetNodeConfig(UEdGraphNode* Node,
		const TArray<TPair<FString, FString>>& Pairs)
	{
		FBlueprintDslOpResult Result;
		if (!Node || !HasNodeConfig(*Node, UE::BlueprintReferences::GetNodeReference(*Node)))
		{
			// Every entry write clears configuration; only naming a key requires node support.
			Result.bSuccess = Pairs.IsEmpty();
			if (!Result.bSuccess)
			{
				Result.Error = FString::Printf(
					TEXT("\"%s\" is not a configuration key; this node has no configuration."), *Pairs[0].Key);
			}
			return Result;
		}
		const UObject* Defaults = Node->GetClass()->GetDefaultObject();
		Node->Modify();
		UK2Node_FunctionEntry* FunctionEntry = Cast<UK2Node_FunctionEntry>(Node);
		const bool bWasThreadSafe = FunctionEntry && FunctionEntry->MetaData.bThreadSafe;
		bool bThreadSafe = false;
		TSet<FString> Written;
		TSet<FString> Named;
		for (const TPair<FString, FString>& Pair : Pairs)
		{
			// Two values for one key would apply silently last-wins.
			if (Named.Contains(Pair.Key.ToLower()))
			{
				Result.Error = FString::Printf(TEXT("duplicate entry keyword :%s"), *Pair.Key);
				return Result;
			}
			Named.Add(Pair.Key.ToLower());
			const bool bBoolValue = Pair.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase);
			if (FunctionEntry && Pair.Key.Equals(ThreadSafeKey, ESearchCase::IgnoreCase))
			{
				if (!bBoolValue && !Pair.Value.Equals(TEXT("false"), ESearchCase::IgnoreCase))
				{
					Result.Error = FString::Printf(TEXT(":%s takes true or false, got \"%s\"."), *Pair.Key, *Pair.Value);
					return Result;
				}
				bThreadSafe = bBoolValue;
				continue;
			}
			const FBoolProperty* Property = nullptr;
			for (const FBpNodeConfigRow& Row : GNodeConfigRows)
			{
				if (Pair.Key.Equals(Row.Key, ESearchCase::IgnoreCase))
				{
					Property = FindFProperty<FBoolProperty>(Node->GetClass(), Row.Property);
					break;
				}
			}
			if (!Property)
			{
				TArray<FString> Available;
				if (FunctionEntry)
				{
					Available.Add(ThreadSafeKey);
				}
				for (const FBpNodeConfigRow& Row : GNodeConfigRows)
				{
					if (FindFProperty<FBoolProperty>(Node->GetClass(), Row.Property))
					{
						Available.Add(Row.Key);
					}
				}
				Result.Error = FString::Printf(
					TEXT("\"%s\" is not a configuration key on this entry. Available: %s."),
					*Pair.Key, *FString::Join(Available, TEXT(", ")));
				return Result;
			}
			if (!Pair.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase)
				&& !Pair.Value.Equals(TEXT("false"), ESearchCase::IgnoreCase))
			{
				Result.Error = FString::Printf(
					TEXT(":%s takes true or false, got \"%s\"."), *Pair.Key, *Pair.Value);
				return Result;
			}
			Property->SetPropertyValue_InContainer(Node,
				Pair.Value.Equals(TEXT("true"), ESearchCase::IgnoreCase));
			Written.Add(Property->GetName());
		}
		// Unnamed keys return to the class default, so a rebuilt entry matches its text.
		for (const FBpNodeConfigRow& Row : GNodeConfigRows)
		{
			const FBoolProperty* Property = FindFProperty<FBoolProperty>(Node->GetClass(), Row.Property);
			if (Property && !Written.Contains(Property->GetName()))
			{
				Property->SetPropertyValue_InContainer(Node, Property->GetPropertyValue_InContainer(Defaults));
			}
		}
		if (FunctionEntry && bThreadSafe != bWasThreadSafe)
		{
			FunctionEntry->MetaData.bThreadSafe = bThreadSafe;
			if (UBlueprint* Blueprint = Node->GetTypedOuter<UBlueprint>())
			{
				FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
			}
		}
		Result.bSuccess = true;
		return Result;
	}

	// Signatures

	bool FBlueprintDslOps::IsSignatureEditable(UEdGraphNode* Entry)
	{
		const UK2Node_EditablePinBase* Editable = Cast<UK2Node_EditablePinBase>(Entry);
		return Editable && Editable->IsEditable();
	}

	TArray<FBlueprintDslPinInfo> FBlueprintDslOps::GetSectionItems(UEdGraphNode* Entry, EBpSignatureSection Section)
	{
		TArray<FBlueprintDslPinInfo> Items;
		UEdGraph* Graph = Entry ? Entry->GetGraph() : nullptr;
		if (!Graph)
		{
			return Items;
		}
		auto AddDataPins = [this, &Items](UEdGraphNode& Node, EEdGraphPinDirection Direction)
		{
			const FBlueprintDslNodeInfo Info = BuildNodeInfo(&Node);
			const TArray<FBlueprintDslPinInfo>& Visible = Direction == EGPD_Output ? Info.OutputPins : Info.InputPins;
			for (const UEdGraphPin* Pin : Node.Pins)
			{
				if (!Pin || Pin->ParentPin || Pin->Direction != Direction || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec
					|| Pin->PinName == FName(OutputDelegatePin))
				{
					continue;
				}
				const FString Name = Pin->PinName.ToString();
				if (const FBlueprintDslPinInfo* Live = Visible.FindByPredicate([&Name](const FBlueprintDslPinInfo& Candidate) { return Candidate.Name == Name; }))
				{
					Items.Add(*Live);
				}
				else if (!Pin->SubPins.IsEmpty())
				{
					// A split pin hides behind its members, yet the signature item is the pin itself.
					FBlueprintDslPinInfo& Item = Items.AddDefaulted_GetRef();
					Item.Name = Name;
					Item.TypeId = PinTypeDisplay(Pin);
					Item.Facts = PinFactsFor(Pin->PinType, /*bAutoCreateRefTerm*/ false);
					Item.Value = Pin->GetDefaultAsString();
					Item.bAtDefault = Item.Value.IsEmpty() || Pin->DoesDefaultValueMatchAutogenerated();
				}
			}
		};
		if (Section == EBpSignatureSection::Params)
		{
			AddDataPins(*Entry, EGPD_Output);
		}
		else if (Section == EBpSignatureSection::Returns)
		{
			TArray<UK2Node_FunctionResult*> ResultNodes;
			Graph->GetNodesOfClass(ResultNodes);
			if (!ResultNodes.IsEmpty())
			{
				AddDataPins(*ResultNodes[0], EGPD_Input);
			}
		}
		else if (const UK2Node_FunctionEntry* FunctionEntry = Cast<UK2Node_FunctionEntry>(Entry))
		{
			for (const FBPVariableDescription& Local : FunctionEntry->LocalVariables)
			{
				FBlueprintDslPinInfo& Item = Items.AddDefaulted_GetRef();
				Item.Name = Local.VarName.ToString();
				Item.TypeId = UE::BlueprintReferences::PinTypeToText(Local.VarType);
				Item.Facts = PinFactsFor(Local.VarType, /*bAutoCreateRefTerm*/ false);
				if (Item.Facts.IsScalar(EBpPinCategory::Text))
				{
					// Text reads as its source string, as a pin's does, and names the string table it comes from.
					FText Text;
					FTextStringHelper::ReadFromBuffer(*Local.DefaultValue, Text);
					Item.Value = Text.BuildSourceString();
					FName TableId;
					if (FTextInspector::GetTableIdAndKey(Text, TableId, Item.StringTableKey))
					{
						Item.StringTableId = TableId.ToString();
					}
				}
				else
				{
					Item.Value = VariableTextToPinText(Item.Facts, Local.DefaultValue);
				}
				Item.bAtDefault = Item.StringTableId.IsEmpty() && Local.DefaultValue.IsEmpty();
			}
		}
		return Items;
	}

	FString FBlueprintDslOps::SplitParentName(UEdGraphNode* Entry, EBpSignatureSection Section, const FString& Name)
	{
		UEdGraphNode* Node = Section == EBpSignatureSection::Params ? Entry : nullptr;
		if (Section == EBpSignatureSection::Returns && Entry && Entry->GetGraph())
		{
			TArray<UK2Node_FunctionResult*> ResultNodes;
			Entry->GetGraph()->GetNodesOfClass(ResultNodes);
			Node = ResultNodes.IsEmpty() ? nullptr : ResultNodes[0];
		}
		const UEdGraphPin* Pin = Node ? Node->FindPin(FName(*Name), Section == EBpSignatureSection::Params ? EGPD_Output : EGPD_Input) : nullptr;
		if (!Pin || !Pin->ParentPin)
		{
			return FString();
		}
		while (Pin->ParentPin)
		{
			Pin = Pin->ParentPin;
		}
		return Pin->PinName.ToString();
	}

	FBlueprintDslBoolResult FBlueprintDslOps::DeclareSection(UEdGraphNode* EntryNode, EBpSignatureSection Section,
		TConstArrayView<FBlueprintDslDeclaration> Declarations)
	{
		FBlueprintDslBoolResult Result;
		UK2Node_EditablePinBase* Entry = Cast<UK2Node_EditablePinBase>(EntryNode);
		UBlueprint* Blueprint = Entry ? FBlueprintEditorUtils::FindBlueprintForNode(Entry) : nullptr;
		if (!Blueprint || !Entry->GetGraph())
		{
			Result.Error = TEXT("The entry has no signature a Blueprint lets text edit.");
			return Result;
		}
		if (Section == EBpSignatureSection::Locals)
		{
			return DeclareLocals(*Blueprint, *Entry, Declarations);
		}

		const EEdGraphPinDirection Direction = Section == EBpSignatureSection::Params ? EGPD_Output : EGPD_Input;
		TArray<UK2Node_EditablePinBase*> Targets;
		if (Section == EBpSignatureSection::Params)
		{
			Targets.Add(Entry);
		}
		else
		{
			TArray<UK2Node_FunctionResult*> ResultNodes;
			Entry->GetGraph()->GetNodesOfClass(ResultNodes);
			Targets.Append(ResultNodes);
			if (Targets.IsEmpty() && !Declarations.IsEmpty())
			{
				Entry->GetGraph()->Modify();
				Targets.Add(FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry));
			}
		}

		auto FindUserPin = [Direction](UK2Node_EditablePinBase& Target, FName Name)
		{
			return Target.UserDefinedPins.FindByPredicate([Direction, Name](const TSharedPtr<FUserPinInfo>& Pin)
			{
				return Pin.IsValid() && Pin->DesiredPinDirection == Direction && Pin->PinName == Name;
			});
		};
		auto DeclarationIndex = [Declarations](const TSharedPtr<FUserPinInfo>& Pin)
		{
			return Pin.IsValid() ? Declarations.IndexOfByPredicate([&Pin](const FBlueprintDslDeclaration& Declaration)
			{
				return FName(*Declaration.Name) == Pin->PinName;
			}) : INDEX_NONE;
		};
		TSet<UK2Node_EditablePinBase*> Changed;
		for (UK2Node_EditablePinBase* Target : Targets)
		{
			if (!Target)
			{
				continue;
			}
			const TArray<TSharedPtr<FUserPinInfo>> Unlisted = Target->UserDefinedPins.FilterByPredicate(
				[Direction, &DeclarationIndex](const TSharedPtr<FUserPinInfo>& Pin)
				{
					return Pin.IsValid() && Pin->DesiredPinDirection == Direction && DeclarationIndex(Pin) == INDEX_NONE;
				});
			for (const TSharedPtr<FUserPinInfo>& Pin : Unlisted)
			{
				Target->Modify();
				Target->RemoveUserDefinedPin(Pin);
				Changed.Add(Target);
			}
			for (const FBlueprintDslDeclaration& Declaration : Declarations)
			{
				const FName Name(*Declaration.Name);
				TSharedPtr<FUserPinInfo>* Existing = FindUserPin(*Target, Name);
				const bool bRetype = Existing && Declaration.Type.IsSet() && !IsSameSpelledType((*Existing)->PinType, *Declaration.Type);
				// A retype passes the editor's check for a new pin of that type, as the details panel's type picker offers only those.
				FText Refusal;
				if ((!Existing || bRetype) && (!Declaration.Type.IsSet() || !FBlueprintEditorUtils::IsPinTypeValid(*Declaration.Type)
					|| !Target->CanCreateUserDefinedPin(*Declaration.Type, Direction, Refusal)))
				{
					Result.Error = FString::Printf(TEXT("The editor refused \"%s\": %s"), *Declaration.Name,
						!Declaration.Type.IsSet() ? TEXT("a new pin needs a type")
						: Refusal.IsEmpty() ? TEXT("its type is not a valid pin type") : *Refusal.ToString());
					return Result;
				}
				if (!Existing)
				{
					Target->Modify();
					if (!Target->CreateUserDefinedPin(Name, *Declaration.Type, Direction, /*bUseUniqueName*/ false))
					{
						Result.Error = FString::Printf(TEXT("The editor refused \"%s\"."), *Declaration.Name);
						return Result;
					}
					Changed.Add(Target);
				}
				else if (bRetype)
				{
					// As the details panel retypes: a by-reference parameter of a node that passes those as const stays const, and the old default goes.
					Target->Modify();
					FEdGraphPinType& Type = (*Existing)->PinType;
					Type = *Declaration.Type;
					if (!Type.bIsConst && Target->ShouldUseConstRefParams())
					{
						Type.bIsConst = Type.IsArray() || Type.bIsReference;
					}
					(*Existing)->PinDefaultValue.Reset();
					Changed.Add(Target);
				}
			}
			TArray<TSharedPtr<FUserPinInfo>> Ordered = Target->UserDefinedPins;
			Algo::StableSortBy(Ordered, DeclarationIndex);
			if (Ordered != Target->UserDefinedPins)
			{
				Target->Modify();
				Target->UserDefinedPins = MoveTemp(Ordered);
				Changed.Add(Target);
			}
		}

		// An animation node can bind a property to a function of an Animation Blueprint, and a binding that no longer resolves
		// is only a warning, so a changed signature would succeed and leave the binding broken. The write rolls back on this error.
		if (!Changed.IsEmpty() && Entry->IsA<UK2Node_FunctionEntry>() && Blueprint->IsA<UAnimBlueprint>())
		{
			Result.Error = TEXT("an animation node can bind a property to a function of an Animation Blueprint, so change its signature in the editor.");
			return Result;
		}

		const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
		for (UK2Node_EditablePinBase* Target : Changed)
		{
			// As the details panel's OnParamsChanged: links to removed pins go rather than linger as orphans, then callers follow.
			const bool bSavedOrphanSaving = Target->bDisableOrphanPinSaving;
			Target->bDisableOrphanPinSaving = true;
			Target->ReconstructNode();
			Target->bDisableOrphanPinSaving = bSavedOrphanSaving;
			Schema->HandleParameterDefaultValueChanged(Target);
		}
		Result.bValue = !Changed.IsEmpty();
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetDeclaredDefault(UEdGraphNode* Entry, EBpSignatureSection Section, const FString& Name,
		const FString& PinText, const FString& TableId, const FString& Key)
	{
		FBlueprintDslOpResult Result;
		if (Section == EBpSignatureSection::Locals)
		{
			UK2Node_FunctionEntry* FunctionEntry = Cast<UK2Node_FunctionEntry>(Entry);
			if (!FunctionEntry)
			{
				Result.Error = TEXT("Only a function holds local variables.");
				return Result;
			}
			return SetLocalDefault(*FunctionEntry, Name, PinText, TableId, Key);
		}
		UEdGraphPin* Pin = Section == EBpSignatureSection::Params && Entry ? Entry->FindPin(FName(*Name), EGPD_Output) : nullptr;
		if (!Pin || Pin->bHidden)
		{
			Result.Error = FString::Printf(TEXT("The entry has no parameter \"%s\" that takes a default."), *Name);
			return Result;
		}
		// The rollback snapshot covers inputs only, so the write's transaction has to record the entry's default.
		Entry->Modify();
		return TableId.IsEmpty() ? SetPinValue(MakePinRef(Pin), PinText) : SetPinStringTableText(MakePinRef(Pin), TableId, Key);
	}

	void FBlueprintDslOps::RefreshSkeleton(UEdGraph* Graph)
	{
		if (UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr)
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			/** Nodes in other Blueprints that call into this one keep the old signature, and an output that came back
			 *  stays an orphan that fails their compile, until they are rebuilt against the new skeleton. */
			UClass* GeneratedClass = Blueprint->GeneratedClass;
			TArray<UBlueprint*> Dependents;
			if (GeneratedClass)
			{
				FBlueprintEditorUtils::GetDependentBlueprints(Blueprint, Dependents);
			}
			for (UBlueprint* Dependent : Dependents)
			{
				FBlueprintEditorUtils::RefreshExternalBlueprintDependencyNodes(Dependent, GeneratedClass);
			}
		}
	}

	FBlueprintDslBoolResult FBlueprintDslOps::SetSwitchCaseNames(UEdGraphNode* Node, const TArray<FString>& CaseNames)
	{
		FBlueprintDslBoolResult Result;
		UBlueprint* Blueprint = Node ? Node->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Node is invalid.");
			return Result;
		}
		for (const FString& CaseName : CaseNames)
		{
			FString TooLong;
			if (!UE::BlueprintReferences::CheckNameLength(CaseName, TooLong))
			{
				Result.Error = FString::Printf(TEXT("The case %s Spell a shorter case."), *TooLong);
				return Result;
			}
		}
		// String and Name switches carry their case names verbatim.
		if (UK2Node_SwitchString* StringNode = Cast<UK2Node_SwitchString>(Node))
		{
			StringNode->Modify();
			StringNode->PinNames = CaseNameList(CaseNames);
			StringNode->ReconstructNode();
		}
		else if (UK2Node_SwitchName* NameNode = Cast<UK2Node_SwitchName>(Node))
		{
			NameNode->Modify();
			NameNode->PinNames = CaseNameList(CaseNames);
			NameNode->ReconstructNode();
		}
		else if (UK2Node_SwitchInteger* IntNode = Cast<UK2Node_SwitchInteger>(Node))
		{
			// No cases to number, so there is nothing to name and nothing for the caller to grow.
			if (CaseNames.IsEmpty())
			{
				Result.bSuccess = true;
				Result.bValue = true;
				return Result;
			}
			/** Integer switch pins are consecutive from StartIndex. Set the lowest case before
			 * growing the required range. */
			int32 Lowest = MAX_int32;
			int32 Highest = MIN_int32;
			for (const FString& Case : CaseNames)
			{
				int32 Value = 0;
				if (!FDefaultValueHelper::ParseInt(Case, Value))
				{
					Result.Error = FString::Printf(TEXT("Integer switch case \"%s\" is not a number."), *Case);
					return Result;
				}
				Lowest = FMath::Min(Lowest, Value);
				Highest = FMath::Max(Highest, Value);
			}
			/** Gaps are not representable because the node stores only StartIndex and a pin count.
			 * Use int64 because the span of two int32 extremes does not fit in an int32. */
			if (static_cast<int64>(Highest) - static_cast<int64>(Lowest) != CaseNames.Num() - 1)
			{
				Result.Error = FString::Printf(
					TEXT("An integer switch numbers its cases consecutively, so cases %d..%d cannot be ")
					TEXT("spelled as %d case(s). Give every value in the range a continuation."),
					Lowest, Highest, CaseNames.Num());
				return Result;
			}
			IntNode->Modify();
			// A reused node keeps its old cases, which would otherwise stay below the new ones.
			const UEdGraphPin* DefaultPin = IntNode->GetDefaultPin();
			for (int32 CasePinIndex = IntNode->Pins.Num() - 1; CasePinIndex >= 0; --CasePinIndex)
			{
				UEdGraphPin* Pin = IntNode->Pins[CasePinIndex];
				if (Pin && Pin != DefaultPin && Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
				{
					Pin->BreakAllPinLinks();
					IntNode->RemovePinFromSwitchNode(Pin);
				}
			}
			IntNode->StartIndex = Lowest;
			for (int32 Grown = 0; Grown < CaseNames.Num(); ++Grown)
			{
				IntNode->AddPinToSwitchNode();
			}
		}
		else if (!SetSwitchCaseArray(Node, CaseNames, Result.Error))
		{
			// Not a switch whose cases can be named; the caller grows anonymous pins instead.
			Result.bSuccess = Result.Error.IsEmpty();
			return Result;
		}
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		Result.bSuccess = true;
		Result.bValue = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetCreateDelegateEvent(UEdGraphNode* Node,
		const FString& FunctionName)
	{
		FBlueprintDslOpResult Result;
		UK2Node_CreateDelegate* CreateDelegate = Cast<UK2Node_CreateDelegate>(Node);
		if (!CreateDelegate)
		{
			Result.Error = FString::Printf(
				TEXT(":!event is only valid on a Create Event node (|CreateDelegate), not \"%s\"."),
				Node ? *Node->GetNodeTitle(ENodeTitleType::ListView).BuildSourceString() : TEXT("<null>"));
			return Result;
		}
		FString TooLong;
		if (!UE::BlueprintReferences::CheckNameLength(FunctionName, TooLong))
		{
			Result.Error = FString::Printf(TEXT("The :!event name %s Name an event or function of the Blueprint."), *TooLong);
			return Result;
		}
		CreateDelegate->Modify();
		CreateDelegate->SetFunction(FName(*FunctionName));
		if (UBlueprint* Blueprint = CreateDelegate->GetBlueprint())
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		}
		if (CreateDelegate->GetFunctionName().IsNone())
		{
			Result.Error = FString::Printf(
				TEXT("Could not bind event \"%s\" to the Create Event node."), *FunctionName);
			return Result;
		}
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslStringResult FBlueprintDslOps::GetCreateDelegateEventName(UEdGraphNode* Node)
	{
		FBlueprintDslStringResult Result;
		Result.bSuccess = true;
		if (const UK2Node_CreateDelegate* CreateDelegate = Cast<UK2Node_CreateDelegate>(Node))
		{
			const FName Name = CreateDelegate->GetFunctionName();
			if (!Name.IsNone())
			{
				Result.Value = Name.ToString();
			}
		}
		return Result;
	}

	// Comment-box operations

	TArray<UEdGraphNode*> FBlueprintDslOps::ListCommentBoxes(UEdGraph* Graph)
	{
		TArray<UEdGraphNode*> Result;
		if (!Graph)
		{
			return Result;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (Cast<UEdGraphNode_Comment>(Node))
			{
				Result.Add(Node);
			}
		}
		return Result;
	}

	FBlueprintDslCommentInfo FBlueprintDslOps::GetCommentInfo(UEdGraphNode* CommentBox)
	{
		FBlueprintDslCommentInfo Result;
		UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
		if (!Box)
		{
			Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
				CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
			return Result;
		}
		Result.Text = UBlueprintEditorLibrary::GetCommentText(Box);
		Result.Color = UBlueprintEditorLibrary::GetCommentColor(Box);
		Result.FontSize = Box->GetFontSize();
		Result.Position = FIntPoint(Box->NodePosX, Box->NodePosY);
		Result.Size = FIntPoint(Box->NodeWidth, Box->NodeHeight);
		for (UK2Node* Member : UBlueprintEditorLibrary::GetNodesInComment(Box))
		{
			Result.RegisteredMembers.Add(Member);
		}
		Result.bSuccess = true;
		return Result;
	}

	namespace
	{
		/**
		 * The rectangle that encloses the member rectangles with 50 pixels of padding. Estimates
		 * dimensions for nodes that have not yet been measured by a graph widget. Only K2 nodes count.
		 */
		bool CommentBoxBounds(TConstArrayView<UEdGraphNode*> Nodes, TArray<UK2Node*>& OutMembers, FIntPoint& OutPosition, FIntPoint& OutSize)
		{
			constexpr int32 Padding = 50;
			int32 MinX = TNumericLimits<int32>::Max();
			int32 MinY = TNumericLimits<int32>::Max();
			int32 MaxX = TNumericLimits<int32>::Min();
			int32 MaxY = TNumericLimits<int32>::Min();
			for (UEdGraphNode* Node : Nodes)
			{
				UK2Node* K2Node = Cast<UK2Node>(Node);
				if (!K2Node)
				{
					continue;
				}
				OutMembers.Add(K2Node);
				const int32 Width = Node->NodeWidth > 0
					? Node->NodeWidth : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeWidth(Node));
				const int32 Height = Node->NodeHeight > 0
					? Node->NodeHeight : static_cast<int32>(UEdGraphSchema_K2::EstimateNodeHeight(Node));
				MinX = FMath::Min(MinX, Node->NodePosX);
				MinY = FMath::Min(MinY, Node->NodePosY);
				MaxX = FMath::Max(MaxX, Node->NodePosX + Width);
				MaxY = FMath::Max(MaxY, Node->NodePosY + Height);
			}
			if (OutMembers.IsEmpty() || MinX > MaxX || MinY > MaxY)
			{
				return false;
			}
			OutPosition = FIntPoint(MinX - Padding, MinY - Padding);
			OutSize = FIntPoint((MaxX - MinX) + Padding * 2, (MaxY - MinY) + Padding * 2);
			return true;
		}
	}

	namespace
	{
		// A transactional comment box with Text at Position and Size, added to Graph; members are the caller's to register.
		UEdGraphNode_Comment* SpawnCommentBox(UBlueprint& Blueprint, UEdGraph& Graph, const FString& Text, const FIntPoint& Position, const FIntPoint& Size)
		{
			UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(&Graph);
			CommentNode->SetFlags(RF_Transactional);
			CommentNode->NodePosX = Position.X;
			CommentNode->NodePosY = Position.Y;
			CommentNode->NodeWidth = Size.X;
			CommentNode->NodeHeight = Size.Y;
			/**
			 * PostPlacedNewNode only syncs display properties and assigns no NodeGuid; the text is
			 * set after it, which resets NodeComment to a default.
			 */
			CommentNode->CreateNewGuid();
			CommentNode->PostPlacedNewNode();
			CommentNode->AllocateDefaultPins();
			CommentNode->NodeComment = Text;
			Graph.Modify();
			Graph.AddNode(CommentNode, /*bFromUI*/ true, /*bSelectNewNode*/ false);
			FBlueprintEditorUtils::MarkBlueprintAsModified(&Blueprint);
			return CommentNode;
		}
	}

	FBlueprintDslNodeResult FBlueprintDslOps::AddCommentBox(UEdGraph* Graph, const FString& Text,
		const TArray<UEdGraphNode*>& Nodes)
	{
		FBlueprintDslNodeResult Result;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Graph has no owning Blueprint.");
			return Result;
		}
		TArray<UK2Node*> Members;
		FIntPoint Position;
		FIntPoint Size;
		if (!CommentBoxBounds(Nodes, Members, Position, Size))
		{
			Result.Error = TEXT("A comment box needs member nodes to wrap.");
			return Result;
		}
		UEdGraphNode_Comment* CommentNode = SpawnCommentBox(*Blueprint, *Graph, Text, Position, Size);
		for (UK2Node* Member : Members)
		{
			CommentNode->AddNodeUnderComment(Member);
		}
		Result.Node = CommentNode;
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslNodeResult FBlueprintDslOps::AddFreeCommentBox(UEdGraph* Graph, const FString& Text, const FIntPoint& Position)
	{
		FBlueprintDslNodeResult Result;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Blueprint)
		{
			Result.Error = TEXT("Graph has no owning Blueprint.");
			return Result;
		}
		Result.Node = SpawnCommentBox(*Blueprint, *Graph, Text, Position, FIntPoint(FreeCommentBoxWidth, FreeCommentBoxHeight));
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::FitCommentBox(UEdGraphNode* CommentBox)
	{
		FBlueprintDslOpResult Result;
		UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
		if (!Box)
		{
			Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
				CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
			return Result;
		}
		TArray<UEdGraphNode*> Nodes;
		for (UObject* Member : Box->GetNodesUnderComment())
		{
			if (UEdGraphNode* Node = Cast<UEdGraphNode>(Member))
			{
				Nodes.Add(Node);
			}
		}
		TArray<UK2Node*> Members;
		FIntPoint Position;
		FIntPoint Size;
		if (!CommentBoxBounds(Nodes, Members, Position, Size))
		{
			Result.Error = TEXT("A comment box needs member nodes to wrap.");
			return Result;
		}
		// Keep the title clearance SetCommentFontSize gave a box whose font is larger than the creation size.
		const int32 TitleExtension = CommentTitleExtension(GetDefault<UEdGraphNode_Comment>()->GetFontSize(), Box->GetFontSize());
		Box->Modify();
		Box->NodePosX = Position.X;
		Box->NodePosY = Position.Y - TitleExtension;
		Box->NodeWidth = Size.X;
		Box->NodeHeight = Size.Y + TitleExtension;
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::RemoveCommentBox(UEdGraphNode* CommentBox)
	{
		FBlueprintDslOpResult Result;
		UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
		UEdGraph* Graph = Box ? Box->GetGraph() : nullptr;
		UBlueprint* Blueprint = Graph ? Graph->GetTypedOuter<UBlueprint>() : nullptr;
		if (!Box || !Blueprint)
		{
			Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
				CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
			return Result;
		}
		Graph->Modify();
		Graph->RemoveNode(Box);
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetCommentColor(UEdGraphNode* CommentBox, FLinearColor Color)
	{
		FBlueprintDslOpResult Result;
		UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
		if (!Box)
		{
			Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
				CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
			return Result;
		}
		UBlueprintEditorLibrary::SetCommentColor(Box, Color);
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslOpResult FBlueprintDslOps::SetCommentFontSize(UEdGraphNode* CommentBox, int32 FontSize)
	{
		FBlueprintDslOpResult Result;
		UEdGraphNode_Comment* Box = Cast<UEdGraphNode_Comment>(CommentBox);
		if (!Box)
		{
			Result.Error = FString::Printf(TEXT("Node is not a comment box: %s"),
				CommentBox ? *CommentBox->GetPathName() : TEXT("<null>"));
			return Result;
		}
		Box->Modify();
		/**
		 * Growing the font extends the rect top to keep members out from under the title. Boxes are
		 * created at the default size and sized once, so the extension never compounds.
		 */
		const int32 Extra = CommentTitleExtension(Box->GetFontSize(), FontSize);
		Box->NodePosY -= Extra;
		Box->NodeHeight += Extra;
		Box->FontSize = FontSize;
		Result.bSuccess = true;
		return Result;
	}

	FBlueprintDslNodeInfo FBlueprintDslOps::GetNodeInfo(UEdGraphNode* Node)
	{
		const TArray<FBlueprintDslNodeInfo> Results = GetNodeInfos({ Node });
		return Results.Num() == 1 ? Results[0] : FBlueprintDslNodeInfo();
	}
}
