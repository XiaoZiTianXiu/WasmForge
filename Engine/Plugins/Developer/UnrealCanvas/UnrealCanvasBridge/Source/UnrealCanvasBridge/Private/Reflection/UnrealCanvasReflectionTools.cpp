// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Reflection/UnrealCanvasReflectionTools.h"
#include "UnrealCanvasBridgeJsonHelpers.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeSettings.h"

#include "Backends/JsonStructDeserializerBackend.h"
#include "Backends/JsonStructSerializerBackend.h"
#include "Dom/JsonObject.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "JsonDomBuilder.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "StructDeserializer.h"
#include "StructSerializer.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/Script.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StructOnScope.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"

// The JSON<->parameter-frame marshaling below follows Remote Control's approach
// (WebRemoteControlInternalUtils::DeserializeCall/SerializeCall and the
// RCJsonStructSerializer backends) but deliberately links only the engine-core
// Serialization module — no RemoteControl plugin dependency.
namespace UE::UnrealCanvasBridge::ReflectionPrivate
{
	// Runtime backstop for the bAllowBlueprintFunctionExecution opt-in: tool
	// registration is already gated on the setting, but an MCP client holding a
	// stale tools/list can still name these tools after the checkbox is switched
	// off. ReleaseExecutionScope is deliberately NOT guarded — it only drops GC
	// retention, and refusing it would leak a live run's scope until the TTL sweep.
	static bool IsBlueprintExecutionAllowed()
	{
		return GetDefault<UUnrealCanvasBridgeSettings>()->bAllowBlueprintFunctionExecution;
	}

