// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionNodes.h"

#include "Components/ActorComponent.h"
#include "Containers/StringView.h"
#include "GameFramework/Actor.h"
#include "Misc/CString.h"
#include "UObject/Class.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace UE::LiveDebugView::Private
{

constexpr int32 MaxStringLength = 64 * 1024;

void SetError(FString& OutError, const FString& Message)
{
	if (OutError.IsEmpty())
	{
		OutError = Message;
	}
}

/** The bound FName, or a fresh lookup when the name didn't exist at bind time (a Blueprint class may have loaded since). */
FName GetMemberName(const FExpressionNode& Node)
{
	return Node.MemberName.IsNone() && !Node.Name.IsEmpty() ? FName(*Node.Name, FNAME_Find) : Node.MemberName;
}

FValue ResolveMember(const FValue& Base, const FString& Name, FName MemberName, FString& OutError)
{
	switch (Base.GetType())
	{
	case EValueType::Object:
	{
		UObject* Object = Base.GetObject();
		if (Object == nullptr)
		{
			return FValue::MakeNull();
		}
		if (const FProperty* Property = FindFProperty<FProperty>(Object->GetClass(), MemberName))
		{
			return FValue::FromProperty(Property, Property->ContainerPtrToValuePtr<void>(Object), /*bDetach*/ false);
		}
		if (const AActor* Actor = Cast<AActor>(Object))
		{
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (Component != nullptr && Component->GetName().Equals(Name, ESearchCase::IgnoreCase))
				{
					return FValue::MakeObject(Component);
				}
			}
		}
		SetError(OutError, FString::Printf(TEXT("%s has no property or component named '%s'"), *Object->GetClass()->GetName(), *Name));
		return FValue::MakeNull();
	}

	case EValueType::PropertyRef:
	{
		const FPropertyRef& Ref = *Base.TryGetPropertyRef();
		const FStructProperty* StructProperty = CastField<FStructProperty>(Ref.Property);
		if (StructProperty != nullptr && !Ref.bStaticArray)
		{
			const FProperty* Field = StructProperty->Struct != nullptr ? FindFProperty<FProperty>(StructProperty->Struct, MemberName) : nullptr;
			if (Field != nullptr)
			{
				return FValue::FromProperty(Field, Field->ContainerPtrToValuePtr<void>(Ref.Value), /*bDetach*/ false);
			}
			SetError(OutError, FString::Printf(TEXT("Struct %s has no member '%s'"), *GetNameSafe(StructProperty->Struct), *Name));
			return FValue::MakeNull();
		}
		break;
	}

	case EValueType::Vector:
	{
		const FVector& Vector = *Base.TryGetVector();
		if (Name.Equals(TEXT("X"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Vector.X);
		}
		if (Name.Equals(TEXT("Y"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Vector.Y);
		}
		if (Name.Equals(TEXT("Z"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Vector.Z);
		}
		if (Name.Equals(TEXT("Size"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Length"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Vector.Size());
		}
		if (Name.Equals(TEXT("Size2D"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Vector.Size2D());
		}
		break;
	}

	case EValueType::Rotator:
	{
		const FRotator& Rotator = *Base.TryGetRotator();
		if (Name.Equals(TEXT("Pitch"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Rotator.Pitch);
		}
		if (Name.Equals(TEXT("Yaw"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Rotator.Yaw);
		}
		if (Name.Equals(TEXT("Roll"), ESearchCase::IgnoreCase))
		{
			return FValue::MakeNumber(Rotator.Roll);
		}
		break;
	}

	case EValueType::Null:
		return FValue::MakeNull();

	default:
		break;
	}

	SetError(OutError, FString::Printf(TEXT("Cannot read '.%s' from %s"), *Name, *Base.ToDisplayString()));
	return FValue::MakeNull();
}

FValue CallFunction(const FValue& Base, const FExpressionNode& Node, FString& OutError)
{
	UObject* Object = Base.GetObject();
	if (Object == nullptr)
	{
		if (!Base.IsNull())
		{
			SetError(OutError, FString::Printf(TEXT("Cannot call %s() on %s"), *Node.Name, *Base.ToDisplayString()));
		}
		return FValue::MakeNull();
	}

	UFunction* Function = Object->FindFunction(GetMemberName(Node));
	if (Function == nullptr)
	{
		SetError(OutError, FString::Printf(TEXT("%s has no function named '%s'"), *Object->GetClass()->GetName(), *Node.Name));
		return FValue::MakeNull();
	}
	if (!IsCallableFunction(Function))
	{
		SetError(OutError, FString::Printf(TEXT("%s() can't be called from expressions: only const functions with no parameters and a return value are allowed, and not BlueprintCallable ones marked BlueprintPure=false (side effects)"), *Node.Name));
		return FValue::MakeNull();
	}

	FStructOnScope Parameters(Function);
	Object->ProcessEvent(Function, Parameters.GetStructMemory());

	const FProperty* ReturnProperty = Function->GetReturnProperty();
	return FValue::FromProperty(ReturnProperty, ReturnProperty->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), /*bDetach*/ true);
}

/** The element property of an array (dynamic or fixed-size), or null when Ref isn't one. */
const FProperty* GetArrayInner(const FPropertyRef& Ref)
{
	if (Ref.bStaticArray)
	{
		return Ref.Property;
	}
	const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Ref.Property);
	return ArrayProperty != nullptr ? ArrayProperty->Inner : nullptr;
}

/** Element count of an array GetArrayInner accepted. */
int32 GetArrayNum(const FPropertyRef& Ref)
{
	if (Ref.bStaticArray)
	{
		return Ref.GetStaticArrayNum();
	}
	return FScriptArrayHelper(CastFieldChecked<FArrayProperty>(Ref.Property), Ref.Value).Num();
}

const void* GetArrayElement(const FPropertyRef& Ref, int32 Index)
{
	if (Ref.bStaticArray)
	{
		return Ref.GetStaticArrayElement(Index);
	}
	return FScriptArrayHelper(CastFieldChecked<FArrayProperty>(Ref.Property), Ref.Value).GetRawPtr(Index);
}

FValue ResolveIndex(const FValue& Base, const FString& Key, int32 IndexNumber, FString& OutError)
{
	if (Base.IsNull())
	{
		return FValue::MakeNull();
	}

	const FPropertyRef* Ref = Base.TryGetPropertyRef();
	const FProperty* Inner = Ref != nullptr ? GetArrayInner(*Ref) : nullptr;
	if (Inner == nullptr)
	{
		SetError(OutError, FString::Printf(TEXT("[] needs an array, not %s"), *Base.ToDisplayString()));
		return FValue::MakeNull();
	}

	const int32 Num = GetArrayNum(*Ref);
	if (IndexNumber != INDEX_NONE)
	{
		return IndexNumber >= 0 && IndexNumber < Num
			? FValue::FromElement(Inner, GetArrayElement(*Ref, IndexNumber), /*bDetach*/ false)
			: FValue::MakeNull();
	}

	const FObjectPropertyBase* ObjectInner = CastField<FObjectPropertyBase>(Inner);
	if (ObjectInner == nullptr)
	{
		SetError(OutError, FString::Printf(TEXT("[%s] filters by class or name, so it needs an array of objects"), *Key));
		return FValue::MakeNull();
	}

	// An element of exactly the named class wins over an earlier subclass instance.
	UObject* ExactClassMatch = nullptr;
	UObject* SubclassMatch = nullptr;
	for (int32 Index = 0; Index < Num; ++Index)
	{
		UObject* Element = ObjectInner->GetObjectPropertyValue(GetArrayElement(*Ref, Index));
		if (Element == nullptr)
		{
			continue;
		}
		if (Element->GetName().Equals(Key, ESearchCase::IgnoreCase))
		{
			return FValue::MakeObject(Element);
		}
		if (ExactClassMatch == nullptr && NameMatchesClass(Element->GetClass()->GetName(), Key))
		{
			ExactClassMatch = Element;
		}
		else if (SubclassMatch == nullptr && IsClassOrSubclassNamed(Element->GetClass(), Key))
		{
			SubclassMatch = Element;
		}
	}
	return FValue::MakeObject(ExactClassMatch != nullptr ? ExactClassMatch : SubclassMatch);
}

FValue ResolveComponent(const FValue& Base, const FString& Key, FString& OutError)
{
	const AActor* Actor = Cast<AActor>(Base.GetObject());
	if (Actor == nullptr)
	{
		// Off an actor, `Components[Key]` is a property named Components filtered by class or name.
		if ((Base.GetType() == EValueType::Object && Base.GetObject() != nullptr) || Base.GetType() == EValueType::PropertyRef)
		{
			static const FName ComponentsName(TEXT("Components"));
			const FValue Components = ResolveMember(Base, ComponentsName.ToString(), ComponentsName, OutError);
			return ResolveIndex(Components, Key, INDEX_NONE, OutError);
		}
		if (!Base.IsNull())
		{
			SetError(OutError, FString::Printf(TEXT("Components[] needs an actor, not %s"), *Base.ToDisplayString()));
		}
		return FValue::MakeNull();
	}

	UActorComponent* ExactClassMatch = nullptr;
	UActorComponent* SubclassMatch = nullptr;
	for (UActorComponent* Component : Actor->GetComponents())
	{
		if (Component == nullptr)
		{
			continue;
		}
		if (Component->GetName().Equals(Key, ESearchCase::IgnoreCase))
		{
			return FValue::MakeObject(Component);
		}
		if (ExactClassMatch == nullptr && NameMatchesClass(Component->GetClass()->GetName(), Key))
		{
			ExactClassMatch = Component;
		}
		else if (SubclassMatch == nullptr && IsClassOrSubclassNamed(Component->GetClass(), Key))
		{
			SubclassMatch = Component;
		}
	}
	return FValue::MakeObject(ExactClassMatch != nullptr ? ExactClassMatch : SubclassMatch);
}

/** Columns and function results are detached to display text, so paths into them fail; the hint says why. */
void AddDetachedValueHint(const FExpressionNode& BaseNode, const FValue& BaseValue, FString& OutError)
{
	if (BaseValue.GetType() != EValueType::String)
	{
		return;
	}
	if (BaseNode.Kind == ENodeKind::ColumnRef)
	{
		OutError += FString::Printf(TEXT(" ('%s' is a column; column values are display values, so use a let for paths)"), *BaseNode.Name);
	}
	else if (BaseNode.Kind == ENodeKind::Call)
	{
		OutError += FString::Printf(TEXT(" (%s() results are display values; read a property path instead)"), *BaseNode.Name);
	}
}

bool PropertyRefsIdentical(const FPropertyRef& Left, const FPropertyRef& Right)
{
	if (Left.bStaticArray != Right.bStaticArray || !Left.Property->SameType(Right.Property) || Left.GetStaticArrayNum() != Right.GetStaticArrayNum())
	{
		return false;
	}
	for (int32 Index = 0; Index < Left.GetStaticArrayNum(); ++Index)
	{
		if (!Left.Property->Identical(Left.GetStaticArrayElement(Index), Right.GetStaticArrayElement(Index)))
		{
			return false;
		}
	}
	return true;
}

/** An integer as its sign and the decimal digits of its magnitude. */
struct FIntegerDigits
{
	FString Digits;
	bool bNegative = false;
};

/** Integral numbers, and the canonical decimal text FValue holds for integers beyond double precision. */
bool TryGetIntegerDigits(const FValue& Value, FIntegerDigits& OutInteger)
{
	FString NumberText;
	FStringView Text;
	if (Value.GetType() == EValueType::Number)
	{
		double Number = 0.0;
		Value.TryGetNumber(Number);
		// Frac is NaN for NaN and infinities, which rejects them too.
		if (FMath::Frac(Number) != 0.0 || FMath::Abs(Number) >= 9.0e18)
		{
			return false;
		}
		NumberText = LexToString(static_cast<int64>(Number));
		Text = NumberText;
	}
	else if (const FString* String = Value.TryGetString())
	{
		Text = *String;
	}
	else
	{
		return false;
	}

	OutInteger.bNegative = !Text.IsEmpty() && Text[0] == TEXT('-');
	if (OutInteger.bNegative)
	{
		Text.RightChopInline(1);
	}
	// Canonical text only, as LexToString writes it, so text such as "007" still compares as text.
	if (Text.IsEmpty() || Text.Len() > 20 || (Text[0] == TEXT('0') && (Text.Len() > 1 || OutInteger.bNegative)))
	{
		return false;
	}
	for (const TCHAR Char : Text)
	{
		if (!FChar::IsDigit(Char))
		{
			return false;
		}
	}
	OutInteger.Digits = FString(Text);
	return true;
}

int32 CompareIntegers(const FIntegerDigits& Left, const FIntegerDigits& Right)
{
	if (Left.bNegative != Right.bNegative)
	{
		return Left.bNegative ? -1 : 1;
	}
	const int32 DigitOrder = Left.Digits.Len() != Right.Digits.Len()
		? Left.Digits.Len() - Right.Digits.Len()
		: Left.Digits.Compare(Right.Digits, ESearchCase::CaseSensitive);
	const int32 MagnitudeOrder = (DigitOrder > 0) - (DigitOrder < 0);
	return Left.bNegative ? -MagnitudeOrder : MagnitudeOrder;
}

/** Text that is wholly a decimal number, such as "1.25" or "-3". */
bool TryParseNumericText(const FValue& Value, double& OutNumber)
{
	const FString* String = Value.TryGetString();
	if (String == nullptr || String->Len() > 64 || !FCString::IsNumeric(**String))
	{
		return false;
	}
	for (const TCHAR Char : *String)
	{
		if (FChar::IsDigit(Char))
		{
			OutNumber = FCString::Atod(**String);
			return true;
		}
	}
	return false;
}

/** A number against numeric text compares by value, not by the number's rounded display text. */
bool TryGetNumberAndNumericText(const FValue& Left, const FValue& Right, double& OutLeft, double& OutRight)
{
	if (Left.GetType() == EValueType::Number && TryParseNumericText(Right, OutRight))
	{
		return Left.TryGetNumber(OutLeft);
	}
	if (Right.GetType() == EValueType::Number && TryParseNumericText(Left, OutLeft))
	{
		return Right.TryGetNumber(OutRight);
	}
	return false;
}

bool NumbersEqual(double Left, double Right)
{
	// The exact test covers infinities, where the tolerance test subtracts to NaN.
	return Left == Right || FMath::IsNearlyEqual(Left, Right);
}

bool ValuesEqual(const FValue& Left, const FValue& Right)
{
	if (Left.IsNull() || Right.IsNull())
	{
		return Left.IsNull() && Right.IsNull();
	}

	double LeftNumber = 0.0;
	double RightNumber = 0.0;
	if (Left.TryGetNumber(LeftNumber) && Right.TryGetNumber(RightNumber))
	{
		return NumbersEqual(LeftNumber, RightNumber);
	}
	FIntegerDigits LeftInteger;
	FIntegerDigits RightInteger;
	if (TryGetIntegerDigits(Left, LeftInteger) && TryGetIntegerDigits(Right, RightInteger))
	{
		return CompareIntegers(LeftInteger, RightInteger) == 0;
	}
	if (TryGetNumberAndNumericText(Left, Right, LeftNumber, RightNumber))
	{
		return NumbersEqual(LeftNumber, RightNumber);
	}
	if (Left.GetType() == EValueType::Object && Right.GetType() == EValueType::Object)
	{
		return Left.GetObject() == Right.GetObject();
	}
	if (const FVector* LeftVector = Left.TryGetVector(); LeftVector != nullptr && Right.TryGetVector() != nullptr)
	{
		return LeftVector->Equals(*Right.TryGetVector());
	}
	if (const FRotator* LeftRotator = Left.TryGetRotator(); LeftRotator != nullptr && Right.TryGetRotator() != nullptr)
	{
		return LeftRotator->Equals(*Right.TryGetRotator());
	}
	// Arrays and structs compare by content; their display strings ("[3 items]") would make any two same-sized arrays equal.
	if (const FPropertyRef* LeftRef = Left.TryGetPropertyRef(); LeftRef != nullptr && Right.TryGetPropertyRef() != nullptr)
	{
		return PropertyRefsIdentical(*LeftRef, *Right.TryGetPropertyRef());
	}

	// Objects and enums compare against their display names.
	return Left.ToDisplayString().Equals(Right.ToDisplayString(), ESearchCase::IgnoreCase);
}

const TCHAR* GetOperatorSymbol(EOperator Operator)
{
	switch (Operator)
	{
	case EOperator::Or: return TEXT("||");
	case EOperator::And: return TEXT("&&");
	case EOperator::Equal: return TEXT("==");
	case EOperator::NotEqual: return TEXT("!=");
	case EOperator::Less: return TEXT("<");
	case EOperator::LessEqual: return TEXT("<=");
	case EOperator::Greater: return TEXT(">");
	case EOperator::GreaterEqual: return TEXT(">=");
	case EOperator::Add: return TEXT("+");
	case EOperator::Subtract: return TEXT("-");
	case EOperator::Multiply: return TEXT("*");
	case EOperator::Divide: return TEXT("/");
	case EOperator::Not: return TEXT("!");
	case EOperator::Negate: return TEXT("-");
	default: return TEXT("?");
	}
}

FValue EvaluateBinary(EOperator Operator, const FValue& Left, const FValue& Right, FString& OutError)
{
	if (Operator == EOperator::Equal)
	{
		return FValue::MakeBool(ValuesEqual(Left, Right));
	}
	if (Operator == EOperator::NotEqual)
	{
		return FValue::MakeBool(!ValuesEqual(Left, Right));
	}

	if (Left.IsNull() || Right.IsNull())
	{
		return FValue::MakeNull();
	}

	double LeftNumber = 0.0;
	double RightNumber = 0.0;
	const bool bLeftNumber = Left.TryGetNumber(LeftNumber);
	const bool bRightNumber = Right.TryGetNumber(RightNumber);
	const bool bNumbers = bLeftNumber && bRightNumber;
	const FVector* LeftVector = Left.TryGetVector();
	const FVector* RightVector = Right.TryGetVector();

	switch (Operator)
	{
	case EOperator::Less:
	case EOperator::LessEqual:
	case EOperator::Greater:
	case EOperator::GreaterEqual:
	{
		int32 Comparison = 0;
		FIntegerDigits LeftInteger;
		FIntegerDigits RightInteger;
		double LeftValue = LeftNumber;
		double RightValue = RightNumber;
		if (!bNumbers && TryGetIntegerDigits(Left, LeftInteger) && TryGetIntegerDigits(Right, RightInteger))
		{
			Comparison = CompareIntegers(LeftInteger, RightInteger);
		}
		else if (bNumbers || TryGetNumberAndNumericText(Left, Right, LeftValue, RightValue))
		{
			// NaN is unordered, so every comparison with it is false.
			if (FMath::IsNaN(LeftValue) || FMath::IsNaN(RightValue))
			{
				return FValue::MakeBool(false);
			}
			Comparison = LeftValue < RightValue ? -1 : (LeftValue > RightValue ? 1 : 0);
		}
		else
		{
			Comparison = Left.ToDisplayString().Compare(Right.ToDisplayString(), ESearchCase::IgnoreCase);
		}
		switch (Operator)
		{
		case EOperator::Less: return FValue::MakeBool(Comparison < 0);
		case EOperator::LessEqual: return FValue::MakeBool(Comparison <= 0);
		case EOperator::Greater: return FValue::MakeBool(Comparison > 0);
		default: return FValue::MakeBool(Comparison >= 0);
		}
	}

	case EOperator::Add:
		if (bNumbers)
		{
			return FValue::MakeNumber(LeftNumber + RightNumber);
		}
		if (LeftVector != nullptr && RightVector != nullptr)
		{
			return FValue::MakeVector(*LeftVector + *RightVector);
		}
		// Text joins with any type; other mixed types are errors.
		if (Left.GetType() == EValueType::String || Right.GetType() == EValueType::String)
		{
			FString Joined = Left.ToDisplayString() + Right.ToDisplayString();
			// Caps length: chained lets that each double a string would reach gigabytes in a few steps.
			if (Joined.Len() > MaxStringLength)
			{
				SetError(OutError, FString::Printf(TEXT("text over %d characters"), MaxStringLength));
				return FValue::MakeNull();
			}
			return FValue::MakeString(MoveTemp(Joined));
		}
		break;

	case EOperator::Subtract:
		if (bNumbers)
		{
			return FValue::MakeNumber(LeftNumber - RightNumber);
		}
		if (LeftVector != nullptr && RightVector != nullptr)
		{
			return FValue::MakeVector(*LeftVector - *RightVector);
		}
		break;

	case EOperator::Multiply:
		if (bNumbers)
		{
			return FValue::MakeNumber(LeftNumber * RightNumber);
		}
		if (LeftVector != nullptr && bRightNumber)
		{
			return FValue::MakeVector(*LeftVector * RightNumber);
		}
		if (RightVector != nullptr && bLeftNumber)
		{
			return FValue::MakeVector(*RightVector * LeftNumber);
		}
		break;

	case EOperator::Divide:
		if (bRightNumber && RightNumber == 0.0)
		{
			return FValue::MakeNull();
		}
		if (bNumbers)
		{
			return FValue::MakeNumber(LeftNumber / RightNumber);
		}
		if (LeftVector != nullptr && bRightNumber)
		{
			return FValue::MakeVector(*LeftVector / RightNumber);
		}
		break;

	default:
		break;
	}

	SetError(OutError, FString::Printf(TEXT("Can't apply '%s' to %s and %s"), GetOperatorSymbol(Operator), *Left.ToDisplayString(), *Right.ToDisplayString()));
	return FValue::MakeNull();
}

FValue EvaluateUnary(EOperator Operator, const FValue& Operand, FString& OutError)
{
	if (Operator == EOperator::Not)
	{
		return FValue::MakeBool(!Operand.IsTruthy());
	}
	if (Operand.IsNull())
	{
		return FValue::MakeNull();
	}
	double Number = 0.0;
	if (Operand.TryGetNumber(Number))
	{
		return FValue::MakeNumber(-Number);
	}
	if (const FVector* Vector = Operand.TryGetVector())
	{
		return FValue::MakeVector(-*Vector);
	}
	SetError(OutError, FString::Printf(TEXT("Can't negate %s"), *Operand.ToDisplayString()));
	return FValue::MakeNull();
}

/** Member, index and component lookups: evaluates the base, resolves, and explains failures on detached bases. */
FValue ResolveOnBase(const FExpressionNode& Node, const FEvalContext& Context, FString& OutError)
{
	const FExpressionNode& BaseNode = *Node.Children[0];
	const FValue Base = EvaluateNode(BaseNode, Context, OutError);
	const bool bHadError = !OutError.IsEmpty();
	FValue Result;
	switch (Node.Kind)
	{
	case ENodeKind::Member:
		Result = ResolveMember(Base, Node.Name, GetMemberName(Node), OutError);
		break;
	case ENodeKind::Index:
		Result = ResolveIndex(Base, Node.Name, Node.IndexNumber, OutError);
		break;
	default:
		Result = ResolveComponent(Base, Node.Name, OutError);
		break;
	}
	if (!bHadError && !OutError.IsEmpty())
	{
		AddDetachedValueHint(BaseNode, Base, OutError);
	}
	return Result;
}

FValue EvaluateNode(const FExpressionNode& Node, const FEvalContext& Context, FString& OutError)
{
	switch (Node.Kind)
	{
	case ENodeKind::Literal:
		return Node.Literal;

	case ENodeKind::Self:
		return FValue::MakeObject(Context.Self);

	case ENodeKind::Viewer:
		return FValue::MakeObject(Context.Viewer);

	case ENodeKind::Time:
		return FValue::MakeNumber(Context.Time);

	case ENodeKind::Named:
		if (Context.NamedValues != nullptr)
		{
			const FExpressionNode* LetRoot = Node.Children[0].Get();
			if (const FNamedValue* Cached = Context.NamedValues->Find(LetRoot))
			{
				SetError(OutError, Cached->Error);
				return Cached->Value;
			}
			FNamedValue Named;
			Named.Value = EvaluateNode(*LetRoot, Context, Named.Error);
			SetError(OutError, Named.Error);
			const FValue Value = Named.Value;
			Context.NamedValues->Add(LetRoot, MoveTemp(Named));
			return Value;
		}
		return EvaluateNode(*Node.Children[0], Context, OutError);

	case ENodeKind::ColumnRef:
		return Context.ColumnValues != nullptr && Context.ColumnValues->IsValidIndex(Node.IndexNumber)
			? (*Context.ColumnValues)[Node.IndexNumber]
			: FValue::MakeNull();

	case ENodeKind::Member:
		if (Context.Variables != nullptr && Node.bImplicitSelf)
		{
			if (const FValue* Variable = Context.Variables->Find(Node.Name))
			{
				return *Variable;
			}
		}
		return ResolveOnBase(Node, Context, OutError);

	case ENodeKind::Call:
		return CallFunction(EvaluateNode(*Node.Children[0], Context, OutError), Node, OutError);

	case ENodeKind::Builtin:
		return ResolveBuiltin(EvaluateNode(*Node.Children[0], Context, OutError), Node.Builtin, OutError);

	case ENodeKind::Index:
	case ENodeKind::ComponentLookup:
		return ResolveOnBase(Node, Context, OutError);

	case ENodeKind::Function:
	{
		TArray<FValue, TInlineAllocator<4>> Arguments;
		for (const TSharedPtr<const FExpressionNode>& Child : Node.Children)
		{
			Arguments.Add(EvaluateNode(*Child, Context, OutError));
		}
		return EvaluateFunction(Node.Function, Arguments, OutError);
	}

	case ENodeKind::Unary:
		return EvaluateUnary(Node.Operator, EvaluateNode(*Node.Children[0], Context, OutError), OutError);

	case ENodeKind::Binary:
	{
		const FValue Left = EvaluateNode(*Node.Children[0], Context, OutError);
		if (Node.Operator == EOperator::And)
		{
			return FValue::MakeBool(Left.IsTruthy() && EvaluateNode(*Node.Children[1], Context, OutError).IsTruthy());
		}
		if (Node.Operator == EOperator::Or)
		{
			return FValue::MakeBool(Left.IsTruthy() || EvaluateNode(*Node.Children[1], Context, OutError).IsTruthy());
		}
		return EvaluateBinary(Node.Operator, Left, EvaluateNode(*Node.Children[1], Context, OutError), OutError);
	}

	case ENodeKind::Ternary:
		return EvaluateNode(*Node.Children[0], Context, OutError).IsTruthy()
			? EvaluateNode(*Node.Children[1], Context, OutError)
			: EvaluateNode(*Node.Children[2], Context, OutError);

	default:
		return FValue::MakeNull();
	}
}

} // namespace UE::LiveDebugView::Private
