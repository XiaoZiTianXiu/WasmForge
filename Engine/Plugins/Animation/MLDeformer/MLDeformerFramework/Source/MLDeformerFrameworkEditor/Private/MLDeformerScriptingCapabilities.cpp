// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerScriptingSubsystem.h"

#include "Dom/JsonObject.h"
#include "Interfaces/IPluginManager.h"
#include "PluginDescriptor.h"
#include "ModuleDescriptor.h"
#include "HAL/FileManager.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "MLDeformerAsset.h"
#include "MLDeformerModel.h"
#include "MLDeformerVizSettings.h"
#include "Modules/ModuleManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UnrealType.h"

namespace UE::MLDeformer::Capabilities
{
	static TSharedRef<FJsonObject> DescribeProperty(const FProperty& Property, int32 Depth = 0)
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("reflected_name"), Property.GetName());
		Schema->SetStringField(TEXT("cpp_type"), Property.GetCPPType());
		Schema->SetStringField(TEXT("description"), Property.GetMetaData(TEXT("ToolTip")));
		for (const TCHAR* Key : { TEXT("Units"), TEXT("ClampMin"), TEXT("ClampMax"), TEXT("EditCondition") })
		{
			if (Property.HasMetaData(Key))
			{
				Schema->SetStringField(Key, Property.GetMetaData(Key));
			}
		}
		const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property);
		const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&Property);
		const UEnum* Enum = EnumProperty ? EnumProperty->GetEnum() :
			(NumericProperty ? NumericProperty->GetIntPropertyEnum() : nullptr);
		if (Enum)
		{
			Schema->SetStringField(TEXT("type"), TEXT("string"));
			TArray<TSharedPtr<FJsonValue>> Names;
			Names.Reserve(Enum->NumEnums());
			for (int32 EnumIndex = 0; EnumIndex < Enum->NumEnums(); ++EnumIndex)
			{
				if (!Enum->HasMetaData(TEXT("Hidden"), EnumIndex))
				{
					Names.Add(MakeShared<FJsonValueString>(Enum->GetNameStringByIndex(EnumIndex)));
				}
			}
			Schema->SetArrayField(TEXT("enum"), Names);
		}
		else if (NumericProperty)
		{
			Schema->SetStringField(TEXT("type"), NumericProperty->IsInteger() ? TEXT("integer") : TEXT("number"));
		}
		else if (Property.IsA<FBoolProperty>())
		{
			Schema->SetStringField(TEXT("type"), TEXT("boolean"));
		}
		else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
		{
			Schema->SetStringField(TEXT("type"), TEXT("asset_path_or_null"));
			Schema->SetStringField(TEXT("class"), GetPathNameSafe(ObjectProperty->PropertyClass));
		}
		else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
		{
			Schema->SetStringField(TEXT("type"), TEXT("array"));
			if (ArrayProperty->Inner && Depth < 8)
			{
				Schema->SetObjectField(TEXT("items"), DescribeProperty(*ArrayProperty->Inner, Depth + 1));
			}
		}
		else if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
		{
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			if (MapProperty->ValueProp && Depth < 8)
			{
				Schema->SetObjectField(TEXT("additionalProperties"), DescribeProperty(*MapProperty->ValueProp, Depth + 1));
			}
		}
		else if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
		{
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> Members = MakeShared<FJsonObject>();
			if (StructProperty->Struct && Depth < 8)
			{
				for (TFieldIterator<FProperty> Member(StructProperty->Struct); Member; ++Member)
				{
					Members->SetObjectField(Member->GetName(), DescribeProperty(**Member, Depth + 1));
				}
			}
			Schema->SetObjectField(TEXT("properties"), Members);
		}
		else
		{
			Schema->SetStringField(TEXT("type"), TEXT("string"));
		}
		return Schema;
	}

	static TSharedRef<FJsonObject> DescribeSettings(UObject* Object, const TSharedPtr<FJsonObject>& Values)
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		if (!Object || !Values)
		{
			return Schema;
		}
		for (TFieldIterator<FProperty> Property(Object->GetClass()); Property; ++Property)
		{
			if (Values->HasField(Property->GetName()))
			{
				Schema->SetObjectField(Property->GetName(), DescribeProperty(**Property));
			}
		}
		return Schema;
	}
}