	static FModelContextProtocolToolResult MakeBlueprintExecutionDisabledError()
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT(
			"Blueprint function execution is disabled in this editor. Enable "
			"'Allow Blueprint Function Execution' under Editor Preferences > "
			"Plugins > Unreal Canvas Bridge > Blueprint to use this tool."));
	}

	// -----------------------------------------------------------------------
	// JSON backends: enum-by-name + object-by-path on read, enum-by-name on
	// write. Everything else (primitives, strings, nested structs, arrays,
	// object paths on write) is handled by the stock Serialization backends.
	// -----------------------------------------------------------------------

	static void* GetPropertyValuePtr(FProperty* Property, FProperty* Outer, void* Data, int32 ArrayIndex)
	{
		check(Property);
		if (FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Outer))
		{
			if (ArrayProperty->Inner != Property)
			{
				return nullptr;
			}
			FScriptArrayHelper_InContainer ArrayHelper(ArrayProperty, Data);
			const int32 Index = ArrayHelper.AddValue();
			return ArrayHelper.GetRawPtr(Index);
		}
		if (ArrayIndex >= Property->ArrayDim)
		{
			return nullptr;
		}
		return Property->ContainerPtrToValuePtr<void>(Data, ArrayIndex);
	}

	static UEnum* GetEnum(FProperty* Property)
	{
		if (FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			return ByteProperty->Enum;
		}
		if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			return EnumProperty->GetEnum();
		}
		return nullptr;
	}

	static bool ReadEnumByName(FProperty* Property, FProperty* Outer, void* Data, int32 ArrayIndex, const FString& StringValue)
	{
		UEnum* Enum = GetEnum(Property);
		if (!Enum)
		{
			return false;
		}

		// Accept display names first (what our signature descriptor advertises),
		// then fall back to internal value names. Display-name compare is
		// case-SENSITIVE: this is a closed wire vocabulary and FString's bare
		// `==` fuzzy-matches case, which could silently pick the wrong member
		// of a pair differing only by case. The internal-name fallback below
		// keeps FName's case-insensitive semantics, so casual casing still
		// resolves through that lane.
		int32 EnumIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index)
		{
			if (StringValue.Equals(Enum->GetDisplayNameTextByIndex(Index).ToString(), ESearchCase::CaseSensitive))
			{
				EnumIndex = Index;
				break;
			}
		}
		if (EnumIndex == INDEX_NONE)
		{
			EnumIndex = Enum->GetIndexByNameString(StringValue);
		}
		if (EnumIndex == INDEX_NONE)
		{
			return false;
		}

		void* Ptr = GetPropertyValuePtr(Property, Outer, Data, ArrayIndex);
		if (!Ptr)
		{
			return false;
		}
		if (FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			ByteProperty->SetPropertyValue(Ptr, (uint8)Enum->GetValueByIndex(EnumIndex));
		}
		else if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(Ptr, Enum->GetValueByIndex(EnumIndex));
		}
		return true;
	}

	template <typename PropertyType>
	static bool ReadObjectByPath(PropertyType* ObjectProperty, FProperty* Outer, void* Data, int32 ArrayIndex, const FString& StringValue, TArray<FString>& OutLoadFailures)
	{
		UObject* LoadedObject = nullptr;
		if (!StringValue.IsEmpty())
		{
			LoadedObject = StaticLoadObject(ObjectProperty->PropertyClass, nullptr, *StringValue, nullptr, LOAD_NoWarn);
			// TSubclassOf<T> params: PropertyClass is just UClass, so the load
			// filters on nothing useful — enforce the MetaClass constraint the
			// signature advertises. Unchecked, SpawnActor-style callees return
			// null "successfully" and GetDefaultObject<T> casts are UB.
			if (LoadedObject)
			{
				if (const FClassProperty* ClassProp = CastField<const FClassProperty>(ObjectProperty))
				{
					const UClass* AsClass = Cast<UClass>(LoadedObject);
					if (ClassProp->MetaClass && (!AsClass || !AsClass->IsChildOf(ClassProp->MetaClass)))
					{
						OutLoadFailures.Add(FString::Printf(TEXT("parameter '%s': '%s' is not a subclass of %s"),
							*ObjectProperty->GetName(), *StringValue, *ClassProp->MetaClass->GetName()));
						LoadedObject = nullptr;
					}
				}
			}
			else
			{
				// Recorded, not just logged: a caller-provided path that doesn't
				// resolve almost always means garbage-but-quiet results downstream
				// (null-tolerant BP functions return defaults), so the call tool
				// fails loudly instead. An EMPTY string stays a deliberate null.
				OutLoadFailures.Add(FString::Printf(TEXT("parameter '%s': no loadable %s at '%s' (transient objects may have been GC'd since they were returned)"),
					*ObjectProperty->GetName(),
					ObjectProperty->PropertyClass ? *ObjectProperty->PropertyClass->GetName() : TEXT("object"),
					*StringValue));
			}
		}
		if (void* Ptr = GetPropertyValuePtr(ObjectProperty, Outer, Data, ArrayIndex))
		{
			ObjectProperty->SetPropertyValue(Ptr, typename PropertyType::TCppType(LoadedObject));
			return true;
		}
		return false;
	}

	class FUnrealCanvasJsonStructDeserializerBackend : public FJsonStructDeserializerBackend
	{
	public:
		using FJsonStructDeserializerBackend::FJsonStructDeserializerBackend;

		/** Non-empty object paths that failed to resolve. The call tool checks
		 *  this after Deserialize and fails the call rather than silently
		 *  invoking with nulls. */
		TArray<FString> ObjectLoadFailures;

		/** Property VALUES that failed to convert (bad enum name, wrong-shaped
		 *  scalar, …). Out-of-band like ObjectLoadFailures because
		 *  FStructDeserializer swallows a false from ReadProperty — it logs
		 *  Verbose and continues, so the call would otherwise run with the
		 *  default value and report success. MissingFields=Error only covers
		 *  unknown KEYS; this accumulator closes the wrong-VALUE hole. */
		TArray<FString> ValueConversionFailures;

		virtual bool ReadProperty(FProperty* Property, FProperty* Outer, void* Data, int32 ArrayIndex) override
		{
			const bool bOk = ReadPropertyInner(Property, Outer, Data, ArrayIndex);
			if (!bOk)
			{
				// Name the outermost param (Outer is set for array elements).
				const FProperty* Named = Outer ? Outer : Property;
				ValueConversionFailures.Add(FString::Printf(
					TEXT("parameter '%s': value could not be converted to %s"),
					*Named->GetName(), *Property->GetCPPType()));
			}
			return bOk;
		}

	private:
		bool ReadPropertyInner(FProperty* Property, FProperty* Outer, void* Data, int32 ArrayIndex)
		{
			if (GetLastNotation() == EJsonNotation::String)
			{
				const FString& StringValue = GetReader()->GetValueAsString();
				if (Property->IsA<FByteProperty>() || Property->IsA<FEnumProperty>())
				{
					return ReadEnumByName(Property, Outer, Data, ArrayIndex, StringValue);
				}
				// FClassProperty derives from FObjectProperty, so this covers both.
				if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
				{
					return ReadObjectByPath(ObjectProperty, Outer, Data, ArrayIndex, StringValue, ObjectLoadFailures);
				}
				if (FWeakObjectProperty* WeakObjectProperty = CastField<FWeakObjectProperty>(Property))
				{
					return ReadObjectByPath(WeakObjectProperty, Outer, Data, ArrayIndex, StringValue, ObjectLoadFailures);
				}
			}
			return FJsonStructDeserializerBackend::ReadProperty(Property, Outer, Data, ArrayIndex);
		}
	};

	class FUnrealCanvasJsonStructSerializerBackend : public FJsonStructSerializerBackend
	{
	public:
		using FJsonStructSerializerBackend::FJsonStructSerializerBackend;

		virtual void WriteProperty(const FStructSerializerState& State, int32 ArrayIndex = 0) override
		{
			// Enums emit display names so results round-trip through the
			// deserializer above and read naturally in the canvas.
			if (State.FieldType == FByteProperty::StaticClass())
			{
				FByteProperty* ByteProperty = CastFieldChecked<FByteProperty>(State.ValueProperty);
				if (ByteProperty->IsEnum())
				{
					const uint8 Value = ByteProperty->GetPropertyValue_InContainer(State.ValueData, ArrayIndex);
					WritePropertyValue(State, ByteProperty->Enum->GetDisplayNameTextByValue(Value).ToString());
					return;
				}
			}
			else if (State.FieldType == FEnumProperty::StaticClass())
			{
				FEnumProperty* EnumProperty = CastFieldChecked<FEnumProperty>(State.ValueProperty);
				const void* ValuePtr = EnumProperty->ContainerPtrToValuePtr<void>(State.ValueData, ArrayIndex);
				const int64 Value = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
				WritePropertyValue(State, EnumProperty->GetEnum()->GetDisplayNameTextByValue(Value).ToString());
				return;
			}
			FJsonStructSerializerBackend::WriteProperty(State, ArrayIndex);
		}
	};

	// -----------------------------------------------------------------------
	// Callability filter (hard). Functions failing this are invisible to
	// ListBlueprintFunctions and rejected by GetSignature/Call regardless of
	// showAll — they cannot work over the bridge at all.
	// -----------------------------------------------------------------------

	static bool IsBridgeCallable(const UFunction& Fn, FString& OutReason)
	{
		if (!Fn.HasAllFunctionFlags(FUNC_Static))
		{
			OutReason = TEXT("only static (function library) functions are supported");
			return false;
		}
		if (!Fn.HasAllFunctionFlags(FUNC_BlueprintCallable | FUNC_Public))
		{
			OutReason = TEXT("not a public BlueprintCallable function");
			return false;
		}
		// Latent functions need a live FLatentActionInfo + latent action manager;
		// via bare ProcessEvent they silently no-op or leak. Reject always.
		if (Fn.HasAnyFunctionFlags(FUNC_Net) || Fn.HasMetaData(TEXT("Latent")))
		{
			OutReason = TEXT("latent/net functions cannot be invoked over the bridge");
			return false;
		}
		if (Fn.HasMetaData(TEXT("DeprecatedFunction")))
		{
			OutReason = TEXT("function is deprecated");
			return false;
		}
		if (Fn.HasMetaData(TEXT("BlueprintInternalUseOnly")))
		{
			OutReason = TEXT("function is internal-use-only");
			return false;
		}
		// CustomThunk marks wildcard-style functions (Kismet array/map helpers
		// etc.) whose params can't be marshaled from a plain JSON description.
		if (Fn.HasMetaData(TEXT("CustomThunk")))
		{
			OutReason = TEXT("custom-thunk / wildcard functions cannot be marshaled");
			return false;
		}
		for (TFieldIterator<FProperty> It(&Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			// Check the param AND (for arrays) its element type — a
			// TArray<FSomeDelegate> param is exactly as unmarshalable as a bare
			// delegate, and checking only the top-level property let it
			// through to fail confusingly inside the serializer.
			const FProperty* Checked = *It;
			if (const FArrayProperty* ArrayProp = CastField<const FArrayProperty>(Checked))
			{
				Checked = ArrayProp->Inner;
			}
			if (Checked->IsA<FDelegateProperty>() || Checked->IsA<FMulticastDelegateProperty>() || Checked->IsA<FInterfaceProperty>())
			{
				OutReason = FString::Printf(TEXT("parameter '%s' is (or contains) a delegate/interface, which cannot be marshaled"), *It->GetName());
				return false;
			}
			if (Checked->IsA<FMapProperty>() || Checked->IsA<FSetProperty>())
			{
				OutReason = FString::Printf(TEXT("parameter '%s' is (or contains) a map/set, which is not supported"), *It->GetName());
				return false;
			}
		}
		return true;
	}

	/** Default (non-showAll) visibility: Blueprint-authored libraries are the
	 *  headline use case and their authors opted into editor context; pure
	 *  natives are side-effect-free. Everything else hides behind showAll. */
	static bool IsEditorSafeDefault(const UClass& Class, const UFunction& Fn)
	{
		return Fn.HasAnyFunctionFlags(FUNC_BlueprintPure) || Cast<const UBlueprintGeneratedClass>(&Class) != nullptr;
	}

	static bool IsSkeletonOrReinstancedClass(const UClass& Class)
	{
		const FString Name = Class.GetName();
		return Class.HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists)
			|| Name.StartsWith(TEXT("SKEL_")) || Name.StartsWith(TEXT("REINST_"))
			|| Name.StartsWith(TEXT("TRASHCLASS_")) || Name.StartsWith(TEXT("HOTRELOADED_"));
	}

	// -----------------------------------------------------------------------
	// Resolution + signature description
	// -----------------------------------------------------------------------

	static UClass* ResolveClassPath(const FString& InPath, FString& OutError)
	{
		UClass* Class = FindObject<UClass>(nullptr, *InPath);
		if (!Class)
		{
			Class = FSoftClassPath(InPath).TryLoadClass<UObject>();
		}
		if (!Class && !InPath.EndsWith(TEXT("_C")))
		{
			// Accept a Blueprint asset path (/Game/X/MyLib.MyLib) in place of its
			// generated class (/Game/X/MyLib.MyLib_C) — pickers hand us the former.
			Class = FSoftClassPath(InPath + TEXT("_C")).TryLoadClass<UObject>();
		}
		if (!Class)
		{
			OutError = FString::Printf(TEXT("Class '%s' could not be found or loaded."), *InPath);
		}
		return Class;
	}

	static UFunction* ResolveFunction(const FString& ClassPath, const FString& FunctionName, UClass*& OutClass, FString& OutError)
	{
		OutClass = ResolveClassPath(ClassPath, OutError);
		if (!OutClass)
		{
			return nullptr;
		}
		UFunction* Fn = OutClass->FindFunctionByName(FName(*FunctionName));
		if (!Fn)
		{
			OutError = FString::Printf(TEXT("Function '%s' not found on class '%s'."), *FunctionName, *ClassPath);
			return nullptr;
		}
		FString Reason;
		if (!IsBridgeCallable(*Fn, Reason))
		{
			OutError = FString::Printf(TEXT("Function '%s' is not callable over the bridge: %s."), *FunctionName, *Reason);
			return nullptr;
		}
		return Fn;
	}

	/** Ancestor chain (leaf first, up to and including UObject) as object
	 *  paths. Lets the canvas check pin covariance (output class feeds input
	 *  wanting a base) with a per-pin lookup instead of mirroring the class
	 *  hierarchy client-side. */
	static FJsonDomBuilder::FArray BuildClassChain(const UClass* Leaf)
	{
		FJsonDomBuilder::FArray Chain;
		for (const UStruct* S = Leaf; S; S = S->GetSuperStruct())
		{
			Chain.Add(S->GetPathName());
		}
		return Chain;
	}

	/** User-facing group for a function — the top segment of its Blueprint
	 *  Category metadata (the hierarchy the BP editor's palette shows), falling
	 *  back to the owning class's display name when no category is authored
	 *  (common for Blueprint-authored libraries; the library name is how those
	 *  functions read in the BP palette too). */
	static FString CategoryGroupOfFunction(const UClass& Class, const UFunction& Fn)
	{
		FString Category = Fn.GetMetaData(TEXT("Category"));
		int32 BarIdx = INDEX_NONE;
		if (Category.FindChar(TEXT('|'), BarIdx))
		{
			Category.LeftInline(BarIdx);
		}
		Category.TrimStartAndEndInline();
		if (!Category.IsEmpty())
		{
			return Category;
		}
		return Class.GetDisplayNameText().ToString();
	}

	static FJsonDomBuilder::FObject DescribeParamType(const FProperty& Prop)
	{
		FJsonDomBuilder::FObject Type;
		Type.Set(TEXT("cppType"), Prop.GetCPPType());

		// Order matters: FClassProperty/FSoftClassProperty derive from the
		// object property types, and enum-carrying bytes beat plain integers.
		if (Prop.IsA<FBoolProperty>())
		{
			Type.Set(TEXT("kind"), TEXT("boolean"));
		}
		else if (const UEnum* Enum = GetEnum(const_cast<FProperty*>(&Prop)))
		{
			Type.Set(TEXT("kind"), TEXT("enum"));
			Type.Set(TEXT("enumPath"), Enum->GetPathName());
			FJsonDomBuilder::FArray Options;
			for (int32 Index = 0; Index < Enum->NumEnums() - 1; ++Index)
			{
				Options.Add(Enum->GetDisplayNameTextByIndex(Index).ToString());
			}
			Type.Set(TEXT("options"), Options);
		}
		else if (Prop.IsA<FByteProperty>() || Prop.IsA<FIntProperty>() || Prop.IsA<FInt64Property>() ||
		         Prop.IsA<FUInt32Property>() || Prop.IsA<FUInt64Property>() || Prop.IsA<FInt16Property>() ||
		         Prop.IsA<FUInt16Property>() || Prop.IsA<FInt8Property>())
		{
			Type.Set(TEXT("kind"), TEXT("integer"));
		}
		else if (Prop.IsA<FFloatProperty>() || Prop.IsA<FDoubleProperty>())
		{
			Type.Set(TEXT("kind"), TEXT("number"));
		}
		else if (Prop.IsA<FStrProperty>())
		{
			Type.Set(TEXT("kind"), TEXT("string"));
		}
		else if (Prop.IsA<FNameProperty>())
		{
			Type.Set(TEXT("kind"), TEXT("name"));
		}
		else if (Prop.IsA<FTextProperty>())
		{
			Type.Set(TEXT("kind"), TEXT("text"));
		}
		else if (const FClassProperty* ClassProp = CastField<FClassProperty>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("class"));
			Type.Set(TEXT("objectClassPath"), ClassProp->MetaClass ? ClassProp->MetaClass->GetPathName() : FString());
			if (ClassProp->MetaClass) Type.Set(TEXT("classChain"), BuildClassChain(ClassProp->MetaClass));
		}
		else if (const FSoftClassProperty* SoftClassProp = CastField<FSoftClassProperty>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("softclass"));
			Type.Set(TEXT("objectClassPath"), SoftClassProp->MetaClass ? SoftClassProp->MetaClass->GetPathName() : FString());
			if (SoftClassProp->MetaClass) Type.Set(TEXT("classChain"), BuildClassChain(SoftClassProp->MetaClass));
		}
		else if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("softobject"));
			Type.Set(TEXT("objectClassPath"), SoftObjProp->PropertyClass ? SoftObjProp->PropertyClass->GetPathName() : FString());
			if (SoftObjProp->PropertyClass) Type.Set(TEXT("classChain"), BuildClassChain(SoftObjProp->PropertyClass));
		}
		else if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("object"));
			Type.Set(TEXT("objectClassPath"), ObjProp->PropertyClass ? ObjProp->PropertyClass->GetPathName() : FString());
			if (ObjProp->PropertyClass) Type.Set(TEXT("classChain"), BuildClassChain(ObjProp->PropertyClass));
		}
		else if (const FStructProperty* StructProp = CastField<FStructProperty>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("struct"));
			Type.Set(TEXT("structPath"), StructProp->Struct ? StructProp->Struct->GetPathName() : FString());
		}
		else if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(&Prop))
		{
			Type.Set(TEXT("kind"), TEXT("array"));
			if (ArrayProp->Inner)
			{
				Type.Set(TEXT("inner"), DescribeParamType(*ArrayProp->Inner));
			}
		}
		else
		{
			Type.Set(TEXT("kind"), TEXT("unsupported"));
		}
		return Type;
	}

	static const TCHAR* ParamDirection(const FProperty& Prop)
	{
		if (Prop.HasAnyPropertyFlags(CPF_ReturnParm))
		{
			return TEXT("return");
		}
		if (Prop.HasAnyPropertyFlags(CPF_OutParm) && !Prop.HasAnyPropertyFlags(CPF_ConstParm))
		{
			return Prop.HasAnyPropertyFlags(CPF_ReferenceParm) ? TEXT("inout") : TEXT("out");
		}
		return TEXT("in");
	}

	/** Parameter names the Blueprint editor would hide on a call node — context
	 *  plumbing, not semantics. Three metadata conventions feed the set:
	 *  WorldContext (Kismet natives), HidePin (e.g. the Automation library's
	 *  DefaultToSelf world-context params), and InternalUseParam
	 *  (comma-separated). LatentInfo needs no entry — latent functions are
	 *  excluded from bridge callability outright. */
	static void CollectHiddenParamNames(const UFunction& Fn, TArray<FString>& OutNames)
	{
		for (const TCHAR* Key : { TEXT("WorldContext"), TEXT("HidePin"), TEXT("InternalUseParam") })
		{
			const FString& Value = Fn.GetMetaData(Key);
			if (Value.IsEmpty())
			{
				continue;
			}
			TArray<FString> Parsed;
			Value.ParseIntoArray(Parsed, TEXT(","), /*bCullEmpty*/ true);
			for (FString& Name : Parsed)
			{
				OutNames.AddUnique(Name.TrimStartAndEnd());
			}
		}
	}

	static FJsonDomBuilder::FObject BuildSignatureJson(const UClass& Class, const UFunction& Fn)
	{
		FJsonDomBuilder::FObject Sig;
		Sig.Set(TEXT("classPath"), Class.GetPathName());
		Sig.Set(TEXT("className"), Class.GetName());
		Sig.Set(TEXT("functionName"), Fn.GetName());
		Sig.Set(TEXT("displayName"), Fn.GetDisplayNameText().ToString());
		Sig.Set(TEXT("tooltip"), Fn.GetToolTipText().ToString());
		Sig.Set(TEXT("category"), Fn.GetMetaData(TEXT("Category")));
		Sig.Set(TEXT("isPure"), Fn.HasAnyFunctionFlags(FUNC_BlueprintPure));

		FJsonDomBuilder::FArray ParamsArr;
		TArray<FString> HiddenParamNames;
		CollectHiddenParamNames(Fn, HiddenParamNames);
		for (TFieldIterator<FProperty> It(&Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			FJsonDomBuilder::FObject Param;
			Param.Set(TEXT("name"), It->GetName());
			Param.Set(TEXT("direction"), ParamDirection(**It));
			Param.Set(TEXT("type"), DescribeParamType(**It));
			// Hidden context plumbing (WorldContext / HidePin /
			// InternalUseParam): the Blueprint editor hides these pins, the
			// call tool auto-fills the world-compatible ones, and the frontend
			// uses the flag to suppress the pin + param UI the same way.
			if (HiddenParamNames.Contains(It->GetName()))
			{
				Param.Set(TEXT("isAutoFilled"), true);
			}
			// Canonical two-channel default lookup (bare param-name metadata =
			// Blueprint-authored pin defaults, then CPP_Default_* = UHT
			// natives) — mirrors the frame-init path in CallBlueprintFunction;
			// reading only CPP_Default_* here made every BP-authored default
			// invisible to the frontend.
			FString DefaultValue;
			if (UEdGraphSchema_K2::FindFunctionParameterDefaultValue(&Fn, *It, DefaultValue))
			{
				// Enum defaults arrive in internal-name form (ECC_WorldStatic);
				// normalize to the display names `options` advertises so a UI
				// can seed a dropdown with a member of its own list. The call
				// path accepts either form regardless.
				if (const UEnum* Enum = GetEnum(const_cast<FProperty*>(*It)))
				{
					const int32 EnumIndex = Enum->GetIndexByNameString(DefaultValue);
					if (EnumIndex != INDEX_NONE)
					{
						DefaultValue = Enum->GetDisplayNameTextByIndex(EnumIndex).ToString();
					}
				}
				Param.Set(TEXT("defaultValue"), DefaultValue);
			}
			ParamsArr.Add(Param);
		}
		Sig.Set(TEXT("params"), ParamsArr);
		return Sig;
	}

	/** The instance-reference class a param carries, for compatibility matching.
	 *  Deliberately EXCLUDES FClassProperty/FSoftClassProperty (TSubclassOf —
	 *  wants a class, not an instance path). Soft and weak refs are INCLUDED:
	 *  soft marshals from a path string via the stock backend, weak via our
	 *  override — both work with the objectRef pin's path values. */
	static const UClass* InstanceClassOfParam(const FProperty& Prop)
	{
		if (CastField<FClassProperty>(&Prop) || CastField<FSoftClassProperty>(&Prop))
		{
			return nullptr;
		}
		if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(&Prop))
		{
			return ObjProp->PropertyClass;
		}
		return nullptr;
	}

	/** Inheritance distance from Derived up to Base; INDEX_NONE if unrelated. */
	static int32 ClassDepth(const UClass* Derived, const UClass* Base)
	{
		int32 Depth = 0;
		for (const UStruct* S = Derived; S; S = S->GetSuperStruct(), ++Depth)
		{
			if (S == Base)
			{
				return Depth;
			}
		}
		return INDEX_NONE;
	}

	/** Best (shallowest) compatibility match between a function and a pin class.
	 *  bConsume=true: dragging an OUTPUT of PinClass — match in/inout params
	 *  whose class is an ancestor of PinClass (the function can consume it).
	 *  bConsume=false: dragging an INPUT wanting PinClass — match return/out
	 *  params whose class IS-A PinClass (the function can produce it). */
	static bool FindCompatibilityMatch(const UFunction& Fn, const UClass* PinClass, bool bConsume, FString& OutParamName, int32& OutDepth)
	{
		// Hidden context params (WorldContext / HidePin / InternalUseParam)
		// are plumbing, not semantics: they accept any UObject and the call
		// tool auto-fills the world-compatible ones, so counting them as
		// "consumers" would suggest every context-taking function for every
		// dragged object pin. Same exclusion the Blueprint editor applies by
		// hiding these pins outright.
		TArray<FString> HiddenParamNames;
		CollectHiddenParamNames(Fn, HiddenParamNames);
		OutDepth = INDEX_NONE;
		for (TFieldIterator<FProperty> It(&Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (HiddenParamNames.Contains(It->GetName()))
			{
				continue;
			}
			const bool bIsReturnish = It->HasAnyPropertyFlags(CPF_ReturnParm)
				|| (It->HasAnyPropertyFlags(CPF_OutParm) && !It->HasAnyPropertyFlags(CPF_ConstParm));
			const bool bIsInput = !It->HasAnyPropertyFlags(CPF_ReturnParm)
				&& (!It->HasAnyPropertyFlags(CPF_OutParm) || It->HasAnyPropertyFlags(CPF_ReferenceParm));
			if (bConsume ? !bIsInput : !bIsReturnish)
			{
				continue;
			}
			const UClass* ParamClass = InstanceClassOfParam(**It);
			if (!ParamClass)
			{
				continue;
			}
			const int32 Depth = bConsume ? ClassDepth(PinClass, ParamClass) : ClassDepth(ParamClass, PinClass);
			if (Depth != INDEX_NONE && (OutDepth == INDEX_NONE || Depth < OutDepth))
			{
				OutDepth = Depth;
				OutParamName = It->GetName();
			}
		}
		return OutDepth != INDEX_NONE;
	}

	static FJsonDomBuilder::FObject StringProp(const TCHAR* Desc)
	{
		FJsonDomBuilder::FObject P;
		P.Set(TEXT("type"), TEXT("string"));
		P.Set(TEXT("description"), Desc);
		return P;
	}

	static FJsonDomBuilder::FObject BoolProp(const TCHAR* Desc)
	{
		FJsonDomBuilder::FObject P;
		P.Set(TEXT("type"), TEXT("boolean"));
		P.Set(TEXT("description"), Desc);
		return P;
	}

	/** Collect every UObject reachable through one property VALUE, recursing
	 *  into array/map/set elements and struct members — a returned transient
	 *  nested anywhere inside a result struct (the GeometryScript shape) needs
	 *  GC-rooting exactly like a top-level object return. Weak/soft members
	 *  resolve through GetObjectPropertyValue and are rooted too when loaded —
	 *  harmless for a scope's lifetime. Recursion terminates: struct value
	 *  types cannot contain themselves, and containers add one level per
	 *  declared nesting. FOptionalProperty is deliberately unhandled — it is
	 *  not Blueprint-representable, so it cannot appear in a bridge-callable
	 *  signature. Static-array (ArrayDim > 1) fields are handled by
	 *  CollectReferencedObjectsFromContainer, which is the entry point for
	 *  both function params and struct members. */
	static void CollectReferencedObjectsFromContainer(const FProperty* Property, void* Container, TArray<UObject*>& OutObjects);

	static void CollectReferencedObjects(const FProperty* Property, void* ValuePtr, TArray<UObject*>& OutObjects)
	{
		if (const FObjectPropertyBase* ObjProp = CastField<const FObjectPropertyBase>(Property))
		{
			if (UObject* Obj = ObjProp->GetObjectPropertyValue(ValuePtr))
			{
				OutObjects.Add(Obj);
			}
		}
		else if (const FArrayProperty* ArrayProp = CastField<const FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProp, ValuePtr);
			for (int32 Index = 0; Index < Helper.Num(); ++Index)
			{
				CollectReferencedObjects(ArrayProp->Inner, Helper.GetRawPtr(Index), OutObjects);
			}
		}
		else if (const FMapProperty* MapProp = CastField<const FMapProperty>(Property))
		{
			FScriptMapHelper Helper(MapProp, ValuePtr);
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (Helper.IsValidIndex(Index))
				{
					CollectReferencedObjects(MapProp->KeyProp, Helper.GetKeyPtr(Index), OutObjects);
					CollectReferencedObjects(MapProp->ValueProp, Helper.GetValuePtr(Index), OutObjects);
				}
			}
		}
		else if (const FSetProperty* SetProp = CastField<const FSetProperty>(Property))
		{
			FScriptSetHelper Helper(SetProp, ValuePtr);
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (Helper.IsValidIndex(Index))
				{
					CollectReferencedObjects(SetProp->ElementProp, Helper.GetElementPtr(Index), OutObjects);
				}
			}
		}
		else if (const FStructProperty* StructProp = CastField<const FStructProperty>(Property))
		{
			for (TFieldIterator<FProperty> It(StructProp->Struct); It; ++It)
			{
				CollectReferencedObjectsFromContainer(*It, ValuePtr, OutObjects);
			}
		}
	}

	/** ArrayDim-aware entry point: visits every slot of a C-style static array
	 *  field (`TObjectPtr<UObject> Refs[8]`), which single-value walks miss —
	 *  only slot 0 would be rooted while the wire JSON emits all of them. */
	static void CollectReferencedObjectsFromContainer(const FProperty* Property, void* Container, TArray<UObject*>& OutObjects)
	{
		for (int32 Dim = 0; Dim < Property->ArrayDim; ++Dim)
		{
			CollectReferencedObjects(Property, Property->ContainerPtrToValuePtr<void>(Container, Dim), OutObjects);
		}
	}
}

