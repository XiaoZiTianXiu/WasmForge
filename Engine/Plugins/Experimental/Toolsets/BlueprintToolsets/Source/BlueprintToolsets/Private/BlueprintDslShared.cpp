// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslShared.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "BlueprintTypePromotion.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "GraphDsl/DslAtomClassify.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/StringOutputDevice.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslNumberText.h"
#include "GraphDsl/DslOperatorTokens.h"
#include "GraphDsl/GraphDslSchemaForms.h"
#include "GraphDsl/DslValueForms.h"
#include "K2Node_AddComponent.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_InputKey.h"
#include "K2Node_Knot.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MakeMap.h"
#include "K2Node_MakeSet.h"
#include "K2Node_MultiGate.h"
#include "K2Node_Self.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_SwitchName.h"
#include "K2Node_SwitchString.h"
#include "K2Node_Timeline.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetTextLibrary.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		bool IsAsciiSpace(TCHAR C)
		{
			return C == TEXT(' ') || C == TEXT('\t') || C == TEXT('\n') || C == TEXT('\r')
				|| C == TEXT('\v') || C == TEXT('\f');
		}

		bool IsAsciiDigit(TCHAR C)
		{
			return C >= TEXT('0') && C <= TEXT('9');
		}

		const TCHAR* const LocTableHead = TEXT("loctable");
	}

	bool HasK2PinTextFormat(const UScriptStruct& Struct)
	{
		return &Struct == TBaseStructure<FVector>::Get() || &Struct == TVariantStructure<FVector3f>::Get()
			|| &Struct == TBaseStructure<FRotator>::Get() || &Struct == TBaseStructure<FTransform>::Get()
			|| &Struct == TBaseStructure<FLinearColor>::Get();
	}

	namespace
	{
		// The two directions of the formats HasK2PinTextFormat names; everything else is export text.
		bool PinTextToStruct(const UScriptStruct& Struct, const FString& Text, void* Memory)
		{
			if (&Struct == TBaseStructure<FVector>::Get())
			{
				return FDefaultValueHelper::ParseVector(Text, *static_cast<FVector*>(Memory));
			}
			if (&Struct == TVariantStructure<FVector3f>::Get())
			{
				return FDefaultValueHelper::ParseVector(Text, *static_cast<FVector3f*>(Memory));
			}
			if (&Struct == TBaseStructure<FRotator>::Get())
			{
				return FDefaultValueHelper::ParseRotator(Text, *static_cast<FRotator*>(Memory));
			}
			if (&Struct == TBaseStructure<FTransform>::Get())
			{
				return static_cast<FTransform*>(Memory)->InitFromString(Text);
			}
			if (&Struct == TBaseStructure<FLinearColor>::Get())
			{
				return static_cast<FLinearColor*>(Memory)->InitFromString(Text);
			}
			FStringOutputDevice Errors;
			return Struct.ImportText(*Text, Memory, nullptr, PPF_None, &Errors, Struct.GetName()) != nullptr
				&& Errors.IsEmpty();
		}

		FString StructToPinText(const UScriptStruct& Struct, const void* Memory)
		{
			auto Triple = [](double A, double B, double C)
			{
				return FString::Printf(TEXT("%s,%s,%s"), *CanonicalDoubleText(A), *CanonicalDoubleText(B), *CanonicalDoubleText(C));
			};
			if (&Struct == TBaseStructure<FVector>::Get())
			{
				const FVector& V = *static_cast<const FVector*>(Memory);
				return Triple(V.X, V.Y, V.Z);
			}
			if (&Struct == TVariantStructure<FVector3f>::Get())
			{
				const FVector3f& V = *static_cast<const FVector3f*>(Memory);
				return Triple(V.X, V.Y, V.Z);
			}
			if (&Struct == TBaseStructure<FRotator>::Get())
			{
				const FRotator& R = *static_cast<const FRotator*>(Memory);
				return Triple(R.Pitch, R.Yaw, R.Roll);
			}
			// The engine's ToString prints six decimals; these spell its layout at full precision, which InitFromString reads.
			if (&Struct == TBaseStructure<FTransform>::Get())
			{
				const FTransform& Transform = *static_cast<const FTransform*>(Memory);
				const FVector Location = Transform.GetTranslation();
				const FRotator Rotation = Transform.Rotator();
				const FVector Scale = Transform.GetScale3D();
				return FString::Printf(TEXT("%s|%s|%s"), *Triple(Location.X, Location.Y, Location.Z),
					*Triple(Rotation.Pitch, Rotation.Yaw, Rotation.Roll), *Triple(Scale.X, Scale.Y, Scale.Z));
			}
			if (&Struct == TBaseStructure<FLinearColor>::Get())
			{
				const FLinearColor& Color = *static_cast<const FLinearColor*>(Memory);
				// The channels are floats, spelled as the shortest text that reads back as the same float.
				return FString::Printf(TEXT("(R=%s,G=%s,B=%s,A=%s)"), *CanonicalFloatText(Color.R), *CanonicalFloatText(Color.G),
					*CanonicalFloatText(Color.B), *CanonicalFloatText(Color.A));
			}
			/** Exported against itself every field is written, as FBlueprintEditorUtils::PropertyValueToString does. Against
			 *  null a field holding zero is left out, and importing into constructed memory then restores the
			 *  constructor's value in its place. */
			FString Text;
			Struct.ExportText(Text, Memory, Memory, nullptr, PPF_None, nullptr);
			return Text;
		}
	}

	FDslForm PinDefaultForm(const FString& Value, const FString& TypeId, const FBpPinFacts& Facts, FString* OutError)
	{
		if (Facts.Struct && !Facts.IsContainer() && !Value.IsEmpty())
		{
			Props::FStructScratch Scratch(*Facts.Struct);
			FDslForm Form;
			if (!PinTextToStruct(*Facts.Struct, Value, Scratch.Get())
				|| Props::ReadStructValue(Facts.Struct, Scratch.Get(), Form) != Props::EReadResult::Value)
			{
				if (OutError)
				{
					*OutError = FString::Printf(TEXT("stored default \"%s\" is not a readable %s value"),
						*Value, *Facts.Struct->GetName());
				}
				return FDslForm::MakeSymbol(TEXT("_"));
			}
			return Form;
		}
		switch (Facts.Category)
		{
		case EBpPinCategory::Bool:
			return FDslForm::MakeBool(Names::EqualsNoCase(Value, TEXT("true")));
		case EBpPinCategory::String:
		case EBpPinCategory::Name:
		case EBpPinCategory::Text:
			return FDslForm::MakeString(Value);
		default:
			break;
		}
		/** A number spells in its pin's form, whatever text the engine stored: a real pin's default
		 *  is a Float, so "360" and an empty default read 360.0 and 0.0, and the write knows the
		 *  pin's width from the literal alone. An unset reference is null. */
		const bool bReal = Facts.Category == EBpPinCategory::Real;
		if (Value.IsEmpty())
		{
			return IsReferencePin(Facts) ? FDslForm::MakeSymbol(TEXT("null")) : bReal ? FDslForm::MakeFloat(0.0) : FDslForm::MakeInt(0);
		}
		// Use the parser's atom grammar so invalid bare numbers remain quoted strings.
		int64 Int = 0;
		double Float = 0.0;
		if (Atoms::ClassifyInt(Value, Int))
		{
			return bReal ? FDslForm::MakeFloat(static_cast<double>(Int)) : FDslForm::MakeInt(Int);
		}
		if (Atoms::ClassifyFloat(Value, Float))
		{
			return FDslForm::MakeFloat(Float);
		}
		return FDslForm::MakeString(Value);
	}

	FDslForm InvertExpr(const FDslForm& Expr)
	{
		if (Expr.Kind == EDslFormKind::List && Expr.Items.Num() == 2
			&& IsSymbolNamed(Expr.Items[0], TEXT("not")))
		{
			return Expr.Items[1];
		}
		return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("not")), Expr });
	}

	FDslForm IncrementExpr(const FDslForm& Expr)
	{
		// Avoid overflowing while folding a literal increment.
		if (Expr.Kind == EDslFormKind::Int && Expr.IntValue < MAX_int64)
		{
			return FDslForm::MakeInt(Expr.IntValue + 1);
		}
		return FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("+")), Expr, FDslForm::MakeInt(1) });
	}

	FString SanitizePinName(const FString& Name, const TCHAR* Default)
	{
		// Non-ASCII UTF-16 code units become underscores.
		FString Result;
		Result.Reserve(Name.Len());
		for (const TCHAR C : Name)
		{
			const bool bAlnum = (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z')) || IsAsciiDigit(C);
			Result.AppendChar(bAlnum ? C : TEXT('_'));
		}
		int32 Begin = 0;
		int32 End = Result.Len();
		while (Begin < End && Result[Begin] == TEXT('_'))
		{
			++Begin;
		}
		while (End > Begin && Result[End - 1] == TEXT('_'))
		{
			--End;
		}
		Result = Result.Mid(Begin, End - Begin).ToLower();
		return Result.IsEmpty() ? FString(Default) : Result;
	}

	namespace
	{
		// The reference the library spells for a function of owner, so the tables below never re-spell an authored name.
		FString FunctionReference(const UClass& Owner, FName Function)
		{
			const UFunction* Found = Owner.FindFunctionByName(Function);
			return Found ? UE::BlueprintReferences::GetMemberReference(*Found, nullptr) : FString();
		}

		FString MathFunctionReference(FName Function)
		{
			return FunctionReference(*UKismetMathLibrary::StaticClass(), Function);
		}
	}

	FString NotBooleanType()
	{
		return MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Not_PreBool));
	}

	TConstArrayView<FBpBinOpDesc> BinOpDescs()
	{
		/** Operator tokens and order come from the core table; this module maps only the binary
		 * tokens to Kismet node types. Unary `not` lowers separately. */
		static const TArray<FBpBinOpDesc> Descs = []
		{
			/** PromotionOp is the engine's type-promotion name. Boolean operators have fixed types
			 * and leave it empty. Modulo has no promotable node either: its overloads share the
			 * token, the first row is the generic type id, and BinOpTypeId picks a row from the
			 * operand categories. */
			static const FBpBinOpDesc Rows[] = {
				{ TEXT("+"), TEXT("Utilities|Operators|Add"), TEXT("Add") },
				{ TEXT("-"), TEXT("Utilities|Operators|Subtract"), TEXT("Subtract") },
				{ TEXT("*"), TEXT("Utilities|Operators|Multiply"), TEXT("Multiply") },
				{ TEXT("/"), TEXT("Utilities|Operators|Divide"), TEXT("Divide") },
				{ TEXT("mod"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Percent_IntInt)), TEXT(""), EBpPinCategory::Int },
				{ TEXT("mod"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Percent_Int64Int64)), TEXT(""), EBpPinCategory::Int64 },
				{ TEXT("mod"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Percent_ByteByte)), TEXT(""), EBpPinCategory::Byte },
				{ TEXT("mod"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Percent_FloatFloat)), TEXT(""), EBpPinCategory::Real },
				{ TEXT("xor"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanXOR)) },
				{ TEXT("=="), TEXT("Utilities|Operators|Equal(==)"), TEXT("EqualEqual") },
				{ TEXT("!="), TEXT("Utilities|Operators|NotEqual(!=)"), TEXT("NotEqual") },
				{ TEXT("<"), TEXT("Utilities|Operators|Less(<)"), TEXT("Less") },
				{ TEXT("<="), TEXT("Utilities|Operators|LessEqual(<=)"), TEXT("LessEqual") },
				{ TEXT(">"), TEXT("Utilities|Operators|Greater(>)"), TEXT("Greater") },
				{ TEXT(">="), TEXT("Utilities|Operators|GreaterEqual(>=)"), TEXT("GreaterEqual") },
				{ TEXT("and"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanAND)) },
				{ TEXT("or"), MathFunctionReference(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanOR)) },
			};
			TArray<FBpBinOpDesc> Result;
			for (const FDslOperatorToken& Op : GetOperatorTokenTable())
			{
				if (!Op.IsBinary())
				{
					continue;
				}
				const int32 Before = Result.Num();
				for (const FBpBinOpDesc& Row : Rows)
				{
					if (FCString::Strcmp(Row.Op, Op.Token) == 0)
					{
						Result.Add(Row);
					}
				}
				checkf(Result.Num() > Before, TEXT("core operator token '%s' has no Kismet mapping"), Op.Token);
			}
			return Result;
		}();
		return Descs;
	}

	TConstArrayView<FBpComponentAttrDesc> ComponentAttrDescs()
	{
		// Order is the documented attribute order; every component lookup derives from this.
		static const FBpComponentAttrDesc Descs[] = {
			{ TEXT("x"), TEXT("KismetMathLibrary.BreakVector"), TEXT("X") },
			{ TEXT("y"), TEXT("KismetMathLibrary.BreakVector"), TEXT("Y") },
			{ TEXT("z"), TEXT("KismetMathLibrary.BreakVector"), TEXT("Z") },
			{ TEXT("pitch"), TEXT("KismetMathLibrary.BreakRotator"), TEXT("Pitch") },
			{ TEXT("yaw"), TEXT("KismetMathLibrary.BreakRotator"), TEXT("Yaw") },
			{ TEXT("roll"), TEXT("KismetMathLibrary.BreakRotator"), TEXT("Roll") },
			{ TEXT("location"), TEXT("KismetMathLibrary.BreakTransform"), TEXT("Location") },
			{ TEXT("rotation"), TEXT("KismetMathLibrary.BreakTransform"), TEXT("Rotation") },
			{ TEXT("scale"), TEXT("KismetMathLibrary.BreakTransform"), TEXT("Scale") },
		};
		return Descs;
	}

	namespace
	{
		// FDslName preserves case-sensitive table lookup.
		using UE::GraphDsl::FDslName;

		// Generic operator node type id -> DSL operator token.
		const TMap<FDslName, FString>& TypeIdToOpTable()
		{
			static const TMap<FDslName, FString> Table = []
			{
				TMap<FDslName, FString> Map;
				for (const FBpBinOpDesc& Desc : BinOpDescs())
				{
					Map.Add(FDslName(*Desc.GenericTypeId), Desc.Op);
				}
				return Map;
			}();
			return Table;
		}

	}


	const FString* FindOpForTypeId(const FString& TypeId)
	{
		return TypeIdToOpTable().Find(FDslName(TypeId));
	}

	const FString* GenericTypeIdForOp(const FString& Op)
	{
		static const TMap<FDslName, FString> Table = []
		{
			TMap<FDslName, FString> Map;
			for (const FBpBinOpDesc& Desc : BinOpDescs())
			{
				// The first row of a token is its generic type id.
				Map.FindOrAdd(FDslName(Desc.Op), Desc.GenericTypeId);
			}
			return Map;
		}();
		return Table.Find(FDslName(Op));
	}

	bool IsComparisonOp(const FString& Op)
	{
		for (const FBpBinOpDesc& Desc : BinOpDescs())
		{
			if (Op.Equals(Desc.Op, ESearchCase::CaseSensitive))
			{
				return FTypePromotion::IsComparisonOpName(FName(Desc.PromotionOp));
			}
		}
		return false;
	}

	FString BinOpTypeId(const FString& Op, TConstArrayView<EBpPinCategory> Operands)
	{
		/** Overloads follow numeric promotion: a real operand wins, then int64, then byte unless
		 *  an int is present. An operand still wildcard counts as real, since a float modulo of
		 *  ints is exact while an int modulo of reals truncates. */
		auto Either = [Operands](EBpPinCategory Want) { return Operands.Contains(Want); };
		const EBpPinCategory Want = Either(EBpPinCategory::Real) || Either(EBpPinCategory::Wildcard) ? EBpPinCategory::Real
			: Either(EBpPinCategory::Int64) ? EBpPinCategory::Int64
			: Either(EBpPinCategory::Byte) && !Either(EBpPinCategory::Int) ? EBpPinCategory::Byte
			: EBpPinCategory::Int;
		const FBpBinOpDesc* Generic = nullptr;
		for (const FBpBinOpDesc& Desc : BinOpDescs())
		{
			if (!Op.Equals(Desc.Op, ESearchCase::CaseSensitive))
			{
				continue;
			}
			if (Desc.Overload == Want)
			{
				return Desc.GenericTypeId;
			}
			Generic = Generic ? Generic : &Desc;
		}
		return Generic ? Generic->GenericTypeId : FString();
	}

	namespace
	{
		struct FBpCaseInsensitiveEquality
		{
			const TCHAR* Op;
			EBpPinCategory Category;
			const UClass* Owner;
			FName Function;
		};

		// Exact comparisons such as EqualEqual_StrStr are deliberately absent: they stay plain calls.
		TConstArrayView<FBpCaseInsensitiveEquality> CaseInsensitiveEqualities()
		{
			static const FBpCaseInsensitiveEquality Rows[] = {
				{ TEXT("=="), EBpPinCategory::String, UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, EqualEqual_StriStri) },
				{ TEXT("!="), EBpPinCategory::String, UKismetStringLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetStringLibrary, NotEqual_StriStri) },
				{ TEXT("=="), EBpPinCategory::Text, UKismetTextLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, EqualEqual_IgnoreCase_TextText) },
				{ TEXT("!="), EBpPinCategory::Text, UKismetTextLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetTextLibrary, NotEqual_IgnoreCase_TextText) },
			};
			return Rows;
		}
	}

	FString CaseInsensitiveEqualityTypeId(const FString& Op, EBpPinCategory Category)
	{
		for (const FBpCaseInsensitiveEquality& Row : CaseInsensitiveEqualities())
		{
			if (Row.Category == Category && Op.Equals(Row.Op, ESearchCase::CaseSensitive))
			{
				return FunctionReference(*Row.Owner, Row.Function);
			}
		}
		return FString();
	}

	const TCHAR* CaseInsensitiveEqualityOp(const UFunction& Function)
	{
		for (const FBpCaseInsensitiveEquality& Row : CaseInsensitiveEqualities())
		{
			if (Function.GetFName() == Row.Function && Function.GetOwnerClass() == Row.Owner)
			{
				return Row.Op;
			}
		}
		return nullptr;
	}

	bool IsSubtractTypeId(const FString& TypeId)
	{
		const FString* Op = FindOpForTypeId(TypeId);
		return Op && Op->Equals(TEXT("-"), ESearchCase::CaseSensitive);
	}

	bool IsMakeLiteralType(const FString& TypeId)
	{
		// The double-precision literal is the one the editor shows as Make Literal Float.
		static const TSet<FString> Set = {
			FunctionReference(*UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, MakeLiteralBool)),
			FunctionReference(*UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, MakeLiteralInt)),
			FunctionReference(*UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, MakeLiteralDouble)),
			FunctionReference(*UKismetSystemLibrary::StaticClass(), GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, MakeLiteralString)),
		};
		return Set.Contains(TypeId);
	}

	FString ReturnNodeType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_FunctionResult::StaticClass());
	}

	FString RerouteNodeType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_Knot::StaticClass());
	}

	FString BranchType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_IfThenElse::StaticClass());
	}

	FString SequenceType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_ExecutionSequence::StaticClass());
	}

	FString MultiGateType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_MultiGate::StaticClass());
	}

	FString MakeArrayType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_MakeArray::StaticClass());
	}

	FString CreateDelegateType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_CreateDelegate::StaticClass());
	}

	FString SelfRefType()
	{
		return UE::BlueprintReferences::GetNodeToken(*UK2Node_Self::StaticClass());
	}

	namespace
	{
		// A standard macro's reference: the library asset, then the macro graph's name.
		FString StandardMacroReference(const TCHAR* MacroName)
		{
			return FString(UE::BlueprintGraph::StandardMacrosLibraryPath) + UE::BlueprintReferences::MemberSeparator + MacroName;
		}
	}

	FString ForLoopType()
	{
		return StandardMacroReference(TEXT("ForLoop"));
	}

	FString ForEachLoopType()
	{
		return StandardMacroReference(TEXT("ForEachLoop"));
	}

	FString WhileLoopType()
	{
		return StandardMacroReference(TEXT("WhileLoop"));
	}

	FString ForLoopBreakType()
	{
		return StandardMacroReference(TEXT("ForLoopWithBreak"));
	}

	FString ForEachBreakType()
	{
		return StandardMacroReference(TEXT("ForEachLoopWithBreak"));
	}

	namespace
	{
		// The switches whose case pins carry no type object read as these words instead of a switch type.
		struct FSwitchAlias
		{
			const TCHAR* Alias;
			UClass* (*NodeClass)();
		};
		const FSwitchAlias GSwitchAliases[] =
		{
			{ TEXT("int"), &UK2Node_SwitchInteger::StaticClass },
			{ TEXT("string"), &UK2Node_SwitchString::StaticClass },
			{ TEXT("name"), &UK2Node_SwitchName::StaticClass },
		};
	}

	FString FindSwitchAlias(const FString& TypeId)
	{
		for (const FSwitchAlias& Row : GSwitchAliases)
		{
			if (TypeId.Equals(UE::BlueprintReferences::GetNodeToken(*Row.NodeClass()), ESearchCase::CaseSensitive))
			{
				return Row.Alias;
			}
		}
		return FString();
	}

	FString SwitchTypeIdForAlias(const FString& Alias)
	{
		for (const FSwitchAlias& Row : GSwitchAliases)
		{
			if (Alias.Equals(Row.Alias, ESearchCase::CaseSensitive))
			{
				return UE::BlueprintReferences::GetNodeToken(*Row.NodeClass());
			}
		}
		return FString();
	}

	TArray<FString> FixedNodeTypeIds()
	{
		TArray<FString> Tokens = { ReturnNodeType(), RerouteNodeType(), BranchType(), SequenceType(), MultiGateType(),
			MakeArrayType(), UE::BlueprintReferences::GetNodeToken(*UK2Node_MakeSet::StaticClass()),
			UE::BlueprintReferences::GetNodeToken(*UK2Node_MakeMap::StaticClass()), CreateDelegateType(), SelfRefType() };
		for (const FSwitchAlias& Row : GSwitchAliases)
		{
			Tokens.Add(UE::BlueprintReferences::GetNodeToken(*Row.NodeClass()));
		}
		return Tokens;
	}

	bool IsNodeToken(const FBlueprintDslNodeInfo& Info, const FString& Id)
	{
		return Info.Node && Id.Equals(UE::BlueprintReferences::GetNodeToken(*Info.Node->GetClass()), ESearchCase::CaseSensitive);
	}

	bool NodeClassIs(const FString& NodeClass, const UClass& Class)
	{
		return NodeClass.Equals(Class.GetName(), ESearchCase::CaseSensitive);
	}

	bool NodeIsFixedKind(const FBlueprintDslNodeInfo& Info, const UClass& NodeClass)
	{
		return NodeClassIs(Info.NodeClass, NodeClass);
	}

	const FString* FindComponentAttr(const FString& TypeId, const FString& PinName)
	{
		using FCompKey = TPair<FDslName, FDslName>;
		static const TMap<FCompKey, FString> Table = []
		{
			TMap<FCompKey, FString> Map;
			for (const FBpComponentAttrDesc& Desc : ComponentAttrDescs())
			{
				Map.Add(FCompKey(FDslName(Desc.BreakTypeId), FDslName(Desc.PinName)), Desc.Attr);
			}
			return Map;
		}();
		return Table.Find(FCompKey(FDslName(TypeId), FDslName(PinName)));
	}

	bool IsComponentAttrName(const FString& Name)
	{
		// These dotted names are reserved for component access and cannot select call outputs.
		static const TSet<FDslName> Attrs = []
		{
			TSet<FDslName> Set;
			for (const FBpComponentAttrDesc& Desc : ComponentAttrDescs())
			{
				Set.Add(FDslName(Desc.Attr));
			}
			return Set;
		}();
		return Attrs.Contains(FDslName(Name));
	}

	bool IsExecPin(const FBlueprintDslPinInfo& Pin)
	{
		return Pin.TypeId.Equals(ExecType, ESearchCase::CaseSensitive);
	}

	bool NumericPathLess(const FString& A, const FString& B)
	{
		int32 IndexA = 0;
		int32 IndexB = 0;
		while (IndexA < A.Len() && IndexB < B.Len())
		{
			if (FChar::IsDigit(A[IndexA]) && FChar::IsDigit(B[IndexB]))
			{
				int32 EndA = IndexA;
				while (EndA < A.Len() && FChar::IsDigit(A[EndA])) { ++EndA; }
				int32 EndB = IndexB;
				while (EndB < B.Len() && FChar::IsDigit(B[EndB])) { ++EndB; }
				int32 SignificantA = IndexA;
				while (SignificantA < EndA - 1 && A[SignificantA] == TEXT('0')) { ++SignificantA; }
				int32 SignificantB = IndexB;
				while (SignificantB < EndB - 1 && B[SignificantB] == TEXT('0')) { ++SignificantB; }
				// More significant digits = larger value; equal counts compare digit by digit.
				if (EndA - SignificantA != EndB - SignificantB)
				{
					return EndA - SignificantA < EndB - SignificantB;
				}
				for (int32 Offset = 0; Offset < EndA - SignificantA; ++Offset)
				{
					if (A[SignificantA + Offset] != B[SignificantB + Offset])
					{
						return A[SignificantA + Offset] < B[SignificantB + Offset];
					}
				}
				// Equal values: fewer leading zeros first.
				if (EndA - IndexA != EndB - IndexB)
				{
					return EndA - IndexA < EndB - IndexB;
				}
				IndexA = EndA;
				IndexB = EndB;
				continue;
			}
			if (A[IndexA] != B[IndexB])
			{
				return A[IndexA] < B[IndexB];
			}
			++IndexA;
			++IndexB;
		}
		return A.Len() - IndexA < B.Len() - IndexB;
	}

	FString NodeSchemaText(const FBlueprintDslNodeInfo& Info)
	{
		auto RenderPins = [](const TArray<FBlueprintDslPinInfo>& Pins)
		{
			TArray<FDslForm> Decls;
			Decls.Reserve(Pins.Num());
			for (const FBlueprintDslPinInfo& Pin : Pins)
			{
				Decls.Add(Schema::MakeDecl(Pin.KeywordSpelling(), Pin.TypeId));
			}
			return Decls;
		};
		// Blueprint node schemas are fully described by their live pins.
		return Schema::MakeNodeSchema(Info.TypeId,
			RenderPins(Info.InputPins), RenderPins(Info.OutputPins), {}, {}).SchemaDslText;
	}

	TArray<const FBlueprintDslPinInfo*> DataIns(const FBlueprintDslNodeInfo& Info)
	{
		TArray<const FBlueprintDslPinInfo*> Result;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (!IsExecPin(Pin))
			{
				Result.Add(&Pin);
			}
		}
		return Result;
	}

	TArray<const FBlueprintDslPinInfo*> DataOuts(const FBlueprintDslNodeInfo& Info)
	{
		TArray<const FBlueprintDslPinInfo*> Result;
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (!IsExecPin(Pin) && !Pin.Name.Equals(OutputDelegatePin, ESearchCase::CaseSensitive))
			{
				Result.Add(&Pin);
			}
		}
		return Result;
	}

	bool IsImplicitSelf(const FBlueprintDslPinInfo& Pin)
	{
		return Names::EqualsNoCase(Pin.Name, TEXT("self")) && Pin.ConnectedPins.IsEmpty() && Pin.Value.IsEmpty();
	}

	FString SelectCaseKey(const FString& OptionPinName, int32 OptionIndex, bool bBoolIndex)
	{
		if (bBoolIndex)
		{
			return OptionIndex == 0 ? TEXT("false") : TEXT("true");
		}
		FString Key = OptionPinName;
		Key.RemoveFromStart(TEXT("Option "), ESearchCase::CaseSensitive);
		return Key;
	}

	const FBlueprintDslPinInfo* SplitSelectPins(const TArray<const FBlueprintDslPinInfo*>& Ins, TArray<const FBlueprintDslPinInfo*>& OutValuePins)
	{
		const FBlueprintDslPinInfo* IndexPin = nullptr;
		OutValuePins.Reset();
		for (const FBlueprintDslPinInfo* Pin : Ins)
		{
			if (Pin->Name.Equals(TEXT("Index"), ESearchCase::CaseSensitive))
			{
				IndexPin = Pin;
			}
			else
			{
				OutValuePins.Add(Pin);
			}
		}
		return IndexPin;
	}

	bool IsEntryNode(const FBlueprintDslNodeInfo& Info)
	{
		if (NodeIsFixedKind(Info, *UK2Node_FunctionResult::StaticClass()))
		{
			return false;
		}
		bool bHasExecOut = false;
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			bHasExecOut |= IsExecPin(Pin);
		}
		bool bHasExecIn = false;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			bHasExecIn |= IsExecPin(Pin);
		}
		return bHasExecOut && !bHasExecIn;
	}

	void SplitTypeId(const FString& TypeId, UE::BlueprintReferences::EReferenceVerb& OutVerb, FString& OutBody)
	{
		FString Ignored;
		if (!UE::BlueprintReferences::ParseReference(TypeId, OutVerb, OutBody, Ignored))
		{
			OutVerb = UE::BlueprintReferences::EReferenceVerb::None;
			OutBody = TypeId;
		}
	}

	bool IsSelectTypeId(const FString& TypeId)
	{
		UE::BlueprintReferences::EReferenceVerb Verb;
		FString Body;
		SplitTypeId(TypeId, Verb, Body);
		return Verb == UE::BlueprintReferences::EReferenceVerb::Select;
	}

	bool IsEntryTypeId(const FString& TypeId)
	{
		UE::BlueprintReferences::EReferenceVerb Verb;
		FString Body;
		SplitTypeId(TypeId, Verb, Body);
		return Verb == UE::BlueprintReferences::EReferenceVerb::Entry;
	}

	bool IsFunctionEntryInfo(const FBlueprintDslNodeInfo& Info)
	{
		return Info.NodeClass.Equals(UK2Node_FunctionEntry::StaticClass()->GetName(), ESearchCase::CaseSensitive);
	}

	bool SplitSignatureEntry(const FString& TypeId, FString& OutSpelling, FString& OutName)
	{
		UE::BlueprintReferences::EReferenceVerb Verb;
		FString Identity;
		SplitTypeId(TypeId, Verb, Identity);
		if (Verb != UE::BlueprintReferences::EReferenceVerb::Entry
			|| !Identity.StartsWith(UE::BlueprintReferences::SignatureEventPrefix, ESearchCase::CaseSensitive))
		{
			return false;
		}
		const FString Rest = Identity.Mid(FCString::Strlen(UE::BlueprintReferences::SignatureEventPrefix));
		int32 BarIndex = INDEX_NONE;
		// The first '|' divides the borrowed reference from the name; a reference that itself holds one would split wrongly.
		if (!Rest.FindChar(UE::BlueprintReferences::PartSeparatorChar, BarIndex))
		{
			return false;
		}
		OutSpelling = Rest.Left(BarIndex);
		OutName = Rest.Mid(BarIndex + 1);
		return !OutSpelling.IsEmpty() && !OutName.IsEmpty();
	}

	FString EntryLabelFor(const FBlueprintDslNodeInfo& Info)
	{
		using UE::BlueprintReferences::EReferenceVerb;
		// A macro's or collapsed graph's entry tunnel is named by its graph.
		if (IsTunnelEntryInfo(Info) && Info.Node && Info.Node->GetGraph())
		{
			return Info.Node->GetGraph()->GetName();
		}
		FString SignatureSpelling, SignatureName;
		if (SplitSignatureEntry(Info.TypeId, SignatureSpelling, SignatureName))
		{
			// The event's own name is the label; duplicate-label checks key on it.
			return SignatureName;
		}
		EReferenceVerb Verb;
		FString Identity;
		SplitTypeId(Info.TypeId, Verb, Identity);
		if (Verb == EReferenceVerb::Entry)
		{
			if (Identity.StartsWith(UE::BlueprintReferences::CustomEventPrefix, ESearchCase::CaseSensitive))
			{
				const FString Name = Identity.Mid(FCString::Strlen(UE::BlueprintReferences::CustomEventPrefix));
				return NeedsCustomEventMarker(Name) ? Identity : Name;
			}
			FString Owner, Member, Ignored;
			if (IsFunctionEntryInfo(Info) && UE::BlueprintReferences::SplitMemberReference(Identity, Owner, Member, Ignored))
			{
				return Member;
			}
			return Identity;
		}
		// An entry the library cannot name reads as its title behind the unresolved marker.
		int32 BarIndex = INDEX_NONE;
		if (Info.TypeId.FindLastChar(UE::BlueprintReferences::PartSeparatorChar, BarIndex))
		{
			return Info.TypeId.Mid(BarIndex + 1);
		}
		return Info.TypeId;
	}

	bool NeedsCustomEventMarker(const FString& Name)
	{
		return UE::BlueprintReferences::IsAmbiguousCustomEventName(Name);
	}

	FString CustomEventFuncNameForLabel(const FString& Label)
	{
		return Label.StartsWith(UE::BlueprintReferences::CustomEventPrefix, ESearchCase::CaseSensitive)
			? Label.Mid(FCString::Strlen(UE::BlueprintReferences::CustomEventPrefix))
			: Label;
	}

	FString EntryIdentityForLabel(const FString& Label, const FString& SignatureSpelling)
	{
		if (!SignatureSpelling.IsEmpty())
		{
			return FString(UE::BlueprintReferences::SignatureEventPrefix) + SignatureSpelling + UE::BlueprintReferences::PartSeparator + Label;
		}
		// A custom event's bare name and a marked one both name the event; any other label already is an identity.
		if (Label.StartsWith(UE::BlueprintReferences::CustomEventPrefix, ESearchCase::CaseSensitive) || NeedsCustomEventMarker(Label))
		{
			return Label;
		}
		return FString(UE::BlueprintReferences::CustomEventPrefix) + Label;
	}

	bool IsRepeatableEntryLabel(const FString& Label)
	{
		/** The family prefix is canonical, as entry creation reads it; only the label after it folds case, like the duplicate checks.
		 *  The editor places any number of events for one widget animation action or one key, and binds each of them. */
		return Label.StartsWith(UE::BlueprintReferences::WidgetAnimationEventPrefix, ESearchCase::CaseSensitive)
			|| Label.StartsWith(GetDefault<UK2Node_InputKey>()->GetReferenceFamily(), ESearchCase::CaseSensitive);
	}

	namespace
	{
		// The member-op kind each wrapping verb stands for; verbs that head their own statement forms have none.
		struct FBpVerbKind
		{
			UE::BlueprintReferences::EReferenceVerb Verb;
			EBpMemberOpKind Kind;
		};
		constexpr FBpVerbKind GVerbKinds[] = {
			{ UE::BlueprintReferences::EReferenceVerb::Set, EBpMemberOpKind::Set },
			{ UE::BlueprintReferences::EReferenceVerb::Add, EBpMemberOpKind::AddDelegate },
			{ UE::BlueprintReferences::EReferenceVerb::Remove, EBpMemberOpKind::RemoveDelegate },
			{ UE::BlueprintReferences::EReferenceVerb::Clear, EBpMemberOpKind::ClearDelegate },
			{ UE::BlueprintReferences::EReferenceVerb::Message, EBpMemberOpKind::Message },
			{ UE::BlueprintReferences::EReferenceVerb::Make, EBpMemberOpKind::MakeStruct },
			{ UE::BlueprintReferences::EReferenceVerb::Break, EBpMemberOpKind::BreakStruct },
			{ UE::BlueprintReferences::EReferenceVerb::SetMembers, EBpMemberOpKind::SetMembersInStruct },
			{ UE::BlueprintReferences::EReferenceVerb::Cast, EBpMemberOpKind::Cast },
			{ UE::BlueprintReferences::EReferenceVerb::CastClass, EBpMemberOpKind::ClassCast },
			{ UE::BlueprintReferences::EReferenceVerb::EnumLiteral, EBpMemberOpKind::EnumLiteral },
			{ UE::BlueprintReferences::EReferenceVerb::EnumCount, EBpMemberOpKind::EnumCount },
			{ UE::BlueprintReferences::EReferenceVerb::ForEach, EBpMemberOpKind::EnumForEach },
			{ UE::BlueprintReferences::EReferenceVerb::Defaults, EBpMemberOpKind::ClassDefaults },
			{ UE::BlueprintReferences::EReferenceVerb::Subsystem, EBpMemberOpKind::Subsystem },
			{ UE::BlueprintReferences::EReferenceVerb::PcSubsystem, EBpMemberOpKind::SubsystemFromPC },
		};

		// The statement forms that take a reference after their own head word.
		constexpr FBpVerbKind GHeadKinds[] = {
			{ UE::BlueprintReferences::EReferenceVerb::Switch, EBpMemberOpKind::SwitchOnType },
			{ UE::BlueprintReferences::EReferenceVerb::Select, EBpMemberOpKind::SelectOnType },
			{ UE::BlueprintReferences::EReferenceVerb::Entry, EBpMemberOpKind::EntryPoint },
		};
	}

	UE::BlueprintReferences::EReferenceVerb VerbForMemberOpKind(EBpMemberOpKind Kind)
	{
		for (TConstArrayView<FBpVerbKind> Rows : { TConstArrayView<FBpVerbKind>(GVerbKinds), TConstArrayView<FBpVerbKind>(GHeadKinds) })
		{
			for (const FBpVerbKind& Row : Rows)
			{
				if (Row.Kind == Kind)
				{
					return Row.Verb;
				}
			}
		}
		return UE::BlueprintReferences::EReferenceVerb::None;
	}

	const EBpMemberOpKind* MemberVerbKind(const FString& Head)
	{
		for (const FBpVerbKind& Row : GVerbKinds)
		{
			if (Head.Equals(UE::BlueprintReferences::VerbWord(Row.Verb), ESearchCase::CaseSensitive))
			{
				return &Row.Kind;
			}
		}
		return nullptr;
	}

	EBpMemberOpKind MemberOpKindForTypeId(const FString& TypeId)
	{
		UE::BlueprintReferences::EReferenceVerb Verb;
		FString Body;
		SplitTypeId(TypeId, Verb, Body);
		for (TConstArrayView<FBpVerbKind> Rows : { TConstArrayView<FBpVerbKind>(GVerbKinds), TConstArrayView<FBpVerbKind>(GHeadKinds) })
		{
			for (const FBpVerbKind& Row : Rows)
			{
				if (Row.Verb == Verb)
				{
					return Row.Kind;
				}
			}
		}
		return EBpMemberOpKind::CallOrGet;
	}

	EBpAnchorKind AnchorKindOfClass(const FString& NodeClass)
	{
		if (NodeClassIs(NodeClass, *UK2Node_Timeline::StaticClass()))
		{
			return EBpAnchorKind::Timeline;
		}
		if (NodeClassIs(NodeClass, *UK2Node_AddComponent::StaticClass()))
		{
			return EBpAnchorKind::AddComponent;
		}
		return EBpAnchorKind::None;
	}

	EBpContainerKind MakeContainerKindOfClass(const FString& NodeClass)
	{
		if (NodeClassIs(NodeClass, *UK2Node_MakeArray::StaticClass()))
		{
			return EBpContainerKind::Array;
		}
		if (NodeClassIs(NodeClass, *UK2Node_MakeSet::StaticClass()))
		{
			return EBpContainerKind::Set;
		}
		if (NodeClassIs(NodeClass, *UK2Node_MakeMap::StaticClass()))
		{
			return EBpContainerKind::Map;
		}
		return EBpContainerKind::None;
	}

	bool IsMapValuePinName(const FString& PinName)
	{
		return PinName.StartsWith(TEXT("Value "), ESearchCase::CaseSensitive);
	}

	const TCHAR* LiteralTerminalType(EDslFormKind Kind)
	{
		switch (Kind)
		{
		case EDslFormKind::Bool: return TEXT("Boolean");
		case EDslFormKind::Int: return TEXT("Integer");
		case EDslFormKind::Float: return TEXT("Float (double-precision)");
		case EDslFormKind::String: return TEXT("String");
		default: return nullptr;
		}
	}

	const TCHAR* LiteralTerminalType(const FDslForm& Form)
	{
		return IsStringTableForm(Form) ? TEXT("Text") : LiteralTerminalType(Form.Kind);
	}

	bool LiteralSpellsTerminalType(const FString& TypeText)
	{
		for (const EDslFormKind Kind : { EDslFormKind::Bool, EDslFormKind::Int, EDslFormKind::Float, EDslFormKind::String })
		{
			if (TypeText.Equals(LiteralTerminalType(Kind), ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}

	EBpAnchorKind ParseAnchorHead(const FString& TypeId, FString& OutName)
	{
		if (TypeId.StartsWith(TimelineAnchorPrefix, ESearchCase::CaseSensitive))
		{
			OutName = TypeId.Mid(FCString::Strlen(TimelineAnchorPrefix));
			return EBpAnchorKind::Timeline;
		}
		if (TypeId.StartsWith(AddComponentAnchorPrefix, ESearchCase::CaseSensitive))
		{
			OutName = TypeId.Mid(FCString::Strlen(AddComponentAnchorPrefix));
			return EBpAnchorKind::AddComponent;
		}
		if (TypeId.StartsWith(CollapsedAnchorPrefix, ESearchCase::CaseSensitive))
		{
			OutName = TypeId.Mid(FCString::Strlen(CollapsedAnchorPrefix));
			return EBpAnchorKind::Collapsed;
		}
		return EBpAnchorKind::None;
	}

	FString AnchorHead(EBpAnchorKind Kind, const FString& Name)
	{
		switch (Kind)
		{
		case EBpAnchorKind::Timeline:
			return TimelineAnchorPrefix + Name;
		case EBpAnchorKind::AddComponent:
			return AddComponentAnchorPrefix + Name;
		case EBpAnchorKind::Collapsed:
			return CollapsedAnchorPrefix + Name;
		default:
			return Name;
		}
	}

	FString AnchorNodeName(EBpAnchorKind Kind, const UEdGraphNode* Node)
	{
		if (Kind == EBpAnchorKind::Collapsed)
		{
			const UEdGraph* Collapsed = CollapsedGraphOf(Node);
			return Collapsed ? Collapsed->GetName() : FString();
		}
		return Kind != EBpAnchorKind::None && Node ? UE::BlueprintReferences::GetNodeAnchorName(*Node) : FString();
	}

	TArray<int32> CommentBoxParents(TConstArrayView<UEdGraphNode*> Boxes,
		TConstArrayView<TSet<const UEdGraphNode*>> Registered, TConstArrayView<FIntRect> Rects)
	{
		TArray<int32> Parents;
		Parents.Init(INDEX_NONE, Boxes.Num());
		auto Area = [&Rects](int32 Index) { return int64(Rects[Index].Width()) * int64(Rects[Index].Height()); };
		for (int32 I = 0; I < Boxes.Num(); ++I)
		{
			for (int32 J = 0; J < Boxes.Num(); ++J)
			{
				if (J == I)
				{
					continue;
				}
				bool bEncloses;
				bool bCloser;
				if (!Registered[I].IsEmpty())
				{
					/** Identical sets stay siblings: a box wrapping only another box registers the
					 *  same nodes, and nothing says which is outer. */
					const int32 NumJ = Registered[J].Num();
					bEncloses = NumJ > Registered[I].Num() && Registered[I].Difference(Registered[J]).IsEmpty();
					const int32 Best = Parents[I];
					bCloser = Best == INDEX_NONE || NumJ < Registered[Best].Num()
						|| (NumJ == Registered[Best].Num()
							&& Boxes[J]->GetPathName().Compare(Boxes[Best]->GetPathName(), ESearchCase::CaseSensitive) < 0);
				}
				else
				{
					bEncloses = Area(J) > Area(I) && Rects[J].Min.X <= Rects[I].Min.X && Rects[J].Min.Y <= Rects[I].Min.Y
						&& Rects[J].Max.X >= Rects[I].Max.X && Rects[J].Max.Y >= Rects[I].Max.Y;
					bCloser = Parents[I] == INDEX_NONE || Area(J) < Area(Parents[I])
						|| (Area(J) == Area(Parents[I])
							&& Boxes[J]->GetPathName().Compare(Boxes[Parents[I]]->GetPathName(), ESearchCase::CaseSensitive) < 0);
				}
				if (bEncloses && bCloser)
				{
					Parents[I] = J;
				}
			}
		}
		return Parents;
	}

	TSet<const UEdGraphNode*> UndirectedReachableNodes(const UEdGraphNode* Start,
		TFunctionRef<FBlueprintDslNodeInfo(const UEdGraphNode*)> InfoFor)
	{
		// A failed node read has no pins and naturally ends traversal.
		TSet<const UEdGraphNode*> Visited;
		TArray<const UEdGraphNode*> Stack;
		Stack.Add(Start);
		while (!Stack.IsEmpty())
		{
			const UEdGraphNode* Node = Stack.Pop();
			if (Visited.Contains(Node))
			{
				continue;
			}
			Visited.Add(Node);
			const FBlueprintDslNodeInfo Info = InfoFor(Node);
			auto VisitPins = [&Visited, &Stack](const TArray<FBlueprintDslPinInfo>& Pins)
			{
				for (const FBlueprintDslPinInfo& Pin : Pins)
				{
					for (const FBlueprintDslPinRef& Connected : Pin.ConnectedPins)
					{
						if (Connected.Node && !Visited.Contains(Connected.Node))
						{
							Stack.Add(Connected.Node);
						}
					}
				}
			};
			VisitPins(Info.InputPins);
			VisitPins(Info.OutputPins);
		}
		return Visited;
	}

	FString FormatLiteral(const FDslForm& Form)
	{
		FString Text;
		return Forms::TryValueText(Form, Text) ? Text : DescribeForm(Form);
	}

	TOptional<FString> ReferencePinText(const FBpPinFacts& Facts, const FString& Text, FString& OutError)
	{
		if (!IsReferencePin(Facts))
		{
			return {};
		}
		if (Text.Equals(TEXT("null"), ESearchCase::CaseSensitive))
		{
			return FString();
		}
		if (Text.IsEmpty())
		{
			OutError = TEXT("an unset reference is spelled null");
			return {};
		}
		FString Path;
		if (Values::StripRefPrefix(Text, Path))
		{
			return Path;
		}
		return {};
	}

	bool IsReferencePin(const FBpPinFacts& Facts)
	{
		return !Facts.IsContainer()
			&& (Facts.Category == EBpPinCategory::Object || Facts.Category == EBpPinCategory::Class
				|| Facts.Category == EBpPinCategory::SoftObject || Facts.Category == EBpPinCategory::SoftClass
				|| Facts.Category == EBpPinCategory::Interface);
	}

	bool IsPinValueForm(const FDslForm& Form)
	{
		return Values::IsTupleForm(Form) || Values::IsStructForm(Form) || IsStringTableForm(Form);
	}

	bool IsStringTableForm(const FDslForm& Form)
	{
		return IsListLike(Form) && !Form.Items.IsEmpty() && IsSymbolNamed(Form.Items[0], LocTableHead);
	}

	bool ParseStringTableForm(const FDslForm& Form, FString& OutTableId, FString& OutKey, FString& OutError)
	{
		if (!IsStringTableForm(Form) || Form.Items.Num() != 3
			|| Form.Items[1].Kind != EDslFormKind::String || Form.Items[2].Kind != EDslFormKind::String)
		{
			OutError = FString::Printf(TEXT("%s is not a string table entry - spell one as (loctable \"TableId\" \"Key\")"), *DescribeForm(Form));
			return false;
		}
		if (Form.Items[1].StringValue.IsEmpty() || Form.Items[2].StringValue.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s names no %s - spell the entry's table id and key, as in (loctable \"TableId\" \"Key\")"),
				*DescribeForm(Form), Form.Items[1].StringValue.IsEmpty() ? TEXT("table id") : TEXT("key"));
			return false;
		}
		OutTableId = Form.Items[1].StringValue;
		OutKey = Form.Items[2].StringValue;
		return true;
	}

	FDslForm MakeStringTableForm(const FString& TableId, const FString& Key)
	{
		return FDslForm::MakeList({ FDslForm::MakeSymbol(LocTableHead), FDslForm::MakeString(TableId), FDslForm::MakeString(Key) });
	}

	bool IsStaleForm(const FDslForm& Form)
	{
		return IsListLike(Form) && !Form.Items.IsEmpty() && IsSymbolNamed(Form.Items[0], TEXT("stale"));
	}

	bool IsLinksForm(const FDslForm& Form)
	{
		return IsListLike(Form) && !Form.Items.IsEmpty() && IsSymbolNamed(Form.Items[0], LinksHead);
	}

	bool PinValueFormText(const FDslForm& Form, const FBpPinFacts& Facts, const FString& TypeId,
		FString& OutText, FString& OutError)
	{
		if (!Facts.Struct || Facts.IsContainer())
		{
			OutError = FString::Printf(TEXT("a value form initializes a struct pin; this pin is %s"), *TypeId);
			return false;
		}
		Props::FStructScratch Scratch(*Facts.Struct);
		if (!Props::WriteStructValue(Facts.Struct, Scratch.Get(), Form, OutError))
		{
			return false;
		}
		OutText = StructToPinText(*Facts.Struct, Scratch.Get());
		return true;
	}

	FString VariableTextToPinText(const FBpPinFacts& Facts, const FString& Text)
	{
		if (Text.IsEmpty() || !Facts.Struct || Facts.IsContainer() || !HasK2PinTextFormat(*Facts.Struct))
		{
			return Text;
		}
		Props::FStructScratch Scratch(*Facts.Struct);
		FStringOutputDevice Errors;
		const bool bRead = Facts.Struct->ImportText(*Text, Scratch.Get(), nullptr, PPF_None, &Errors, Facts.Struct->GetName()) != nullptr
			&& Errors.IsEmpty();
		return bRead ? StructToPinText(*Facts.Struct, Scratch.Get()) : Text;
	}

	FString PinTextToVariableText(const FBpPinFacts& Facts, const FString& Text)
	{
		if (Text.IsEmpty() || !Facts.Struct || Facts.IsContainer() || !HasK2PinTextFormat(*Facts.Struct))
		{
			return Text;
		}
		Props::FStructScratch Scratch(*Facts.Struct);
		if (!PinTextToStruct(*Facts.Struct, Text, Scratch.Get()))
		{
			return Text;
		}
		FString Exported;
		Facts.Struct->ExportText(Exported, Scratch.Get(), Scratch.Get(), nullptr, PPF_None, nullptr);
		return Exported;
	}

	bool IsWritableTypeText(const FString& TypeText)
	{
		FEdGraphPinType Type;
		FString Ignored;
		return UE::BlueprintReferences::PinTypeFromText(TypeText, Type, Ignored)
			&& UE::BlueprintReferences::PinTypeToText(Type).Equals(TypeText, ESearchCase::CaseSensitive);
	}

	bool IsSignatureSectionHead(const FString& Head)
	{
		return Head.Equals(TEXT("params"), ESearchCase::CaseSensitive) || Head.Equals(TEXT("returns"), ESearchCase::CaseSensitive)
			|| Head.Equals(TEXT("locals"), ESearchCase::CaseSensitive);
	}

	namespace Meta
	{
		TConstArrayView<FDslMetaKeywordDesc> Keywords()
		{
			static const FDslMetaKeywordDesc Table[] =
			{
				{ TEXT("event"),        EventToken,        EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("an event name: the custom event a Create Event node binds") },
				{ TEXT("label"),        LabelToken,        EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("a label name that (goto ...) forms target") },
				{ TEXT("type"),         TypeToken,         EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("a pin type like \"Actor Object Reference\": the terminal (element) type a wildcard container node resolved to") },
				{ TEXT("valuetype"),    ValueTypeToken,    EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("a pin type like \"Actor Object Reference\": the second terminal type of a two-terminal container, such as a map's value type") },
				{ TEXT("signature"),    SignatureToken,    EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ true,  TEXT("a function reference like `Owner.Member` whose parameters the entry borrows") },
				{ TEXT("via"),          ViaToken,          EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ true,  TEXT("the exec input pin the flow enters, when it is not the node's first one") },
				{ TEXT("pure"),         PureToken,         EDslMetaValueShape::Bool, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ true,  TEXT("true for the pure form of a cast (no exec pins, the value plus a success output); on a function call, true or false for the form other than the function's own") },
				{ TEXT("enabledstate"), EnabledStateToken, EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ false, /*bRefuse*/ true,  TEXT("Disabled, or DevelopmentOnly set by the user: the node's enabled state; omitted otherwise") },
			};
			return Table;
		}

		void AppendVia(TArray<FDslForm>& Items, const FString& PinName)
		{
			Items.Add(FDslForm::MakeSymbol(ViaToken));
			Items.Add(FDslForm::MakeExternalName(PinName));
		}

		void AppendEvent(TArray<FDslForm>& Items, const FString& EventName)
		{
			Items.Add(FDslForm::MakeSymbol(EventToken));
			Items.Add(FDslForm::MakeExternalName(EventName));
		}

		void AppendLabel(TArray<FDslForm>& Items, const FString& Label)
		{
			Items.Add(FDslForm::MakeSymbol(LabelToken));
			Items.Add(Values::LocalName(Label));
		}

		void AppendTerminalType(TArray<FDslForm>& Items, const FString& TypeText)
		{
			Items.Add(FDslForm::MakeSymbol(TypeToken));
			// Pin types are strings because their display names may contain spaces.
			Items.Add(FDslForm::MakeString(TypeText));
		}

		void AppendValueTerminalType(TArray<FDslForm>& Items, const FString& TypeText)
		{
			Items.Add(FDslForm::MakeSymbol(ValueTypeToken));
			Items.Add(FDslForm::MakeString(TypeText));
		}

		void AppendSignature(TArray<FDslForm>& Items, const FString& Spelling)
		{
			Items.Add(FDslForm::MakeSymbol(SignatureToken));
			Items.Add(FDslForm::MakeExternalName(Spelling));
		}

		void AppendPure(TArray<FDslForm>& Items, bool bPure)
		{
			Items.Add(FDslForm::MakeSymbol(PureToken));
			Items.Add(FDslForm::MakeBool(bPure));
		}

		void AppendEnabledState(TArray<FDslForm>& Items, ENodeEnabledState State)
		{
			Items.Add(FDslForm::MakeSymbol(EnabledStateToken));
			Items.Add(FDslForm::MakeSymbol(LexToString(State)));
		}

		bool SpellsEnabledState(const UEdGraphNode& Node)
		{
			const ENodeEnabledState State = Node.GetDesiredEnabledState();
			return State == ENodeEnabledState::Disabled
				|| (Node.HasUserSetTheEnabledState() && (State == ENodeEnabledState::DevelopmentOnly || State != DefaultEnabledState(Node)));
		}

		ENodeEnabledState DefaultEnabledState(const UEdGraphNode& Node)
		{
			// A fresh parent call is Enabled whatever its function says; only a plain call takes DevelopmentOnly from it.
			if (Node.IsA<UK2Node_CallParentFunction>())
			{
				return ENodeEnabledState::Enabled;
			}
			const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(&Node);
			const UFunction* Function = Call ? Call->GetTargetFunction() : nullptr;
			return Function && Function->HasMetaData(FBlueprintMetadata::MD_DevelopmentOnly)
				? ENodeEnabledState::DevelopmentOnly : ENodeEnabledState::Enabled;
		}

		bool ParseEnabledState(const FString& Text, ENodeEnabledState& OutState)
		{
			for (const ENodeEnabledState Candidate : { ENodeEnabledState::Enabled, ENodeEnabledState::Disabled, ENodeEnabledState::DevelopmentOnly })
			{
				if (Text.Equals(LexToString(Candidate), ESearchCase::IgnoreCase))
				{
					OutState = Candidate;
					return true;
				}
			}
			return false;
		}
	}

	const TArray<FString>& SupportedMetaKeywords()
	{
		/** CreateCallNode consumes :!type, :!valuetype, and :!pure before the rest is applied. "signature"
		 *  is deliberately absent: this list doubles as the call-position capability list in
		 *  ApplyMetaArgs, and the key belongs to entry heads only (EntryMetaKeywords). */
		static const TArray<FString> Keywords = { TEXT("pos"), TEXT("pinned"), TEXT("event"),
			TEXT("label"), TEXT("via"), TEXT("type"), TEXT("valuetype"), TEXT("pure"), TEXT("enabledstate") };
		return Keywords;
	}

	const TArray<FString>& EntryMetaKeywords()
	{
		static const TArray<FString> Keywords = { TEXT("signature"), TEXT("enabledstate") };
		return Keywords;
	}

	int32 FirstExecInputIndex(const FBlueprintDslNodeInfo& Info)
	{
		for (int32 Index = 0; Index < Info.InputPins.Num(); ++Index)
		{
			if (IsExecPin(Info.InputPins[Index]))
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	const TArray<FString>& CallMetaKeywords()
	{
		// Real node calls without the create-delegate op accept everything but :!event.
		static const TArray<FString> Keywords = { TEXT("pos"), TEXT("pinned"), TEXT("label"),
			TEXT("via"), TEXT("type"), TEXT("valuetype"), TEXT("pure"), TEXT("enabledstate") };
		return Keywords;
	}

	const TArray<FString>& SugarMetaKeywords()
	{
		// Expression shorthand accepts :!pos, :!pinned and :!enabledstate.
		static const TArray<FString> Keywords = { TEXT("pos"), TEXT("pinned"), TEXT("enabledstate") };
		return Keywords;
	}
	TArray<UEdGraphNode*> NodesInBoxRect(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> Nodes,
		TFunctionRef<bool(const UEdGraphNode*)> IsCommentBox)
	{
		const int32 Left = Box->NodePosX;
		const int32 Top = Box->NodePosY;
		const int32 Right = Left + Box->NodeWidth;
		const int32 Bottom = Top + Box->NodeHeight;
		TArray<UEdGraphNode*> Members;
		for (UEdGraphNode* Node : Nodes)
		{
			if (IsCommentBox(Node))
			{
				continue;
			}
			if (Left <= Node->NodePosX && Node->NodePosX <= Right
				&& Top <= Node->NodePosY && Node->NodePosY <= Bottom)
			{
				Members.Add(Node);
			}
		}
		return Members;
	}

	FString WidgetDesignerRefusalMessage(const FString& Name)
	{
		return FString::Printf(TEXT("\"%s\" is Widget Blueprint designer data (the widget tree, property bindings, and animation tracks), ")
			TEXT("which the Blueprint Graph DSL doesn't edit; edit it in the Widget Blueprint editor's Designer. ")
			TEXT("Script graphs read widget and animation variables through their getters."), *Name);
	}
}
