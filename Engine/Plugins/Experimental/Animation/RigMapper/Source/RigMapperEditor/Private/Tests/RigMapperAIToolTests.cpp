// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperAssetService.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperGraphService.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_METADATA

#include "Containers/Map.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::RigMapper::AIToolTests::Private
{
	struct FExpectedToolset
	{
		UClass* Class = nullptr;
		bool bInstanceDispatch = false;
		// Tool name to AIAccessMode. This is the reviewed AI surface: adding or removing a tool must update it.
		TMap<FName, FString> Tools;
	};

	TArray<FExpectedToolset> GetExpectedToolsets()
	{
		const FString Read = TEXT("Read");
		const FString Write = TEXT("Write");
		const FString Execute = TEXT("Execute");
		return
		{
			{
				URigMapperAssetService::StaticClass(), false,
				{
					{ TEXT("CreateDefinition"), Write },
					{ TEXT("OpenPosePairs"), Write },
					{ TEXT("GetContentBrowserSelection"), Read },
					{ TEXT("OpenDefinition"), Write },
					{ TEXT("OpenDefinitionAtPath"), Write },
					{ TEXT("CloseDefinition"), Write },
					{ TEXT("SaveDefinition"), Execute },
					{ TEXT("ResolveSyncConflict"), Write },
					{ TEXT("DuplicateDefinition"), Write },
					{ TEXT("DeleteDefinition"), Execute },
				}
			},
			{
				URigMapperDefinitionService::StaticClass(), false,
				{
					{ TEXT("DescribeDefinition"), Read },
					{ TEXT("GetDocument"), Read },
					{ TEXT("ListNodes"), Read },
					{ TEXT("ValidateDefinition"), Read },
					{ TEXT("EvaluateDefinition"), Read },
					{ TEXT("ListDefinitions"), Read },
					{ TEXT("ValidateLinkedDefinitions"), Read },
					{ TEXT("ListRigChannels"), Read },
				}
			},
			{
				URigMapperGraphService::StaticClass(), false,
				{
					{ TEXT("AddNode"), Write },
					{ TEXT("RemoveNode"), Write },
					{ TEXT("RenameNode"), Write },
					{ TEXT("Connect"), Write },
					{ TEXT("Disconnect"), Write },
					{ TEXT("SetNodePosition"), Write },
					{ TEXT("SetWeightedSum"), Write },
					{ TEXT("SetSdkKeys"), Write },
					{ TEXT("SetMathOp"), Write },
					{ TEXT("SelectNodes"), Write },
					{ TEXT("FocusNode"), Write },
					{ TEXT("GetSelectedNodes"), Read },
					{ TEXT("LayoutNodes"), Write },
					{ TEXT("AddComment"), Write },
					{ TEXT("ListComments"), Read },
					{ TEXT("UpdateComment"), Write },
					{ TEXT("RemoveComment"), Write },
					{ TEXT("GetFocusState"), Read },
					{ TEXT("ClearFocus"), Write },
					{ TEXT("ApplyPatchBatch"), Write },
					{ TEXT("GetPreviewState"), Read },
					{ TEXT("SetPreviewAnimation"), Write },
					{ TEXT("SetPreviewPlaying"), Write },
					{ TEXT("SetPreviewPosition"), Write },
					{ TEXT("SetPreviewIsolate"), Write },
					{ TEXT("SetPreviewIsolateValue"), Write },
					{ TEXT("RefreshPreview"), Write },
				}
			},
			{
				URigMapperAuthoringSubsystem::StaticClass(), true,
				{
					{ TEXT("GetSession"), Read },
					{ TEXT("OpenSession"), Write },
					{ TEXT("ListSessions"), Read },
					{ TEXT("ResolveRigSetup"), Read },
					{ TEXT("ListChannels"), Read },
					{ TEXT("ConfigureRigs"), Write },
					{ TEXT("SetRigDraft"), Write },
					{ TEXT("ClearRigDraftFields"), Write },
					{ TEXT("ConfigureRigsFromDrafts"), Write },
					{ TEXT("SuggestChannelMatches"), Read },
					{ TEXT("SuggestChannelMatchesWithConfig"), Read },
					{ TEXT("SetChannelValues"), Write },
					{ TEXT("SetChannelsIncluded"), Write },
					{ TEXT("SetRule"), Write },
					{ TEXT("ResetPose"), Write },
					{ TEXT("SetMixerWeights"), Write },
					{ TEXT("SetMappingLabel"), Write },
					{ TEXT("SampleAnimationFrame"), Write },
					{ TEXT("FreezeAnimationFrame"), Write },
					{ TEXT("SetCurrentPoseAsNeutral"), Write },
					{ TEXT("RevertNeutralToRest"), Write },
					{ TEXT("AddExample"), Write },
					{ TEXT("UpdateExample"), Write },
					{ TEXT("RenameExample"), Write },
					{ TEXT("RemoveExample"), Write },
					{ TEXT("StartNewExample"), Write },
					{ TEXT("RecallExample"), Write },
					{ TEXT("StartNewMappingGroup"), Write },
					{ TEXT("ReviewProposal"), Write },
					{ TEXT("GetProposal"), Read },
					{ TEXT("CommitProposal"), Write },
					{ TEXT("SaveSession"), Execute },
					{ TEXT("LoadSession"), Write },
					{ TEXT("CloseSession"), Execute },
				}
			},
		};
	}

	/** Calls a static UToolsetRegistry function that takes InToolsetClass and returns a bool or an FString. */
	bool CallRegistryWithClass(UClass* RegistryClass, const TCHAR* FunctionName, UClass* ToolsetClass, bool* OutBool, FString* OutString)
	{
		UFunction* Function = RegistryClass->FindFunctionByName(FunctionName);
		FObjectPropertyBase* ClassParam = Function ? CastField<FObjectPropertyBase>(Function->FindPropertyByName(TEXT("InToolsetClass"))) : nullptr;
		FProperty* ReturnProperty = Function ? Function->GetReturnProperty() : nullptr;
		if (!ClassParam || !ReturnProperty)
		{
			return false;
		}

		TArray<uint8, TAlignedHeapAllocator<16>> Params;
		Params.SetNumZeroed(Function->ParmsSize);
		Function->InitializeStruct(Params.GetData());
		ClassParam->SetObjectPropertyValue_InContainer(Params.GetData(), ToolsetClass);
		RegistryClass->GetDefaultObject()->ProcessEvent(Function, Params.GetData());

		bool bReadReturn = false;
		const FBoolProperty* BoolReturn = CastField<FBoolProperty>(ReturnProperty);
		const FStrProperty* StringReturn = CastField<FStrProperty>(ReturnProperty);
		if (BoolReturn && OutBool)
		{
			*OutBool = BoolReturn->GetPropertyValue_InContainer(Params.GetData());
			bReadReturn = true;
		}
		else if (StringReturn && OutString)
		{
			*OutString = StringReturn->GetPropertyValue_InContainer(Params.GetData());
			bReadReturn = true;
		}
		Function->DestroyStruct(Params.GetData());
		return bReadReturn;
	}

	TSharedPtr<FJsonObject> FindSchemaTool(const TSharedPtr<FJsonObject>& ToolsetSchema, const FName ToolName)
	{
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!ToolsetSchema.IsValid() || !ToolsetSchema->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
		{
			return nullptr;
		}
		const FString Suffix = TEXT(".") + ToolName.ToString();
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* ToolObject = nullptr;
			FString Name;
			if (ToolValue.IsValid() && ToolValue->TryGetObject(ToolObject) && ToolObject &&
				(*ToolObject)->TryGetStringField(TEXT("name"), Name) && (Name == ToolName.ToString() || Name.EndsWith(Suffix)))
			{
				return *ToolObject;
			}
		}
		return nullptr;
	}

	/** Whether the tool schema marks the parameter optional with the given default. */
	bool IsOptionalWithDefault(const TSharedPtr<FJsonObject>& ToolSchema, const FString& ParameterName, const FString& ExpectedDefault)
	{
		const TSharedPtr<FJsonObject>* InputSchema = nullptr;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		const TSharedPtr<FJsonObject>* ParameterSchema = nullptr;
		if (!ToolSchema.IsValid() ||
			!ToolSchema->TryGetObjectField(TEXT("inputSchema"), InputSchema) ||
			!(*InputSchema)->TryGetObjectField(TEXT("properties"), Properties) ||
			!(*Properties)->TryGetObjectField(ParameterName, ParameterSchema))
		{
			return false;
		}

		const TSharedPtr<FJsonValue> Default = (*ParameterSchema)->TryGetField(TEXT("default"));
		// Compare by JSON type so a numeric 0 cannot pass for a boolean false, or the reverse.
		const bool bExpectsTrue = ExpectedDefault.Equals(TEXT("true"), ESearchCase::IgnoreCase);
		const bool bExpectsBool = bExpectsTrue || ExpectedDefault.Equals(TEXT("false"), ESearchCase::IgnoreCase);
		bool bDefaultMatches = false;
		if (Default.IsValid() && Default->Type == EJson::Boolean)
		{
			bDefaultMatches = bExpectsBool && Default->AsBool() == bExpectsTrue;
		}
		else if (Default.IsValid() && Default->Type == EJson::Number)
		{
			bDefaultMatches = !bExpectsBool && ExpectedDefault.IsNumeric() && Default->AsNumber() == FCString::Atod(*ExpectedDefault);
		}
		else if (Default.IsValid() && Default->Type == EJson::String)
		{
			bDefaultMatches = Default->AsString().Equals(ExpectedDefault, ESearchCase::IgnoreCase);
		}

		TArray<FString> Required;
		(*InputSchema)->TryGetStringArrayField(TEXT("required"), Required);
		return bDefaultMatches && !Required.Contains(ParameterName);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAIToolSurfaceTest,
	"RigMapper.AITools.Surface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAIToolSurfaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::AIToolTests::Private;

	int32 TotalToolCount = 0;
	for (const FExpectedToolset& Expected : GetExpectedToolsets())
	{
		const FString ClassName = Expected.Class->GetName();
		if (!TestTrue(*FString::Printf(TEXT("%s is a toolset provider"), *ClassName),
			Expected.Class->ImplementsInterface(UToolsetProvider::StaticClass())))
		{
			continue;
		}

		const IToolsetProvider* Provider = Cast<IToolsetProvider>(Expected.Class->GetDefaultObject());
		if (!TestNotNull(*FString::Printf(TEXT("%s has a native provider"), *ClassName), Provider))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("%s dispatch mode"), *ClassName), Provider->UsesInstanceDispatch(), Expected.bInstanceDispatch);

		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(Expected.Class, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (!Function->HasMetaData(TEXT("AICallable")))
			{
				continue;
			}
			++ToolCount;
			const FName Name = Function->GetFName();
			const FString* AccessMode = Expected.Tools.Find(Name);
			if (!TestNotNull(*FString::Printf(TEXT("%s.%s is a reviewed tool"), *ClassName, *Name.ToString()), AccessMode))
			{
				continue;
			}
			TestEqual(*FString::Printf(TEXT("%s.%s access mode"), *ClassName, *Name.ToString()),
				Function->GetMetaData(TEXT("AIAccessMode")), *AccessMode);
			TestTrue(*FString::Printf(TEXT("%s.%s is Python callable"), *ClassName, *Name.ToString()),
				Function->HasMetaData(TEXT("PythonCallable")));
			TestFalse(*FString::Printf(TEXT("%s.%s adds no Blueprint surface"), *ClassName, *Name.ToString()),
				Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			// Static-dispatch classes can only expose static tools; instance dispatch runs member functions on the live subsystem.
			TestEqual(*FString::Printf(TEXT("%s.%s is static"), *ClassName, *Name.ToString()),
				Function->HasAnyFunctionFlags(FUNC_Static), !Expected.bInstanceDispatch);
		}
		TestEqual(*FString::Printf(TEXT("%s exposes exactly the reviewed tools"), *ClassName), ToolCount, Expected.Tools.Num());
		TotalToolCount += ToolCount;
	}
	TestEqual(TEXT("Total RigMapper AI tool count"), TotalToolCount, 79);

	// Defaults are part of the tool contract: the registry makes defaulted parameters optional.
	const UFunction* CreateDefinition = URigMapperAssetService::StaticClass()->FindFunctionByName(TEXT("CreateDefinition"));
	if (TestNotNull(TEXT("CreateDefinition is reflected"), CreateDefinition))
	{
		TestEqual(TEXT("CreateDefinition.bOpenEditor default"),
			CreateDefinition->GetMetaData(TEXT("CPP_Default_bOpenEditor")), FString(TEXT("false")));
		TestEqual(TEXT("CreateDefinition.bOpenPosePairs default"),
			CreateDefinition->GetMetaData(TEXT("CPP_Default_bOpenPosePairs")), FString(TEXT("false")));
	}
	const UFunction* ListNodes = URigMapperDefinitionService::StaticClass()->FindFunctionByName(TEXT("ListNodes"));
	if (TestNotNull(TEXT("ListNodes is reflected"), ListNodes))
	{
		TestEqual(TEXT("ListNodes.Offset default"), ListNodes->GetMetaData(TEXT("CPP_Default_Offset")), FString(TEXT("0")));
		TestEqual(TEXT("ListNodes.Limit default"), ListNodes->GetMetaData(TEXT("CPP_Default_Limit")), FString(TEXT("0")));
	}

	const IToolsetProvider* AuthoringProvider = Cast<IToolsetProvider>(URigMapperAuthoringSubsystem::StaticClass()->GetDefaultObject());
	if (TestNotNull(TEXT("Authoring subsystem has a native provider"), AuthoringProvider) && GEditor)
	{
		TestEqual(TEXT("Authoring tools dispatch to the editor-owned subsystem"), AuthoringProvider->ResolveToolDispatchTarget(),
			static_cast<UObject*>(GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>()));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAIToolRegistryTest,
	"RigMapper.AITools.RegistrySchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAIToolRegistryTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::AIToolTests::Private;

	// RigMapper does not depend on the ToolsetRegistry plugin, so its script API is reached through reflection.
	UClass* RegistryClass = FindObject<UClass>(nullptr, TEXT("/Script/ToolsetRegistry.ToolsetRegistry"));
	if (!RegistryClass)
	{
		AddInfo(TEXT("The ToolsetRegistry plugin is not loaded; RigMapper toolsets register when it is."));
		return true;
	}

	for (const FExpectedToolset& Expected : GetExpectedToolsets())
	{
		const FString ClassName = Expected.Class->GetName();
		bool bRegistered = false;
		if (!TestTrue(*FString::Printf(TEXT("%s registration can be queried"), *ClassName),
			CallRegistryWithClass(RegistryClass, TEXT("IsToolsetClassRegistered"), Expected.Class, &bRegistered, nullptr)))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("%s is registered by RigMapperEditor"), *ClassName), bRegistered);

		FString SchemaJson;
		if (!TestTrue(*FString::Printf(TEXT("%s schema can be read"), *ClassName),
			CallRegistryWithClass(RegistryClass, TEXT("GetToolsetJsonSchema"), Expected.Class, nullptr, &SchemaJson)))
		{
			continue;
		}
		TSharedPtr<FJsonObject> Schema;
		if (!TestTrue(*FString::Printf(TEXT("%s schema is JSON"), *ClassName),
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SchemaJson), Schema) && Schema.IsValid()))
		{
			continue;
		}

		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		TestTrue(*FString::Printf(TEXT("%s schema lists tools"), *ClassName), Schema->TryGetArrayField(TEXT("tools"), Tools) && Tools);
		TestEqual(*FString::Printf(TEXT("%s schema exposes exactly the reviewed tools"), *ClassName),
			Tools ? Tools->Num() : 0, Expected.Tools.Num());
		for (const TPair<FName, FString>& Tool : Expected.Tools)
		{
			const TSharedPtr<FJsonObject> ToolSchema = FindSchemaTool(Schema, Tool.Key);
			if (!TestTrue(*FString::Printf(TEXT("%s.%s is in the registry schema"), *ClassName, *Tool.Key.ToString()), ToolSchema.IsValid()))
			{
				continue;
			}
			const TSharedPtr<FJsonObject>* Annotations = nullptr;
			FString AccessMode;
			TestTrue(*FString::Printf(TEXT("%s.%s schema access mode is %s"), *ClassName, *Tool.Key.ToString(), *Tool.Value),
				ToolSchema->TryGetObjectField(TEXT("annotations"), Annotations) && Annotations &&
				(*Annotations)->TryGetStringField(TEXT("accessMode"), AccessMode) &&
				AccessMode.Equals(Tool.Value, ESearchCase::IgnoreCase));
		}

		// Defaulted parameters must stay optional for callers that omit them.
		if (Expected.Class == URigMapperAssetService::StaticClass())
		{
			const TSharedPtr<FJsonObject> CreateDefinition = FindSchemaTool(Schema, TEXT("CreateDefinition"));
			TestTrue(TEXT("CreateDefinition.bOpenEditor defaults to false"),
				IsOptionalWithDefault(CreateDefinition, TEXT("bOpenEditor"), TEXT("false")));
			TestTrue(TEXT("CreateDefinition.bOpenPosePairs defaults to false"),
				IsOptionalWithDefault(CreateDefinition, TEXT("bOpenPosePairs"), TEXT("false")));
		}
		else if (Expected.Class == URigMapperDefinitionService::StaticClass())
		{
			const TSharedPtr<FJsonObject> ListNodes = FindSchemaTool(Schema, TEXT("ListNodes"));
			TestTrue(TEXT("ListNodes.Offset defaults to 0"), IsOptionalWithDefault(ListNodes, TEXT("Offset"), TEXT("0")));
			TestTrue(TEXT("ListNodes.Limit defaults to 0"), IsOptionalWithDefault(ListNodes, TEXT("Limit"), TEXT("0")));
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_METADATA