// ---------------------------------------------------------------------------
// FUnrealCanvasObjectScopeRegistry
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge
{
	namespace ScopePrivate
	{
		/** Idle scopes older than this are dropped by the pre-GC sweep — the
		 *  backstop for a frontend that died without ReleaseExecutionScope.
		 *  Sized at 2 hours because the stamp refreshes ONLY on Retain (an
		 *  object-returning call): a graph whose last blueprintCall precedes a
		 *  long generation stage (multi-minute mesh/video jobs, several in
		 *  sequence) must not have its scope swept mid-run. The cost of the
		 *  generous window is bounded — a leaked scope holds at most
		 *  MaxObjectsPerScope small references until the sweep. */
		constexpr double ScopeTtlSeconds = 2.0 * 60.0 * 60.0;

		/** Runaway guard per scope (a loop spamming object-returning calls
		 *  under one id). Excess objects are dropped-oldest with a log line,
		 *  not silently. */
		constexpr int32 MaxObjectsPerScope = 4096;
	}

	FUnrealCanvasObjectScopeRegistry& FUnrealCanvasObjectScopeRegistry::Get()
	{
		// Deliberately leaked: a function-static VALUE would run ~FUnrealCanvasObjectScopeRegistry
		// during CRT static teardown, where removing our lambda from the
		// FCoreUObjectDelegates pre-GC multicast is destruction-order-dependent
		// (the delegate object is itself a static in another TU). FGCObject's
		// own teardown is guarded engine-side, but the delegate removal isn't.
		// The registry holds only editor-lifetime state, so never destructing
		// is strictly safer than destructing late.
		static FUnrealCanvasObjectScopeRegistry* Instance = new FUnrealCanvasObjectScopeRegistry();
		return *Instance;
	}

	FUnrealCanvasObjectScopeRegistry::FUnrealCanvasObjectScopeRegistry()
	{
		// Sweep just before each GC: rooting only ever matters at GC time, so
		// this is exactly as good as a ticker without owning one.
		PreGcSweepHandle = FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([this]()
		{
			SweepExpired();
		});
	}

	FUnrealCanvasObjectScopeRegistry::~FUnrealCanvasObjectScopeRegistry()
	{
		FCoreUObjectDelegates::GetPreGarbageCollectDelegate().Remove(PreGcSweepHandle);
	}

	void FUnrealCanvasObjectScopeRegistry::Retain(const FString& ScopeId, TArrayView<UObject* const> InObjects)
	{
		check(IsInGameThread());
		FScope& Scope = Scopes.FindOrAdd(ScopeId);
		Scope.LastTouchedSeconds = FPlatformTime::Seconds();
		// Entries nulled by GC (undo/ForceDelete of a rooted object) hold
		// nothing — compact them so they don't count against the cap or the
		// released tally. AddUnique: the same object returned by several calls
		// (or several out-params) needs one slot, not one per sighting.
		Scope.Objects.Remove(nullptr);
		for (UObject* Object : InObjects)
		{
			if (Object)
			{
				Scope.Objects.AddUnique(Object);
			}
		}
		if (Scope.Objects.Num() > ScopePrivate::MaxObjectsPerScope)
		{
			const int32 Excess = Scope.Objects.Num() - ScopePrivate::MaxObjectsPerScope;
			Scope.Objects.RemoveAt(0, Excess);
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasBridge] Object scope '%ls' exceeded %d retained objects; dropped the %d oldest.",
				*ScopeId, ScopePrivate::MaxObjectsPerScope, Excess);
		}
	}

	int32 FUnrealCanvasObjectScopeRegistry::Release(const FString& ScopeId)
	{
		check(IsInGameThread());
		FScope Removed;
		if (!Scopes.RemoveAndCopyValue(ScopeId, Removed))
		{
			return 0;
		}
		return Removed.Objects.Num();
	}

	void FUnrealCanvasObjectScopeRegistry::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (TPair<FString, FScope>& Pair : Scopes)
		{
			// Stable references: an entry whose object is force-destroyed
			// anyway (editor undo of a transacted call, ForceDelete) nulls
			// out instead of keeping a dead object partially alive.
			Collector.AddStableReferenceArray(&Pair.Value.Objects);
		}
	}

	FString FUnrealCanvasObjectScopeRegistry::GetReferencerName() const
	{
		return TEXT("FUnrealCanvasObjectScopeRegistry");
	}

	void FUnrealCanvasObjectScopeRegistry::SweepExpired()
	{
		const double Now = FPlatformTime::Seconds();
		for (auto It = Scopes.CreateIterator(); It; ++It)
		{
			if (Now - It->Value.LastTouchedSeconds > ScopePrivate::ScopeTtlSeconds)
			{
				UE_LOGF(LogUnrealCanvasBridge, Log,
					"[UnrealCanvasBridge] Object scope '%ls' expired with %d retained objects (frontend never released it).",
					*It->Key, It->Value.Objects.Num());
				It.RemoveCurrent();
			}
		}
	}
} // namespace UE::UnrealCanvasBridge