FString UMLDeformerScriptingSubsystem::GetCapabilities(UMLDeformerAsset* Asset)
{
	using namespace UE::MLDeformer::Capabilities;
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("schema_version"), TEXT("1.0.0"));
	Result->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Result->SetStringField(TEXT("configuration_semantics"), TEXT("Case-insensitive reflected names. Arrays replace. Struct objects merge supplied members. Validate JSON types before one transaction. Save assets explicitly."));
	TSharedPtr<FJsonObject> ModelTypes;
	if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ListModelTypes()), ModelTypes) && ModelTypes)
	{
		Result->SetArrayField(TEXT("model_types"), ModelTypes->GetArrayField(TEXT("model_types")));
	}
	TArray<TSharedPtr<FJsonValue>> Plugins;
	for (const TCHAR* Name : { TEXT("MLDeformerFramework"), TEXT("NeuralMorphModel"), TEXT("DetailPoseModel"),
		TEXT("NearestNeighborModel"), TEXT("ChaosClothGenerator"), TEXT("ChaosClothAssetDataflowNodes"), TEXT("DeformerGraph") })
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(Name);
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Name);
		Entry->SetBoolField(TEXT("installed"), Plugin.IsValid());
		Entry->SetBoolField(TEXT("enabled"), Plugin && Plugin->IsEnabled());
		if (Plugin)
		{
			Entry->SetStringField(TEXT("descriptor"), Plugin->GetDescriptorFileName());
			TArray<TSharedPtr<FJsonValue>> Modules;
			Modules.Reserve(Plugin->GetDescriptor().Modules.Num());
			for (const FModuleDescriptor& Descriptor : Plugin->GetDescriptor().Modules)
			{
				TSharedRef<FJsonObject> Module = MakeShared<FJsonObject>();
				const FString ModuleName = Descriptor.Name.ToString();
				FString FileName;
				const bool bModuleExists = FModuleManager::Get().ModuleExists(*ModuleName, &FileName);
				Module->SetStringField(TEXT("name"), ModuleName);
				Module->SetBoolField(TEXT("loaded"), FModuleManager::Get().IsModuleLoaded(Descriptor.Name));
				Module->SetBoolField(TEXT("binary_exists"), bModuleExists && (FileName.IsEmpty() || IFileManager::Get().FileExists(*FileName)));
				Module->SetStringField(TEXT("binary"), FileName);
				Modules.Add(MakeShared<FJsonValueObject>(Module));
			}
			Entry->SetArrayField(TEXT("modules"), Modules);
		}
		Plugins.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Result->SetArrayField(TEXT("plugins"), Plugins);
	TArray<TSharedPtr<FJsonValue>> Methods;
	for (TFieldIterator<UFunction> Function(GetClass(), EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
	{
		if (!Function->HasMetaData(TEXT("PythonCallable")))
		{
			continue;
		}
		TSharedRef<FJsonObject> Method = MakeShared<FJsonObject>();
		Method->SetStringField(TEXT("reflected_name"), Function->GetName());
		Method->SetStringField(TEXT("access"), Function->GetMetaData(TEXT("AIAccessMode")));
		Method->SetStringField(TEXT("description"), Function->GetMetaData(TEXT("ToolTip")));
		TArray<TSharedPtr<FJsonValue>> Arguments;
		for (TFieldIterator<FProperty> Parameter(*Function); Parameter && Parameter->HasAnyPropertyFlags(CPF_Parm); ++Parameter)
		{
			TSharedRef<FJsonObject> Argument = DescribeProperty(**Parameter);
			Argument->SetBoolField(TEXT("return_value"), Parameter->HasAnyPropertyFlags(CPF_ReturnParm));
			Arguments.Add(MakeShared<FJsonValueObject>(Argument));
		}
		Method->SetArrayField(TEXT("parameters"), Arguments);
		Methods.Add(MakeShared<FJsonValueObject>(Method));
	}
	Result->SetArrayField(TEXT("methods"), Methods);
	TSharedRef<FJsonObject> Units = MakeShared<FJsonObject>();
	Units->SetStringField(TEXT("positions_and_deltas"), TEXT("centimeters"));
	Units->SetStringField(TEXT("memory_estimates"), TEXT("bytes"));
	Units->SetStringField(TEXT("component_cpu_time"), TEXT("microseconds"));
	Units->SetStringField(TEXT("elapsed_time"), TEXT("seconds"));
	Units->SetStringField(TEXT("normals_and_tangents"), TEXT("unit vectors"));
	Units->SetStringField(TEXT("gpu_vertex_domain"), TEXT("skeletal render LOD vertices"));
	Units->SetStringField(TEXT("authoring_masks"), TEXT("render LOD0 with imported vertex indices"));
	Result->SetObjectField(TEXT("units"), Units);
	TSharedRef<FJsonObject> Directories = MakeShared<FJsonObject>();
	Directories->SetStringField(TEXT("project_saved"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()));
	Directories->SetStringField(TEXT("shader_working"), FPaths::ConvertRelativePathToFull(FPaths::ShaderWorkingDir()));
	Directories->SetStringField(TEXT("training_jobs"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MLDeformer/Jobs")));
	Result->SetObjectField(TEXT("working_directories"), Directories);
	Result->SetStringField(TEXT("blocking_operations"), TEXT("Training and legacy processing execute on the game thread. Controlled Neural Morph training publishes progress_path and accepts cancel_path without editor dispatch."));
	Result->SetStringField(TEXT("evaluation_requirements"), TEXT("Offscreen evaluation requires a rendering editor, GPU and compatible deformer graph. animation_data accepts raw or compressed (default). Match the reference animation domain. NullRHI commandlets are unsupported."));
	Result->SetStringField(TEXT("persistence"), TEXT("Asset settings and trained payload persist when saved. Job IDs and offscreen scenes are session-local. Host progress files remain until explicitly removed."));
	UMLDeformerModel* Model = Asset ? Asset->GetModel() : nullptr;
	if (Model)
	{
		TSharedPtr<FJsonObject> Configuration;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(GetConfiguration(Asset)), Configuration) && Configuration)
		{
			Result->SetObjectField(TEXT("configuration"), Configuration);
			Result->SetObjectField(TEXT("model_settings_schema"), DescribeSettings(Model, Configuration->GetObjectField(TEXT("model"))));
			Result->SetObjectField(TEXT("visualization_settings_schema"), DescribeSettings(Model->GetVizSettings(), Configuration->GetObjectField(TEXT("viz_settings"))));
		}
		TSharedPtr<FJsonObject> Diagnostics;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Validate(Asset)), Diagnostics) && Diagnostics)
		{
			Result->SetObjectField(TEXT("asset_diagnostics"), Diagnostics);
		}
	}
	FString Json;
	FJsonSerializer::Serialize(Result, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
	return Json;
}
