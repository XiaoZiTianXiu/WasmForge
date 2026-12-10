// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugExpressionNodes.h"

#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Math/Box.h"
#include "Math/Transform.h"

namespace UE::LiveDebugView
{

namespace Private
{

constexpr FFunctionInfo FunctionTable[] = {
	{ TEXT("distance"), EFunction::Distance, 2, TEXT("$distance(a, b): metres between two locations or actors") },
	{ TEXT("distance2d"), EFunction::Distance2D, 2, TEXT("$distance2d(a, b): horizontal metres between two locations or actors") },
	{ TEXT("angle"), EFunction::Angle, 2, TEXT("$angle(a, b): degrees between a's forward and the direction to b") },
	{ TEXT("len"), EFunction::Len, 1, TEXT("$len(x): length of a vector or a string") },
	{ TEXT("vec"), EFunction::Vec, 3, TEXT("$vec(x, y, z): a vector") },
	{ TEXT("min"), EFunction::Min, 2, TEXT("$min(a, b)") },
	{ TEXT("max"), EFunction::Max, 2, TEXT("$max(a, b)") },
	{ TEXT("clamp"), EFunction::Clamp, 3, TEXT("$clamp(x, low, high)") },
	{ TEXT("abs"), EFunction::Abs, 1, TEXT("$abs(x)") },
	{ TEXT("round"), EFunction::Round, 1, TEXT("$round(x)") },
	{ TEXT("isvalid"), EFunction::IsValid, 1, TEXT("$isvalid(x): false for null and destroyed objects") },
	{ TEXT("contains"), EFunction::Contains, 2, TEXT("$contains(text, part): case-insensitive substring test") },
	{ TEXT("str"), EFunction::Str, 1, TEXT("$str(x): x as display text") },
	{ TEXT("format"), EFunction::Format, 2, TEXT("$format(x, \"%.1f m\"): a number with a printf-style format") },
	{ TEXT("lerpcolor"), EFunction::LerpColor, 3, TEXT("$lerpcolor(t, \"Green\", \"Red\"): blends two colours, t from 0 to 1") },
	{ TEXT("strip"), EFunction::Strip, 3, TEXT("$strip(text, \"IB_\", \"_C\"): text without that prefix and suffix, where present") }
};

constexpr FBuiltinInfo BuiltinTable[] = {
	{ TEXT("Name"), EBuiltin::Name, TEXT("$Name: object name") },
	{ TEXT("Class"), EBuiltin::Class, TEXT("$Class: class name") },
	{ TEXT("Path"), EBuiltin::Path, TEXT("$Path: full object path") },
	{ TEXT("Location"), EBuiltin::Location, TEXT("$Location: world location of an actor or scene component") },
	{ TEXT("Rotation"), EBuiltin::Rotation, TEXT("$Rotation: world rotation of an actor or scene component") },
	{ TEXT("Forward"), EBuiltin::Forward, TEXT("$Forward: forward direction of an actor or scene component") },
	{ TEXT("Velocity"), EBuiltin::Velocity, TEXT("$Velocity: velocity of an actor or scene component") },
	{ TEXT("Owner"), EBuiltin::Owner, TEXT("$Owner: an actor's owner, or a component's owning actor") },
	{ TEXT("Pawn"), EBuiltin::Pawn, TEXT("$Pawn: a pawn itself, or a controller's pawn") },
	{ TEXT("Controller"), EBuiltin::Controller, TEXT("$Controller: a controller itself, or a pawn's controller") },
	{ TEXT("BoundsCenter"), EBuiltin::BoundsCenter, TEXT("$BoundsCenter: world centre of an actor's (colliding components) or scene component's bounds, oriented with $Rotation") },
	{ TEXT("BoundsExtent"), EBuiltin::BoundsExtent, TEXT("$BoundsExtent: half size (cm) of those bounds along the object's own axes") }
};

/** Bounds in the object's own space, so a rotated volume gives a tight box rather than its world-aligned hull. */
bool TryGetOrientedBounds(const UObject& Object, FVector& OutCenter, FVector& OutExtent)
{
	FBox LocalBox(ForceInit);
	FTransform Transform;
	if (const AActor* Actor = Cast<AActor>(&Object))
	{
		// Like AActor::CalculateComponentsBoundingBoxInLocalSpace, in one pass for both the colliding and the full box.
		Transform = Actor->GetActorTransform();
		const FTransform WorldToActor = Transform.Inverse();
		FBox CollidingBox(ForceInit);
		Actor->ForEachComponent<UPrimitiveComponent>(/*bIncludeFromChildActors*/ false, [&WorldToActor, &CollidingBox, &LocalBox](const UPrimitiveComponent* Primitive)
		{
			// Reading the bounds of an asset that is compiling can deadlock the game thread against its build worker.
			if (Primitive->IsRegistered() && !Primitive->IsCompiling())
			{
				const FBox Box = Primitive->CalcBounds(Primitive->GetComponentTransform() * WorldToActor).GetBox();
				LocalBox += Box;
				if (Primitive->IsCollisionEnabled())
				{
					CollidingBox += Box;
				}
			}
		});
		// Colliding components only when there are any: pawns carry invisible components (widgets, effects) whose bounds can be hundreds of metres.
		if (CollidingBox.IsValid)
		{
			LocalBox = CollidingBox;
		}
	}
	else if (const USceneComponent* SceneComponent = Cast<USceneComponent>(&Object))
	{
		const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(SceneComponent);
		if (Primitive == nullptr || !Primitive->IsCompiling())
		{
			LocalBox = SceneComponent->CalcBounds(FTransform::Identity).GetBox();
		}
		Transform = SceneComponent->GetComponentTransform();
	}

	if (!LocalBox.IsValid)
	{
		return false;
	}
	OutCenter = Transform.TransformPosition(LocalBox.GetCenter());
	// Local-space bounds leave out the object's own scale.
	OutExtent = LocalBox.GetExtent() * Transform.GetScale3D().GetAbs();
	return true;
}

TConstArrayView<FFunctionInfo> GetFunctionInfos()
{
	return FunctionTable;
}

TConstArrayView<FBuiltinInfo> GetBuiltinInfos()
{
	return BuiltinTable;
}

const FFunctionInfo* FindFunctionInfo(const FString& Name)
{
	return GetFunctionInfos().FindByPredicate([&Name](const FFunctionInfo& Info) { return Name.Equals(Info.Name, ESearchCase::IgnoreCase); });
}

const FBuiltinInfo* FindBuiltinInfo(const FString& Name)
{
	return GetBuiltinInfos().FindByPredicate([&Name](const FBuiltinInfo& Info) { return Name.Equals(Info.Name, ESearchCase::IgnoreCase); });
}

FString ListFunctionNames()
{
	TArray<FString> Names;
	for (const FFunctionInfo& Info : GetFunctionInfos())
	{
		Names.Add(FString(TEXT("$")) + Info.Name);
	}
	return FString::Join(Names, TEXT(" "));
}

FString ListBuiltinNames()
{
	TArray<FString> Names;
	for (const FBuiltinInfo& Info : GetBuiltinInfos())
	{
		Names.Add(FString(TEXT("$")) + Info.Name);
	}
	return FString::Join(Names, TEXT(" "));
}

FValue EvaluateFunction(EFunction Function, TConstArrayView<FValue> Arguments, FString& OutError)
{
	// The bind stage has already checked the argument count against the registry.
	auto Number = [&Arguments](int32 Index, double& OutNumber)
	{
		return Arguments[Index].TryGetNumber(OutNumber);
	};

	switch (Function)
	{
	case EFunction::IsValid:
		return FValue::MakeBool(!Arguments[0].IsNull());

	case EFunction::Distance:
	case EFunction::Distance2D:
	{
		FVector From;
		FVector To;
		if (!Arguments[0].TryGetLocation(From) || !Arguments[1].TryGetLocation(To))
		{
			return FValue::MakeNull();
		}
		const double Centimeters = Function == EFunction::Distance ? FVector::Dist(From, To) : FVector::Dist2D(From, To);
		return FValue::MakeNumber(Centimeters / 100.0);
	}

	case EFunction::Angle:
	{
		FVector Origin;
		FVector Forward;
		FVector Target;
		if (!Arguments[0].TryGetLocation(Origin) || !Arguments[0].TryGetDirection(Forward) || !Arguments[1].TryGetLocation(Target))
		{
			return FValue::MakeNull();
		}
		const FVector ToTarget = (Target - Origin).GetSafeNormal();
		Forward = Forward.GetSafeNormal();
		// Without a facing, or at the same point as the target, there's no angle.
		if (ToTarget.IsZero() || Forward.IsZero())
		{
			return FValue::MakeNull();
		}
		return FValue::MakeNumber(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, ToTarget), -1.0, 1.0))));
	}

	case EFunction::Len:
		if (const FVector* Vector = Arguments[0].TryGetVector())
		{
			return FValue::MakeNumber(Vector->Size());
		}
		if (const FString* String = Arguments[0].TryGetString())
		{
			return FValue::MakeNumber(String->Len());
		}
		return FValue::MakeNull();

	case EFunction::Vec:
	{
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;
		return Number(0, X) && Number(1, Y) && Number(2, Z) ? FValue::MakeVector(FVector(X, Y, Z)) : FValue::MakeNull();
	}

	case EFunction::Min:
	case EFunction::Max:
	{
		double A = 0.0;
		double B = 0.0;
		if (!Number(0, A) || !Number(1, B))
		{
			return FValue::MakeNull();
		}
		return FValue::MakeNumber(Function == EFunction::Min ? FMath::Min(A, B) : FMath::Max(A, B));
	}

	case EFunction::Clamp:
	{
		double Value = 0.0;
		double Low = 0.0;
		double High = 0.0;
		return Number(0, Value) && Number(1, Low) && Number(2, High) ? FValue::MakeNumber(FMath::Clamp(Value, Low, High)) : FValue::MakeNull();
	}

	case EFunction::Abs:
	case EFunction::Round:
	{
		double Value = 0.0;
		if (!Number(0, Value))
		{
			return FValue::MakeNull();
		}
		return FValue::MakeNumber(Function == EFunction::Abs ? FMath::Abs(Value) : FMath::RoundToDouble(Value));
	}

	case EFunction::Contains:
		// Null displays as "-", which would otherwise match any text with a hyphen.
		if (Arguments[0].IsNull() || Arguments[1].IsNull())
		{
			return FValue::MakeBool(false);
		}
		return FValue::MakeBool(Arguments[0].ToDisplayString().Contains(Arguments[1].ToDisplayString(), ESearchCase::IgnoreCase));

	case EFunction::Str:
		return FValue::MakeString(Arguments[0].ToDisplayString());

	case EFunction::Format:
		return FValue::MakeString(Arguments[0].ToDisplayString(Arguments[1].ToDisplayString()));

	case EFunction::LerpColor:
	{
		double Alpha = 0.0;
		FColor From;
		FColor To;
		if (!Number(0, Alpha) || !ParseColor(Arguments[1].ToDisplayString(), From) || !ParseColor(Arguments[2].ToDisplayString(), To))
		{
			return FValue::MakeNull();
		}
		const FLinearColor Blended = FLinearColor::LerpUsingHSV(FLinearColor(From), FLinearColor(To), FMath::Clamp(static_cast<float>(Alpha), 0.0f, 1.0f));
		return FValue::MakeString(TEXT("#") + Blended.ToFColor(true).ToHex());
	}

	case EFunction::Strip:
	{
		if (Arguments[0].IsNull())
		{
			return FValue::MakeNull();
		}
		FString Text = Arguments[0].ToDisplayString();
		// Null displays as "-", which must not be stripped as a prefix or suffix.
		const FString Prefix = Arguments[1].IsNull() ? FString() : Arguments[1].ToDisplayString();
		const FString Suffix = Arguments[2].IsNull() ? FString() : Arguments[2].ToDisplayString();
		if (!Prefix.IsEmpty() && Text.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			Text.RightChopInline(Prefix.Len(), EAllowShrinking::No);
		}
		if (!Suffix.IsEmpty() && Text.EndsWith(Suffix, ESearchCase::CaseSensitive))
		{
			Text.LeftChopInline(Suffix.Len(), EAllowShrinking::No);
		}
		return FValue::MakeString(MoveTemp(Text));
	}

	default:
		SetError(OutError, TEXT("Internal error: unhandled function"));
		return FValue::MakeNull();
	}
}

