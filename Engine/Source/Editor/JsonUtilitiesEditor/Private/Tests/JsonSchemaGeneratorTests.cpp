// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "JsonSchemaGeneratorTests.h"

#include "Features/IModularFeatures.h"
#include "JsonUtilitiesModularFeature.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "Tests/AutomationEditorCommon.h"
#endif

#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/UniquePtr.h"
#include "UObject/VerseStringProperty.h"

#include <type_traits>


// Expected values.

// Tests.

#if WITH_DEV_AUTOMATION_TESTS

#define DEBUG_PRINT_JSONS_TO_LOG 0


BEGIN_DEFINE_SPEC(FJsonSchemaGeneratorSpec, "System.Engine.JsonUtilities.JsonSchemaGenerator",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FJsonSchemaGeneratorSpec)

void TestBasics(
	FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Type, const FString& Description,
	const TOptional<FString>& Title = TOptional<FString>())
{
	Test.TestTrue("Valid schema", Schema.IsValid());
	if (!Schema.IsValid())
	{
		return;
	}
	FString FieldType;
	Test.TestEqual("Type", Schema->TryGetStringField(TEXT("type"), FieldType), !Type.IsEmpty());
	if (!Type.IsEmpty())
	{
		Test.TestEqual("Type", Type, FieldType);
	}
	FString FieldDescription;
	Test.TestEqual("Description", Schema->TryGetStringField(TEXT("description"), FieldDescription), !Description.IsEmpty());
	if (!Description.IsEmpty())
	{
		Test.TestEqual("Description", Description, FieldDescription);
	}
	FString FieldTitle;
	Test.TestEqual("Title", Schema->TryGetStringField(TEXT("title"), FieldTitle), (bool)Title);
	if (Title)
	{
		Test.TestEqual("Title", Title.GetValue(), FieldTitle);
	}
}

void TestFloat(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description,
	TOptional<float> Min = TOptional<float>(), TOptional<float> Max = TOptional<float>(), TOptional<float> Default = TOptional<float>())
{
	TestBasics(Test, Schema, "number", Description);
	float FieldMin;
	Test.TestEqual("Min", Schema->TryGetNumberField(TEXT("minimum"), FieldMin), (bool)Min);
	if (Min)
	{		
		Test.TestEqual("Min", Min.GetValue(), FieldMin);
	}
	float FieldMax;
	Test.TestEqual("Max", Schema->TryGetNumberField(TEXT("maximum"), FieldMax), (bool)Max);
	if (Max)
	{		
		Test.TestEqual("Max", Max.GetValue(), FieldMax);
	}
	float FieldDefault;
	Test.TestEqual("Default", Schema->TryGetNumberField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		Test.TestEqual("Default", Default.GetValue(), FieldDefault);
	}
}

void TestInteger(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description,
	TOptional<int32> Min = TOptional<int32>(), TOptional<int32> Max = TOptional<int32>(), TOptional<int32> Default = TOptional<int32>())
{
	TestBasics(Test, Schema, "integer", Description);
	int FieldMin;
	Test.TestEqual("Min", Schema->TryGetNumberField(TEXT("minimum"), FieldMin), (bool)Min);
	if (Min)
	{
		Test.TestEqual("Min", Min.GetValue(), FieldMin);
	}
	int FieldMax;
	Test.TestEqual("Max", Schema->TryGetNumberField(TEXT("maximum"), FieldMax), (bool)Max);
	if (Max)
	{
		Test.TestEqual("Max", Max.GetValue(), FieldMax);
	}
	int FieldDefault;
	Test.TestEqual("Default", Schema->TryGetNumberField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		Test.TestEqual("Default", Default.GetValue(), FieldDefault);
	}
}

void TestBoolean(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<bool> Default = TOptional<bool>())
{
	TestBasics(Test, Schema, "boolean", Description);
	bool FieldDefault;
	Test.TestEqual("Default", Schema->TryGetBoolField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		Test.TestEqual("Default", Default.GetValue(), FieldDefault);
	}
}

void TestString(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FString> Default = TOptional<FString>())
{
	TestBasics(Test, Schema, "string", Description);
	FString FieldDefault;
	Test.TestEqual("Default", Schema->TryGetStringField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		Test.TestEqual("Default", Default.GetValue(), FieldDefault);
	}
}

void TestObjectRef(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, const FString& Title, bool HasNullDefault)
{
	TestBasics(Test, Schema, "string", Description, Title);
	TSharedPtr<FJsonValue> Default = Schema->TryGetField(TEXT("default"));
	Test.TestEqual("Default", Default.IsValid(), HasNullDefault);
	if (Default.IsValid())
	{				
		Test.TestTrue("Default", Default->IsNull());		
	}
}

void TestClassRef(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, bool HasNullDefault)
{
	TestBasics(Test, Schema, "string", Description, FString("Class"));
	TSharedPtr<FJsonValue> Default = Schema->TryGetField(TEXT("default"));
	Test.TestEqual("Default", Default.IsValid(), HasNullDefault);
	if (Default.IsValid())
	{
		Test.TestTrue("Default", Default->IsNull());
	}
}

void TestEnum(
	FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, const FString& Title,
	const TArray<FString>& Enums, TOptional<FString> Default = TOptional<FString>())
{
	TestBasics(Test, Schema, "string", Description, Title);
	TArray<FString> FieldEnums;
	Test.TestEqual("Enums", Schema->TryGetStringArrayField(TEXT("enum"), FieldEnums), !Enums.IsEmpty());
	if (!Enums.IsEmpty())
	{
		Test.TestEqual("Enums", Enums, FieldEnums);
	}
	FString FieldDefault;
	Test.TestEqual("Default", Schema->TryGetStringField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		Test.TestEqual("Default", Default.GetValue(), FieldDefault);
	}
}

void TestRequired(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const TArray<FString>& Required)
{
	TArray<FString> RequiredField;	
	Test.TestEqual("Required", Schema->TryGetStringArrayField(TEXT("required"), RequiredField), !Required.IsEmpty());
	if (!Required.IsEmpty())
	{
		Test.TestEqual("Required", Required.Num(), RequiredField.Num());
		for (auto& Item : Required)
		{
			Test.TestTrue("Required", RequiredField.Contains(Item));
		}
	}
}

template <typename T>
void TestNumericProperties(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const TArray<FString>& PropertyNames, const TArray<FString>& PropertyDescriptions,
	TOptional<T> Min = TOptional<T>(), TOptional<T> Max = TOptional<T>(), const TArray<TOptional<T>>& PropertyDefaults = TArray<TOptional<T>>())
{
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	Test.TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
	if (Properties)
	{
		Test.TestEqual("Properties", Properties->Get()->Values.Num(), PropertyNames.Num());
		for (int PropIndex = 0; PropIndex < PropertyNames.Num(); ++PropIndex)
		{
			FString PropertyName = PropertyNames[PropIndex];
			FString PropertyDescription = PropIndex < PropertyDescriptions.Num() ? PropertyDescriptions[PropIndex] : "";
			TOptional<T> PropertyDefault = PropIndex < PropertyDefaults.Num() ? PropertyDefaults[PropIndex] : TOptional<T>();
			const TSharedPtr<FJsonObject>* Property = nullptr;
			Test.TestTrue("Properties", Properties->Get()->TryGetObjectField(PropertyName, Property));
			if (Property)
			{
				if constexpr (std::is_integral_v<T>)
				{
					TestInteger(Test, *Property, PropertyDescription, Min, Max, PropertyDefault);
				}
				else
				{
					TestFloat(Test, *Property, PropertyDescription, Min, Max, PropertyDefault);
				}
			}
		}
	}
}

void TestVector(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FVector> Default = TOptional<FVector>(), bool bDefaultOverriddenByEnclosingStruct = false)
{
	TestBasics(Test, Schema, "object", Description, FString("Vector"));
	TArray<FString> PropertyNames({ "x", "y", "z" });
	if (bDefaultOverriddenByEnclosingStruct)
	{
		// The enclosing struct defaults the vector to something other than FVector's own default, so a
		// default-constructed destination holds the enclosing value: x/y/z advertise no default, and stay optional.
		TestNumericProperties<float>(Test, Schema, PropertyNames, TArray<FString>());
		TestRequired(Test, Schema, TArray<FString>());
	}
	else
	{
		// FVector is zero-constructed, so each member's real default-constructed value (0) is now its own
		// "default", and none of x/y/z are required.
		TestNumericProperties<float>(Test, Schema, PropertyNames, TArray<FString>(), TOptional<float>(), TOptional<float>(),
			TArray<TOptional<float>>({ 0.f, 0.f, 0.f }));
		TestRequired(Test, Schema, TArray<FString>());
	}

	const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
	Test.TestEqual("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault), (bool)Default);
	if(Default)
	{
		if (FieldDefault)
		{
			Test.TestEqual("Default", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			for (int PropIndex = 0; PropIndex < PropertyNames.Num(); ++PropIndex)
			{
				float PropertyValue;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetNumberField(PropertyNames[PropIndex], PropertyValue));
				Test.TestEqual("Default", PropertyValue, (float)Default.GetValue()[PropIndex]);
			}
		}
	}
}

void TestQuat(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FQuat> Default = TOptional<FQuat>())
{
	TestBasics(Test, Schema, "object", Description, FString("Quat"));
	TArray<FString> PropertyNames({ "x", "y", "z", "w"});
	// FQuat's reflected default comes from its ForceInit constructor: identity (0,0,0,1), not zero.
	TestNumericProperties<float>(Test, Schema, PropertyNames, TArray<FString>(), TOptional<float>(), TOptional<float>(),
		TArray<TOptional<float>>({ 0.f, 0.f, 0.f, 1.f }));
	TestRequired(Test, Schema, TArray<FString>());

	const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
	Test.TestEqual("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		if (FieldDefault)
		{
			Test.TestEqual("Default", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			for (auto& PropertyName : PropertyNames)
			{
				double PropertyValue;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetNumberField(PropertyName, PropertyValue));
				if (PropertyName == "x")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().X);
				}
				else if (PropertyName == "y")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().Y);
				}
				else if (PropertyName == "z")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().Z);
				}
				else if (PropertyName == "w")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().W);
				}
			}
		}
	}
}

