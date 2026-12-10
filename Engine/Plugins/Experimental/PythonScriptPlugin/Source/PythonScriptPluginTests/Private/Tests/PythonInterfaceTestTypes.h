// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "UObject/Interface.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "PythonInterfaceTestTypes.generated.h"

/** The base class for the Python test classes. Has an event of its own, for the tests of parent class events. */
UCLASS(Blueprintable, Abstract)
class UPyInterfaceTestBase : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Test")
	int32 PyInterfaceTestParentEvent(int32 Value);
};

UINTERFACE(Blueprintable)
class UPyInterfaceTestAnswer : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestAnswer
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Test")
	int32 PyInterfaceTestAnswer(int32 Value);
};

/** A child of UPyInterfaceTestAnswer. A class listing both interfaces should see one event, not two. */
UINTERFACE(Blueprintable)
class UPyInterfaceTestAnswerChild : public UPyInterfaceTestAnswer
{
	GENERATED_BODY()
};

class IPyInterfaceTestAnswerChild : public IPyInterfaceTestAnswer
{
	GENERATED_BODY()
};

/** A second interface, for testing a class that implements two. */
UINTERFACE(Blueprintable)
class UPyInterfaceTestName : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestName
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Test")
	FString PyInterfaceTestName();
};

/** An interface with a BlueprintNativeEvent, which C++ classes implement by overriding the _Implementation function. */
UINTERFACE(Blueprintable)
class UPyInterfaceTestNative : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestNative
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category = "Python|Test")
	int32 PyInterfaceTestNativeAnswer(int32 Value);
};

/** Declares an event with the same name as UPyInterfaceTestAnswer's. A class can't implement both. */
UINTERFACE(Blueprintable)
class UPyInterfaceTestClash : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestClash
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Test")
	int32 PyInterfaceTestAnswer(int32 Value);
};

/**
 * Interfaces that only C++ can implement, so a Python class that lists one is refused. Each has a
 * BlueprintCallable function because Python only exposes interfaces that have one.
 */
UINTERFACE(NotBlueprintable)
class UPyInterfaceTestNotBlueprintable : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestNotBlueprintable
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	virtual int32 PyInterfaceTestNotBlueprintableValue() const
	{
		return 0;
	}
};

UINTERFACE(meta = (CannotImplementInterfaceInBlueprint))
class UPyInterfaceTestCppOnly : public UInterface
{
	GENERATED_BODY()
};

class IPyInterfaceTestCppOnly
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Python|Test")
	virtual int32 PyInterfaceTestCppOnlyValue() const
	{
		return 0;
	}
};

/** A C++ class that implements the native event, for a Python class to derive from. */
UCLASS()
class UPyInterfaceTestNativeImplementer : public UPyInterfaceTestBase, public IPyInterfaceTestNative
{
	GENERATED_BODY()

public:
	virtual int32 PyInterfaceTestNativeAnswer_Implementation(int32 Value) override
	{
		return Value * 10;
	}
};

/** A base class that prohibits its subclasses from implementing IPyInterfaceTestName. */
UCLASS(Blueprintable, Abstract, meta = (ProhibitedInterfaces = "IPyInterfaceTestName"))
class UPyInterfaceTestProhibitingBase : public UPyInterfaceTestBase
{
	GENERATED_BODY()
};

/** Holds an object in a property, to test that reinstancing a reloaded class updates the property. */
UCLASS()
class UPyInterfaceTestHolder : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UObject> Held;
};