FValue ResolveBuiltin(const FValue& Base, EBuiltin Builtin, FString& OutError)
{
	UObject* Object = Base.GetObject();
	if (Object == nullptr)
	{
		if (!Base.IsNull())
		{
			const FBuiltinInfo* Info = GetBuiltinInfos().FindByPredicate([Builtin](const FBuiltinInfo& Candidate) { return Candidate.Builtin == Builtin; });
			SetError(OutError, FString::Printf(TEXT("$%s needs an object, not %s"), Info != nullptr ? Info->Name : TEXT("?"), *Base.ToDisplayString()));
		}
		return FValue::MakeNull();
	}

	AActor* Actor = Cast<AActor>(Object);
	const USceneComponent* SceneComponent = Cast<USceneComponent>(Object);

	switch (Builtin)
	{
	case EBuiltin::Name:
		return FValue::MakeString(Object->GetName());

	case EBuiltin::Class:
		return FValue::MakeString(Object->GetClass()->GetName());

	case EBuiltin::Path:
		return FValue::MakeString(Object->GetPathName());

	case EBuiltin::Location:
	{
		FVector Location;
		return Base.TryGetLocation(Location) ? FValue::MakeVector(Location) : FValue::MakeNull();
	}

	case EBuiltin::Forward:
	{
		FVector Direction;
		return Base.TryGetDirection(Direction) ? FValue::MakeVector(Direction) : FValue::MakeNull();
	}

	case EBuiltin::Rotation:
		if (Actor != nullptr)
		{
			return FValue::MakeRotator(Actor->GetActorRotation());
		}
		return SceneComponent != nullptr ? FValue::MakeRotator(SceneComponent->GetComponentRotation()) : FValue::MakeNull();

	case EBuiltin::Velocity:
		if (Actor != nullptr)
		{
			return FValue::MakeVector(Actor->GetVelocity());
		}
		return SceneComponent != nullptr ? FValue::MakeVector(SceneComponent->GetComponentVelocity()) : FValue::MakeNull();

	case EBuiltin::Owner:
	{
		if (Actor != nullptr)
		{
			return FValue::MakeObject(Actor->GetOwner());
		}
		const UActorComponent* Component = Cast<UActorComponent>(Object);
		return Component != nullptr ? FValue::MakeObject(Component->GetOwner()) : FValue::MakeNull();
	}

	case EBuiltin::Pawn:
	{
		if (APawn* Pawn = Cast<APawn>(Object))
		{
			return FValue::MakeObject(Pawn);
		}
		const AController* Controller = Cast<AController>(Object);
		return Controller != nullptr ? FValue::MakeObject(Controller->GetPawn()) : FValue::MakeNull();
	}

	case EBuiltin::Controller:
	{
		if (AController* Controller = Cast<AController>(Object))
		{
			return FValue::MakeObject(Controller);
		}
		const APawn* Pawn = Cast<APawn>(Object);
		return Pawn != nullptr ? FValue::MakeObject(Pawn->GetController()) : FValue::MakeNull();
	}

	case EBuiltin::BoundsCenter:
	case EBuiltin::BoundsExtent:
	{
		FVector Center;
		FVector Extent;
		if (!TryGetOrientedBounds(*Object, Center, Extent))
		{
			return FValue::MakeNull();
		}
		return FValue::MakeVector(Builtin == EBuiltin::BoundsCenter ? Center : Extent);
	}

	default:
		SetError(OutError, TEXT("Internal error: unhandled builtin"));
		return FValue::MakeNull();
	}
}

} // namespace Private