void TestRotator(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FRotator> Default = TOptional<FRotator>())
{
	TestBasics(Test, Schema, "object", Description, FString("Rotator"));
	TArray<FString> PropertyNames({ "yaw", "pitch", "roll" });
	TArray<FString> PropertyDescriptions(
		{
			"Yaw (degrees) around Z axis",
			"Pitch (degrees) around Y axis",
			"Roll (degrees) around X axis"
		});
	// FRotator is zero-constructed, so each member's real default-constructed value (0) is now its own
	// "default", and none of yaw/pitch/roll are required.
	TestNumericProperties<float>(Test, Schema, PropertyNames, PropertyDescriptions, TOptional<float>(), TOptional<float>(),
		TArray<TOptional<float>>({ 0.f, 0.f, 0.f }));
	TestRequired(Test, Schema, TArray<FString>());

	const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
	Test.TestEqual("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		if (FieldDefault)
		{
			Test.TestEqual("Default", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			for (auto& PropertyName : PropertyNames)
			{
				double PropertyValue;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetNumberField(PropertyName, PropertyValue));				
				if (PropertyName == "yaw")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().Yaw);
				}
				else if (PropertyName == "pitch")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().Pitch);
				}
				else if (PropertyName == "roll")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().Roll);
				}
			}
		}
	}
}

void TestTransform(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FTransform> Default = TOptional<FTransform>())
{
	TestBasics(Test, Schema, "object", Description, FString("Transform"));
	TArray<FString> PropertyNames({ "translation", "rotation", "scale3D" });
	TestRequired(Test, Schema, TArray<FString>());

	const TSharedPtr<FJsonObject>* Properties = nullptr;
	Test.TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
	if (Properties)
	{
		Test.TestEqual("Properties", Properties->Get()->Values.Num(), PropertyNames.Num());
		const TSharedPtr<FJsonObject>* Translation = nullptr;
		Test.TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("translation"), Translation));
		if (Translation)
		{
			TestVector(Test, *Translation, "Translation of this transformation, as a vector.", FVector::ZeroVector);
		}

		const TSharedPtr<FJsonObject>* Quat = nullptr;
		Test.TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("rotation"), Quat));
		if (Quat)
		{
			// FQuat's reflected default comes from its ForceInit constructor: identity (0,0,0,1), not zero.
			TestQuat(Test, *Quat, "Rotation of this transformation, as a quaternion.", FQuat(0.0, 0.0, 0.0, 1.0));
		}

		const TSharedPtr<FJsonObject>* Scale = nullptr;
		Test.TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("scale3D"), Scale));
		if (Scale)
		{
			// An identity FTransform's Scale3D is (1,1,1), not FVector's own default of zero.
			TestVector(Test, *Scale, "3D scale (always applied in local space) as a vector.", FVector::OneVector, true);
		}
	}
	
	if (Default)
	{
		const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
		Test.TestTrue("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault));
		if (FieldDefault)
		{
			Test.TestEqual("Properties", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			{
				const TSharedPtr<FJsonObject>* Translation = nullptr;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetObjectField(TEXT("translation"), Translation));
				if (Translation)
				{
					UScriptStruct* VectorStruct = TBaseStructure<FVector>::Get();
					FVector ParsedVector;
					FJsonObjectConverter::JsonObjectToUStruct(
						Translation->ToSharedRef(),
						VectorStruct,
						&ParsedVector
					);
					Test.TestEqual("Default", ParsedVector, Default.GetValue().GetLocation());
				}
			}
			
			{
				const TSharedPtr<FJsonObject>* Quat = nullptr;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetObjectField(TEXT("rotation"), Quat));
				if (Quat)
				{
					UScriptStruct* QuatStruct = TBaseStructure<FQuat>::Get();
					FQuat ParsedQuat;
					FJsonObjectConverter::JsonObjectToUStruct(
						Quat->ToSharedRef(),
						QuatStruct,
						&ParsedQuat
					);
					Test.TestEqual("Default", ParsedQuat, Default.GetValue().GetRotation());
				}
			}
			
			{
				const TSharedPtr<FJsonObject>* Scale = nullptr;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetObjectField(TEXT("scale3D"), Scale));
				if (Scale)
				{
					UScriptStruct* VectorStruct = TBaseStructure<FVector>::Get();
					FVector ParsedVector;
					FJsonObjectConverter::JsonObjectToUStruct(
						Scale->ToSharedRef(),
						VectorStruct,
						&ParsedVector
					);
					Test.TestEqual("Default", ParsedVector, Default.GetValue().GetScale3D());
				}
			}			
		}
	}	
}

void TestLinearColor(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FLinearColor> Default = TOptional<FLinearColor>())
{
	TestBasics(Test, Schema, "object", Description, FString("LinearColor"));
	TArray<FString> PropertyNames({ "r", "g", "b", "a" });
	// FLinearColor is zero-constructed, so each member's real default-constructed value (0) is now its
	// own "default", and none of r/g/b/a are required.
	TestNumericProperties<float>(Test, Schema, PropertyNames, TArray<FString>(), TOptional<float>(), TOptional<float>(),
		TArray<TOptional<float>>({ 0.f, 0.f, 0.f, 0.f }));
	TestRequired(Test, Schema, TArray<FString>());

	const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
	Test.TestEqual("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		if (FieldDefault)
		{
			Test.TestEqual("Default", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			for (auto& PropertyName : PropertyNames)
			{
				float PropertyValue;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetNumberField(PropertyName, PropertyValue));
				if (PropertyName == "r")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().R);
				}
				else if (PropertyName == "g")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().G);
				}
				else if (PropertyName == "b")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().B);
				}
				else if (PropertyName == "a")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().A);
				}
			}
		}
	}
}

void TestColor(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& Schema, const FString& Description, TOptional<FColor> Default = TOptional<FColor>())
{
	TestBasics(Test, Schema, "object", Description, FString("Color"));
	TArray<FString> PropertyNames({ "r", "g", "b", "a" });
	// FColor is zero-constructed, so each member's real default-constructed value (0) is now its own
	// "default", and none of r/g/b/a are required.
	TestNumericProperties<int32>(Test, Schema, PropertyNames, TArray<FString>(), 0, 255,
		TArray<TOptional<int32>>({ 0, 0, 0, 0 }));
	TestRequired(Test, Schema, TArray<FString>());

	const TSharedPtr<FJsonObject>* FieldDefault = nullptr;
	Test.TestEqual("Default", Schema->TryGetObjectField(TEXT("default"), FieldDefault), (bool)Default);
	if (Default)
	{
		if (FieldDefault)
		{
			Test.TestEqual("Default", FieldDefault->Get()->Values.Num(), PropertyNames.Num());
			for (auto& PropertyName : PropertyNames)
			{
				uint8 PropertyValue;
				Test.TestTrue("Default", FieldDefault->Get()->TryGetNumberField(PropertyName, PropertyValue));
				if (PropertyName == "r")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().R);
				}
				else if (PropertyName == "g")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().G);
				}
				else if (PropertyName == "b")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().B);
				}
				else if (PropertyName == "a")
				{
					Test.TestEqual("Default", PropertyValue, Default.GetValue().A);
				}
			}
		}
	}
}

bool TestCustomCallback(const FProperty* Property, const FString& ParameterDefaultString, const TSharedRef<FJsonObject>& OutputSchema)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{	
		if (StructProperty->Struct == TBaseStructure<FSoftClassPath>::Get())
		{
			if (ParameterDefaultString.IsEmpty())
			{
				OutputSchema->SetStringField(TEXT("type"), TEXT("string"));
			}
			else
			{
				OutputSchema->SetStringField(TEXT("default"), ParameterDefaultString);
			}
			return true;
		}		
	}
	return false;
}