// ---------------------------------------------------------------------------
// FUnrealCanvasListBlueprintFunctionsTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasListBlueprintFunctionsTool::GetDescription() const
{
	return TEXT("Lists BlueprintCallable static functions from BlueprintFunctionLibrary classes (native and "
		"Blueprint-authored). Default view is the editor-safe subset (pure natives + Blueprint-authored "
		"libraries); pass showAll=true to include every callable static — impure natives may assume gameplay "
		"state that does not exist in the editor world and can crash the editor. Functions that cannot be "
		"marshaled over the bridge (latent, wildcard, delegate/interface/map/set params) are never listed. "
		"Returns { functions: [{ classPath, className, functionName, displayName, category, isPure, "
		"isEditorSafe }], total, truncated }.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListBlueprintFunctionsTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("search"), StringProp(
		TEXT("Optional case-insensitive substring matched against function name, display name and class name.")));
	Properties.Set(TEXT("classPath"), StringProp(
		TEXT("Optional class or Blueprint asset path (e.g. \"/Script/Engine.KismetMathLibrary\" or "
			"\"/Game/Tools/MyLib.MyLib\"). When set, only that class is listed — loading it on demand, so "
			"unloaded Blueprint libraries become visible.")));
	Properties.Set(TEXT("showAll"), BoolProp(
		TEXT("Default false = editor-safe subset only (pure natives + Blueprint-authored libraries). "
			"True = every callable static, including impure natives that may misbehave in editor context.")));
	FJsonDomBuilder::FObject LimitProp;
	LimitProp.Set(TEXT("type"), TEXT("integer"));
	LimitProp.Set(TEXT("description"), TEXT("Maximum entries to return (default 200)."));
	Properties.Set(TEXT("limit"), LimitProp);
	FJsonDomBuilder::FObject MaxPerClassProp;
	MaxPerClassProp.Set(TEXT("type"), TEXT("integer"));
	MaxPerClassProp.Set(TEXT("description"),
		TEXT("Optional per-class result cap (0 = uncapped). With a cap, omitted counts are reported in "
			"moreByClass so a browser can show breadth-first results with per-class drill-in."));
	Properties.Set(TEXT("maxPerClass"), MaxPerClassProp);
	Properties.Set(TEXT("summarize"), BoolProp(
		TEXT("When true, return aggregates only, no per-function entries. Default grouping is per-class — "
			"{ classes: [{ classPath, className, count }], total }; with groupBy=\"category\" it is "
			"{ groups: [{ group, count }], total }. Every matching group is included (no limit). Pair with a "
			"classPath / categoryGroup call to lazily fetch one group's functions.")));
	Properties.Set(TEXT("groupBy"), StringProp(
		TEXT("Summarize grouping: \"class\" (default) or \"category\" — the top segment of each function's "
			"Blueprint Category metadata (the BP editor's palette hierarchy), falling back to the owning "
			"class's display name when no category is authored.")));
	Properties.Set(TEXT("categoryGroup"), StringProp(
		TEXT("Optional filter: only functions whose category group (see groupBy=\"category\") equals this "
			"string, exactly. The lazy-fetch counterpart of a groupBy=\"category\" summary.")));
	Properties.Set(TEXT("compatibleClassPath"), StringProp(
		TEXT("Optional pin-compatibility filter: an object path of a UClass. Only functions with an "
			"instance-reference parameter compatible with that class are returned, each annotated with "
			"matchedParam and matchDepth (inheritance distance; 0 = exact class). See compatibleDirection.")));
	Properties.Set(TEXT("compatibleDirection"), StringProp(
		TEXT("With compatibleClassPath: \"consume\" (default) finds functions whose in/inout params accept an "
			"instance of the class (drag from an output pin); \"produce\" finds functions whose return/out "
			"params emit one (drag from an input pin).")));
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasListBlueprintFunctionsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;

	if (!IsBlueprintExecutionAllowed())
	{
		return MakeBlueprintExecutionDisabledError();
	}

	FString Search;
	FString ClassPath;
	FString CompatibleClassPath;
	FString CompatibleDirection;
	FString GroupBy;
	FString CategoryGroup;
	bool bShowAll = false;
	bool bSummarize = false;
	int32 Limit = 200;
	int32 MaxPerClass = 0;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("search"), Search);
		Params->TryGetStringField(TEXT("classPath"), ClassPath);
		Params->TryGetStringField(TEXT("compatibleClassPath"), CompatibleClassPath);
		Params->TryGetStringField(TEXT("compatibleDirection"), CompatibleDirection);
		Params->TryGetStringField(TEXT("groupBy"), GroupBy);
		Params->TryGetStringField(TEXT("categoryGroup"), CategoryGroup);
		Params->TryGetBoolField(TEXT("showAll"), bShowAll);
		Params->TryGetBoolField(TEXT("summarize"), bSummarize);
		Params->TryGetNumberField(TEXT("limit"), Limit);
		Params->TryGetNumberField(TEXT("maxPerClass"), MaxPerClass);
	}
	const bool bGroupByCategory = GroupBy == TEXT("category");
	Limit = FMath::Clamp(Limit, 1, 2000);
	MaxPerClass = FMath::Max(MaxPerClass, 0);

	const UClass* CompatibleClass = nullptr;
	if (!CompatibleClassPath.IsEmpty())
	{
		FString Error;
		CompatibleClass = ResolveClassPath(CompatibleClassPath, Error);
		if (!CompatibleClass)
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
	}
	const bool bCompatConsume = CompatibleDirection != TEXT("produce");

	TArray<UClass*> Classes;
	if (!ClassPath.IsEmpty())
	{
		FString Error;
		UClass* Class = ResolveClassPath(ClassPath, Error);
		if (!Class)
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		Classes.Add(Class);
	}
	else
	{
		// GetDerivedClasses answers off the class-hierarchy hash; iterating
		// GUObjectArray (TObjectIterator) walks millions of objects in a loaded
		// Fortnite editor, on a per-keystroke (debounced) path.
		TArray<UClass*> Derived;
		GetDerivedClasses(UBlueprintFunctionLibrary::StaticClass(), Derived, /*bRecursive*/ true);
		for (UClass* Class : Derived)
		{
			if (!IsSkeletonOrReinstancedClass(*Class))
			{
				Classes.Add(Class);
			}
		}
		Classes.Sort([](const UClass& A, const UClass& B) { return A.GetName() < B.GetName(); });
	}

	int32 Total = 0;
	int32 Emitted = 0;
	bool bTruncated = false;
	TMap<FString, int32> MoreByClass;
	TMap<FString, int32> CountByGroup; // summarize + groupBy=category mode
	FJsonDomBuilder::FArray FunctionsArr;
	FJsonDomBuilder::FArray ClassesArr; // summarize mode (groupBy=class)
	for (UClass* Class : Classes)
	{
		int32 EmittedForClass = 0;
		int32 MatchedForClass = 0;
		for (TFieldIterator<UFunction> FnIt(Class, EFieldIteratorFlags::ExcludeSuper); FnIt; ++FnIt)
		{
			UFunction* Fn = *FnIt;
			FString Reason;
			if (!IsBridgeCallable(*Fn, Reason))
			{
				continue;
			}
			const bool bEditorSafe = IsEditorSafeDefault(*Class, *Fn);
			if (!bShowAll && !bEditorSafe)
			{
				continue;
			}
			// GetDisplayNameText does metadata + localization lookups per call —
			// only pay it when a search needs it (or at emission, below).
			FString DisplayName;
			if (!Search.IsEmpty())
			{
				DisplayName = Fn->GetDisplayNameText().ToString();
				if (!Fn->GetName().Contains(Search)
					&& !DisplayName.Contains(Search)
					&& !Class->GetName().Contains(Search))
				{
					continue;
				}
			}
			FString MatchedParam;
			int32 MatchDepth = INDEX_NONE;
			if (CompatibleClass && !FindCompatibilityMatch(*Fn, CompatibleClass, bCompatConsume, MatchedParam, MatchDepth))
			{
				continue;
			}
			// Category-group filter / aggregation key — computed only when a
			// caller asked for the category view (GetDisplayNameText does
			// metadata + localization work per call).
			FString Group;
			if (bGroupByCategory || !CategoryGroup.IsEmpty())
			{
				Group = CategoryGroupOfFunction(*Class, *Fn);
				if (!CategoryGroup.IsEmpty() && Group != CategoryGroup)
				{
					continue;
				}
			}

			++Total;
			++MatchedForClass;
			if (bSummarize)
			{
				if (bGroupByCategory)
				{
					CountByGroup.FindOrAdd(Group)++;
				}
				continue; // aggregate only — no per-function entries
			}
			// Caps gate EMISSION only; Total (and the per-class omitted tally)
			// keep counting so the client can report scale and offer drill-in.
			// The overall limit counts emitted entries, NOT Total — otherwise
			// per-class-capped suppressions would eat the budget and starve
			// every later class.
			if (MaxPerClass > 0 && EmittedForClass >= MaxPerClass)
			{
				MoreByClass.FindOrAdd(Class->GetPathName())++;
				continue;
			}
			if (Emitted >= Limit)
			{
				bTruncated = true;
				continue;
			}
			++EmittedForClass;
			++Emitted;
			if (DisplayName.IsEmpty())
			{
				DisplayName = Fn->GetDisplayNameText().ToString();
			}

			FJsonDomBuilder::FObject Entry;
			Entry.Set(TEXT("classPath"), Class->GetPathName());
			Entry.Set(TEXT("className"), Class->GetName());
			Entry.Set(TEXT("functionName"), Fn->GetName());
			Entry.Set(TEXT("displayName"), DisplayName);
			Entry.Set(TEXT("category"), Fn->GetMetaData(TEXT("Category")));
			Entry.Set(TEXT("isPure"), Fn->HasAnyFunctionFlags(FUNC_BlueprintPure));
			Entry.Set(TEXT("isEditorSafe"), bEditorSafe);
			Entry.Set(TEXT("isBlueprintAuthored"), Cast<UBlueprintGeneratedClass>(Class) != nullptr);
			if (CompatibleClass)
			{
				Entry.Set(TEXT("matchedParam"), MatchedParam);
				Entry.Set(TEXT("matchDepth"), MatchDepth);
			}
			FunctionsArr.Add(Entry);
		}
		if (bSummarize && !bGroupByCategory && MatchedForClass > 0)
		{
			FJsonDomBuilder::FObject ClassEntry;
			ClassEntry.Set(TEXT("classPath"), Class->GetPathName());
			ClassEntry.Set(TEXT("className"), Class->GetName());
			ClassEntry.Set(TEXT("count"), MatchedForClass);
			ClassesArr.Add(ClassEntry);
		}
	}

	FJsonDomBuilder::FObject ResultObj;
	if (bSummarize && bGroupByCategory)
	{
		CountByGroup.KeySort([](const FString& A, const FString& B) { return A < B; });
		FJsonDomBuilder::FArray GroupsArr;
		for (const TPair<FString, int32>& Pair : CountByGroup)
		{
			FJsonDomBuilder::FObject GroupEntry;
			GroupEntry.Set(TEXT("group"), Pair.Key);
			GroupEntry.Set(TEXT("count"), Pair.Value);
			GroupsArr.Add(GroupEntry);
		}
		ResultObj.Set(TEXT("groups"), GroupsArr);
		ResultObj.Set(TEXT("total"), Total);
	}
	else if (bSummarize)
	{
		ResultObj.Set(TEXT("classes"), ClassesArr);
		ResultObj.Set(TEXT("total"), Total);
	}
	else
	{
		ResultObj.Set(TEXT("functions"), FunctionsArr);
		ResultObj.Set(TEXT("total"), Total);
		ResultObj.Set(TEXT("truncated"), bTruncated);
		if (MoreByClass.Num() > 0)
		{
			FJsonDomBuilder::FObject MoreObj;
			for (const TPair<FString, int32>& Pair : MoreByClass)
			{
				MoreObj.Set(*Pair.Key, Pair.Value);
			}
			ResultObj.Set(TEXT("moreByClass"), MoreObj);
		}
	}
	return UE::ModelContextProtocol::MakeTextResult(UE::UnrealCanvasBridge::Private::SerializeJson(ResultObj));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasGetBlueprintFunctionSignatureTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasGetBlueprintFunctionSignatureTool::GetDescription() const
{
	return TEXT("Describes a bridge-callable Blueprint function's signature: parameter names, directions "
		"(in/out/inout/return), neutral type descriptors (kind, cppType, enum options, struct/object class "
		"paths, array inner types) and declared C++ defaults. Errors with the reason if the function exists "
		"but cannot be invoked over the bridge (latent, wildcard, delegate params, non-static, ...).");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetBlueprintFunctionSignatureTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("classPath"), StringProp(
		TEXT("Class or Blueprint asset path, e.g. \"/Script/Engine.KismetMathLibrary\" or \"/Game/Tools/MyLib.MyLib\".")));
	Properties.Set(TEXT("functionName"), StringProp(TEXT("Exact (non-display) function name, as returned by ListBlueprintFunctions.")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("classPath"));
	Required.Add(TEXT("functionName"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetBlueprintFunctionSignatureTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;

	if (!IsBlueprintExecutionAllowed())
	{
		return MakeBlueprintExecutionDisabledError();
	}

	FString ClassPath;
	FString FunctionName;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("classPath"), ClassPath);
		Params->TryGetStringField(TEXT("functionName"), FunctionName);
	}
	if (ClassPath.IsEmpty() || FunctionName.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("GetBlueprintFunctionSignature requires classPath and functionName."));
	}

	UClass* Class = nullptr;
	FString Error;
	UFunction* Fn = ResolveFunction(ClassPath, FunctionName, Class, Error);
	if (!Fn)
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}

	return UE::ModelContextProtocol::MakeTextResult(
		UE::UnrealCanvasBridge::Private::SerializeJson(BuildSignatureJson(*Class, *Fn)));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasCallBlueprintFunctionTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasCallBlueprintFunctionTool::GetDescription() const
{
	return TEXT("Invokes a bridge-callable Blueprint function (static, on its class default object) with "
		"arguments from a JSON object keyed by parameter name. Enum arguments accept value or display names; "
		"object/class arguments accept object-path strings (loaded synchronously); struct arguments accept "
		"nested JSON objects. Returns a JSON object containing the return value and out-parameters. Runs "
		"synchronously on the game thread — a long-running function blocks the editor until it finishes. "
		"Pass transact=true to wrap the call in an editor transaction when it mutates the level — note undo "
		"capture depends on the called function invoking Modify() on what it changes; direct property writes "
		"may not be recorded. Pass a scopeId to root returned UObjects against garbage collection until "
		"ReleaseExecutionScope(scopeId) — callers chaining transient (non-asset) objects across multiple "
		"calls should use one scopeId for the whole chain and release it when done.");
}