FString GetExpressionReference()
{
	TArray<FString> Lines;
	Lines.Add(TEXT("builtins (on the row, or after a dot on any object: Controller.$Pawn):"));
	Lines.Add(TEXT("  $Self: the row  $Viewer: the player the view is evaluated for  $Time: world time in seconds"));
	for (const Private::FBuiltinInfo& Info : Private::GetBuiltinInfos())
	{
		Lines.Add(FString(TEXT("  ")) + Info.Usage);
	}
	Lines.Add(TEXT("functions:"));
	for (const Private::FFunctionInfo& Info : Private::GetFunctionInfos())
	{
		Lines.Add(FString(TEXT("  ")) + Info.Usage);
	}
	return FString::Join(Lines, TEXT("\n"));
}

bool ParseColor(const FString& Text, FColor& OutColor)
{
	static const TMap<FString, FColor> NamedColors = {
		{ TEXT("red"), FColor::Red },
		{ TEXT("green"), FColor::Green },
		{ TEXT("blue"), FColor::Blue },
		{ TEXT("yellow"), FColor::Yellow },
		{ TEXT("cyan"), FColor::Cyan },
		{ TEXT("magenta"), FColor::Magenta },
		{ TEXT("orange"), FColor::Orange },
		{ TEXT("purple"), FColor::Purple },
		{ TEXT("white"), FColor::White },
		{ TEXT("black"), FColor::Black },
		{ TEXT("silver"), FColor::Silver },
		{ TEXT("grey"), FColor(128, 128, 128) },
		{ TEXT("gray"), FColor(128, 128, 128) },
		{ TEXT("turquoise"), FColor::Turquoise },
		{ TEXT("emerald"), FColor::Emerald }
	};

	const FString Trimmed = Text.TrimStartAndEnd();
	if (const FColor* Named = NamedColors.Find(Trimmed.ToLower()))
	{
		OutColor = *Named;
		return true;
	}
	if (Trimmed.StartsWith(TEXT("#")) && (Trimmed.Len() == 7 || Trimmed.Len() == 9))
	{
		for (int32 Index = 1; Index < Trimmed.Len(); ++Index)
		{
			if (!FChar::IsHexDigit(Trimmed[Index]))
			{
				return false;
			}
		}
		OutColor = FColor::FromHex(Trimmed);
		return true;
	}
	return false;
}

} // namespace UE::LiveDebugView
