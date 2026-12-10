// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UserWidgetExtension.h"

#include "ContextDataWidgetExtension.generated.h"

/**
 * This extention holds info that can be used to resolve vms that use the context creation type.
 */
UCLASS()
class UContextDataWidgetExtension : public UUserWidgetExtension
{
	GENERATED_BODY()
	
public:
	template <typename DataType>
	DataType* FindData() const
	{
		return CastChecked<DataType>(FindData(DataType::StaticClass()), ECastCheckedType::NullAllowed);
	}

	UObject* FindData(const UClass* Class) const
	{
		for (UObject* Data : ContextData)
		{
			if (Data && Data->IsA(Class)) // Can become null from GC
			{
				return Data;
			}
		}
		return nullptr;
	}

	void AddData(UObject* Data)
	{
		// Todo: Support multiple instances? What about existing data that is of this type?
		if (ensure(Data) && ensure(!FindData(Data->GetClass())))
		{
			ContextData.Add(Data);
		}
	}

	const UUserWidget* GetContextWidget() const
	{
		return ContextWidget;
	}

	void SetContextWidget(const UUserWidget* Widget)
	{
		ensure(!ContextWidget);
		ContextWidget = Widget;
	}

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> ContextData;

	UPROPERTY(Transient)
	TObjectPtr<const UUserWidget> ContextWidget;
};
