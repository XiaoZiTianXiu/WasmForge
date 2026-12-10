// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimDetailsScopedPropertyChangedEvent.h"

#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"

namespace UE::ControlRigEditor
{
	FAnimDetailsScopedPropertyChangedEvent::FAnimDetailsScopedPropertyChangedEvent(UObject& Object, FProperty& InProperty)
		: Property(InProperty)
	{
		InitObjectToNotify(Object);

		PropertyChain.AddHead(&Property);

		for (UObject* ObjectToNotify : ObjectsToNotify)
		{
			ObjectToNotify->PreEditChange(PropertyChain);
		}
	}

	FAnimDetailsScopedPropertyChangedEvent::FAnimDetailsScopedPropertyChangedEvent(UObject& Object, FStructProperty& InStructProperty, FProperty& InProperty)
		: Property(InProperty)
	{
		InitObjectToNotify(Object);

		PropertyChain.AddHead(&InStructProperty);
		PropertyChain.AddHead(&Property);

		for (UObject* ObjectToNotify : ObjectsToNotify)
		{
			ObjectToNotify->PreEditChange(PropertyChain);
		}
	}

	FAnimDetailsScopedPropertyChangedEvent::FAnimDetailsScopedPropertyChangedEvent(UObject& Object, const FString& InPropertyPath, FProperty& InProperty)
		: Property(InProperty)
	{
		InitObjectToNotify(Object);

		if (InPropertyPath.Contains(TEXT(".")))
		{
			InitPropertyChain(Object, InPropertyPath);
		}
		if (PropertyChain.Num() == 0)
		{
			PropertyChain.AddHead(&Property);
		}

		for (UObject* const ObjectToNotify : ObjectsToNotify)
		{
			ObjectToNotify->PreEditChange(PropertyChain);
		}
	}

	FAnimDetailsScopedPropertyChangedEvent::~FAnimDetailsScopedPropertyChangedEvent()
	{
		FPropertyChangedEvent PropertyChangedEvent(&Property, EPropertyChangeType::ValueSet, MakeArrayView(ObjectsToNotify));

		FPropertyChangedChainEvent PropertyChangedChainEvent(PropertyChain, PropertyChangedEvent);

		for (UObject* ObjectToNotify : ObjectsToNotify)
		{
			ObjectToNotify->PostEditChangeChainProperty(PropertyChangedChainEvent);
		}
	}

	void FAnimDetailsScopedPropertyChangedEvent::InitObjectToNotify(UObject& Object)
	{
		ObjectsToNotify.Add(&Object);

		// Also notify the the actor, its root component and the outer scene component (similar to LiveLink)
		AActor* Actor = Object.IsA(AActor::StaticClass()) ? Cast<AActor>(&Object) : Object.GetTypedOuter<AActor>();
		if (Actor)
		{
			ObjectsToNotify.AddUnique(Actor);

			if (USceneComponent* RootComponent = Actor->GetRootComponent())
			{
				ObjectsToNotify.AddUnique(Actor->GetRootComponent());
			}
		}

		if (USceneComponent* OuterSceneComponent = Object.GetTypedOuter<USceneComponent>())
		{
			ObjectsToNotify.AddUnique(OuterSceneComponent);
		}
	}

	void FAnimDetailsScopedPropertyChangedEvent::InitPropertyChain(UObject& Object, const FString& InPropertyPath)
	{
		auto GetPropertySegmentName = [](const FString& InSegment) -> FString
		{
			FString OutSegmentName = InSegment;
			int32 ArrayIndexStart = INDEX_NONE;
			if (OutSegmentName.FindChar(TEXT('['), ArrayIndexStart))
			{
				OutSegmentName.LeftInline(ArrayIndexStart);
			}
			return OutSegmentName;
		};

		TArray<FString> PropertyPathSegments;
		InPropertyPath.ParseIntoArray(PropertyPathSegments, TEXT("."), true);
		if (PropertyPathSegments.IsEmpty())
		{
			return;
		}

		TArray<FProperty*> ResolvedProperties;
		ResolvedProperties.Reserve(PropertyPathSegments.Num());

		UStruct* Struct = Object.GetClass();
		for (const FString& PropertyPathSegment : PropertyPathSegments)
		{
			if (!Struct)
			{
				return;
			}

			const FString PropertyName = GetPropertySegmentName(PropertyPathSegment);
			FProperty* const ResolvedProperty = FindFProperty<FProperty>(Struct, *PropertyName);
			if (!ResolvedProperty)
			{
				return;
			}

			ResolvedProperties.Add(ResolvedProperty);

			const FStructProperty* const StructProperty = CastField<FStructProperty>(ResolvedProperty);
			Struct = StructProperty ? StructProperty->Struct.Get() : nullptr;
		}

		if (ResolvedProperties.Last() != &Property)
		{
			return;
		}

		for (FProperty* const ResolvedProperty : ResolvedProperties)
		{
			PropertyChain.AddHead(ResolvedProperty);
		}
	}
}