void FJsonSchemaGeneratorSpec::Define()
{	
	BeforeEach([this]() -> void
		{
			// Loading this module will enable the collection of metadata for the schemas.
			static const TCHAR* JsonUtilitiesEditorModuleName = TEXT("JsonUtilitiesEditor");
			const IModuleInterface* Module = FModuleManager::Get().LoadModule(JsonUtilitiesEditorModuleName);
			TestTrue(
				FString::Printf(TEXT("Load module '%s'"), JsonUtilitiesEditorModuleName), 
				LIKELY(Module));
		});
	
	Describe(
		"Should generate JSON schemas from UClasses/UStructs/UProperties/UFunctions", 
		[this]() -> void
		{
			It(
				"Should generate valid JSON schema from float property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestFloat");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestFloat(*this, Schema, "TestFloatDesc", -101.f, 102.f, 1.0f);
				});

			It(
				"Should generate valid JSON schema from int property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestInt");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestInteger(*this, Schema, "TestIntDesc", -201, 202, 2);
				});

			It(
				"Should generate valid JSON schema from bool property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestBool");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBoolean(*this, Schema, "TestBoolDesc", true);
				});

			It(
				"Should generate valid JSON schema from string property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestString");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestString(*this, Schema, "TestStringDesc", FString("DefaultString"));
				});

			It(
				"Should generate valid JSON schema from name property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestName");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestString(*this, Schema, "TestNameDesc", FString("DefaultName"));
				});

			It(
				"Should emit maxLength from MaxLength metadata on string and text properties only when declared",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorMaxLengthStruct::StaticStruct();
					for (const TCHAR* BoundedName : { TEXT("TestBoundedString"), TEXT("TestBoundedText") })
					{
						const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Struct->FindPropertyByName(BoundedName));
						if (!TestTrue(*FString::Printf(TEXT("%s schema"), BoundedName), Schema.IsValid()))
						{
							continue;
						}
						int32 MaxLength = 0;
						TestTrue(*FString::Printf(TEXT("%s has maxLength"), BoundedName), Schema->TryGetNumberField(TEXT("maxLength"), MaxLength));
						TestEqual(*FString::Printf(TEXT("%s maxLength"), BoundedName), MaxLength, 16);
						TestEqual(*FString::Printf(TEXT("%s type"), BoundedName), Schema->GetStringField(TEXT("type")), FString(TEXT("string")));
					}

					const TSharedPtr<FJsonObject> UnboundedSchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Struct->FindPropertyByName("TestUnboundedString"));
					if (TestTrue("Unbounded string schema", UnboundedSchema.IsValid()))
					{
						TestFalse("Unbounded string has no maxLength", UnboundedSchema->HasField(TEXT("maxLength")));
					}

					const TSharedPtr<FJsonObject> IntSchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Struct->FindPropertyByName("TestBoundedInt"));
					if (TestTrue("Bounded int schema", IntSchema.IsValid()))
					{
						int32 Minimum = 0;
						int32 Maximum = 0;
						TestTrue("Bounded int has minimum", IntSchema->TryGetNumberField(TEXT("minimum"), Minimum));
						TestTrue("Bounded int has maximum", IntSchema->TryGetNumberField(TEXT("maximum"), Maximum));
						TestEqual("Bounded int minimum", Minimum, -5);
						TestEqual("Bounded int maximum", Maximum, 5);
						TestFalse("Bounded int has no maxLength", IntSchema->HasField(TEXT("maxLength")));
					}
				});

			// A Verse string member can only be declared from Verse, so these two cases build the property by hand, owned by
			// the fake class for the tooltip lookup. It must come from the field's own operator new: FField construction is
			// two-stage, and only the heap path runs the internal constructor that sets the class pointer CastField reads.
			// The property has no value layout (element size, Inner); the schema path reads only its type and metadata,
			// which is the precondition these cases rely on.
			It(
				"Should generate a string schema without maxLength from a Verse string property without MaxLength",
				[this]() -> void
				{
					const TUniquePtr<FVerseStringProperty> VerseStringProperty(new FVerseStringProperty(FFieldVariant(UJsonSchemaGeneratorFakeClass::StaticClass()), FName("TestVerseString")));
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(VerseStringProperty.Get());
					if (TestTrue("Verse string schema", Schema.IsValid()))
					{
						TestEqual("Verse string type", Schema->GetStringField(TEXT("type")), FString(TEXT("string")));
						TestFalse("Verse string without MaxLength has no maxLength", Schema->HasField(TEXT("maxLength")));
					}
				});

			It(
				"Should emit maxLength from MaxLength metadata on a Verse string property",
				[this]() -> void
				{
					const TUniquePtr<FVerseStringProperty> VerseStringProperty(new FVerseStringProperty(FFieldVariant(UJsonSchemaGeneratorFakeClass::StaticClass()), FName("TestVerseString")));
					VerseStringProperty->SetMetaData(TEXT("MaxLength"), TEXT("16"));
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(VerseStringProperty.Get());
					if (TestTrue("Bounded Verse string schema", Schema.IsValid()))
					{
						TestEqual("Bounded Verse string type", Schema->GetStringField(TEXT("type")), FString(TEXT("string")));
						int32 MaxLength = 0;
						TestTrue("Bounded Verse string has maxLength", Schema->TryGetNumberField(TEXT("maxLength"), MaxLength));
						TestEqual("Bounded Verse string maxLength", MaxLength, 16);
					}
				});

			It(
				"Should generate valid JSON schema from enum property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEnum");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					TestEnum(*this, Schema, "TestEnumDesc", "EJsonSchemaGeneratorFakeEnum", TArray<FString>({"Zero", "One"}), FString("One"));
				});

			It(
				"Should append meaningfully-different DisplayNames to an enum property description",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorDisplayStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestDisplayEnum");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					// Includes Water's (Hidden) and MAX's DisplayNames too -- this shared layer only
					// skips the literal "_MAX" suffix, same as the "enum" array below.
					TestEnum(*this, Schema,
						"TestDisplayEnumDesc Value display names: Ground = \"Walking\", Air = \"Flying\", "
						"Water = \"Swimming\", MAX = \"Sentinel\".",
						"EJsonSchemaGeneratorDisplayEnum",
						TArray<FString>({"Ground", "Air", "Water", "MAX", "Alias"}), FString("Ground"));
				});

			It(
				"Should exclude an auto-generated-style _MAX sentinel from the description",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorAutoMaxStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestAutoMaxEnum");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					// Named "EJsonSchemaGeneratorAutoMaxEnum_MAX" to mimic UHT's auto-generated sentinel
					// naming; the same literal "_MAX" suffix check the "enum" array below uses also
					// excludes it here.
					TestEnum(*this, Schema,
						"TestAutoMaxEnumDesc Value display names: Red = \"Crimson\".",
						"EJsonSchemaGeneratorAutoMaxEnum",
						TArray<FString>({"Red", "Green", "Blue"}), FString("Red"));
				});

			It(
				"Should generate valid JSON schema from UObject property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestObject");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestObjectRef(*this, Schema, "TestObjectDesc", FString(TEXT("Actor")), true);
				});

			It(
				"Should generate valid JSON schema from SoftObject property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestSoftObject");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestObjectRef(*this, Schema, "TestSoftObjectDesc", FString(TEXT("Actor")), true);
				});

			It(
				"Should generate valid JSON schema from UClass property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestClass");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestClassRef(*this, Schema, "TestClassDesc", true);
				});

			It(
				"Should generate valid JSON schema from SoftClass property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestSoftClass");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestClassRef(*this, Schema, "TestSoftClassDesc", true);
				});

			It(
				"Should generate valid JSON schema from Struct property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestNestedStruct");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "TestNestedStructDesc", FString("JsonSchemaGeneratorFakeNestedStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* Property = nullptr;
						TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestNestedStructFloat"), Property));
						if (Property)
						{
							TestFloat(*this, *Property, "TestNestedFloatDesc", -301.f, 302.f, 3.0f);
							Property = nullptr;
						}
					}
				});

			It(
				"Should generate valid JSON schema from an Array property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestArray");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "array", "TestArrayDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("items"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
				});

			It(
				"Should generate valid JSON schema from a fixed-size array property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestFixedArray");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "array", "TestFixedArrayDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("items"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					int32 MinItems = 0;
					TestTrue("MinItems", Schema->TryGetNumberField(TEXT("minItems"), MinItems));
					TestEqual("MinItems", 3, MinItems);
					int32 MaxItems = 0;
					TestTrue("MaxItems", Schema->TryGetNumberField(TEXT("maxItems"), MaxItems));
					TestEqual("MaxItems", 3, MaxItems);
				});

			It(
				"Should generate valid JSON schema from an EditFixedSize array property with instance memory",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEditFixedArray");
					FJsonSchemaGeneratorFakeStruct Instance;
					Instance.TestEditFixedArray.Add(1.0f);
					Instance.TestEditFixedArray.Add(2.0f);
					Instance.TestEditFixedArray.Add(3.0f);
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &Instance.TestEditFixedArray);
					TestBasics(*this, Schema, "array", "TestEditFixedArrayDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("items"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					int32 MinItems = 0;
					TestTrue("MinItems", Schema->TryGetNumberField(TEXT("minItems"), MinItems));
					TestEqual("MinItems", 3, MinItems);
					int32 MaxItems = 0;
					TestTrue("MaxItems", Schema->TryGetNumberField(TEXT("maxItems"), MaxItems));
					TestEqual("MaxItems", 3, MaxItems);
				});

			It(
				"Should not emit min/maxItems for an EditFixedSize array property with an empty instance",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEditFixedArray");
					FJsonSchemaGeneratorFakeStruct Instance;  // TestEditFixedArray is empty
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &Instance.TestEditFixedArray);
					TestBasics(*this, Schema, "array", "TestEditFixedArrayDesc");
					int32 Unused = 0;
					TestFalse("No MinItems", Schema->TryGetNumberField(TEXT("minItems"), Unused));
					TestFalse("No MaxItems", Schema->TryGetNumberField(TEXT("maxItems"), Unused));
				});

			It(
				"Should generate valid JSON schema from an EditFixedSize Set property with instance memory",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEditFixedSet");
					FJsonSchemaGeneratorFakeStruct Instance;
					Instance.TestEditFixedSet.Add(1.0f);
					Instance.TestEditFixedSet.Add(2.0f);
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &Instance.TestEditFixedSet);
					TestBasics(*this, Schema, "array", "TestEditFixedSetDesc");
					bool UniqueItems = false;
					TestTrue("UniqueItems", Schema->TryGetBoolField(TEXT("uniqueItems"), UniqueItems));
					TestTrue("UniqueItems", UniqueItems);
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("items"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					int32 MinItems = 0;
					TestTrue("MinItems", Schema->TryGetNumberField(TEXT("minItems"), MinItems));
					TestEqual("MinItems", 2, MinItems);
					int32 MaxItems = 0;
					TestTrue("MaxItems", Schema->TryGetNumberField(TEXT("maxItems"), MaxItems));
					TestEqual("MaxItems", 2, MaxItems);
				});

			It(
				"Should generate valid JSON schema from an EditFixedSize Map property with instance memory",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEditFixedMap");
					FJsonSchemaGeneratorFakeStruct Instance;
					Instance.TestEditFixedMap.Add(TEXT("KeyA"), 1.0f);
					Instance.TestEditFixedMap.Add(TEXT("KeyB"), 2.0f);
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &Instance.TestEditFixedMap);
					TestBasics(*this, Schema, "object", "TestEditFixedMapDesc");
					const TSharedPtr<FJsonObject>* AdditionalProperties = nullptr;
					TestTrue("AdditionalProperties", Schema->TryGetObjectField(TEXT("additionalProperties"), AdditionalProperties));
					if (AdditionalProperties)
					{
						TestFloat(*this, *AdditionalProperties, "");
					}
					int32 MinProperties = 0;
					TestTrue("MinProperties", Schema->TryGetNumberField(TEXT("minProperties"), MinProperties));
					TestEqual("MinProperties", 2, MinProperties);
					int32 MaxProperties = 0;
					TestTrue("MaxProperties", Schema->TryGetNumberField(TEXT("maxProperties"), MaxProperties));
					TestEqual("MaxProperties", 2, MaxProperties);
				});

			It(
				"Should generate valid JSON schema from a Set property",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestSet");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "array", "TestSetDesc");
					bool UniqueItems = false;
					TestTrue("Items", Schema->TryGetBoolField(TEXT("uniqueItems"), UniqueItems));
					TestTrue("Items", UniqueItems);
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("items"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
				});

			It(
				"Should generate valid JSON schema from a Map property w/ String key",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "TestMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
				});

			It(
				"Should generate valid JSON schema from a Map property w/ Name key",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestNameMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "TestNameMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
				});

			It(
				"Should generate valid JSON schema from a Map property w/ TopLevelAssetPath key",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestTopLevelAssetPathMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					TestBasics(*this, Schema, "object", "TestTopLevelAssetPathMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					// Like string/name keys, the key is a free-form string, so there is no propertyNames constraint.
					TestFalse("PropertyNames", Schema->HasField(TEXT("propertyNames")));
				});

			It(
				"Should generate valid JSON schema from a Map property w/ SoftObjectPath key",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestSoftObjectPathMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					TestBasics(*this, Schema, "object", "TestSoftObjectPathMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					TestFalse("PropertyNames", Schema->HasField(TEXT("propertyNames")));
				});

			It(
				"Should generate valid JSON schema from a Map property w/ Enum key",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestEnumMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					TestBasics(*this, Schema, "object", "TestEnumMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					// Enum keys get a propertyNames constraint, unlike bare string/name keys.
					const TSharedPtr<FJsonObject>* PropertyNames = nullptr;
					TestTrue("PropertyNames", Schema->TryGetObjectField(TEXT("propertyNames"), PropertyNames));
					if (PropertyNames)
					{
						TestEnum(*this, *PropertyNames, "", "EJsonSchemaGeneratorFakeEnum",
							TArray<FString>({"Zero", "One"}));
					}
				});

			It(
				"Should generate valid JSON schema from a Map property w/ byte-backed enum key",
				[this]() -> void
				{
					// TestByteEnumMap's key reflects as an FByteProperty (TEnumAsByte), not the
					// FEnumProperty TestEnumMap's key does; both must get the same treatment.
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					FProperty* Prop = Struct->FindPropertyByName("TestByteEnumMap");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					TestBasics(*this, Schema, "object", "TestByteEnumMapDesc");
					const TSharedPtr<FJsonObject>* Items = nullptr;
					TestTrue("Items", Schema->TryGetObjectField(TEXT("additionalProperties"), Items));
					if (Items)
					{
						TestFloat(*this, *Items, "");
					}
					const TSharedPtr<FJsonObject>* PropertyNames = nullptr;
					TestTrue("PropertyNames", Schema->TryGetObjectField(TEXT("propertyNames"), PropertyNames));
					if (PropertyNames)
					{
						TestEnum(*this, *PropertyNames, "", "EJsonSchemaGeneratorFakeByteEnum",
							TArray<FString>({"Zero", "One"}));
					}
				});

			It(
				"Should generate valid JSON schema from structs",
				[this]() -> void
				{
					UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Struct);
					TestBasics(*this, Schema, "object", "TestStructDesc", FString("JsonSchemaGeneratorFakeStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestFloat"), Property));
							if (Property)
							{
								TestFloat(*this, *Property, "TestFloatDesc", -101.f, 102.f, 1.0f);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestInt"), Property));
							if (Property)
							{
								TestInteger(*this, *Property, "TestIntDesc", -201, 202, 2);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestBool"), Property));
							if (Property)
							{
								TestBoolean(*this, *Property, "TestBoolDesc", true);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestString"), Property));
							if (Property)
							{
								TestString(*this, *Property, "TestStringDesc", FString("DefaultString"));
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestName"), Property));
							if (Property)
							{
								TestString(*this, *Property, "TestNameDesc", FString("DefaultName"));
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestObject"), Property));
							if (Property)
							{
								TestObjectRef(*this, *Property, "TestObjectDesc", FString(TEXT("Actor")), true);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestSoftObject"), Property));
							if (Property)
							{
								TestObjectRef(*this, *Property, "TestSoftObjectDesc", FString(TEXT("Actor")), true);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestClass"), Property));
							if (Property)
							{
								TestClassRef(*this, *Property, "TestClassDesc", true);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestsoftClass"), Property));
							if (Property)
							{
								TestClassRef(*this, *Property, "TestSoftClassDesc", true);
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestNestedStruct"), Property));
							if (Property)
							{
								TestBasics(*this, *Property, "object", "TestNestedStructDesc", FString("JsonSchemaGeneratorFakeNestedStruct"));
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestArray"), Property));
							if (Property)
							{
								TestBasics(*this, *Property, "array", "TestArrayDesc");
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestSet"), Property));
							if (Property)
							{
								TestBasics(*this, *Property, "array", "TestSetDesc");
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestMap"), Property));
							if (Property)
							{
								TestBasics(*this, *Property, "object", "TestMapDesc");
							}
						}

						{
							const TSharedPtr<FJsonObject>* Property = nullptr;
							TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestNameMap"), Property));
							if (Property)
							{
								TestBasics(*this, *Property, "object", "TestNameMapDesc");
							}
						}
					}
				});

			It(
				"Should generate valid JSON schema from a UClass",
				[this]() -> void
				{
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject<UJsonSchemaGeneratorFakeClass>();
					TestBasics(*this, Schema, "object", "TestClassDesc", FString("JsonSchemaGeneratorFakeClass"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* Property = nullptr;
						TestTrue("Properties", Properties->Get()->TryGetObjectField(TEXT("TestFloat"), Property));
						if (Property)
						{
							TestFloat(*this, *Property, "TestFloatDesc", -101.f, 102.f);
						}
					}
				});

			It(
				"Should generate JSON schema from a basic UFunction",
				[this]() -> void
				{
					UFunction* FunctionPtr = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName("TestFunc");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FunctionPtr);
					TestTrue("Schema", Schema.IsValid());
					TestBasics(*this, Schema, "", "TestFuncDesc");
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema));
					if (InputSchema)
					{
						TestBasics(*this, *InputSchema, "object", "");

						const TSharedPtr<FJsonObject>* Properties = nullptr;
						TestTrue("Input", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
						if (Properties)
						{
							TestEqual("Input", Properties->Get()->Values.Num(), 15);
							TestRequired(*this, *InputSchema, TArray<FString>({ "requiredParam" }));

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("requiredParam"), Property));
								if (Property)
								{
									TestInteger(*this, *Property, "TestRequiredDesc");
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("optionalParam"), Property));
								if (Property)
								{
									TestFloat(*this, *Property, "TestOptionalDesc");
									// TOptional parameters carry "default": null in the schema (not a
									// numeric default), so their natural unset state round-trips correctly.
									const TSharedPtr<FJsonValue> Default = (*Property)->TryGetField(TEXT("default"));
									TestTrue("TOptional default is present", Default.IsValid());
									if (Default.IsValid())
									{
										TestTrue("TOptional default is null", Default->IsNull());
									}
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("boolParam"), Property));
								if (Property)
								{
									TestBoolean(*this, *Property, "TestBoolDesc", true);
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("floatParam"), Property));
								if (Property)
								{
									TestFloat(*this, *Property, "TestFloatDesc", TOptional<float>(), TOptional<float>(), 1.23f);
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("enumParam"), Property));
								if (Property)
								{
									TestEnum(
										*this, *Property, "TestEnumDesc", "EJsonSchemaGeneratorFakeEnum",
										TArray<FString>({"Zero", "One"}), FString("One"));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("byteEnumParam"), Property));
								if (Property)
								{
									TestEnum(
										*this, *Property, "TestByteEnumDesc", "EJsonSchemaGeneratorFakeByteEnum",
										TArray<FString>({"Zero", "One"}), FString("One"));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("stringParam"), Property));
								if (Property)
								{
									TestString(*this, *Property, "TestStringDesc", FString("foo"));
								}
							}

							{
								// A parameter whose declared default is the empty string must still be optional
								// (absent from "required", asserted above) and expose "default": "".
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("emptyStringParam"), Property));
								if (Property)
								{
									TestString(*this, *Property, "TestEmptyStringDesc", FString());
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("nameParam"), Property));
								if (Property)
								{
									TestString(*this, *Property, "TestNameDesc", FString("bar"));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("objectParam"), Property));
								if (Property)
								{
									TestObjectRef(*this, *Property, "TestObjectDesc", FString(TEXT("Object")), true);
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("linearColorParam"), Property));
								if (Property)
								{
									TestLinearColor(*this, *Property, "TestLinearColorDesc", FLinearColor(0.1f, 0.2f, 0.3f, 0.4f));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("colorParam"), Property));
								if (Property)
								{
									TestColor(*this, *Property, "TestColorDesc", FColor(10, 20, 30, 40));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("rotatorParam"), Property));
								if (Property)
								{
									TestRotator(*this, *Property, "TestRotatorDesc", FRotator(20, 10, 30));
								}
							}

							{
								const TSharedPtr<FJsonObject>* Property = nullptr;
								TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("vectorParam"), Property));
								if (Property)
								{
									TestVector(*this, *Property, "TestVectorDesc", FVector(1.f, 2.f, 3.f));
								}
							}
						}
					}

					const TSharedPtr<FJsonObject>* OutputSchema = nullptr;
					TestTrue("Output", Schema->TryGetObjectField(TEXT("outputSchema"), OutputSchema));
					if (OutputSchema)
					{
						TestEqual("Output", OutputSchema->Get()->Values.Num(), 3);
						TestBasics(*this, *OutputSchema, "object", "");
						TestRequired(*this, *OutputSchema, TArray<FString>({ "returnValue" }));

						const TSharedPtr<FJsonObject>* Properties = nullptr;
						TestTrue("Output", OutputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
						if (Properties)
						{
							TestEqual("Output", Properties->Get()->Values.Num(), 1);
							const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
							TestTrue("Output", Properties->Get()->TryGetObjectField(TEXT("returnValue"), ReturnValue));
							if (ReturnValue)
							{
								TestFloat(*this, *ReturnValue, "TestReturnDesc");
							}
						}
					}
				});

			It(
				"Should preserve editor conversion for an optional class default",
				[this]() -> void
				{
					UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestOptionalClassDefaultFunc"));
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function);
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					const TSharedPtr<FJsonObject>* OptionalClassParameter = nullptr;
					if (!TestTrue(TEXT("Schema exists"), Schema.IsValid()) ||
						!TestTrue(TEXT("Input schema exists"), Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) ||
						!TestTrue(TEXT("Input properties exist"), (*InputSchema)->TryGetObjectField(TEXT("properties"), Properties)) ||
						!TestTrue(TEXT("Optional class parameter exists"), (*Properties)->TryGetObjectField(TEXT("optionalClassParam"), OptionalClassParameter)))
					{
						return;
					}
					TestRequired(*this, *InputSchema, TArray<FString>());
					TestBasics(*this, *OptionalClassParameter, TEXT("string"), TEXT("TestOptionalClassDefaultParamDesc"), FString(TEXT("Class")));
					TestEqual(TEXT("Optional class default"), (*OptionalClassParameter)->GetStringField(TEXT("default")), FString(TEXT("/Script/Engine.Actor")));
				});

			It(
				"Should advertise an optional struct's own default, and none below it",
				[this]() -> void
				{
					UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestOptionalStructDefaultFunc"));
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function);
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					const TSharedPtr<FJsonObject>* OptionalVectorParameter = nullptr;
					const TSharedPtr<FJsonObject>* AxisProperties = nullptr;
					const TSharedPtr<FJsonObject>* OptionalDefault = nullptr;
					if (!TestTrue(TEXT("Schema exists"), Schema.IsValid()) ||
						!TestTrue(TEXT("Input schema exists"), Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) ||
						!TestTrue(TEXT("Input properties exist"), (*InputSchema)->TryGetObjectField(TEXT("properties"), Properties)) ||
						!TestTrue(TEXT("Optional vector parameter exists"), (*Properties)->TryGetObjectField(TEXT("optionalVectorParam"), OptionalVectorParameter)) ||
						!TestTrue(TEXT("Axis properties exist"), (*OptionalVectorParameter)->TryGetObjectField(TEXT("properties"), AxisProperties)) ||
						!TestTrue(TEXT("Optional default is the declared vector"), (*OptionalVectorParameter)->TryGetObjectField(TEXT("default"), OptionalDefault)))
					{
						return;
					}

					// The declared default is on the optional itself, so the axes below it have none of their own.
					const TCHAR* AxisNames[] = { TEXT("x"), TEXT("y"), TEXT("z") };
					for (int32 AxisIndex = 0; AxisIndex < UE_ARRAY_COUNT(AxisNames); ++AxisIndex)
					{
						TestEqual(*FString::Printf(TEXT("Default %s"), AxisNames[AxisIndex]), (*OptionalDefault)->GetNumberField(AxisNames[AxisIndex]), static_cast<double>(AxisIndex + 1));
						const TSharedPtr<FJsonObject>* AxisSchema = nullptr;
						if (TestTrue(AxisNames[AxisIndex], (*AxisProperties)->TryGetObjectField(AxisNames[AxisIndex], AxisSchema)))
						{
							TestFalse(*FString::Printf(TEXT("%s has no default"), AxisNames[AxisIndex]), (*AxisSchema)->HasField(TEXT("default")));
						}
					}
				});

			It(
				"Should leave the required members of a non-immutable struct alone when the import is strict for immutable ones",
				[this]() -> void
				{
					FJsonSchemaPropertyFilter StrictFilter;
					StrictFilter.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;
					UStruct* Struct = FJsonSchemaGeneratorFakeNestedStruct::StaticStruct();
					const TSharedPtr<FJsonObject> Lenient = FJsonSchemaGenerator::UStructToJsonSchemaObject(Struct);
					const TSharedPtr<FJsonObject> Strict = FJsonSchemaGenerator::UStructToJsonSchemaObject(Struct, StrictFilter);
					if (!TestTrue(TEXT("Schemas exist"), Lenient.IsValid() && Strict.IsValid()))
					{
						return;
					}

					TArray<FString> LenientRequired;
					TArray<FString> StrictRequired;
					Lenient->TryGetStringArrayField(TEXT("required"), LenientRequired);
					Strict->TryGetStringArrayField(TEXT("required"), StrictRequired);
					TestEqual(TEXT("Required members are unchanged"), StrictRequired, LenientRequired);
				});

			It(
				"Should stop an unset optional struct's schema at its null default",
				[this]() -> void
				{
					UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestOptionalStructFunc"));
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function);
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					const TSharedPtr<FJsonObject>* OptionalVectorParameter = nullptr;
					const TSharedPtr<FJsonObject>* AxisProperties = nullptr;
					if (!TestTrue(TEXT("Schema exists"), Schema.IsValid()) ||
						!TestTrue(TEXT("Input schema exists"), Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) ||
						!TestTrue(TEXT("Input properties exist"), (*InputSchema)->TryGetObjectField(TEXT("properties"), Properties)) ||
						!TestTrue(TEXT("Optional vector parameter exists"), (*Properties)->TryGetObjectField(TEXT("optionalVectorParam"), OptionalVectorParameter)) ||
						!TestTrue(TEXT("Axis properties exist"), (*OptionalVectorParameter)->TryGetObjectField(TEXT("properties"), AxisProperties)))
					{
						return;
					}
					TestRequired(*this, *InputSchema, TArray<FString>());

					// The optional's own default is null, and nothing below it advertises one.
					const TSharedPtr<FJsonValue> OptionalDefault = (*OptionalVectorParameter)->TryGetField(TEXT("default"));
					TestTrue(TEXT("Optional default is null"), OptionalDefault.IsValid() && OptionalDefault->IsNull());
					for (const FString& Axis : TArray<FString>({ TEXT("x"), TEXT("y"), TEXT("z") }))
					{
						const TSharedPtr<FJsonObject>* AxisSchema = nullptr;
						if (TestTrue(*Axis, (*AxisProperties)->TryGetObjectField(Axis, AxisSchema)))
						{
							TestFalse(*(Axis + TEXT(" has no default")), (*AxisSchema)->HasField(TEXT("default")));
						}
					}
				});

			It(
				"Should require every member of an immutable struct when the import is strict for them",
				[this]() -> void
				{
					UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestOptionalStructFunc"));
					FJsonSchemaPropertyFilter Filter;
					Filter.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function, Filter);
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					const TSharedPtr<FJsonObject>* OptionalVectorParameter = nullptr;
					if (!TestTrue(TEXT("Schema exists"), Schema.IsValid()) ||
						!TestTrue(TEXT("Input schema exists"), Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) ||
						!TestTrue(TEXT("Input properties exist"), (*InputSchema)->TryGetObjectField(TEXT("properties"), Properties)) ||
						!TestTrue(TEXT("Optional vector parameter exists"), (*Properties)->TryGetObjectField(TEXT("optionalVectorParam"), OptionalVectorParameter)))
					{
						return;
					}

					// The optional parameter stays optional, but a vector provided for it must be complete.
					TestRequired(*this, *InputSchema, TArray<FString>());
					TestRequired(*this, *OptionalVectorParameter, TArray<FString>({ TEXT("x"), TEXT("y"), TEXT("z") }));
				});

			It(
				"Should generate JSON schema from a UFunction with custom structs with defaults",
				[this]() -> void
				{
					UFunction* FunctionPtr = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName("TestEngineStructFunc");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FunctionPtr);
					TestTrue("Schema", Schema.IsValid());
					TestBasics(*this, Schema, "", "TestEngineStructFuncDesc");

					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema));
					if (InputSchema)
					{
						TestBasics(*this, *InputSchema, "object", "");
						TestRequired(*this, *InputSchema, TArray<FString>());
						const TSharedPtr<FJsonObject>* Properties = nullptr;
						TestTrue("Input", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
						if (Properties)
						{
							const TSharedPtr<FJsonObject>* Transform = nullptr;
							TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("transform"), Transform));
							if (Transform)
							{
								TestTransform(*this, *Transform, "TestEngineStructFuncParamTransformDesc",
									FTransform(FQuat(0.1, 0.2, 0.3, 0.4), FVector(1, 2, 3), FVector(10, 20, 30)));
							}
						}
					}

					const TSharedPtr<FJsonObject>* OutputSchema = nullptr;
					TestTrue("Output", Schema->TryGetObjectField(TEXT("outputSchema"), OutputSchema));
					if (OutputSchema)
					{
						TestEqual("Output", OutputSchema->Get()->Values.Num(), 3);
						TestBasics(*this, *OutputSchema, "object", "");
						TestRequired(*this, *OutputSchema, TArray<FString>({ "returnValue" }));
						const TSharedPtr<FJsonObject>* Properties = nullptr;
						TestTrue("Output", OutputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
						if (Properties)
						{
							TestEqual("Output", Properties->Get()->Values.Num(), 1);
							const TSharedPtr<FJsonObject>* ReturnValue = nullptr;
							TestTrue("Output", Properties->Get()->TryGetObjectField(TEXT("returnValue"), ReturnValue));
							if (ReturnValue)
							{
								// No "required" key: testNestedStructFloat has a default, and an
								// empty required list is omitted rather than serialized as [].
								TestEqual("Output", ReturnValue->Get()->Values.Num(), 4);
								TestBasics(
									*this, *ReturnValue, "object", "TestEngineStructFuncReturnValueDesc",
									FString("JsonSchemaGeneratorFakeNestedStruct"));
								TestRequired(*this, *ReturnValue, TArray<FString>());
								TestTrue("Output", ReturnValue->Get()->TryGetObjectField(TEXT("properties"), Properties));
								if (Properties)
								{
									TestEqual("Output", Properties->Get()->Values.Num(), 1);
									const TSharedPtr<FJsonObject>* FloatProperty = nullptr;
									TestTrue("Output", Properties->Get()->TryGetObjectField(TEXT("testNestedStructFloat"), FloatProperty));
									if (FloatProperty)
									{
										TestFloat(*this, *FloatProperty, "TestNestedFloatDesc", -301.f, 302.f, 3.0f);
									}
								}
							}
						}
					}
				});

			It(
				"Should not generate JSON schema from an UFunction with non-Json-able params",
				[this]() -> void
				{									
					UFunction* FunctionPtr = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName("TestIllegalFunc");
					if (!TestTrue("Found named function", LIKELY(FunctionPtr)))
					{
						return;
					}
				
					AddExpectedError(TEXT(".*unhandled during Json schema generation.*"),
						EAutomationExpectedErrorFlags::Contains, INDEX_NONE);
						
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FunctionPtr);
					TestFalse("Schema is invalid", Schema.IsValid());					
			});

			It(
				"Should generate a fallback FInstancedStruct schema with _structType without instance memory",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("InstancedStructField");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					// No description: it would shadow the property's own. The instruction is on _structType.
					TestBasics(*this, Schema, "object", "", FString("FInstancedStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Has properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						TestTrue("Has _structType", Properties->Get()->HasField(TEXT("_structType")));
					}
				});

			It(
				"Should let a documented FInstancedStruct property's own description through",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("DocumentedInstancedStructField");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "TestDocumentedInstancedStructDesc",
						FString("FInstancedStruct"));

					// The "provide it" instruction moved here, so it survives the parent having none.
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					if (TestTrue("Has properties", Schema->TryGetObjectField(TEXT("properties"), Properties)) &&
						Properties)
					{
						const TSharedPtr<FJsonObject>* StructType = nullptr;
						if (TestTrue("Has _structType",
							Properties->Get()->TryGetObjectField(TEXT("_structType"), StructType)) && StructType)
						{
							FString Description;
							TestTrue("_structType described",
								StructType->Get()->TryGetStringField(TEXT("description"), Description));
							TestTrue("Says to provide it", Description.Contains(TEXT("Provide it")));
						}
					}
				});

			It(
				"Should generate full FInstancedStruct schema when instance memory is provided",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("InstancedStructField");
					FInstancedStruct InstancedStruct;
					InstancedStruct.InitializeAs<FJsonSchemaGeneratorInstancedInnerStruct>();
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &InstancedStruct);
					TestBasics(*this, Schema, "object", "", FString("JsonSchemaGeneratorInstancedInnerStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* FloatField = nullptr;
						TestTrue("FloatValue", Properties->Get()->TryGetObjectField(TEXT("FloatValue"), FloatField));
						if (FloatField)
						{
							TestFloat(*this, *FloatField, "", TOptional<float>(), TOptional<float>(), 42.0f);
						}
						const TSharedPtr<FJsonObject>* StringField = nullptr;
						TestTrue("StringValue", Properties->Get()->TryGetObjectField(TEXT("StringValue"), StringField));
						if (StringField)
						{
							TestString(*this, *StringField, "", FString(TEXT("hello")));
						}
					}
					TestRequired(*this, Schema, TArray<FString>());
				});

			It(
				"Should generate a FInstancedPropertyBag fallback schema without instance memory",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorPropertyBagWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("PropertyBagField");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "", FString("FInstancedPropertyBag"));
					TestFalse("No properties field", Schema->HasField(TEXT("properties")));
				});

			It(
				"Should generate full FInstancedPropertyBag schema when instance memory is provided",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorPropertyBagWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("PropertyBagField");
					FInstancedPropertyBag Bag;
					Bag.AddProperty(FName("TestFloat"), EPropertyBagPropertyType::Float);
					Bag.AddProperty(FName("TestString"), EPropertyBagPropertyType::String);
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &Bag);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					FString Type;
					TestTrue("Type field present", Schema->TryGetStringField(TEXT("type"), Type));
					TestEqual("Type", Type, FString("object"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* FloatProp = nullptr;
						TestTrue("TestFloat", Properties->Get()->TryGetObjectField(TEXT("TestFloat"), FloatProp));
						if (FloatProp)
						{
							TestFloat(*this, *FloatProp, "", TOptional<float>(), TOptional<float>(), 0.0f);
						}
						const TSharedPtr<FJsonObject>* StringProp = nullptr;
						TestTrue("TestString", Properties->Get()->TryGetObjectField(TEXT("TestString"), StringProp));
						if (StringProp)
						{
							TestString(*this, *StringProp, "", FString());
						}
					}
				});

			It(
				"Should generate a fallback TOptional<FInstancedStruct> schema with _structType without instance memory",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalInstancedStructField");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					// No description: it would shadow the property's own. The instruction is on _structType.
					TestBasics(*this, Schema, "object", "", FString("FInstancedStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Has properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						TestTrue("Has _structType", Properties->Get()->HasField(TEXT("_structType")));
					}
				});

			It(
				"Should generate full TOptional<FInstancedStruct> schema when instance memory is provided and the optional is set",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalInstancedStructField");
					TOptional<FInstancedStruct> OptionalField;
					OptionalField.Emplace();
					OptionalField->InitializeAs<FJsonSchemaGeneratorInstancedInnerStruct>();
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &OptionalField);
					TestBasics(*this, Schema, "object", "", FString("JsonSchemaGeneratorInstancedInnerStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* FloatField = nullptr;
						TestTrue("FloatValue", Properties->Get()->TryGetObjectField(TEXT("FloatValue"), FloatField));
						if (FloatField)
						{
							TestFloat(*this, *FloatField, "", TOptional<float>(), TOptional<float>(), 42.0f);
						}
						const TSharedPtr<FJsonObject>* StringField = nullptr;
						TestTrue("StringValue", Properties->Get()->TryGetObjectField(TEXT("StringValue"), StringField));
						if (StringField)
						{
							TestString(*this, *StringField, "", FString(TEXT("hello")));
						}
					}
					TestRequired(*this, Schema, TArray<FString>());
				});

			It(
				"Should generate a fallback TOptional<FInstancedStruct> schema with _structType when instance memory is provided but the optional is not set",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorInstancedStructWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalInstancedStructField");
					TOptional<FInstancedStruct> OptionalField; // not set
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &OptionalField);
					// No description: it would shadow the property's own. The instruction is on _structType.
					TestBasics(*this, Schema, "object", "", FString("FInstancedStruct"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Has properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						TestTrue("Has _structType", Properties->Get()->HasField(TEXT("_structType")));
					}
				});

			It(
				"Should generate a fallback TOptional<FInstancedPropertyBag> schema without instance memory",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorPropertyBagWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalPropertyBagField");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
					TestBasics(*this, Schema, "object", "", FString("FInstancedPropertyBag"));
					TestFalse("No properties field", Schema->HasField(TEXT("properties")));
				});

			It(
				"Should generate full TOptional<FInstancedPropertyBag> schema when instance memory is provided and the optional is set",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorPropertyBagWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalPropertyBagField");
					TOptional<FInstancedPropertyBag> OptionalField;
					OptionalField.Emplace();
					OptionalField->AddProperty(FName("TestFloat"), EPropertyBagPropertyType::Float);
					OptionalField->AddProperty(FName("TestString"), EPropertyBagPropertyType::String);
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &OptionalField);
					TestTrue("Schema", Schema.IsValid());
					if (!Schema.IsValid())
					{
						return;
					}
					FString Type;
					TestTrue("Type field present", Schema->TryGetStringField(TEXT("type"), Type));
					TestEqual("Type", Type, FString("object"));
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties));
					if (Properties)
					{
						const TSharedPtr<FJsonObject>* FloatProp = nullptr;
						TestTrue("TestFloat", Properties->Get()->TryGetObjectField(TEXT("TestFloat"), FloatProp));
						if (FloatProp)
						{
							TestFloat(*this, *FloatProp, "", TOptional<float>(), TOptional<float>(), 0.0f);
						}
						const TSharedPtr<FJsonObject>* StringProp = nullptr;
						TestTrue("TestString", Properties->Get()->TryGetObjectField(TEXT("TestString"), StringProp));
						if (StringProp)
						{
							TestString(*this, *StringProp, "", FString());
						}
					}
				});

			It(
				"Should generate a fallback TOptional<FInstancedPropertyBag> schema when instance memory is provided but the optional is not set",
				[this]() -> void
				{
					UStruct* WrapperStruct = FJsonSchemaGeneratorPropertyBagWrapper::StaticStruct();
					FProperty* Prop = WrapperStruct->FindPropertyByName("OptionalPropertyBagField");
					TOptional<FInstancedPropertyBag> OptionalField; // not set
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(
						Prop, FJsonSchemaPropertyFilter(), nullptr, &OptionalField);
					TestBasics(*this, Schema, "object", "", FString("FInstancedPropertyBag"));
					TestFalse("No properties field", Schema->HasField(TEXT("properties")));
				});

			It(
				"Should support custom callbacks",
				[this]() -> void
				{
					UFunction* FunctionPtr = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName("TestEngineCustomizedFunc");
					FJsonSchemaPropertyFilter::CustomCallback CustomCallback;
					CustomCallback.BindStatic(TestCustomCallback);
					FJsonSchemaPropertyFilter PropertyFilter;
					PropertyFilter.CustomCb = &CustomCallback;
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FunctionPtr, PropertyFilter);
					TestTrue("Schema", Schema.IsValid());
					TestBasics(*this, Schema, "", "TestCustomizedFuncDesc");
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema));
					if (InputSchema)
					{
						TestBasics(*this, *InputSchema, "object", "");
						TestRequired(*this, *InputSchema, TArray<FString>());
						const TSharedPtr<FJsonObject>* Properties = nullptr;
						TestTrue("Input", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
						if (Properties)
						{
							const TSharedPtr<FJsonObject>* SoftPath = nullptr;
							TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("softPath"), SoftPath));
							if (SoftPath)
							{
								TestString(*this, *SoftPath, "TestSoftPathDesc", FString("/Engine/StaticMesh.StaticMesh"));
							}
						}
					}
				});

			It(
				"Should match editor metadata when the editor provider is absent",
				[this]() -> void
				{
					UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestRuntimeMetadataFunc"));
					const TSharedPtr<FJsonObject> EditorSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function);
					UFunction* DefaultTypesFunction = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestFunc"));
					const TSharedPtr<FJsonObject> EditorDefaultTypesSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(DefaultTypesFunction);
					UFunction* OptionalClassFunction = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestOptionalClassDefaultFunc"));
					const TSharedPtr<FJsonObject> EditorOptionalClassSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(OptionalClassFunction);
					UFunction* ReservedMetadataFunction = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestReservedMetadataFunc"));
					const TSharedPtr<FJsonObject> EditorReservedMetadataSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(ReservedMetadataFunction);
					FProperty* DisplayEnumProperty = FJsonSchemaGeneratorDisplayStruct::StaticStruct()->FindPropertyByName(TEXT("TestDisplayEnum"));
					const TSharedPtr<FJsonObject> EditorDisplayEnumSchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(DisplayEnumProperty);
					FProperty* FilteredProperty = FJsonSchemaGeneratorFakeStruct::StaticStruct()->FindPropertyByName(TEXT("TestFloat"));
					const FJsonSchemaPropertyFilter ParameterOnlyFilter(CPF_Parm);
					const TSharedPtr<FJsonObject> EditorFilteredPropertySchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(FilteredProperty, ParameterOnlyFilter);
					UFunction* EngineStructFunction = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestEngineStructFunc"));
					FProperty* FilteredCompoundProperty = EngineStructFunction->GetReturnProperty();
					const FJsonSchemaPropertyFilter ParameterSkippingFilter(CPF_None, CPF_Parm);
					const TSharedPtr<FJsonObject> EditorFilteredCompoundPropertySchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(FilteredCompoundProperty, ParameterSkippingFilter);

					IJsonUtilitiesModularFeature* ModularFeature = IJsonUtilitiesModularFeature::Get();
					if (!TestNotNull(TEXT("Editor metadata provider exists"), ModularFeature))
					{
						return;
					}
					IModularFeatures::Get().UnregisterModularFeature(IJsonUtilitiesModularFeature::Name, ModularFeature);
					ON_SCOPE_EXIT
					{
						IModularFeatures::Get().RegisterModularFeature(IJsonUtilitiesModularFeature::Name, ModularFeature);
					};

					const TSharedPtr<FJsonObject> RuntimeSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Function);
					const TSharedPtr<FJsonObject> RuntimeDefaultTypesSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(DefaultTypesFunction);
					const TSharedPtr<FJsonObject> RuntimeOptionalClassSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(OptionalClassFunction);
					const TSharedPtr<FJsonObject> RuntimeReservedMetadataSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(ReservedMetadataFunction);
					const TSharedPtr<FJsonObject> RuntimeDisplayEnumSchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(DisplayEnumProperty);
					const TSharedPtr<FJsonObject> RuntimeFilteredPropertySchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(FilteredProperty, ParameterOnlyFilter);
					const TSharedPtr<FJsonObject> RuntimeFilteredCompoundPropertySchema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(FilteredCompoundProperty, ParameterSkippingFilter);
					if (!TestTrue(TEXT("Editor schema exists"), EditorSchema.IsValid()) ||
						!TestTrue(TEXT("Runtime schema exists"), RuntimeSchema.IsValid()) ||
						!TestTrue(TEXT("Editor default types schema exists"), EditorDefaultTypesSchema.IsValid()) ||
						!TestTrue(TEXT("Runtime default types schema exists"), RuntimeDefaultTypesSchema.IsValid()) ||
						!TestTrue(TEXT("Editor optional class schema exists"), EditorOptionalClassSchema.IsValid()) ||
						!TestTrue(TEXT("Runtime optional class schema exists"), RuntimeOptionalClassSchema.IsValid()) ||
						!TestTrue(TEXT("Editor reserved metadata schema exists"), EditorReservedMetadataSchema.IsValid()) ||
						!TestTrue(TEXT("Runtime reserved metadata schema exists"), RuntimeReservedMetadataSchema.IsValid()) ||
						!TestTrue(TEXT("Editor display enum schema exists"), EditorDisplayEnumSchema.IsValid()) ||
						!TestTrue(TEXT("Runtime display enum schema exists"), RuntimeDisplayEnumSchema.IsValid()) ||
						!TestTrue(TEXT("Editor filtered property schema exists"), EditorFilteredPropertySchema.IsValid()) ||
						!TestTrue(TEXT("Runtime filtered property schema exists"), RuntimeFilteredPropertySchema.IsValid()) ||
						!TestTrue(TEXT("Editor filtered compound property schema exists"), EditorFilteredCompoundPropertySchema.IsValid()) ||
						!TestTrue(TEXT("Runtime filtered compound property schema exists"), RuntimeFilteredCompoundPropertySchema.IsValid()))
					{
						return;
					}

					const FJsonValueObject EditorSchemaValue(EditorSchema);
					const FJsonValueObject RuntimeSchemaValue(RuntimeSchema);
					TestTrue(TEXT("Runtime metadata matches editor metadata"), FJsonValue::CompareEqual(EditorSchemaValue, RuntimeSchemaValue));
					const FJsonValueObject EditorDefaultTypesSchemaValue(EditorDefaultTypesSchema);
					const FJsonValueObject RuntimeDefaultTypesSchemaValue(RuntimeDefaultTypesSchema);
					TestTrue(TEXT("Runtime default conversions match editor conversions"), FJsonValue::CompareEqual(EditorDefaultTypesSchemaValue, RuntimeDefaultTypesSchemaValue));
					const FJsonValueObject EditorOptionalClassSchemaValue(EditorOptionalClassSchema);
					const FJsonValueObject RuntimeOptionalClassSchemaValue(RuntimeOptionalClassSchema);
					TestTrue(TEXT("Runtime optional class metadata matches editor metadata"), FJsonValue::CompareEqual(EditorOptionalClassSchemaValue, RuntimeOptionalClassSchemaValue));
					const FJsonValueObject EditorReservedMetadataSchemaValue(EditorReservedMetadataSchema);
					const FJsonValueObject RuntimeReservedMetadataSchemaValue(RuntimeReservedMetadataSchema);
					TestTrue(TEXT("Runtime reserved metadata handling matches editor handling"), FJsonValue::CompareEqual(EditorReservedMetadataSchemaValue, RuntimeReservedMetadataSchemaValue));
					const FJsonValueObject EditorDisplayEnumSchemaValue(EditorDisplayEnumSchema);
					const FJsonValueObject RuntimeDisplayEnumSchemaValue(RuntimeDisplayEnumSchema);
					TestTrue(TEXT("Runtime enum display metadata matches editor metadata"), FJsonValue::CompareEqual(EditorDisplayEnumSchemaValue, RuntimeDisplayEnumSchemaValue));
					TestEnum(*this, RuntimeDisplayEnumSchema, "TestDisplayEnumDesc Value display names: Ground = \"Walking\", Air = \"Flying\", Water = \"Swimming\", MAX = \"Sentinel\".", "EJsonSchemaGeneratorDisplayEnum", TArray<FString>({"Ground", "Air", "Water", "MAX", "Alias"}), FString("Ground"));
					const FJsonValueObject EditorFilteredPropertySchemaValue(EditorFilteredPropertySchema);
					const FJsonValueObject RuntimeFilteredPropertySchemaValue(RuntimeFilteredPropertySchema);
					TestTrue(TEXT("Runtime property filter handling matches editor handling"), FJsonValue::CompareEqual(EditorFilteredPropertySchemaValue, RuntimeFilteredPropertySchemaValue));
					const FJsonValueObject EditorFilteredCompoundPropertySchemaValue(EditorFilteredCompoundPropertySchema);
					const FJsonValueObject RuntimeFilteredCompoundPropertySchemaValue(RuntimeFilteredCompoundPropertySchema);
					TestTrue(TEXT("Runtime compound property filter handling matches editor handling"), FJsonValue::CompareEqual(EditorFilteredCompoundPropertySchemaValue, RuntimeFilteredCompoundPropertySchemaValue));
					const TSharedPtr<FJsonObject>* RuntimeFilteredCompoundPropertyProperties = nullptr;
					const TSharedPtr<FJsonObject>* RuntimeFilteredNestedPropertySchema = nullptr;
					if (!TestTrue(TEXT("Runtime filtered compound property properties exist"), RuntimeFilteredCompoundPropertySchema->TryGetObjectField(TEXT("properties"), RuntimeFilteredCompoundPropertyProperties)) ||
						!TestTrue(TEXT("Runtime filtered nested property schema exists"), (*RuntimeFilteredCompoundPropertyProperties)->TryGetObjectField(TEXT("testNestedStructFloat"), RuntimeFilteredNestedPropertySchema)))
					{
						return;
					}
					TestFalse(TEXT("Runtime filtered nested property has no description"), (*RuntimeFilteredNestedPropertySchema)->HasField(TEXT("description")));
					TestFalse(TEXT("Runtime filtered nested property has no minimum"), (*RuntimeFilteredNestedPropertySchema)->HasField(TEXT("minimum")));
					TestFalse(TEXT("Runtime filtered nested property has no maximum"), (*RuntimeFilteredNestedPropertySchema)->HasField(TEXT("maximum")));

					const TSharedPtr<FJsonObject>* OptionalClassInputSchema = nullptr;
					const TSharedPtr<FJsonObject>* OptionalClassProperties = nullptr;
					const TSharedPtr<FJsonObject>* RuntimeOptionalClassParameter = nullptr;
					if (!TestTrue(TEXT("Optional class input schema exists"), RuntimeOptionalClassSchema->TryGetObjectField(TEXT("inputSchema"), OptionalClassInputSchema)) ||
						!TestTrue(TEXT("Optional class properties exist"), (*OptionalClassInputSchema)->TryGetObjectField(TEXT("properties"), OptionalClassProperties)) ||
						!TestTrue(TEXT("Optional class parameter exists"), (*OptionalClassProperties)->TryGetObjectField(TEXT("optionalClassParam"), RuntimeOptionalClassParameter)))
					{
						return;
					}
					TestRequired(*this, *OptionalClassInputSchema, TArray<FString>());
					TestEqual(TEXT("Runtime optional class default"), (*RuntimeOptionalClassParameter)->GetStringField(TEXT("default")), FString(TEXT("/Script/Engine.Actor")));

					const TSharedPtr<FJsonObject>* ReservedInputSchema = nullptr;
					const TSharedPtr<FJsonObject>* ReservedProperties = nullptr;
					const TSharedPtr<FJsonObject>* TooltipParameter = nullptr;
					const TSharedPtr<FJsonObject>* CategoryParameter = nullptr;
					if (!TestTrue(TEXT("Reserved input schema exists"), RuntimeReservedMetadataSchema->TryGetObjectField(TEXT("inputSchema"), ReservedInputSchema)) ||
						!TestTrue(TEXT("Reserved properties exist"), (*ReservedInputSchema)->TryGetObjectField(TEXT("properties"), ReservedProperties)) ||
						!TestTrue(TEXT("Tooltip parameter exists"), (*ReservedProperties)->TryGetObjectField(TEXT("tooltip"), TooltipParameter)) ||
						!TestTrue(TEXT("Category parameter exists"), (*ReservedProperties)->TryGetObjectField(TEXT("category"), CategoryParameter)))
					{
						return;
					}
					TestRequired(*this, *ReservedInputSchema, TArray<FString>({ TEXT("tooltip"), TEXT("comment"), TEXT("worldContext") }));
					TestFalse(TEXT("Tooltip parameter has no default"), (*TooltipParameter)->HasField(TEXT("default")));
					TestEqual(TEXT("Runtime category default"), (*CategoryParameter)->GetStringField(TEXT("default")), FString(TEXT("cat")));

					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					if (!TestTrue(TEXT("Input schema exists"), RuntimeSchema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) ||
						!TestTrue(TEXT("Input properties exist"), (*InputSchema)->TryGetObjectField(TEXT("properties"), Properties)))
					{
						return;
					}

					TestRequired(*this, *InputSchema, { TEXT("requiredParam") });

					const TSharedPtr<FJsonObject>* LimitedParameter = nullptr;
					if (TestTrue(TEXT("Limited parameter exists"), (*Properties)->TryGetObjectField(TEXT("limitedParam"), LimitedParameter)))
					{
						TestInteger(*this, *LimitedParameter, TEXT("TestRuntimeLimitedDesc"), 1, 1000, 1000);
					}

					const TSharedPtr<FJsonObject>* VectorParameter = nullptr;
					if (TestTrue(TEXT("Vector parameter exists"), (*Properties)->TryGetObjectField(TEXT("vectorParam"), VectorParameter)))
					{
						TestVector(*this, *VectorParameter, TEXT("TestRuntimeVectorDesc"), FVector(1.f, 2.f, 3.f));
					}

					const TSharedPtr<FJsonObject>* SoftClassParameter = nullptr;
					const TSharedPtr<FJsonObject>* SoftClassDefault = nullptr;
					const TSharedPtr<FJsonObject>* AssetPath = nullptr;
					if (!TestTrue(TEXT("Soft class parameter exists"), (*Properties)->TryGetObjectField(TEXT("softClassParam"), SoftClassParameter)) ||
						!TestTrue(TEXT("Soft class default exists"), (*SoftClassParameter)->TryGetObjectField(TEXT("default"), SoftClassDefault)) ||
						!TestTrue(TEXT("Soft class asset path exists"), (*SoftClassDefault)->TryGetObjectField(TEXT("assetPath"), AssetPath)))
					{
						return;
					}
					TestEqual(TEXT("Soft class package name"), (*AssetPath)->GetStringField(TEXT("packageName")), FString(TEXT("/Script/Engine")));
					TestEqual(TEXT("Soft class asset name"), (*AssetPath)->GetStringField(TEXT("assetName")), FString(TEXT("Actor")));
					TestEqual(TEXT("Soft class subpath"), (*SoftClassDefault)->GetStringField(TEXT("subPathString")), FString());

					const TSharedPtr<FJsonObject>* OptionalClassParameter = nullptr;
					if (TestTrue(TEXT("Optional class parameter exists"), (*Properties)->TryGetObjectField(TEXT("optionalClassParam"), OptionalClassParameter)))
					{
						TestEqual(TEXT("Optional class default"), (*OptionalClassParameter)->GetStringField(TEXT("default")), FString(TEXT("/Script/Engine.Actor")));
					}
				});

			It(
				"Should not read a param default from a meta-data key matching the param's name",
				[this]() -> void
				{
					UFunction* FunctionPtr =
						UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName("TestReservedMetadataFunc");
					const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FunctionPtr);
					if (TestTrue("Schema", Schema.IsValid()))
					{
						TestBasics(*this, Schema, "", "TestReservedMetadataFuncDesc");
						const TSharedPtr<FJsonObject>* InputSchema = nullptr;
						TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema));
						if (InputSchema)
						{
							// A param sharing its name with a function meta-data key must not inherit that
							// key's value, so tooltip, comment, and worldContext have no declared default and stay required.
							TestRequired(*this, *InputSchema, TArray<FString>({ "tooltip", "comment", "worldContext" }));
							const TSharedPtr<FJsonObject>* Properties = nullptr;
							TestTrue("Input", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties));
							if (Properties)
							{
								{
									const TSharedPtr<FJsonObject>* Property = nullptr;
									TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("tooltip"), Property));
									if (Property)
									{
										TestString(*this, *Property, "TestReservedTooltipDesc");
									}
								}

								{
									const TSharedPtr<FJsonObject>* Property = nullptr;
									TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("comment"), Property));
									if (Property)
									{
										TestString(*this, *Property, "TestReservedCommentDesc");
									}
								}

								{
									const TSharedPtr<FJsonObject>* Property = nullptr;
									TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("worldContext"), Property));
									if (Property)
									{
										TestString(*this, *Property, "TestReservedWorldContextDesc");
									}
								}

								{
									const TSharedPtr<FJsonObject>* Property = nullptr;
									TestTrue("Input", Properties->Get()->TryGetObjectField(TEXT("category"), Property));
									if (Property)
									{
										TestString(*this, *Property, "TestReservedCategoryDesc", FString("cat"));
									}
								}
							}
						}
					}
				});
		});

	Describe("MakeSchemaTitle should be the single source of truth for the schema `title` convention.", [this]() -> void
	{
		It("Returns `GetName()` for a `UStruct`.", [this]() -> void
		{
			const UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
			TestEqual("MakeSchemaTitle matches GetName", FJsonSchemaGenerator::MakeSchemaTitle(Struct), Struct->GetName());
		});

		It("Returns `GetName()` for a `UEnum`.", [this]() -> void
		{
			const UEnum* EnumDef = StaticEnum<EJsonSchemaGeneratorFakeEnum>();
			TestTrue("Enum reflection found", EnumDef != nullptr);
			if (EnumDef != nullptr)
			{
				TestEqual("MakeSchemaTitle matches GetName", FJsonSchemaGenerator::MakeSchemaTitle(EnumDef), EnumDef->GetName());
			}
		});

		It("Matches the `title` field stamped on a generated struct schema.", [this]() -> void
		{
			const UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(Struct);
			TestTrue("Schema valid", Schema.IsValid());
			if (Schema.IsValid())
			{
				FString Title;
				TestTrue("Schema has title field", Schema->TryGetStringField(TEXT("title"), Title));
				TestEqual("Title matches MakeSchemaTitle", Title, FJsonSchemaGenerator::MakeSchemaTitle(Struct));
			}
		});

		It("Matches the `title` field stamped on a generated enum-property schema.", [this]() -> void
		{
			UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
			FProperty* Prop = Struct->FindPropertyByName("TestEnum");
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Prop);
			TestTrue("Schema valid", Schema.IsValid());
			if (Schema.IsValid())
			{
				FString Title;
				TestTrue("Schema has title field", Schema->TryGetStringField(TEXT("title"), Title));
				const UEnum* EnumDef = StaticEnum<EJsonSchemaGeneratorFakeEnum>();
				TestEqual("Title matches MakeSchemaTitle", Title, FJsonSchemaGenerator::MakeSchemaTitle(EnumDef));
			}
		});

		It("FProperty overload dispatches `FEnumProperty` to its `UEnum`.", [this]() -> void
		{
			UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
			FProperty* Prop = Struct->FindPropertyByName("TestEnum");
			TestTrue("Enum property found", Prop != nullptr);
			if (Prop != nullptr)
			{
				const UEnum* EnumDef = StaticEnum<EJsonSchemaGeneratorFakeEnum>();
				TestEqual("FProperty overload matches UField overload", FJsonSchemaGenerator::MakeSchemaTitle(Prop), FJsonSchemaGenerator::MakeSchemaTitle(EnumDef));
			}
		});

		It("FProperty overload dispatches `FObjectPropertyBase` to its `PropertyClass`.", [this]() -> void
		{
			UStruct* Struct = FJsonSchemaGeneratorFakeStruct::StaticStruct();
			FProperty* Prop = Struct->FindPropertyByName("TestObject");
			TestTrue("Object property found", Prop != nullptr);
			const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Prop);
			TestTrue("Property is FObjectPropertyBase", ObjectProp != nullptr);
			if (Prop != nullptr && ObjectProp != nullptr)
			{
				TestEqual("FProperty overload matches UField overload", FJsonSchemaGenerator::MakeSchemaTitle(Prop), FJsonSchemaGenerator::MakeSchemaTitle(ObjectProp->PropertyClass));
			}
		});
	});

	Describe("FVariant", [this]()
	{
		It("Takes any JSON value, and documents _structType for an object", [this]()
		{
			UFunction* Function = UJsonSchemaGeneratorFakeClass::StaticClass()->FindFunctionByName(TEXT("TestVariantFunc"));
			if (!Function)
			{
				AddError(TEXT("TestVariantFunc not found."));
				return;
			}

			for (FProperty* Property : { Function->FindPropertyByName(TEXT("VariantParam")), Function->GetReturnProperty() })
			{
				const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Property);
				if (!Schema.IsValid())
				{
					AddError(TEXT("No schema."));
					return;
				}
				TArray<FString> TypeNames;
				const TArray<TSharedPtr<FJsonValue>>* Types = nullptr;
				if (Schema->TryGetArrayField(TEXT("type"), Types) && Types)
				{
					for (const TSharedPtr<FJsonValue>& Type : *Types)
					{
						TypeNames.Add(Type->AsString());
					}
				}
				for (const TCHAR* Expected : { TEXT("null"), TEXT("boolean"), TEXT("integer"), TEXT("number"), TEXT("string"), TEXT("array"), TEXT("object") })
				{
					TestTrue(FString::Printf(TEXT("%s takes %s"), *Property->GetName(), Expected), TypeNames.Contains(Expected));
				}

				const TSharedPtr<FJsonObject>* Properties = nullptr;
				const TSharedPtr<FJsonObject>* StructType = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* StructPaths = nullptr;
				TestTrue(FString::Printf(TEXT("%s documents _structType"), *Property->GetName()),
					Schema->TryGetObjectField(TEXT("properties"), Properties) && Properties && (*Properties)->TryGetObjectField(TEXT("_structType"), StructType) && StructType);
				TestTrue(FString::Printf(TEXT("%s lists the structs a variant can hold"), *Property->GetName()),
					StructType && (*StructType)->TryGetArrayField(TEXT("enum"), StructPaths) && StructPaths
					&& StructPaths->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Path) { return Path->AsString() == TBaseStructure<FIntPoint>::Get()->GetPathName(); })
					&& !StructPaths->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Path) { return Path->AsString() == TBaseStructure<FRandomStream>::Get()->GetPathName(); }));
				TestTrue(FString::Printf(TEXT("%s documents byte items"), *Property->GetName()), Schema->HasField(TEXT("items")));
				const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
				TestTrue(FString::Printf(TEXT("%s requires _structType on an object"), *Property->GetName()),
					Schema->TryGetArrayField(TEXT("required"), Required) && Required && Required->Num() == 1 && (*Required)[0]->AsString() == TEXT("_structType"));
			}
		});
	});
}

#endif
