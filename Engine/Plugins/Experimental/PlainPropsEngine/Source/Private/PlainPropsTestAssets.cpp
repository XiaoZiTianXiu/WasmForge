// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsTestAssets.h"

#if WITH_TESTS && !defined(PLATFORM_COMPILER_IWYU)

#include "PlainPropsTestTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Misc/PackagePath.h"
#include "Misc/Paths.h"
#include "Serialization/LargeMemoryReader.h"
#include "UObject/LinkerLoad.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectGlobalsInternal.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectThreadContext.h"

#if WITH_EDITOR
#include "Blueprint/BlueprintSupport.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Kismet2/StructureEditorUtils.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UObject/UnrealType.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#endif

namespace PlainProps::UE
{

static FString GetTestMountpoint()
{
	static FString TestMountpoint = TEXT("/Test/");
	return TestMountpoint;
}

template<typename T>
T* CreateTestAsset(const FString& AssetName, T* Template = nullptr)
{
	const FString PackageName = GetTestMountpoint() / AssetName;
	UPackage* Package = CreatePackage(*PackageName);

	T* Asset = NewObject<T>(Package, T::StaticClass(), *AssetName, RF_Public | RF_Standalone, Template);
	check(Asset);
	FAssetRegistryModule::AssetCreated(Asset);

	Package->ClearPackageFlags(PKG_NewlyCreated);
	Package->SetFlags(RF_Public | RF_WasLoaded);

	return Asset;
}

#if WITH_EDITOR
static UUserDefinedStruct* CreateUserDefinedStruct()
{
	// Fixed GUIDs — must not change between runs (UDS identity is GUID-based).
	static constexpr FGuid UDSGuid         { 0xA1B2C3D4, 0x11223344, 0x55667788, 0x99AABBCC };
	static constexpr FGuid VarGuid_X       { 0x00000001, 0x00000000, 0x00000000, 0x00000000 };
	static constexpr FGuid VarGuid_bFlag   { 0x00000002, 0x00000000, 0x00000000, 0x00000000 };
	static constexpr FGuid VarGuid_Label   { 0x00000003, 0x00000000, 0x00000000, 0x00000000 };

	const FString PackageName = GetTestMountpoint() / "PlainPropsTestUDS";
	UPackage* Package = CreatePackage(*PackageName);

	UUserDefinedStruct* UDS = NewObject<UUserDefinedStruct>(Package, TEXT("PlainPropsTestUDS"), RF_Public | RF_Standalone);
	UUserDefinedStructEditorData* EditorData = NewObject<UUserDefinedStructEditorData>(UDS, NAME_None, RF_Transactional);
	UDS->EditorData = EditorData;
	EditorData->MetaData.Add(FBlueprintTags::BlueprintType, TEXT("true"));

	{
		FStructVariableDescription& Var = EditorData->VariablesDescriptions.AddDefaulted_GetRef();
		Var.VarGuid      = VarGuid_X;
		Var.VarName      = FName("X");
		Var.FriendlyName = TEXT("X");
		Var.Category     = FName("int");
		Var.DefaultValue = TEXT("0");
	}

	{
		FStructVariableDescription& Var = EditorData->VariablesDescriptions.AddDefaulted_GetRef();
		Var.VarGuid      = VarGuid_bFlag;
		Var.VarName      = FName("bFlag");
		Var.FriendlyName = TEXT("bFlag");
		Var.Category     = FName("bool");
		Var.DefaultValue = TEXT("false");
	}

	{
		FStructVariableDescription& Var = EditorData->VariablesDescriptions.AddDefaulted_GetRef();
		Var.VarGuid      = VarGuid_Label;
		Var.VarName      = FName("Label");
		Var.FriendlyName = TEXT("Label");
		Var.Category     = FName("name");
		Var.DefaultValue = TEXT("RandomUDSName");
	}

	UDS->Guid = UDSGuid;
	UDS->Bind();
	UDS->StaticLink(true);
	UDS->Status = UDSS_UpToDate;
	FStructureEditorUtils::CompileStructure(UDS);

	FAssetRegistryModule::AssetCreated(UDS);
	Package->ClearPackageFlags(PKG_NewlyCreated);
	Package->SetFlags(RF_Public | RF_WasLoaded);

	return UDS;
}

static UBlueprint* CreateUDSTestClass(UUserDefinedStruct* UDS)
{
	const FString PackageName = GetTestMountpoint() / "PlainPropsUDSTestClass";
	UPackage* Package = CreatePackage(*PackageName);

	UBlueprintGeneratedClass* BPGC = NewObject<UBlueprintGeneratedClass>(Package, FName("PlainPropsUDSTestClass_C"), RF_Public | RF_Standalone);
	BPGC->ClassFlags = CLASS_CompiledFromBlueprint;
	BPGC->ClassWithin = UObject::StaticClass();
	BPGC->ClassConstructor = UObject::StaticClass()->ClassConstructor;
	BPGC->CppClassStaticFunctions = UObject::StaticClass()->CppClassStaticFunctions;
	BPGC->SetSuperStruct(UObject::StaticClass());

	UBlueprint* Blueprint = NewObject<UBlueprint>(Package, FName("PlainPropsUDSTestClass"), RF_Public | RF_Standalone);
	Blueprint->ParentClass      = UObject::StaticClass();
	Blueprint->BlueprintType    = BPTYPE_Normal;
	Blueprint->Status              = BS_UpToDate;
	Blueprint->bHasBeenRegenerated = true;
	Blueprint->GeneratedClass   = BPGC;
	BPGC->ClassGeneratedBy      = Blueprint;

	static const FName PinCategoryStruct("struct");
	static const FName PinCategoryString("string");

	{
		FBPVariableDescription& Var = Blueprint->NewVariables.AddDefaulted_GetRef();
		Var.VarName                      = FName("UDSField");
		Var.VarGuid                      = FGuid(0xBBBB0001, 0, 0, 0);
		Var.FriendlyName                 = TEXT("UDS Field");
		Var.VarType.PinCategory          = PinCategoryStruct;
		Var.VarType.PinSubCategoryObject = UDS;
		Var.VarType.ContainerType        = EPinContainerType::None;
		Var.PropertyFlags                = CPF_Edit | CPF_BlueprintVisible;
	}

	{
		FBPVariableDescription& Var = Blueprint->NewVariables.AddDefaulted_GetRef();
		Var.VarName                      = FName("UDSArray");
		Var.VarGuid                      = FGuid(0xBBBB0002, 0, 0, 0);
		Var.FriendlyName                 = TEXT("UDS Array");
		Var.VarType.PinCategory          = PinCategoryStruct;
		Var.VarType.PinSubCategoryObject = UDS;
		Var.VarType.ContainerType        = EPinContainerType::Array;
		Var.PropertyFlags                = CPF_Edit | CPF_BlueprintVisible;
	}

	{
		FBPVariableDescription& Var = Blueprint->NewVariables.AddDefaulted_GetRef();
		Var.VarName                                          = FName("UDSMap");
		Var.VarGuid                                          = FGuid(0xBBBB0003, 0, 0, 0);
		Var.FriendlyName                                     = TEXT("UDS Map");
		Var.VarType.PinCategory                              = PinCategoryString;
		Var.VarType.ContainerType                            = EPinContainerType::Map;
		Var.VarType.PinValueType.TerminalCategory            = PinCategoryStruct;
		Var.VarType.PinValueType.TerminalSubCategoryObject   = UDS;
		Var.PropertyFlags                                    = CPF_Edit | CPF_BlueprintVisible;
	}

	// Direct inline UDS struct member (no FInstancedStruct wrapper — mirrors a real Blueprint variable)
	FStructProperty* UDSFieldProp = new FStructProperty(BPGC, FName("UDSField"));
	UDSFieldProp->Struct = UDS;
	UDSFieldProp->ArrayDim = 1;
	UDSFieldProp->PropertyFlags = CPF_Edit | CPF_BlueprintVisible;

	// Array of inline UDS structs
	FArrayProperty* UDSArrayProp = new FArrayProperty(BPGC, FName("UDSArray"));
	UDSArrayProp->ArrayDim = 1;
	UDSArrayProp->PropertyFlags = CPF_Edit | CPF_BlueprintVisible;
	FStructProperty* UDSArrayInner = new FStructProperty(UDSArrayProp, NAME_None);
	UDSArrayInner->Struct = UDS;
	UDSArrayInner->ArrayDim = 1;
	UDSArrayProp->Inner = UDSArrayInner;

	// Map from FString key to inline UDS struct value
	FMapProperty* UDSMapProp = new FMapProperty(BPGC, FName("UDSMap"));
	UDSMapProp->ArrayDim = 1;
	UDSMapProp->PropertyFlags = CPF_Edit | CPF_BlueprintVisible;
	FStrProperty* UDSMapKeyProp = new FStrProperty(UDSMapProp, NAME_None);
	UDSMapKeyProp->ArrayDim = 1;
	UDSMapKeyProp->SetPropertyFlags(CPF_HasGetValueTypeHash);
	UDSMapProp->KeyProp = UDSMapKeyProp;
	FStructProperty* UDSMapValueProp = new FStructProperty(UDSMapProp, FName("UDSMap_Value"));
	UDSMapValueProp->Struct = UDS;
	UDSMapValueProp->ArrayDim = 1;
	UDSMapProp->ValueProp = UDSMapValueProp;

	// AddCppProperty prepends, so add in reverse order to get UDSFieldProp first
	BPGC->AddCppProperty(UDSMapProp);
	BPGC->AddCppProperty(UDSArrayProp);
	BPGC->AddCppProperty(UDSFieldProp);
	BPGC->StaticLink(true);
	BPGC->GetDefaultObject(true);
	BPGC->UpdateCustomPropertyListForPostConstruction();

	FAssetRegistryModule::AssetCreated(Blueprint);
	Package->ClearPackageFlags(PKG_NewlyCreated);
	Package->SetFlags(RF_Public | RF_WasLoaded);

	return Blueprint;
}
#endif // WITH_EDITOR

TArray<UObject*> CreateTestAssets()
{
	FPackageName::RegisterMountPoint(GetTestMountpoint(), FPaths::ProjectContentDir() / GetTestMountpoint());

	TArray<UObject*> Assets;

	UPlainPropsTestEmptyDataAsset* EmptyAsset = CreateTestAsset<UPlainPropsTestEmptyDataAsset>(TEXT("PlainPropsTestEmptyDataAsset"));
	Assets.Add(EmptyAsset);

	{
		UPlainPropsInstancedStructTestAsset* TestAsset = CreateTestAsset<UPlainPropsInstancedStructTestAsset>(TEXT("PlainPropsInstancedStructTestAssetModified"));
		{
			FPlainPropsInstancedStructTestSchemaA& InstancedStruct = TestAsset->StructA.GetMutable<FPlainPropsInstancedStructTestSchemaA>();
			InstancedStruct.bValue = true;
			InstancedStruct.X++;
		}
		
		{
			FPlainPropsInstancedStructTestSchemaB& InstancedStruct = TestAsset->StructB.GetMutable<FPlainPropsInstancedStructTestSchemaB>();
			InstancedStruct.Count++;
			InstancedStruct.Label = FName("Modified");
		}

		{
			FPlainPropsInstancedStructTestCustomBound& InstancedStruct = TestAsset->StructC.GetMutable<FPlainPropsInstancedStructTestCustomBound>();
			InstancedStruct.bValue = true;
			InstancedStruct.Id++;
		}

		{
			FPlainPropsInstancedStructTestSchemaA& InstancedStruct = TestAsset->MixedArray[0].GetMutable<FPlainPropsInstancedStructTestSchemaA>();
			InstancedStruct.X+=1;
			InstancedStruct.Y+=2;
			InstancedStruct.Z+=3;
		}
		
		{
			FPlainPropsInstancedStructTestSchemaB& InstancedStruct = TestAsset->MixedArray[1].GetMutable<FPlainPropsInstancedStructTestSchemaB>();
			InstancedStruct = FPlainPropsInstancedStructTestSchemaB();

			InstancedStruct.Label = FName("Modified2");
		}
		
		{
			FPlainPropsInstancedStructTestCustomBound& InstancedStruct = TestAsset->MixedArray[2].GetMutable<FPlainPropsInstancedStructTestCustomBound>();
			InstancedStruct.bValue = true;
			InstancedStruct.Id++;
		}

		{
			TestAsset->MixedArray[3].InitializeAs<FPlainPropsInstancedStructTestSchemaB>();
			FPlainPropsInstancedStructTestSchemaB& InstancedStruct = TestAsset->MixedArray[3].GetMutable<FPlainPropsInstancedStructTestSchemaB>();
			InstancedStruct.Label = FName("Modified3");
		}

		{
			TestAsset->MixedArray.Add(FInstancedStruct::Make<FPlainPropsInstancedStructTestSchemaA>(FPlainPropsInstancedStructTestSchemaA({ {true}, 20.f, 21.f, 22.f })));
		}
		
		{
			FPlainPropsInstancedStructTestSchemaA& InstancedStruct = TestAsset->BaseStruct.GetMutable<FPlainPropsInstancedStructTestSchemaA>();
			InstancedStruct.X+=2;
			InstancedStruct.Y+=3;
			InstancedStruct.Z+=4;
		}

		{
			TestAsset->EmptyStruct.InitializeAs<FPlainPropsInstancedStructTestCustomBound>(FPlainPropsInstancedStructTestCustomBound{ { true }, 12 });
		}

		{
			FPlainPropsInstancedStructTestSchemaA& InstancedStruct = TestAsset->StructContainer[0].Get<FPlainPropsInstancedStructTestSchemaA>();
			InstancedStruct.X += 1;
			InstancedStruct.Y += 2;
			InstancedStruct.Z += 3;
		}

		{
			FPlainPropsInstancedStructTestSchemaB& InstancedStruct = TestAsset->StructContainer[1].Get<FPlainPropsInstancedStructTestSchemaB>();
			InstancedStruct = FPlainPropsInstancedStructTestSchemaB();
			InstancedStruct.Label = FName("ModifiedContainer");
		}

		{
			FPlainPropsInstancedStructTestCustomBound& InstancedStruct = TestAsset->StructContainer[2].Get<FPlainPropsInstancedStructTestCustomBound>();
			InstancedStruct.bValue = false;
			InstancedStruct.Id++;
		}

		{
			TestAsset->StructContainer.RemoveAt(3, 1);
			TestAsset->StructContainer.InsertAt(3, TArray<FInstancedStruct>{
				FInstancedStruct::Make<FPlainPropsInstancedStructTestSchemaB>(FPlainPropsInstancedStructTestSchemaB{ { false }, 22, FName("ModifiedContainer2") }),
			});
		}

		{
			FPlainPropsInstancedStructTestSchemaWithRef& InstancedStruct = TestAsset->StructContainer[4].Get<FPlainPropsInstancedStructTestSchemaWithRef>();
			InstancedStruct.AssetRef = EmptyAsset;
		}

		Assets.Add(TestAsset);

		TestAsset = CreateTestAsset<UPlainPropsInstancedStructTestAsset>(TEXT("PlainPropsInstancedStructTestAssetNotModified"));

		Assets.Add(TestAsset);
	}

#if WITH_EDITOR
	{
		UUserDefinedStruct* UDS = CreateUserDefinedStruct();
		Assets.Add(UDS);

		UBlueprint* Blueprint = CreateUDSTestClass(UDS);
		Assets.Add(Blueprint);
		UBlueprintGeneratedClass* BPGC = CastChecked<UBlueprintGeneratedClass>(Blueprint->GeneratedClass);

		FStructProperty* UDSFieldProp = CastField<FStructProperty>(BPGC->FindPropertyByName(FName("UDSField")));
		FArrayProperty*  UDSArrayProp = CastField<FArrayProperty>(BPGC->FindPropertyByName(FName("UDSArray")));
		FMapProperty*    UDSMapProp   = CastField<FMapProperty>(BPGC->FindPropertyByName(FName("UDSMap")));
		check(UDSFieldProp && UDSArrayProp && UDSMapProp);

		auto CreateBPGCInstance = [&](const FString& AssetName) -> UObject*
		{
			UPackage* Package = CreatePackage(*(GetTestMountpoint() / AssetName));
			UObject* Instance = NewObject<UObject>(Package, BPGC, *AssetName, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(Instance);
			Package->ClearPackageFlags(PKG_NewlyCreated);
			Package->SetFlags(RF_Public | RF_WasLoaded);
			return Instance;
		};

		// Not-modified: default UDS values — exercises the PlainProps UDS binding path with no overrides.
		Assets.Add(CreateBPGCInstance(TEXT("PlainPropsUDSTestNotModified")));

		// Modified: non-default field values and one array entry with bool set.
		{
			UObject* Instance = CreateBPGCInstance(TEXT("PlainPropsUDSTestModified"));

			// Modify the single inline UDS field
			uint8* FieldMemory = UDSFieldProp->ContainerPtrToValuePtr<uint8>(Instance);
			for (TFieldIterator<FProperty> PropIt(UDS); PropIt; ++PropIt)
			{
				if (FIntProperty* IntProp = CastField<FIntProperty>(*PropIt))
				{
					IntProp->SetPropertyValue(IntProp->ContainerPtrToValuePtr<void>(FieldMemory), 42);
				}
				else if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
				{
					BoolProp->SetPropertyValue(BoolProp->ContainerPtrToValuePtr<void>(FieldMemory), true);
				}
			}

			// Add one array entry and set its bool property
			FScriptArrayHelper ArrayHelper(UDSArrayProp, UDSArrayProp->ContainerPtrToValuePtr<void>(Instance));
			ArrayHelper.AddValue();
			uint8* EntryMemory = static_cast<uint8*>(ArrayHelper.GetRawPtr(0));
			for (TFieldIterator<FProperty> PropIt(UDS); PropIt; ++PropIt)
			{
				if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
				{
					BoolProp->SetPropertyValue(BoolProp->ContainerPtrToValuePtr<void>(EntryMemory), true);
					break;
				}
			}

			// Add one map entry: key = "TestKey", value with bool set to true
			{
				FScriptMapHelper MapHelper(UDSMapProp, UDSMapProp->ContainerPtrToValuePtr<void>(Instance));
				const int32 Idx = MapHelper.AddDefaultValue_Invalid_NeedsRehash();

				CastFieldChecked<FStrProperty>(UDSMapProp->KeyProp)->SetPropertyValue(MapHelper.GetKeyPtr(Idx), TEXT("TestKey"));

				uint8* MapEntryMemory = MapHelper.GetValuePtr(Idx);
				for (TFieldIterator<FProperty> PropIt(UDS); PropIt; ++PropIt)
				{
					if (FBoolProperty* BoolProp = CastField<FBoolProperty>(*PropIt))
					{
						BoolProp->SetPropertyValue(BoolProp->ContainerPtrToValuePtr<void>(MapEntryMemory), true);
						break;
					}
				}

				MapHelper.Rehash();
			}

			Assets.Add(Instance);
		}
	}
#endif // WITH_EDITOR

	return Assets;
}

} // namespace PlainProps::UE

#else

namespace PlainProps::UE
{

TArray<UObject*> CreateTestAssets()
{
	return {};
}

}

#endif // WITH_TESTS && !defined(PLATFORM_COMPILER_IWYU)