TSharedPtr<FJsonObject> FUnrealCanvasCallBlueprintFunctionTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject ParamsProp;
	ParamsProp.Set(TEXT("type"), TEXT("object"));
	ParamsProp.Set(TEXT("description"),
		TEXT("Arguments keyed by parameter name (see GetBlueprintFunctionSignature). Omitted parameters keep "
			"their default-initialized values."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("classPath"), StringProp(
		TEXT("Class or Blueprint asset path, e.g. \"/Script/Engine.KismetMathLibrary\" or \"/Game/Tools/MyLib.MyLib\".")));
	Properties.Set(TEXT("functionName"), StringProp(TEXT("Exact (non-display) function name.")));
	Properties.Set(TEXT("params"), ParamsProp);
	Properties.Set(TEXT("transact"), BoolProp(
		TEXT("Default false. True wraps the call in an editor transaction so level/asset mutations are undoable.")));
	Properties.Set(TEXT("scopeId"), StringProp(
		TEXT("Optional retention-scope id. Returned UObjects are rooted against garbage collection under this "
			"id until ReleaseExecutionScope(scopeId) or a ~2 h idle expiry — lets transient (non-asset) "
			"objects survive between chained calls. Use one id per logical run/chain.")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("classPath"));
	Required.Add(TEXT("functionName"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasCallBlueprintFunctionTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;

	if (!IsBlueprintExecutionAllowed())
	{
		return MakeBlueprintExecutionDisabledError();
	}

	FString ClassPath;
	FString FunctionName;
	FString ScopeId;
	bool bTransact = false;
	const TSharedPtr<FJsonObject>* ArgsObj = nullptr;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("classPath"), ClassPath);
		Params->TryGetStringField(TEXT("functionName"), FunctionName);
		Params->TryGetStringField(TEXT("scopeId"), ScopeId);
		Params->TryGetBoolField(TEXT("transact"), bTransact);
		// A present-but-non-object `params` must fail loudly: TryGetObjectField
		// leaves ArgsObj null on shape mismatch, which downstream is identical
		// to "no arguments" — the call would run on all defaults and report
		// success (e.g. an LLM sending params as a JSON-encoded STRING).
		if (Params->HasField(TEXT("params")) && !Params->TryGetObjectField(TEXT("params"), ArgsObj))
		{
			return UE::ModelContextProtocol::MakeErrorResult(
				TEXT("CallBlueprintFunction: 'params' must be a JSON object keyed by parameter name (not a string or array)."));
		}
	}
	if (ClassPath.IsEmpty() || FunctionName.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("CallBlueprintFunction requires classPath and functionName."));
	}

	UClass* Class = nullptr;
	FString Error;
	UFunction* Fn = ResolveFunction(ClassPath, FunctionName, Class, Error);
	if (!Fn)
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}

	// A UFunction is a UStruct whose fields are its parameters; FStructOnScope
	// allocates and default-initializes the whole call frame, and ProcessEvent
	// writes return/out-params back into the same block.
	FStructOnScope Frame(Fn);

	// Apply declared defaults to the frame before caller args land —
	// FStructOnScope only constructor/zero-initializes, so without this a
	// param declared `FVector Scale = FVector(1,1,1)` would be invoked at
	// zero. UEdGraphSchema_K2::FindFunctionParameterDefaultValue is the
	// canonical two-channel lookup: BARE param-name metadata first (what the
	// Kismet compiler emits for Blueprint-authored pin defaults — they never
	// get CPP_Default_*), then CPP_Default_* (UHT natives), plus the
	// FClassProperty short-name→path fixup that only lives on the bare-name
	// branch. Hand-rolling either lookup alone silently drops the other
	// channel — RemoteControl's AssignDefaultFunctionArguments has exactly
	// that bug (CPP_Default_*-only).
	for (TFieldIterator<FProperty> ParamIt(Fn); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm); ++ParamIt)
	{
		if (ParamIt->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			continue;
		}
		FString DefaultText;
		if (UEdGraphSchema_K2::FindFunctionParameterDefaultValue(Fn, *ParamIt, DefaultText))
		{
			// A malformed default is a declaration bug worth surfacing — a
			// silently zero-initialized param is this tool's least detectable
			// failure shape.
			if (ParamIt->ImportText_Direct(*DefaultText, ParamIt->ContainerPtrToValuePtr<void>(Frame.GetStructMemory()), nullptr, PPF_None) == nullptr)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasBridge] CallBlueprintFunction '%ls': declared default '%ls' for parameter '%ls' failed to import; the parameter stays zero-initialized.",
					*FunctionName, *DefaultText, *ParamIt->GetName());
			}
		}
	}

	if (ArgsObj && (*ArgsObj)->Values.Num() > 0)
	{
		FString ArgsJson;
		{
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ArgsJson);
			FJsonSerializer::Serialize(ArgsObj->ToSharedRef(), Writer);
		}
		// The stock JSON deserializer backend reads WIDECHAR from its archive,
		// so feed it the raw UTF-16 bytes of the argument string.
		TArray<uint8> ArgsUtf16((const uint8*)GetData(ArgsJson), ArgsJson.Len() * sizeof(TCHAR));
		FMemoryReader Reader(ArgsUtf16);
		FUnrealCanvasJsonStructDeserializerBackend Backend(Reader);
		// MissingFields=Error: an argument key that matches no parameter must
		// FAIL the call, not silently drop (the default Ignore policy would run
		// the function with that param zero-initialized and report success —
		// undetectable by the caller, and this tool's primary caller is an LLM).
		FStructDeserializerPolicies Policies;
		Policies.MissingFields = EStructDeserializerErrorPolicies::Error;
		if (!FStructDeserializer::Deserialize(Frame.GetStructMemory(), *const_cast<UStruct*>(Frame.GetStruct()), Backend, Policies))
		{
			return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
				TEXT("Arguments for '%s' could not be deserialized — an argument name may not match any parameter, or a value has the wrong shape. Check GetBlueprintFunctionSignature."),
				*FunctionName));
		}
		// Both accumulators exist because FStructDeserializer swallows
		// property-level failures (logs Verbose, returns true): object-path
		// loads AND value conversions must fail the call out-of-band, or an
		// LLM sending a hallucinated enum value would run the function with
		// the default and be told it succeeded.
		TArray<FString> Failures = MoveTemp(Backend.ObjectLoadFailures);
		Failures.Append(Backend.ValueConversionFailures);
		if (Failures.Num() > 0)
		{
			return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
				TEXT("CallBlueprintFunction '%s': %s"),
				*FunctionName, *FString::Join(Failures, TEXT("; "))));
		}
	}

	// Auto-fill still-null hidden context parameters (WorldContext / HidePin /
	// InternalUseParam) with the editor world. Kismet natives with
	// meta=(WorldContext=…) — many of them BlueprintPure, i.e. in the DEFAULT
	// browse tier — otherwise hit LogAndReturnNull and return a plausible
	// wrong default (e.g. GetGameTimeInSeconds → 0.0); HidePin+DefaultToSelf
	// world-context params (the Automation library pattern) resolve their
	// world the same way. Only params that can legally HOLD a world are
	// filled (declared UObject or UWorld) — a hidden AActor-typed param stays
	// null rather than receiving a wrong-typed object. An explicit non-null
	// caller value wins; an explicit NULL is indistinguishable from an omitted
	// param here and gets autofilled — a deliberate null context is not an
	// intent this tool supports.
	{
		TArray<FString> HiddenParamNames;
		CollectHiddenParamNames(*Fn, HiddenParamNames);
		for (const FString& HiddenName : HiddenParamNames)
		{
			FObjectPropertyBase* ContextProp = CastField<FObjectPropertyBase>(Fn->FindPropertyByName(FName(*HiddenName)));
			if (!ContextProp || (ContextProp->PropertyClass && !UWorld::StaticClass()->IsChildOf(ContextProp->PropertyClass)))
			{
				continue;
			}
			void* ValuePtr = ContextProp->ContainerPtrToValuePtr<void>(Frame.GetStructMemory());
			if (!ContextProp->GetObjectPropertyValue(ValuePtr))
			{
				ContextProp->SetObjectPropertyValue(ValuePtr, UE::UnrealCanvasBridge::Private::GetEditorWorld());
			}
		}
	}

	UObject* CallTarget = Class->GetDefaultObject();
	if (!CallTarget)
	{
		return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
			TEXT("Class '%s' has no default object to invoke '%s' on."), *ClassPath, *FunctionName));
	}

	{
		TOptional<FScopedTransaction> Transaction;
		if (bTransact)
		{
			Transaction.Emplace(FText::Format(
				NSLOCTEXT("UnrealCanvasBridge", "CallBlueprintFunctionTransaction", "Unreal Canvas: {0}"),
				FText::FromString(Fn->GetName())));
		}
		// Permits BP/script execution from C++ while in the editor (same guard
		// Remote Control uses around its InvokeCall).
		FEditorScriptExecutionGuard ScriptGuard;
		CallTarget->ProcessEvent(Fn, Frame.GetStructMemory());
	}

	// Root returned objects while the frame still holds hard pointers — the
	// serialization below flattens them to path strings, and a transient whose
	// only reference was this frame would otherwise live only until the next
	// GC pass. CollectReferencedObjects recurses through arrays and struct
	// members, so an object nested in a GeometryScript-style result struct is
	// rooted the same as a top-level return.
	if (!ScopeId.IsEmpty())
	{
		TArray<UObject*> ReturnedObjects;
		for (TFieldIterator<FProperty> ParamIt(Fn); ParamIt && ParamIt->HasAnyPropertyFlags(CPF_Parm); ++ParamIt)
		{
			if (!ParamIt->HasAnyPropertyFlags(CPF_ReturnParm | CPF_OutParm))
			{
				continue;
			}
			// Const references carry CPF_OutParm too but are INPUTS — the
			// caller already owns their lifetime, and rooting them only
			// inflates the scope budget. Genuine inout refs (non-const) and
			// returns stay in.
			if (ParamIt->HasAllPropertyFlags(CPF_OutParm | CPF_ConstParm) && !ParamIt->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}
			CollectReferencedObjectsFromContainer(*ParamIt, Frame.GetStructMemory(), ReturnedObjects);
		}
		if (ReturnedObjects.Num() > 0)
		{
			UE::UnrealCanvasBridge::FUnrealCanvasObjectScopeRegistry::Get().Retain(ScopeId, ReturnedObjects);
		}
	}

	TArray<uint8> OutBytes;
	FMemoryWriter Writer(OutBytes);
	FUnrealCanvasJsonStructSerializerBackend SerBackend(Writer, EStructSerializerBackendFlags::Default);
	FStructSerializerPolicies Policies;
	Policies.PropertyFilter = [](const FProperty* CurrentProp, const FProperty* ParentProp) -> bool
	{
		return CurrentProp->HasAnyPropertyFlags(CPF_ReturnParm | CPF_OutParm) || ParentProp != nullptr;
	};
	FStructSerializer::Serialize(Frame.GetStructMemory(), *const_cast<UStruct*>(Frame.GetStruct()), SerBackend, Policies);

	// The stock serializer writes UCS2CHAR (== TCHAR on our editor platforms).
	const FString OutJson = FString::ConstructFromPtrSize((const TCHAR*)OutBytes.GetData(), OutBytes.Num() / sizeof(TCHAR));
	return UE::ModelContextProtocol::MakeTextResult(OutJson.IsEmpty() ? TEXT("{}") : *OutJson);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasReleaseExecutionScopeTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasReleaseExecutionScopeTool::GetDescription() const
{
	return TEXT("Releases a retention scope (CallBlueprintFunction's objects, RunMeshOps' selections): every UObject rooted "
		"under the given scopeId becomes garbage-collectable again. Call this when the run/chain that passed the scopeId finishes. "
		"Releasing an unknown or already-expired scope is a valid no-op (returns released: 0).");
}

TSharedPtr<FJsonObject> FUnrealCanvasReleaseExecutionScopeTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::ReflectionPrivate;
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("scopeId"), StringProp(TEXT("The scope id previously passed to CallBlueprintFunction or RunMeshOps.")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("scopeId"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasReleaseExecutionScopeTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString ScopeId;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("scopeId"), ScopeId);
	}
	if (ScopeId.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("ReleaseExecutionScope requires scopeId."));
	}

	const int32 Released = UE::UnrealCanvasBridge::FUnrealCanvasObjectScopeRegistry::Get().Release(ScopeId);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("released"), Released);
	return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
}

namespace UE::UnrealCanvasBridge
{
	void AddReflectionTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasReleaseExecutionScopeTool>());

		if (ReflectionPrivate::IsBlueprintExecutionAllowed())
		{
			OutTools.LevelTools.Append({
				MakeShared<FUnrealCanvasListBlueprintFunctionsTool>(),
				MakeShared<FUnrealCanvasGetBlueprintFunctionSignatureTool>(),
				MakeShared<FUnrealCanvasCallBlueprintFunctionTool>(),
			});
		}
	}
}
