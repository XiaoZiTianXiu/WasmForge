// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeController.h"

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNode/UAFAnimTree_EditorData.h"
#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeGraphLayout.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "UAFEdGraphScriptingUtils.h"
#include "AssetRegistry/AssetData.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFFunctionCall.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
#include "Containers/Ticker.h"
#include "Editor/Transactor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphToken.h"
#include "Editor.h"
#include "Layout/SlateRect.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/UObjectToken.h"
#include "RigVMCore/RigVMGraphFunctionHost.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMPythonUtils.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAFCompilationScope.h"
#include "UAFNavigationToken.h"
#include "UncookedOnlyUtils.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextVariableReference.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimTreeController)

#define LOCTEXT_NAMESPACE "UAFAnimTreeController"

DEFINE_LOG_CATEGORY_STATIC(LogUAFAnimTreeController, Log, All);

namespace UE::UAF::UncookedOnly::AnimTreeController::Private
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	static TInstancedStruct<FUAFAnimNodeDesc> ToDesc(const FInstancedStruct& InStruct)
	{
		TInstancedStruct<FUAFAnimNodeDesc> Desc;
		if (InStruct.IsValid())
		{
			Desc.InitializeAsScriptStruct(InStruct.GetScriptStruct(), InStruct.GetMemory());
		}
		return Desc;
	}

	static FInstancedStruct ToInstancedStruct(const TInstancedStruct<FUAFAnimNodeDesc>& InDesc)
	{
		FInstancedStruct Struct;
		if (InDesc.IsValid())
		{
			Struct.InitializeAs(InDesc.GetScriptStruct(), InDesc.GetMemory());
		}
		return Struct;
	}

	/** A name derived from a node type for a node the caller did not name: "Two Way Blend" becomes "TwoWayBlend". */
	static FString MakeBaseNodeName(const UScriptStruct* InStruct)
	{
		FString Name;
		if (InStruct != nullptr)
		{
			// A copy, since FText::ToString returns a reference into the temporary FText
			const FString DisplayName = InStruct->GetDisplayNameText().ToString();
			for (const TCHAR Char : DisplayName)
			{
				if (FChar::IsAlnum(Char) || Char == TEXT('_'))
				{
					Name.AppendChar(Char);
				}
			}
		}
		return Name.IsEmpty() ? FString(TEXT("AnimNode")) : Name;
	}

	/** The sizes the layout works with: as drawn when the graph is open, estimated from the nodes when not. */
	static Layout::FGetNodeSize MakeBestSizeProvider()
	{
		return [](const UEdGraphNode& Node, bool& bOutMeasured)
		{
			FVector2f Size = FVector2f::ZeroVector;
			bOutMeasured = FUAFAnimTreeGraphEditorHooks::GetMeasuredNodeSize.IsBound() && FUAFAnimTreeGraphEditorHooks::GetMeasuredNodeSize.Execute(Node, Size);
			return bOutMeasured ? Size : Layout::EstimateNodeSize(Node);
		};
	}

	static FString BoolToPython(bool bValue)
	{
		return bValue ? TEXT("True") : TEXT("False");
	}

	static FString Vector2DToPython(const FVector2D& InVector)
	{
		return FString::Printf(TEXT("unreal.Vector2D(%s, %s)"), *FString::SanitizeFloat(InVector.X), *FString::SanitizeFloat(InVector.Y));
	}

	static FString LinearColorToPython(const FLinearColor& InColor)
	{
		return FString::Printf(TEXT("unreal.LinearColor(%s, %s, %s, %s)"),
			*FString::SanitizeFloat(InColor.R), *FString::SanitizeFloat(InColor.G), *FString::SanitizeFloat(InColor.B), *FString::SanitizeFloat(InColor.A));
	}

	static FString AssetToPython(const UObject* InAsset)
	{
		return InAsset != nullptr
			? FString::Printf(TEXT("unreal.load_asset(%s)"), *ToPythonString(InAsset->GetPathName()))
			: FString(TEXT("None"));
	}

	/** The Python type of a struct, as the Python plugin names it, such as unreal.UAFTwoWayBlendDesc. */
	static FString StructToPythonType(const UScriptStruct& InStruct)
	{
		const FString PythonType = RigVMPythonUtils::StructToPythonName(&InStruct);

		// Without Python nothing runs the commands, but they still name the type
		return PythonType.IsEmpty() ? FString::Printf(TEXT("unreal.%s"), *InStruct.GetName()) : PythonType;
	}

	/** A property's Python name, as the Python plugin names it: bSyncPhase is sync_phase. */
	static FString PropertyToPythonName(const FProperty& InProperty)
	{
		const FString PythonName = RigVMPythonUtils::PropertyToPythonName(InProperty.GetOwnerStruct(), InProperty.GetFName());

		// Without Python nothing runs the commands, but they still name the property
		return PythonName.IsEmpty() ? InProperty.GetName() : PythonName;
	}

	/**
	 * A Python identifier made from InName for a variable the commands define, such as clip_a for ClipA.
	 * Letters and digits are kept in lower case, and a new word or anything else becomes one underscore.
	 * A Python keyword gets a trailing underscore.
	 */
	static FString ToPythonIdentifier(FStringView InName)
	{
		FString Identifier;
		Identifier.Reserve(InName.Len() + 4);
		for (int32 Index = 0; Index < InName.Len(); ++Index)
		{
			const TCHAR Char = InName[Index];
			if (!FChar::IsAlnum(Char))
			{
				if (!Identifier.IsEmpty() && Identifier[Identifier.Len() - 1] != TEXT('_'))
				{
					Identifier.AppendChar(TEXT('_'));
				}
				continue;
			}

			// A word starts at an upper case letter after a lower case letter or digit, or at the last capital of an
			// acronym that a lower case word follows: UAFAnim is uaf_anim.
			if (FChar::IsUpper(Char) && Index > 0 && !Identifier.IsEmpty() && Identifier[Identifier.Len() - 1] != TEXT('_'))
			{
				const TCHAR Previous = InName[Index - 1];
				const bool bLowerFollows = Index + 1 < InName.Len() && FChar::IsLower(InName[Index + 1]);
				if (FChar::IsLower(Previous) || FChar::IsDigit(Previous) || (FChar::IsUpper(Previous) && bLowerFollows))
				{
					Identifier.AppendChar(TEXT('_'));
				}
			}
			Identifier.AppendChar(FChar::ToLower(Char));
		}

		while (!Identifier.IsEmpty() && Identifier[Identifier.Len() - 1] == TEXT('_'))
		{
			Identifier.LeftChopInline(1);
		}

		static const TSet<FString> Keywords = {
			TEXT("and"), TEXT("as"), TEXT("assert"), TEXT("async"), TEXT("await"), TEXT("break"), TEXT("class"),
			TEXT("continue"), TEXT("def"), TEXT("del"), TEXT("elif"), TEXT("else"), TEXT("except"), TEXT("finally"),
			TEXT("for"), TEXT("from"), TEXT("global"), TEXT("if"), TEXT("import"), TEXT("in"), TEXT("is"), TEXT("lambda"),
			TEXT("nonlocal"), TEXT("not"), TEXT("or"), TEXT("pass"), TEXT("raise"), TEXT("return"), TEXT("try"),
			TEXT("while"), TEXT("with"), TEXT("yield") };
		if (Keywords.Contains(Identifier))
		{
			Identifier.AppendChar(TEXT('_'));
		}
		return Identifier;
	}

	/** Whether Python has a type for InEnum, and so names its values. */
	static bool IsPythonEnum(const UEnum& InEnum)
	{
		// UEnum::HasMetaData hides the FName overload of UField::HasMetaData
		return InEnum.GetClass() == UEnum::StaticClass() && InEnum.GetOuter()->IsA<UPackage>()
			&& (InEnum.GetBoolMetaData(TEXT("BlueprintType")) || InEnum.UField::HasMetaData(TEXT("PythonType")));
	}

	/** A value of an enum, as Python names it: unreal.UAFVariableScope.INTERNAL. Empty when Python cannot name it. */
	static FString EnumValueToPython(const UEnum& InEnum, int64 InValue)
	{
		const int32 Index = InEnum.GetIndexByValue(InValue);
		if (!IsPythonEnum(InEnum) || Index == INDEX_NONE || InEnum.HasMetaData(TEXT("Hidden"), Index))
		{
			return FString();
		}

		return RigVMPythonUtils::EnumValueToPythonString(const_cast<UEnum*>(&InEnum), InValue);
	}

	template<typename EnumType>
	static FString EnumValueToPython(EnumType InValue)
	{
		return EnumValueToPython(*StaticEnum<EnumType>(), static_cast<int64>(InValue));
	}

	static bool IsPythonStruct(const UScriptStruct& InStruct);

	/** A struct, enum or class, as Python gets one: unreal.Vector.static_struct(). */
	static FString TypeObjectToPython(const UObject& InTypeObject)
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(&InTypeObject);
		if (Struct != nullptr && IsPythonStruct(*Struct))
		{
			return FString::Printf(TEXT("%s.static_struct()"), *StructToPythonType(*Struct));
		}
		const FString Path = ToPythonString(InTypeObject.GetPathName());
		return InTypeObject.IsA<UClass>() ? FString::Printf(TEXT("unreal.load_class(None, %s)"), *Path) : FString::Printf(TEXT("unreal.load_object(None, %s)"), *Path);
	}

	static bool IsPythonExposedProperty(const FProperty& InProperty)
	{
		return !InProperty.HasMetaData(TEXT("ScriptNoExport"))
			&& (InProperty.HasAnyPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintAssignable) || InProperty.HasMetaData(TEXT("PythonReadOnly")) || InProperty.HasMetaData(TEXT("PythonReadWrite")));
	}

	/** Whether Python has a type for InStruct, by the Python plugin's rules. */
	static bool IsPythonStruct(const UScriptStruct& InStruct)
	{
		if (InStruct.GetClass() != UScriptStruct::StaticClass() || !InStruct.GetOuter()->IsA<UPackage>())
		{
			return false;
		}

		// PythonType on a parent overrides NotBlueprintType
		bool bNotBlueprintType = false;
		for (const UScriptStruct* Struct = &InStruct; Struct != nullptr; Struct = Cast<UScriptStruct>(Struct->GetSuperStruct()))
		{
			if (Struct->HasMetaData(TEXT("PythonType")))
			{
				return true;
			}
			if (!bNotBlueprintType && Struct->GetBoolMetaData(TEXT("BlueprintType")))
			{
				return true;
			}
			bNotBlueprintType |= Struct->GetBoolMetaData(TEXT("NotBlueprintType"));
		}

		for (TFieldIterator<FProperty> It(&InStruct, EFieldIterationFlags::None); It; ++It)
		{
			if (IsPythonExposedProperty(**It))
			{
				return true;
			}
		}
		return false;
	}

	/** Whether set_editor_property can set InProperty. */
	static bool CanSetEditorProperty(const FProperty& InProperty)
	{
		return InProperty.HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible | CPF_BlueprintAssignable)
			&& !InProperty.HasAnyPropertyFlags(CPF_EditConst | CPF_Deprecated) && !InProperty.HasMetaData(TEXT("ScriptNoExport"));
	}

	/**
	 * A statement setting InProperty of the struct in InVariable to InExpression: with set_editor_property, or as an
	 * attribute for a property only Python sees, such as a descriptor's node_name. False when Python cannot set it.
	 */
	static bool SetMemberToPython(const FString& InVariable, const FProperty& InProperty, const FString& InExpression, FString& OutLine)
	{
		if (CanSetEditorProperty(InProperty))
		{
			OutLine = FString::Printf(TEXT("%s.set_editor_property('%s', %s)"), *InVariable, *PropertyToPythonName(InProperty), *InExpression);
			return true;
		}
		if (InProperty.HasMetaData(TEXT("PythonReadWrite")))
		{
			OutLine = FString::Printf(TEXT("%s.%s = %s"), *InVariable, *PropertyToPythonName(InProperty), *InExpression);
			return true;
		}
		return false;
	}

	/** Whether a struct's Python constructor takes InProperty as a keyword argument. */
	static bool IsPythonInitParam(const FProperty& InProperty)
	{
		return InProperty.HasAnyPropertyFlags(CPF_BlueprintVisible) && !InProperty.HasAnyPropertyFlags(CPF_BlueprintReadOnly | CPF_EditConst | CPF_Deprecated)
			&& !InProperty.HasMetaData(TEXT("ScriptNoExport"));
	}

	/** A float as Python reads it back the same: 0.5 rather than 0.500000. False for infinities and NaN. */
	static bool FloatToPython(double InValue, bool bInSinglePrecision, FString& OutText)
	{
		if (!FMath::IsFinite(InValue))
		{
			return false;
		}

		OutText = FString::SanitizeFloat(InValue);
		const double ReadBack = FCString::Atod(*OutText);
		if (bInSinglePrecision ? static_cast<float>(ReadBack) != static_cast<float>(InValue) : ReadBack != InValue)
		{
			OutText = bInSinglePrecision ? FString::Printf(TEXT("%.9g"), InValue) : FString::Printf(TEXT("%.17g"), InValue);
		}
		return true;
	}

	using FVariableReferenceVisitor = TFunctionRef<void(FAnimNextVariableReference&)>;
	using FFunctionReferenceVisitor = TFunctionRef<void(FAnimNextFunctionReference&)>;

	static void VisitSourceReferences(const UStruct& InStruct, void* InMemory, FVariableReferenceVisitor InVariable, FFunctionReferenceVisitor InFunction, int32 InDepth);

	static void VisitSourceReferencesInValue(const FProperty& InProperty, void* InValue, FVariableReferenceVisitor InVariable, FFunctionReferenceVisitor InFunction, int32 InDepth)
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty))
		{
			FScriptArrayHelper Array(ArrayProperty, InValue);
			for (int32 Index = 0; Index < Array.Num(); ++Index)
			{
				VisitSourceReferencesInValue(*ArrayProperty->Inner, Array.GetRawPtr(Index), InVariable, InFunction, InDepth);
			}
			return;
		}

		const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty);
		if (StructProperty == nullptr)
		{
			return;
		}

		if (StructProperty->Struct == FAnimNextVariableReference::StaticStruct())
		{
			InVariable(*static_cast<FAnimNextVariableReference*>(InValue));
		}
		else if (StructProperty->Struct == FAnimNextFunctionReference::StaticStruct())
		{
			InFunction(*static_cast<FAnimNextFunctionReference*>(InValue));
		}
		else if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
		{
			FInstancedStruct& Instanced = *static_cast<FInstancedStruct*>(InValue);
			if (Instanced.IsValid())
			{
				VisitSourceReferences(*Instanced.GetScriptStruct(), Instanced.GetMutableMemory(), InVariable, InFunction, InDepth + 1);
			}
		}
		else
		{
			VisitSourceReferences(*StructProperty->Struct, InValue, InVariable, InFunction, InDepth + 1);
		}
	}

	/** Calls the visitors with each variable and function reference in a value of InStruct, in members, arrays and instanced structs. */
	static void VisitSourceReferences(const UStruct& InStruct, void* InMemory, FVariableReferenceVisitor InVariable, FFunctionReferenceVisitor InFunction, int32 InDepth = 0)
	{
		// Deeper than any descriptor nests; it stops a struct that holds an array of itself
		if (InDepth > 16)
		{
			return;
		}

		for (TFieldIterator<FProperty> It(&InStruct); It; ++It)
		{
			for (int32 Index = 0; Index < It->ArrayDim; ++Index)
			{
				VisitSourceReferencesInValue(**It, It->ContainerPtrToValuePtr<void>(InMemory, Index), InVariable, InFunction, InDepth);
			}
		}
	}

	/** The Guid a reference caches, which is not otherwise writable. */
	template<typename ReferenceType>
	static FGuid& GetReferenceGuid(ReferenceType& InReference, const TCHAR* InGuidPropertyName)
	{
		const FStructProperty* GuidProperty = FindFProperty<FStructProperty>(ReferenceType::StaticStruct(), InGuidPropertyName);
		check(GuidProperty != nullptr && GuidProperty->Struct == TBaseStructure<FGuid>::Get());
		return *GuidProperty->ContainerPtrToValuePtr<FGuid>(&InReference);
	}

	/**
	 * Clears the Guids of the references in InNodeData to variables and functions of InAsset. A reference without one
	 * finds its source by name, so it reads the same source in a copy of InAsset, whose sources have Guids of their own.
	 */
	static void ClearSourceGuids(FInstancedStruct& InNodeData, const UObject& InAsset)
	{
		VisitSourceReferences(*InNodeData.GetScriptStruct(), InNodeData.GetMutableMemory(),
			[&InAsset](FAnimNextVariableReference& InReference)
			{
				if (InReference.GetObject() == &InAsset)
				{
					GetReferenceGuid(InReference, TEXT("CachedGuid")).Invalidate();
				}
			},
			[&InAsset](FAnimNextFunctionReference& InReference)
			{
				if (InReference.GetObject() == &InAsset)
				{
					GetReferenceGuid(InReference, TEXT("FunctionGuid")).Invalidate();
				}
			});
	}

	/** Gives references in InNodeData to InAsset's variables and functions that have no Guid the one their source has. */
	static void RestoreSourceGuids(const UScriptStruct& InStruct, void* InNodeData, UUAFRigVMAsset& InAsset)
	{
		using namespace UE::UAF::UncookedOnly;

		VisitSourceReferences(InStruct, InNodeData,
			[&InAsset](FAnimNextVariableReference& InReference)
			{
				if (InReference.GetObject() == &InAsset && !GetReferenceGuid(InReference, TEXT("CachedGuid")).IsValid())
				{
					InReference = FAnimNextVariableReference::FromName(InReference.GetName(), &InAsset);
				}
			},
			[&InAsset](FAnimNextFunctionReference& InReference)
			{
				if (InReference.GetObject() == &InAsset && !InReference.GetFunctionGuid().IsValid())
				{
					const FRigVMGraphFunctionHeader Header = FUtils::ResolveFunctionHeader(InReference);
					if (Header.IsValid())
					{
						InReference = FAnimNextFunctionReference::FromHeader(Header, &InAsset);
					}
				}
			});
	}

	/** What generated commands write for the asset they edit. The command puts back the path of the asset it runs on. */
	static const TCHAR* AssetPathToken = TEXT("{asset}");

	/** Python names the generated commands define themselves, which nothing else may take. */
	static TSet<FString> MakeReservedPythonNames()
	{
		return { TEXT("unreal"), TEXT("asset"), TEXT("controller"), TEXT("desc") };
	}

	/** InHint, or InHint_2 and so on when that is taken, which is then taken. */
	static FString MakeUniquePythonName(const FString& InHint, TSet<FString>& InOutTaken)
	{
		FString Name = InHint.IsEmpty() ? FString(TEXT("value")) : InHint;
		if (FChar::IsDigit(Name[0]))
		{
			Name.InsertAt(0, TEXT('_'));
		}

		const FString Base = Name;
		for (int32 Suffix = 2; InOutTaken.Contains(Name); ++Suffix)
		{
			Name = FString::Printf(TEXT("%s_%d"), *Base, Suffix);
		}
		InOutTaken.Add(Name);
		return Name;
	}

	/**
	 * Writes values as Python expressions, the way a script would spell them: literals, enum values, assets, lists, and
	 * structs built member by member. Statements an expression needs first, such as those building a struct in a
	 * variable, are added to the lines. A value Python cannot spell is refused, with nothing added.
	 */
	class FPythonValueWriter
	{
	public:
		FPythonValueWriter(const UObject& InAsset, TArray<FString>& InLines, TSet<FString>& InTakenNames)
			: Asset(InAsset), Lines(InLines), TakenNames(InTakenNames)
		{
		}

		/** An expression for InValue, a value of InProperty. InNameHint names a variable it may need. */
		bool Write(const FProperty& InProperty, const void* InValue, const FString& InNameHint, FString& OutExpression)
		{
			const int32 NumLines = Lines.Num();
			if (WriteValue(InProperty, InValue, InNameHint, OutExpression))
			{
				return true;
			}
			Lines.SetNum(NumLines);
			return false;
		}

	private:
		bool WriteValue(const FProperty& InProperty, const void* InValue, const FString& InNameHint, FString& OutExpression)
		{
			if (InProperty.ArrayDim != 1)
			{
				return false;
			}

			if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(&InProperty))
			{
				OutExpression = BoolToPython(BoolProperty->GetPropertyValue(InValue));
				return true;
			}
			if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&InProperty))
			{
				OutExpression = EnumValueToPython(*EnumProperty->GetEnum(), EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(InValue));
				return !OutExpression.IsEmpty();
			}
			if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(&InProperty))
			{
				if (const UEnum* Enum = NumericProperty->GetIntPropertyEnum())
				{
					OutExpression = EnumValueToPython(*Enum, NumericProperty->GetSignedIntPropertyValue(InValue));
					return !OutExpression.IsEmpty();
				}
				if (NumericProperty->IsFloatingPoint())
				{
					return FloatToPython(NumericProperty->GetFloatingPointPropertyValue(InValue), NumericProperty->IsA<FFloatProperty>(), OutExpression);
				}
				OutExpression = NumericProperty->GetNumericPropertyValueToString(InValue);
				return true;
			}
			if (const FNameProperty* NameProperty = CastField<FNameProperty>(&InProperty))
			{
				OutExpression = ToPythonString(NameProperty->GetPropertyValue(InValue).ToString());
				return true;
			}
			if (const FStrProperty* StrProperty = CastField<FStrProperty>(&InProperty))
			{
				OutExpression = ToPythonString(StrProperty->GetPropertyValue(InValue));
				return true;
			}
			if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(&InProperty))
			{
				return WriteObjectPath(SoftObjectProperty->GetPropertyValue(InValue).ToSoftObjectPath(), SoftObjectProperty->IsA<FSoftClassProperty>(), OutExpression);
			}
			if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&InProperty))
			{
				// An instanced object belongs to the value, so loading it would share it
				const UObject* Object = ObjectProperty->GetObjectPropertyValue(InValue);
				if (ObjectProperty->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance) || (Object != nullptr && !Object->IsAsset() && !Object->IsA<UClass>()))
				{
					return false;
				}
				return WriteObjectPath(FSoftObjectPath(Object), Object != nullptr && Object->IsA<UClass>(), OutExpression);
			}
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
			{
				return WriteStruct(*StructProperty->Struct, InValue, InNameHint, OutExpression);
			}
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty))
			{
				FScriptArrayHelper Array(ArrayProperty, InValue);
				TArray<FString> Items;
				for (int32 Index = 0; Index < Array.Num(); ++Index)
				{
					if (!WriteValue(*ArrayProperty->Inner, Array.GetRawPtr(Index), InNameHint, Items.AddDefaulted_GetRef()))
					{
						return false;
					}
				}
				OutExpression = FString::Printf(TEXT("[%s]"), *FString::Join(Items, TEXT(", ")));
				return true;
			}

			// Text keeps a localization key Python does not spell, and sets, maps and the rest are rare in node data
			return false;
		}

		bool WriteObjectPath(const FSoftObjectPath& InPath, bool bInIsClass, FString& OutExpression)
		{
			if (InPath.IsNull())
			{
				OutExpression = TEXT("None");
			}
			else if (InPath == FSoftObjectPath(&Asset))
			{
				OutExpression = TEXT("asset");
			}
			else
			{
				// A transient object cannot be loaded, only found while it exists
				const FString Path = ToPythonString(InPath.ToString());
				if (InPath.GetLongPackageFName() == GetTransientPackage()->GetFName())
				{
					OutExpression = FString::Printf(TEXT("unreal.find_object(None, %s)"), *Path);
				}
				else
				{
					OutExpression = bInIsClass ? FString::Printf(TEXT("unreal.load_class(None, %s)"), *Path) : FString::Printf(TEXT("unreal.load_asset(%s)"), *Path);
				}
			}
			return true;
		}

		/** The members of a value of InStruct that differ from those of InCompareTo, or false when one cannot be set. */
		static bool GetChangedMembers(const UScriptStruct& InStruct, const void* InValue, const void* InCompareTo, const FProperty* InSkip, TArray<const FProperty*>& OutChanged)
		{
			for (TFieldIterator<FProperty> It(&InStruct); It; ++It)
			{
				if (*It == InSkip || !It->ShouldPort() || It->Identical_InContainer(InValue, InCompareTo, 0, PPF_None))
				{
					continue;
				}
				if (It->ArrayDim != 1)
				{
					return false;
				}
				OutChanged.Add(*It);
			}
			return true;
		}

		/** Sets InMembers of the struct in InVariable to their values in InValue. */
		bool SetMembers(const FString& InVariable, TConstArrayView<const FProperty*> InMembers, const void* InValue)
		{
			for (const FProperty* Member : InMembers)
			{
				const FString PythonName = PropertyToPythonName(*Member);
				FString Expression;
				if (!WriteValue(*Member, Member->ContainerPtrToValuePtr<void>(InValue), PythonName, Expression))
				{
					return false;
				}

				FString Line;
				if (!SetMemberToPython(InVariable, *Member, Expression, Line))
				{
					return false;
				}
				Lines.Add(MoveTemp(Line));
			}
			return true;
		}

		bool WriteStruct(const UScriptStruct& InStruct, const void* InValue, const FString& InNameHint, FString& OutExpression)
		{
			if (&InStruct == TBaseStructure<FInstancedStruct>::Get())
			{
				// Python wraps a plain struct given for an instanced struct
				const FInstancedStruct& Instanced = *static_cast<const FInstancedStruct*>(InValue);
				if (!Instanced.IsValid())
				{
					OutExpression = TEXT("unreal.InstancedStruct()");
					return true;
				}
				return WriteStruct(*Instanced.GetScriptStruct(), Instanced.GetMemory(), InNameHint, OutExpression);
			}

			if (InStruct.IsChildOf(FBindableValueBase::StaticStruct()) && static_cast<const FBindableValueBase*>(InValue)->HasBinding())
			{
				return WriteBinding(InStruct, InValue, InNameHint, OutExpression);
			}

			if (!IsPythonStruct(InStruct))
			{
				return false;
			}

			// Python builds a struct from its type's defaults, so members are written as they differ from those
			const FStructOnScope Defaults(&InStruct);
			TArray<const FProperty*> Changed;
			if (!GetChangedMembers(InStruct, InValue, Defaults.GetStructMemory(), nullptr, Changed))
			{
				return false;
			}

			const FString Type = StructToPythonType(InStruct);
			if (Algo::AllOf(Changed, [](const FProperty* InMember) { return IsPythonInitParam(*InMember); }))
			{
				TArray<FString> Arguments;
				for (const FProperty* Member : Changed)
				{
					const FString PythonName = PropertyToPythonName(*Member);
					FString Expression;
					if (!WriteValue(*Member, Member->ContainerPtrToValuePtr<void>(InValue), PythonName, Expression))
					{
						return false;
					}
					Arguments.Add(FString::Printf(TEXT("%s=%s"), *PythonName, *Expression));
				}
				OutExpression = FString::Printf(TEXT("%s(%s)"), *Type, *FString::Join(Arguments, TEXT(", ")));
				return true;
			}

			// Members only the editor sees are not constructor arguments
			OutExpression = MakeUniquePythonName(InNameHint, TakenNames);
			Lines.Add(FString::Printf(TEXT("%s = %s()"), *OutExpression, *Type));
			return SetMembers(OutExpression, Changed, InValue);
		}

		/**
		 * A bound bindable value, made by the asset declaring its source as a script makes one. Refused when the binding
		 * does not resolve or holds more than make_variable_binding or make_function_binding gives, such as arguments.
		 */
		bool WriteBinding(const UScriptStruct& InStruct, const void* InValue, const FString& InNameHint, FString& OutExpression)
		{
			using namespace UE::UAF::UncookedOnly;

			const FBindableValueBase& Bindable = *static_cast<const FBindableValueBase*>(InValue);
			TInstancedStruct<FBindableValueBase> Actual;
			Actual.InitializeAsScriptStruct(&InStruct, static_cast<const uint8*>(InValue));

			FName SourceName;
			FString SubPropertyPath;
			bool bIsFunction = false;
			UUAFRigVMAsset* Owner = nullptr;
			if (!UUAFRigVMAssetLibrary::GetBindingSource(Actual, SourceName, SubPropertyPath, bIsFunction, Owner) || Owner == nullptr || SourceName.IsNone())
			{
				return false;
			}

			// A binding that resolves is one the make functions make without an error
			const FUAFPropertyBinding& Binding = *Bindable.GetBinding();
			if (BindingPropertyUtils::Validation::ValidatePropertyBinding(Binding, FBindableValueBase::GetBindableValueType(&InStruct, &Bindable), Owner) != EBindingValidationResult::Valid)
			{
				return false;
			}

			const TInstancedStruct<FBindableValueBase> Made = bIsFunction
				? UUAFRigVMAssetLibrary::MakeFunctionBinding(Owner, SourceName, const_cast<UScriptStruct*>(&InStruct))
				: UUAFRigVMAssetLibrary::MakeVariableBinding(Owner, SourceName, SubPropertyPath, const_cast<UScriptStruct*>(&InStruct));
			const FProperty* BindingProperty = FBindableValueBase::StaticStruct()->FindPropertyByName(TEXT("Binding"));
			if (Made.GetScriptStruct() != &InStruct || BindingProperty == nullptr || !BindingProperty->Identical_InContainer(InValue, Made.GetMemory(), 0, PPF_None))
			{
				return false;
			}

			FString OwnerExpression;
			WriteObjectPath(FSoftObjectPath(Owner), false, OwnerExpression);

			TArray<FString> Arguments = { ToPythonString(SourceName.ToString()) };
			if (!SubPropertyPath.IsEmpty())
			{
				Arguments.Add(ToPythonString(SubPropertyPath));
			}

			// Left out when it is the type made for the source's
			const FAnimNextParamType SourceType = BindingPropertyUtils::Validation::GetBindingValueType(Binding);
			if (!SourceType.IsValid() || FBindableValueBase::GetBindableStructForType(SourceType) != &InStruct)
			{
				Arguments.Add(FString::Printf(TEXT("bindable_type=%s.static_struct()"), *StructToPythonType(InStruct)));
			}

			const FString Make = FString::Printf(TEXT("%s.make_%s_binding(%s).get_value()"), *OwnerExpression, bIsFunction ? TEXT("function") : TEXT("variable"), *FString::Join(Arguments, TEXT(", ")));

			// What the binding holds besides its source, such as the value it falls back to, is set on what was made
			TArray<const FProperty*> Changed;
			if (!GetChangedMembers(InStruct, InValue, Made.GetMemory(), BindingProperty, Changed))
			{
				return false;
			}
			if (Changed.IsEmpty())
			{
				OutExpression = Make;
				return true;
			}

			OutExpression = MakeUniquePythonName(InNameHint, TakenNames);
			Lines.Add(FString::Printf(TEXT("%s = %s"), *OutExpression, *Make));
			return SetMembers(OutExpression, Changed, InValue);
		}

		const UObject& Asset;
		TArray<FString>& Lines;
		TSet<FString>& TakenNames;
	};

	/**
	 * Python that builds a copy of a descriptor: statements that set it up in desc, which can be none, and an expression
	 * for it. Each property that differs from a new descriptor's is set with set_editor_property, a binding made with
	 * make_variable_binding or make_function_binding. What Python cannot spell is imported as text, in which references
	 * to InAsset's variables and functions are written so they read from the asset the commands run on.
	 *
	 * @param InOutTakenNames	Python names the setup must not take for the variables it needs, which it adds to.
	 * @param bInWithNodeName	Whether to write the descriptor's own node_name, which a command naming the node leaves out.
	 *							Nested descriptors always keep theirs, which names the nodes built from them.
	 */
	static void NodeDataToPython(const FInstancedStruct& InNodeData, const UObject& InAsset, TSet<FString>& InOutTakenNames, TArray<FString>& OutSetup, FString& OutExpression, bool bInWithNodeName = false)
	{
		const UScriptStruct& Struct = *InNodeData.GetScriptStruct();
		const FStructOnScope Defaults(&Struct);

		TArray<FString> Lines;
		FPythonValueWriter Writer(InAsset, Lines, InOutTakenNames);

		static const FProperty* NodeNameProperty = FUAFAnimNodeDesc::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFAnimNodeDesc, NodeName));

		// What is left in here once the properties Python spells are reset is imported as text
		FInstancedStruct AsText = InNodeData;
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			const FProperty& Property = **It;
			const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property);
			if (!Property.ShouldPort() || Property.Identical_InContainer(InNodeData.GetMemory(), Defaults.GetStructMemory(), 0, PPF_None)
				|| IsChildNodeEntryProperty(&Property) || (ArrayProperty != nullptr && IsChildNodeEntryProperty(ArrayProperty->Inner)))
			{
				continue;
			}

			if (!bInWithNodeName && &Property == NodeNameProperty)
			{
				Property.CopyCompleteValue_InContainer(AsText.GetMutableMemory(), Defaults.GetStructMemory());
				continue;
			}

			// Checked first, so a value written into variables for a property Python cannot set leaves no lines behind
			if (!CanSetEditorProperty(Property) && !Property.HasMetaData(TEXT("PythonReadWrite")))
			{
				continue;
			}

			const FString PythonName = PropertyToPythonName(Property);
			FString Expression, Line;
			if (Writer.Write(Property, Property.ContainerPtrToValuePtr<void>(InNodeData.GetMemory()), PythonName, Expression)
				&& SetMemberToPython(TEXT("desc"), Property, Expression, Line))
			{
				Lines.Add(MoveTemp(Line));
				Property.CopyCompleteValue_InContainer(AsText.GetMutableMemory(), Defaults.GetStructMemory());
			}
		}

		ClearSourceGuids(AsText, InAsset);
		FString Text = ExportStructValue(Struct, AsText.GetMemory(), Defaults.GetStructMemory());
		if (!Text.IsEmpty() && Text != TEXT("()"))
		{
			const bool bReadsFromAsset = Text.ReplaceInline(*InAsset.GetPathName(), AssetPathToken, ESearchCase::CaseSensitive) > 0;
			Lines.Insert(FString::Printf(TEXT("desc.import_text(%s)"), bReadsFromAsset
				? *FString::Printf(TEXT("%s.replace('%s', asset.get_path_name())"), *ToPythonString(Text), AssetPathToken)
				: *ToPythonString(Text)), 0);
		}

		OutSetup.Reset();
		if (Lines.IsEmpty())
		{
			OutExpression = FString::Printf(TEXT("%s()"), *StructToPythonType(Struct));
			return;
		}

		OutSetup.Add(FString::Printf(TEXT("desc = %s()"), *StructToPythonType(Struct)));
		OutSetup.Append(MoveTemp(Lines));
		OutExpression = TEXT("desc");
	}

	/**
	 * Readies descriptors nested in a descriptor's pose inputs to be turned into nodes, checking each is a type a node
	 * can be made of. A script fills an FUAFAnimNodeDescEx input through its base and modifiers, so each one's baked
	 * node is rebuilt from them, innermost first, as the details panel does when they change.
	 */
	static bool PrepareNestedDescs(const UScriptStruct& InStruct, uint8* InMemory, TConstArrayView<const UScriptStruct*> InInstantiable, FString& OutError)
	{
		if (!InInstantiable.Contains(&InStruct))
		{
			OutError = FString::Printf(TEXT("'%s' cannot be placed in an anim tree. get_available_node_types lists the types that can."), *InStruct.GetName());
			return false;
		}

		// A node is named after its descriptor's NodeName, and one without is named after its type, as AddNode names it
		FUAFAnimNodeDesc& Desc = *reinterpret_cast<FUAFAnimNodeDesc*>(InMemory);
		if (Desc.NodeName.IsNone())
		{
			Desc.NodeName = *MakeBaseNodeName(&InStruct);
		}

		for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(&InStruct))
		{
			if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
			{
				FUAFAnimNodeDescEx& DescEx = *Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(InMemory);
				TInstancedStruct<FUAFAnimNodeDesc> Base = DescEx.GetBase();
				if (!Base.IsValid())
				{
					// Nothing authored, though text may have filled the baked node directly, which then is what is built.
					// It becomes the base, which builds the same nodes, since the baked node already holds any modifiers.
					TInstancedStruct<FUAFAnimNodeDesc> Baked = DescEx.Get();
					if (Baked.IsValid())
					{
						if (!PrepareNestedDescs(*Baked.GetScriptStruct(), Baked.GetMutableMemory(), InInstantiable, OutError))
						{
							return false;
						}
						DescEx = FUAFAnimNodeDescEx::Make(Baked, {});
					}
					continue;
				}

				if (!PrepareNestedDescs(*Base.GetScriptStruct(), Base.GetMutableMemory(), InInstantiable, OutError))
				{
					return false;
				}

				// Each modifier becomes a node too
				TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>> Modifiers = DescEx.GetModifiers();
				for (TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier : Modifiers)
				{
					if (Modifier.IsValid() && !PrepareNestedDescs(*Modifier.GetScriptStruct(), Modifier.GetMutableMemory(), InInstantiable, OutError))
					{
						return false;
					}
				}

				DescEx.Build(Base, Modifiers);
				continue;
			}

			FInstancedStruct& Nested = *Entry.Property->ContainerPtrToValuePtr<FInstancedStruct>(InMemory);
			if (!Nested.IsValid())
			{
				continue;
			}

			if (Entry.BaseStruct != nullptr && !Nested.GetScriptStruct()->IsChildOf(Entry.BaseStruct))
			{
				OutError = FString::Printf(TEXT("Input '%s' of '%s' takes a %s, not a %s."),
					*Entry.Name.ToString(), *InStruct.GetName(), *Entry.BaseStruct->GetName(), *Nested.GetScriptStruct()->GetName());
				return false;
			}

			if (!PrepareNestedDescs(*Nested.GetScriptStruct(), Nested.GetMutableMemory(), InInstantiable, OutError))
			{
				return false;
			}
		}

		return true;
	}

	static EUAFAnimTreeMessageSeverity ToMessageSeverity(int32 InSeverity)
	{
		// Lower is more severe
		if (InSeverity <= EMessageSeverity::Error)
		{
			return EUAFAnimTreeMessageSeverity::Error;
		}
		return InSeverity <= EMessageSeverity::Warning ? EUAFAnimTreeMessageSeverity::Warning : EUAFAnimTreeMessageSeverity::Info;
	}

	/** The object a compiler message token points at: a graph node, a pin's node, a model node or a navigation target. */
	static const UObject* GetTokenObject(const IMessageToken& InToken)
	{
		switch (InToken.GetType())
		{
		case EMessageToken::EdGraph:
			{
				const FEdGraphToken& EdGraphToken = static_cast<const FEdGraphToken&>(InToken);
				const UEdGraphPin* Pin = EdGraphToken.GetPin();
				return Pin ? Pin->GetOwningNodeUnchecked() : EdGraphToken.GetGraphObject();
			}
		case EMessageToken::Object:
			return static_cast<const FUObjectToken&>(InToken).GetObject().Get();
		case EMessageToken::AssetName:
			// A UAF compile only adds asset name tokens as navigation tokens, as the compiler results navigation also assumes
			return static_cast<const FUAFNavigationToken&>(InToken).GetTarget();
		default:
			return nullptr;
		}
	}

	/**
	 * A compiler message's text, without the severity FTokenizedMessage::ToText puts first.
	 * With InBadgeNode, a token naming that node reads "This node", as the node's badge writes it.
	 */
	static FString GetMessageText(const FTokenizedMessage& InMessage, const UEdGraphNode* InBadgeNode = nullptr)
	{
		FString Text;
		for (const TSharedRef<IMessageToken>& Token : InMessage.GetMessageTokens())
		{
			if (Token->GetType() == EMessageToken::Severity)
			{
				continue;
			}

			const bool bIsBadgeNode = InBadgeNode != nullptr && Token->GetType() == EMessageToken::EdGraph && GetTokenObject(*Token) == InBadgeNode;
			const FString Piece = bIsBadgeNode ? FString(TEXT("This node")) : Token->ToText().ToString();
			if (Piece.IsEmpty())
			{
				continue;
			}

			// Tokens split the text at a link with its spacing kept, but a link token after plain text needs a space
			const bool bNeedsSpace = !Text.IsEmpty() && !FChar::IsWhitespace(Text[Text.Len() - 1]) && !FChar::IsWhitespace(Piece[0])
				&& FCString::Strchr(TEXT(".,;:!?)"), Piece[0]) == nullptr;
			Text += bNeedsSpace ? TEXT(" ") + Piece : Piece;
		}
		return Text;
	}

	/**
	 * Names the node InObject is, or stands for, in OutMessage. False when it is not a node in this asset.
	 * A node in the anim tree graph has no graph name; one in a RigVM graph has the graph's.
	 */
	static bool SetMessageNode(const UObject* InObject, const UUAFAnimTreeEdGraph& InAnimTreeGraph, FUAFAnimTreeCompilerMessage& OutMessage)
	{
		if (const UEdGraphNode* EdNode = Cast<UEdGraphNode>(InObject); EdNode != nullptr && EdNode->GetGraph() == &InAnimTreeGraph)
		{
			OutMessage.NodeName = EdNode->GetFName();
			return true;
		}

		const URigVMEdGraphNode* RigVMEdNode = Cast<URigVMEdGraphNode>(InObject);
		const URigVMNode* ModelNode = RigVMEdNode ? RigVMEdNode->GetModelNode() : Cast<URigVMNode>(InObject);

		// An injected node, such as a variable getter on a pin, cannot be edited by name, so name the node it sits on
		while (ModelNode != nullptr && ModelNode->IsInjected())
		{
			ModelNode = ModelNode->GetTypedOuter<URigVMNode>();
		}

		const URigVMGraph* ModelGraph = ModelNode ? ModelNode->GetGraph() : nullptr;
		if (ModelGraph == nullptr || ModelGraph->GetTypedOuter<UUAFAnimTree_EditorData>() != InAnimTreeGraph.GetTypedOuter<UUAFAnimTree_EditorData>())
		{
			return false;
		}

		OutMessage.NodeName = ModelNode->GetFName();
		OutMessage.GraphName = ModelGraph->GetGraphName();
		return true;
	}

	/**
	 * Calls InFunctor with each property of InStruct a user edits, base type's first as GetChildNodeEntries orders
	 * inputs. Inputs are not among them.
	 */
	template<typename FunctorType>
	static void ForEachEditableProperty(const UStruct& InStruct, FunctorType&& InFunctor)
	{
		TArray<const UStruct*> Chain;
		for (const UStruct* Struct = &InStruct; Struct != nullptr; Struct = Struct->GetSuperStruct())
		{
			Chain.Insert(Struct, 0);
		}

		for (const UStruct* Struct : Chain)
		{
			for (TFieldIterator<FProperty> It(Struct, EFieldIterationFlags::None); It; ++It)
			{
				const FProperty* Property = *It;
				const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
				if (!Property->HasAnyPropertyFlags(CPF_Edit) || Property->HasAnyPropertyFlags(CPF_Deprecated)
					|| IsChildNodeEntryProperty(Property) || (ArrayProperty != nullptr && IsChildNodeEntryProperty(ArrayProperty->Inner)))
				{
					continue;
				}

				InFunctor(*Property);
			}
		}
	}

	/** The type an instanced struct property holds, from the BaseStruct UHT writes for a TInstancedStruct. */
	static UScriptStruct* GetInstancedBaseStruct(const FProperty& InProperty)
	{
		// For an array, UHT puts the key on the array rather than its element
		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty);
		const FStructProperty* StructProperty = CastField<FStructProperty>(ArrayProperty ? ArrayProperty->Inner : &InProperty);
		if (StructProperty == nullptr || StructProperty->Struct != TBaseStructure<FInstancedStruct>::Get())
		{
			return nullptr;
		}

		const FString* BaseStructPath = InProperty.FindMetaData(TEXT("BaseStruct"));
		return BaseStructPath != nullptr ? UClass::TryFindTypeSlow<UScriptStruct>(*BaseStructPath) : nullptr;
	}

	/**
	 * Adds the path of every bindable reachable through InStruct's editable properties, with InPrefix before each:
	 * "Alpha", "Settings.Weight", "Curves[i].Value". Instanced structs are not followed, as their type is not known here.
	 */
	static void GatherBindablePaths(const UStruct& InStruct, const FString& InPrefix, int32 InDepth, TArray<FString>& OutPaths)
	{
		// Deeper than any descriptor nests; it stops a struct that holds an array of itself
		if (InDepth > 8)
		{
			return;
		}

		ForEachEditableProperty(InStruct, [&InPrefix, InDepth, &OutPaths](const FProperty& InProperty)
		{
			FString Path = InPrefix + InProperty.GetName();
			const FProperty* ValueProperty = &InProperty;
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty))
			{
				ValueProperty = ArrayProperty->Inner;
				Path += TEXT("[i]");
			}

			const FStructProperty* StructProperty = CastField<FStructProperty>(ValueProperty);
			if (StructProperty == nullptr || StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
			{
				return;
			}

			if (StructProperty->Struct->IsChildOf(FBindableValueBase::StaticStruct()))
			{
				OutPaths.Add(MoveTemp(Path));
			}
			else
			{
				GatherBindablePaths(*StructProperty->Struct, Path + TEXT("."), InDepth + 1, OutPaths);
			}
		});
	}
}

/**
 * What every edit does around its change: an undo step if asked for, and a recompile bracket so the asset compiles once
 * when the edit (or the undo bracket around it) is done rather than at every step along the way.
 */
struct UUAFAnimTreeController::FEditScope
{
	UE_NONCOPYABLE(FEditScope);

	FEditScope(const UUAFAnimTreeController& InController, const FText& InTitle, bool bInSetupUndoRedo)
		: bInsideOuterTransaction(GEditor != nullptr && GEditor->IsTransactionActive())
		, Transaction(TEXT("UAFAnimTreeController"), InTitle, nullptr, bInSetupUndoRedo)
		, ClientHost(InController.GetEditorData())
	{
		if (ClientHost != nullptr)
		{
			ClientHost->IncrementVMRecompileBracket();
		}
	}

	~FEditScope()
	{
		if (ClientHost != nullptr)
		{
			ClientHost->DecrementVMRecompileBracket();
		}
	}

	/**
	 * Drops the undo step of an edit that changed nothing.
	 * The transaction buffer cannot cancel part of a transaction, and cancels all of it instead.
	 * So inside an undo bracket, or any other open transaction, the scope ends normally.
	 */
	void Cancel()
	{
		if (!bInsideOuterTransaction)
		{
			Transaction.Cancel();
		}
	}

	// Declared before Transaction, so it is read before Transaction begins.
	const bool bInsideOuterTransaction;
	FScopedTransaction Transaction;
	IRigVMClientHost* ClientHost = nullptr;
};

// Access

UUAFAnimTree_EditorData* UUAFAnimTreeController::GetEditorData() const
{
	return Cast<UUAFAnimTree_EditorData>(GetOuter());
}

UUAFAnimTreeEdGraph* UUAFAnimTreeController::GetAnimTreeGraph() const
{
	UUAFAnimTree_EditorData* EditorData = GetEditorData();
	return EditorData != nullptr ? EditorData->GetOrCreateGraph() : nullptr;
}

UE::UAF::UUAFAnimTree* UUAFAnimTreeController::GetAnimTree() const
{
	const UUAFAnimTree_EditorData* EditorData = GetEditorData();
	return EditorData != nullptr ? EditorData->GetTypedOuter<UE::UAF::UUAFAnimTree>() : nullptr;
}

UEdGraph* UUAFAnimTreeController::GetGraph() const
{
	return GetAnimTreeGraph();
}

UEdGraphNode* UUAFAnimTreeController::GetNode(FName InNodeName) const
{
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	return Graph != nullptr ? UE::UAF::UncookedOnly::EdGraphScripting::FindNodeByName(*Graph, InNodeName) : nullptr;
}

void UUAFAnimTreeController::ReportError(const FString& InMessage)
{
	UUAFRigVMAssetEditorData::ReportError(*FString::Printf(TEXT("UUAFAnimTreeController: %s"), *InMessage));
}

void UUAFAnimTreeController::PrintPythonCommand(const FString& InCommand, TConstArrayView<FString> InSetup) const
{
	const UE::UAF::UUAFAnimTree* AnimTree = GetAnimTree();
	const FString AssetName = AnimTree != nullptr ? AnimTree->GetName() : FString();
	for (const FString& Line : InSetup)
	{
		RigVMPythonUtils::Print(AssetName, Line);
	}
	RigVMPythonUtils::Print(AssetName, FString::Printf(TEXT("asset.get_anim_tree_controller().%s"), *InCommand));
}

UEdGraphNode* UUAFAnimTreeController::FindNodeChecked(FName InNodeName) const
{
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return nullptr;
	}

	UEdGraphNode* Node = UE::UAF::UncookedOnly::EdGraphScripting::FindNodeByName(*Graph, InNodeName);
	if (Node == nullptr)
	{
		ReportError(FString::Printf(TEXT("Cannot find node '%s'."), *InNodeName.ToString()));
	}
	return Node;
}

UEdGraphNode_Comment* UUAFAnimTreeController::FindCommentChecked(FName InCommentName) const
{
	UEdGraphNode* Node = FindNodeChecked(InCommentName);
	if (Node == nullptr)
	{
		return nullptr;
	}

	UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
	if (Comment == nullptr)
	{
		ReportError(FString::Printf(TEXT("'%s' is not a comment."), *InCommentName.ToString()));
	}
	return Comment;
}

UUAFAnimTreeEdGraphNode* UUAFAnimTreeController::FindAnimNodeChecked(FName InNodeName) const
{
	UEdGraphNode* Node = FindNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return nullptr;
	}

	UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node);
	if (AnimNode == nullptr)
	{
		ReportError(FString::Printf(TEXT("Node '%s' is not an anim node."), *InNodeName.ToString()));
	}
	return AnimNode;
}

bool UUAFAnimTreeController::ValidateNodeData(const FInstancedStruct& InNodeData)
{
	const UScriptStruct* Struct = InNodeData.GetScriptStruct();
	if (Struct == nullptr)
	{
		ReportError(TEXT("The node data is empty. Pass a descriptor struct, such as unreal.UAFTwoWayBlendDesc()."));
		return false;
	}

	if (!Struct->IsChildOf(UE::UAF::FUAFAnimNodeDesc::StaticStruct()))
	{
		ReportError(FString::Printf(TEXT("'%s' is not an anim node descriptor. Node data is a struct derived from FUAFAnimNodeDesc."), *Struct->GetName()));
		return false;
	}

	if (!UE::UAF::UncookedOnly::AnimTreeGraph::GetInstantiableDescStructs().Contains(Struct))
	{
		ReportError(FString::Printf(TEXT("'%s' cannot be placed in an anim tree. get_available_node_types lists the types that can."), *Struct->GetName()));
		return false;
	}

	return true;
}

FName UUAFAnimTreeController::ResolveNewNodeName(const FString& InRequestedName, const FString& InFallbackBaseName) const
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	const FString BaseName = InRequestedName.IsEmpty() ? InFallbackBaseName : InRequestedName;

	FString Reason;
	if (!IsValidNodeName(BaseName, Reason))
	{
		ReportError(Reason);
		return NAME_None;
	}

	return MakeUniqueNodeName(*GetAnimTreeGraph(), BaseName);
}

UUAFAnimTreeEdGraphNode* UUAFAnimTreeController::SpawnNode(const FInstancedStruct& InDesc, const FVector2D& InPosition, FName InNodeName)
{
	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	Graph->Modify();

	// What FGraphNodeCreator does, but with the name the caller asked for rather than a generated one
	UUAFAnimTreeEdGraphNode* Node = NewObject<UUAFAnimTreeEdGraphNode>(Graph, InNodeName, RF_Transactional);
	Node->NodeData.InitializeAsScriptStruct(InDesc.GetScriptStruct(), InDesc.GetMemory());
	Node->SanitizeChildNodeEntries();
	Graph->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
	Node->CreateNewGuid();
	Node->PostPlacedNewNode();
	Node->AllocateDefaultPins();

	Node->NodePosX = FMath::RoundToInt(InPosition.X);
	Node->NodePosY = FMath::RoundToInt(InPosition.Y);

	Node->MarkGraphModifiedForCompile();
	Graph->NotifyGraphChanged();

	return Node;
}

void UUAFAnimTreeController::CommitNodeData(UUAFAnimTreeEdGraphNode& InNode, const FInstancedStruct& InNewData)
{
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	const bool bTypeChanged = InNewData.GetScriptStruct() != InNode.NodeData.GetScriptStruct();
	UE::UAF::UncookedOnly::AnimTreeGraph::ApplyNodeDesc(InNode, ToDesc(InNewData));

	// A type change rebuilt the graph's widgets already; otherwise the node's inline rows need refreshing
	if (!bTypeChanged)
	{
		if (UEdGraph* Graph = InNode.GetGraph())
		{
			Graph->NotifyNodeChanged(&InNode);
		}
	}
}

void UUAFAnimTreeController::ShareBindingSources(const FInstancedStruct& InNodeData, bool bSetupUndoRedo)
{
	using namespace UE::UAF::UncookedOnly;

	const UE::UAF::UUAFAnimTree* AnimTree = GetAnimTree();
	UUAFAnimTree_EditorData* EditorData = GetEditorData();
	if (AnimTree == nullptr || EditorData == nullptr)
	{
		return;
	}

	BindingPropertyUtils::Visit(InNodeData, FBindableValueBase::StaticStruct(), [AnimTree, EditorData, bSetupUndoRedo](const void*, const FUAFBindingSite& InSite)
	{
		const FBindableValueBase* Bindable = InSite.GetOwningBindable();
		const FUAFPropertyBinding* Binding = Bindable != nullptr ? Bindable->GetBinding() : nullptr;
		if (Binding == nullptr)
		{
			return;
		}

		if (Binding->SourceType == EUAFBindingSourceType::Function)
		{
			const FAnimNextFunctionReference& Function = Binding->FunctionCall.GetFunction();
			if (Function.GetObject() != nullptr && Function.GetObject() != AnimTree)
			{
				FUtils::EnsureFunctionIsPublic(Function);
			}
			return;
		}

		UUAFRigVMAsset* VariableOwner = const_cast<UUAFRigVMAsset*>(Cast<UUAFRigVMAsset>(Binding->SourceVariable.GetObject().Get()));
		if (VariableOwner == nullptr || VariableOwner == AnimTree)
		{
			return;
		}

		FUtils::EnsureVariableIsPublic(FUtils::GetEditorData(VariableOwner), Binding->SourceVariable.GetName(), bSetupUndoRedo);
		if (const UUAFSharedVariables* SharedVariables = Cast<UUAFSharedVariables>(VariableOwner))
		{
			FUtils::EnsureSharedVariableDependency(EditorData, SharedVariables, bSetupUndoRedo);
		}
	});
}

bool UUAFAnimTreeController::CanShareBindingSources(const FInstancedStruct& InNodeData) const
{
	using namespace UE::UAF::UncookedOnly;

	const UE::UAF::UUAFAnimTree* AnimTree = GetAnimTree();
	if (AnimTree == nullptr)
	{
		return true;
	}

	TArray<FString> Errors;
	BindingPropertyUtils::Visit(InNodeData, FBindableValueBase::StaticStruct(), [AnimTree, &Errors](const void*, const FUAFBindingSite& InSite)
	{
		const FBindableValueBase* Bindable = InSite.GetOwningBindable();
		const FUAFPropertyBinding* Binding = Bindable != nullptr ? Bindable->GetBinding() : nullptr;
		if (Binding == nullptr || Binding->SourceType == EUAFBindingSourceType::Function)
		{
			return;
		}

		const UUAFRigVMAsset* VariableOwner = Cast<UUAFRigVMAsset>(Binding->SourceVariable.GetObject().Get());
		if (VariableOwner == nullptr || VariableOwner == AnimTree || FUtils::HasSharedVariableDependency(AnimTree, VariableOwner))
		{
			return;
		}

		// ShareBindingSources adds a dependency on shared variables only, and the compile refuses a variable read without one
		const FString VariableName = Binding->SourceVariable.GetName().ToString();
		if (!VariableOwner->IsA<UUAFSharedVariables>())
		{
			Errors.Add(FString::Printf(TEXT("'%s' is a variable of '%s', which is not a shared variables asset, so this anim tree cannot read it."),
				*VariableName, *VariableOwner->GetPathName()));
		}
		else if (FUtils::HasSharedVariableDependency(VariableOwner, AnimTree))
		{
			Errors.Add(FString::Printf(TEXT("'%s' is a variable of '%s', which depends on this anim tree, so reading it would make a dependency cycle."),
				*VariableName, *VariableOwner->GetPathName()));
		}
	});

	for (const FString& Error : Errors)
	{
		ReportError(Error);
	}
	return Errors.IsEmpty();
}

void UUAFAnimTreeController::RunLayout(UEdGraphNode& InRoot, bool bInNewSubtree)
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	// One synchronous pass, unlike the editor's, which runs again once new nodes have been drawn. A script wants the
	// positions when the call returns, inside its own undo step.
	Layout::FLayoutRequest Request;
	Request.GetNodeSize = UE::UAF::UncookedOnly::AnimTreeController::Private::MakeBestSizeProvider();

	// A new subtree's nodes sit wherever they were created, so comments around them hold nothing yet.
	// The caller placed its root, so the nodes already there stay too, as when the editor builds a subtree.
	if (!bInNewSubtree)
	{
		Request.bMoveCoveredNodes = true;
		if (const UEdGraph* Graph = InRoot.GetGraph())
		{
			Request.CommentFits = Layout::GatherCommentFits(*Graph, Request.GetNodeSize);
		}
	}

	Layout::LayoutFrom(InRoot, Request);
}

// Queries

TArray<FName> UUAFAnimTreeController::GetNodeNames(bool bIncludeComments) const
{
	TArray<FName> Names;
	if (const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph())
	{
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node != nullptr && (Node->IsA<UUAFAnimTreeEdGraphNode>() || (bIncludeComments && Node->IsA<UEdGraphNode_Comment>())))
			{
				Names.Add(Node->GetFName());
			}
		}
	}
	return Names;
}

FName UUAFAnimTreeController::GetOutputNodeName() const
{
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	const UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph != nullptr ? Graph->FindOutputNode() : nullptr;
	return OutputNode != nullptr ? OutputNode->GetFName() : NAME_None;
}

TArray<UScriptStruct*> UUAFAnimTreeController::GetAvailableNodeTypes() const
{
	TArray<UScriptStruct*> Types;
	for (const UScriptStruct* Struct : UE::UAF::UncookedOnly::AnimTreeGraph::GetInstantiableDescStructs())
	{
		Types.Add(const_cast<UScriptStruct*>(Struct));
	}
	Types.Sort([](const UScriptStruct& A, const UScriptStruct& B) { return A.GetName() < B.GetName(); });
	return Types;
}

FUAFAnimTreeNodeTypeInfo UUAFAnimTreeController::DescribeNodeType(UScriptStruct* InNodeType) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	FUAFAnimTreeNodeTypeInfo Info;
	if (InNodeType == nullptr || !InNodeType->IsChildOf(UE::UAF::FUAFAnimNodeDesc::StaticStruct()))
	{
		ReportError(FString::Printf(TEXT("'%s' is not an anim node descriptor type. get_available_node_types lists the types that are."),
			InNodeType != nullptr ? *InNodeType->GetName() : TEXT("None")));
		return Info;
	}

	Info.Type = InNodeType;
	Info.PythonType = StructToPythonType(*InNodeType);
	Info.DisplayName = InNodeType->GetDisplayNameText().ToString();
	Info.Category = GetDescStructCategory(InNodeType).ToString();
	Info.Tooltip = InNodeType->GetToolTipText().ToString();
	Info.bIsModifier = InNodeType->IsChildOf(UE::UAF::FUAFModifierAnimNodeDesc::StaticStruct());

	for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(InNodeType))
	{
		FUAFAnimTreeNodeInputInfo& Input = Info.Inputs.AddDefaulted_GetRef();
		Input.Name = Entry.Name;
		Input.DisplayName = Entry.Property->GetDisplayNameText().ToString();
		// A descriptor ex entry has no base struct, and takes any descriptor
		Input.AcceptedType = const_cast<UScriptStruct*>(Entry.BaseStruct != nullptr ? Entry.BaseStruct : UE::UAF::FUAFAnimNodeDesc::StaticStruct());
	}

	// A new descriptor, for the defaults and to ask which property holds the asset, which only an instance can say
	FInstancedStruct Defaults;
	Defaults.InitializeAs(InNodeType);
	const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(Defaults.GetPtr<UE::UAF::FUAFAnimNodeDesc>());
	const FName AssetPropertyName = HasAsset != nullptr ? HasAsset->GetAssetPropertyName() : NAME_None;

	ForEachEditableProperty(*InNodeType, [&Info, &Defaults, AssetPropertyName](const FProperty& InProperty)
	{
		FUAFAnimTreeNodePropertyInfo& Property = Info.Properties.AddDefaulted_GetRef();
		Property.Name = InProperty.GetFName();
		Property.DisplayName = InProperty.GetDisplayNameText().ToString();
		Property.Tooltip = InProperty.GetToolTipText().ToString();
		Property.Category = InProperty.GetMetaData(TEXT("Category"));
		Property.Type = InProperty.GetCPPType();
		InProperty.ExportText_InContainer(0, Property.DefaultValue, Defaults.GetMemory(), /*Delta*/ nullptr, /*Parent*/ nullptr, PPF_None);

		const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty);
		Property.bBindable = StructProperty != nullptr && StructProperty->Struct->IsChildOf(FBindableValueBase::StaticStruct());
		Property.bAsset = InProperty.GetFName() == AssetPropertyName;
		Property.InstancedBaseType = GetInstancedBaseStruct(InProperty);
	});

	GatherBindablePaths(*InNodeType, FString(), 0, Info.BindablePaths);
	return Info;
}

UScriptStruct* UUAFAnimTreeController::GetNodeType(FName InNodeName) const
{
	const UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(FindNodeChecked(InNodeName));
	return Node != nullptr ? const_cast<UScriptStruct*>(Node->NodeData.GetScriptStruct()) : nullptr;
}

FString UUAFAnimTreeController::GetNodeTitle(FName InNodeName) const
{
	const UEdGraphNode* Node = FindNodeChecked(InNodeName);
	return Node != nullptr ? Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString() : FString();
}

UObject* UUAFAnimTreeController::GetNodeAsset(FName InNodeName) const
{
	const UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	return Node != nullptr ? const_cast<UObject*>(Node->GetNodeAsset()) : nullptr;
}

TArray<FName> UUAFAnimTreeController::GetPinNames(FName InNodeName) const
{
	TArray<FName> Names;
	const UEdGraphNode* Node = FindNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return Names;
	}

	if (const UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
	{
		TArray<UEdGraphPin*> InputPins;
		AnimNode->GetInputPins(InputPins);
		for (const UEdGraphPin* Pin : InputPins)
		{
			Names.Add(Pin->PinName);
		}
		if (const UEdGraphPin* OutputPin = AnimNode->GetOutputPin())
		{
			Names.Add(OutputPin->PinName);
		}
		return Names;
	}

	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin != nullptr && !Pin->bHidden)
		{
			Names.Add(Pin->PinName);
		}
	}
	return Names;
}

FString UUAFAnimTreeController::GetLinkedPin(const FString& InPinPath) const
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		return FString();
	}

	FString Error;
	const UEdGraphPin* Pin = ResolvePinPath(*Graph, InPinPath, Error);
	if (Pin == nullptr)
	{
		ReportError(Error);
		return FString();
	}

	return !Pin->LinkedTo.IsEmpty() && Pin->LinkedTo[0] != nullptr ? MakePinPath(*Pin->LinkedTo[0]) : FString();
}

FName UUAFAnimTreeController::GetOutputPoseNode() const
{
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	const UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph != nullptr ? Graph->FindOutputNode() : nullptr;
	const UEdGraphPin* ResultPin = OutputNode != nullptr ? OutputNode->GetInputPin() : nullptr;
	if (ResultPin == nullptr || ResultPin->LinkedTo.IsEmpty() || ResultPin->LinkedTo[0] == nullptr)
	{
		return NAME_None;
	}

	const UEdGraphNode* LinkedNode = ResultPin->LinkedTo[0]->GetOwningNodeUnchecked();
	return LinkedNode != nullptr ? LinkedNode->GetFName() : NAME_None;
}

FVector2D UUAFAnimTreeController::GetNodePosition(FName InNodeName) const
{
	const UEdGraphNode* Node = FindNodeChecked(InNodeName);
	return Node != nullptr ? FVector2D(Node->NodePosX, Node->NodePosY) : FVector2D::ZeroVector;
}

bool UUAFAnimTreeController::IsNodeEnabled(FName InNodeName) const
{
	const UEdGraphNode* Node = FindNodeChecked(InNodeName);
	return Node != nullptr && Node->GetDesiredEnabledState() == ENodeEnabledState::Enabled;
}

TArray<FName> UUAFAnimTreeController::GetNodesInComment(FName InCommentName) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	TArray<FName> Names;
	const UEdGraphNode_Comment* Comment = FindCommentChecked(InCommentName);
	if (Comment == nullptr)
	{
		return Names;
	}

	const Layout::FGetNodeSize GetNodeSize = UE::UAF::UncookedOnly::AnimTreeController::Private::MakeBestSizeProvider();
	const FSlateRect CommentRect = Layout::GetNodeBounds(*Comment, GetNodeSize);
	for (const UEdGraphNode* Node : Comment->GetGraph()->Nodes)
	{
		if (Node != nullptr && Node != Comment && FSlateRect::IsRectangleContained(CommentRect, Layout::GetNodeBounds(*Node, GetNodeSize)))
		{
			Names.Add(Node->GetFName());
		}
	}
	return Names;
}

// Nodes

FName UUAFAnimTreeController::AddNode(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, const FVector2D& InPosition, const FString& InNodeName, EUAFAnimTreeNameClash InIfNameTaken, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	if (GetAnimTreeGraph() == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return NAME_None;
	}

	FInstancedStruct NodeData = static_cast<const FInstancedStruct&>(InNodeData);
	if (!ValidateNodeData(NodeData))
	{
		return NAME_None;
	}
	RestoreSourceGuids(*NodeData.GetScriptStruct(), NodeData.GetMutableMemory(), *GetAnimTree());

	// Without a name, the node is named as its data says
	const FName DataNodeName = NodeData.Get<UE::UAF::FUAFAnimNodeDesc>().NodeName;
	const FString RequestedName = InNodeName.IsEmpty() && !DataNodeName.IsNone() ? DataNodeName.ToString() : InNodeName;

	if (!RequestedName.IsEmpty() && InIfNameTaken != EUAFAnimTreeNameClash::MakeUnique)
	{
		if (const UEdGraphNode* Existing = GetNode(FName(*RequestedName)))
		{
			if (InIfNameTaken == EUAFAnimTreeNameClash::Fail)
			{
				ReportError(FString::Printf(TEXT("'%s' names another node already."), *RequestedName));
				return NAME_None;
			}

			if (!Existing->IsA<UUAFAnimTreeEdGraphNode>())
			{
				ReportError(FString::Printf(TEXT("'%s' names a node that holds no node data, so it cannot be updated."), *RequestedName));
				return NAME_None;
			}

			return SetNodeData(Existing->GetFName(), InNodeData, bSetupUndoRedo, bPrintPythonCommand) ? Existing->GetFName() : FName(NAME_None);
		}
	}

	const FName NodeName = ResolveNewNodeName(RequestedName, MakeBaseNodeName(NodeData.GetScriptStruct()));
	if (NodeName.IsNone())
	{
		return NAME_None;
	}

	if (!CanShareBindingSources(NodeData))
	{
		return NAME_None;
	}

	UUAFAnimTreeEdGraphNode* Node = nullptr;
	{
		FEditScope Scope(*this, LOCTEXT("AddNode", "Add Anim Node"), bSetupUndoRedo);
		ShareBindingSources(NodeData, bSetupUndoRedo);
		Node = SpawnNode(NodeData, InPosition, NodeName);
	}

	if (bPrintPythonCommand)
	{
		// From the node, whose pose inputs are cleared, so the command does not carry children it ignores
		TSet<FString> TakenNames = MakeReservedPythonNames();
		TArray<FString> Setup;
		FString Expression;
		NodeDataToPython(ToInstancedStruct(Node->NodeData), *GetAnimTree(), TakenNames, Setup, Expression);
		PrintPythonCommand(FString::Printf(TEXT("add_node(%s, %s, %s)"),
			*Expression, *Vector2DToPython(InPosition), *EdGraphScripting::ToPythonString(NodeName.ToString())), Setup);
	}

	return NodeName;
}

TArray<FName> UUAFAnimTreeController::AddNodesFromDesc(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, const FVector2D& InPosition, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	TArray<FName> Names;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return Names;
	}

	if (!ValidateNodeData(static_cast<const FInstancedStruct&>(InNodeData)))
	{
		return Names;
	}

	// Ready a copy, so that a bad descriptor deep in the tree is reported before any node is made
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = InNodeData;
	FString Error;
	if (!PrepareNestedDescs(*Desc.GetScriptStruct(), Desc.GetMutableMemory(), GetInstantiableDescStructs(), Error))
	{
		ReportError(Error);
		return Names;
	}
	RestoreSourceGuids(*Desc.GetScriptStruct(), Desc.GetMutableMemory(), *GetAnimTree());
	if (!CanShareBindingSources(static_cast<const FInstancedStruct&>(Desc)))
	{
		return Names;
	}

	{
		FEditScope Scope(*this, LOCTEXT("AddNodesFromDesc", "Add Anim Nodes"), bSetupUndoRedo);
		ShareBindingSources(static_cast<const FInstancedStruct&>(Desc), bSetupUndoRedo);
		Graph->Modify();

		const FGraphBuildResult Result = BuildNodesFromDesc(*Graph, Desc);
		for (UUAFAnimTreeEdGraphNode* Node : Result.CreatedNodes)
		{
			Node->MarkGraphModifiedForCompile();
		}

		if (Result.RootNode != nullptr)
		{
			Names.Add(Result.RootNode->GetFName());
			Result.RootNode->NodePosX = FMath::RoundToInt(InPosition.X);
			Result.RootNode->NodePosY = FMath::RoundToInt(InPosition.Y);
			RunLayout(*Result.RootNode, /*bInNewSubtree*/ true);
		}

		for (const UUAFAnimTreeEdGraphNode* Node : Result.CreatedNodes)
		{
			if (Node != Result.RootNode)
			{
				Names.Add(Node->GetFName());
			}
		}

		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		TSet<FString> TakenNames = MakeReservedPythonNames();
		TArray<FString> Setup;
		FString Expression;
		NodeDataToPython(static_cast<const FInstancedStruct&>(InNodeData), *GetAnimTree(), TakenNames, Setup, Expression, /*bInWithNodeName*/ true);
		PrintPythonCommand(FString::Printf(TEXT("add_nodes_from_desc(%s, %s)"), *Expression, *Vector2DToPython(InPosition)), Setup);
	}

	return Names;
}

bool UUAFAnimTreeController::FindSubtreeRoot(FName InRootNodeName, UUAFAnimTreeEdGraphNode*& OutRoot, UEdGraphPin*& OutConsumer) const
{
	OutRoot = nullptr;
	OutConsumer = nullptr;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return false;
	}

	// No name, or the output node's, means the subtree feeding the output
	UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph->FindOutputNode();
	if (InRootNodeName.IsNone() || (OutputNode != nullptr && OutputNode->GetFName() == InRootNodeName))
	{
		OutConsumer = OutputNode != nullptr ? OutputNode->GetInputPin() : nullptr;
		const UEdGraphPin* RootPin = OutConsumer != nullptr && !OutConsumer->LinkedTo.IsEmpty() ? OutConsumer->LinkedTo[0] : nullptr;
		OutRoot = RootPin != nullptr ? Cast<UUAFAnimTreeEdGraphNode>(RootPin->GetOwningNode()) : nullptr;
		return true;
	}

	OutRoot = FindAnimNodeChecked(InRootNodeName);
	if (OutRoot == nullptr)
	{
		return false;
	}

	const UEdGraphPin* OutputPin = OutRoot->GetOutputPin();
	OutConsumer = OutputPin != nullptr && !OutputPin->LinkedTo.IsEmpty() ? OutputPin->LinkedTo[0] : nullptr;
	return true;
}

TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> UUAFAnimTreeController::GetSubtreeDesc(FName InRootNodeName) const
{
	UUAFAnimTreeEdGraphNode* Root = nullptr;
	UEdGraphPin* Consumer = nullptr;
	if (!FindSubtreeRoot(InRootNodeName, Root, Consumer) || Root == nullptr)
	{
		return TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>();
	}

	TArray<FString> Errors;
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = UE::UAF::UncookedOnly::AnimTreeGraph::ReadSubtreeAsDesc(*Root, Errors);
	if (!Errors.IsEmpty())
	{
		ReportError(FString::Printf(TEXT("Cannot read the subtree from '%s' as one descriptor: %s"), *Root->GetName(), *FString::Join(Errors, TEXT(" "))));
		return TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>();
	}
	return Desc;
}

TArray<FName> UUAFAnimTreeController::SetSubtreeDesc(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc, FName InRootNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	TArray<FName> Names;

	UUAFAnimTreeEdGraphNode* OldRoot = nullptr;
	UEdGraphPin* Consumer = nullptr;
	if (!FindSubtreeRoot(InRootNodeName, OldRoot, Consumer) || !ValidateNodeData(static_cast<const FInstancedStruct&>(InDesc)))
	{
		return Names;
	}

	// Ready a copy, so that a bad descriptor deep in the tree is reported before any node is removed
	TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = InDesc;
	FString Error;
	if (!PrepareNestedDescs(*Desc.GetScriptStruct(), Desc.GetMutableMemory(), GetInstantiableDescStructs(), Error))
	{
		ReportError(Error);
		return Names;
	}
	RestoreSourceGuids(*Desc.GetScriptStruct(), Desc.GetMutableMemory(), *GetAnimTree());

	// An input declaring a narrower type than any descriptor takes only that type
	const UScriptStruct* ConsumerType = Consumer != nullptr ? Cast<UScriptStruct>(Consumer->PinType.PinSubCategoryObject.Get()) : nullptr;
	if (ConsumerType != nullptr && !Desc.GetScriptStruct()->IsChildOf(ConsumerType))
	{
		ReportError(FString::Printf(TEXT("'%s' takes a %s, not a %s."), *EdGraphScripting::MakePinPath(*Consumer), *ConsumerType->GetName(), *Desc.GetScriptStruct()->GetName()));
		return Names;
	}

	// The old root and every node feeding it
	TArray<UUAFAnimTreeEdGraphNode*> OldNodes;
	for (TArray<UUAFAnimTreeEdGraphNode*> Stack = { OldRoot }; !Stack.IsEmpty();)
	{
		UUAFAnimTreeEdGraphNode* Node = Stack.Pop(EAllowShrinking::No);
		if (Node == nullptr || OldNodes.Contains(Node))
		{
			continue;
		}
		OldNodes.Add(Node);

		TArray<UEdGraphPin*> InputPins;
		Node->GetInputPins(InputPins);
		for (const UEdGraphPin* InputPin : InputPins)
		{
			for (const UEdGraphPin* Linked : InputPin->LinkedTo)
			{
				Stack.Push(Linked != nullptr ? Cast<UUAFAnimTreeEdGraphNode>(Linked->GetOwningNode()) : nullptr);
			}
		}
	}

	// Where the old root was, or left of the output when nothing fed it
	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	FVector2D Position = FVector2D::ZeroVector;
	if (OldRoot != nullptr)
	{
		Position = FVector2D(OldRoot->NodePosX, OldRoot->NodePosY);
	}
	else if (const UEdGraphNode* ConsumerNode = Consumer != nullptr ? Consumer->GetOwningNode() : nullptr)
	{
		Position = FVector2D(ConsumerNode->NodePosX - Layout::ColumnGap - Layout::EstimateNodeSize(*ConsumerNode).X, ConsumerNode->NodePosY);
	}

	if (!CanShareBindingSources(static_cast<const FInstancedStruct&>(Desc)))
	{
		return Names;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetSubtreeDesc", "Replace Anim Nodes"), bSetupUndoRedo);
		ShareBindingSources(static_cast<const FInstancedStruct&>(Desc), bSetupUndoRedo);
		Graph->Modify();

		// Frees the removed nodes' names for the new nodes to take
		for (UUAFAnimTreeEdGraphNode* Node : OldNodes)
		{
			RemoveNodeFromGraph(*Node);
		}

		// As pasting a copied descriptor builds it
		const FGraphBuildResult Result = BuildNodesFromDesc(*Graph, Desc);
		for (UUAFAnimTreeEdGraphNode* Node : Result.CreatedNodes)
		{
			Node->MarkGraphModifiedForCompile();
		}

		if (Result.RootNode != nullptr)
		{
			Names.Add(Result.RootNode->GetFName());
			Result.RootNode->NodePosX = FMath::RoundToInt(Position.X);
			Result.RootNode->NodePosY = FMath::RoundToInt(Position.Y);

			if (Consumer != nullptr && !EdGraphScripting::TryLink(*Result.RootNode->GetOutputPin(), *Consumer, Error))
			{
				ReportError(Error);
			}

			RunLayout(*Result.RootNode, /*bInNewSubtree*/ true);
		}

		for (const UUAFAnimTreeEdGraphNode* Node : Result.CreatedNodes)
		{
			if (Node != Result.RootNode)
			{
				Names.Add(Node->GetFName());
			}
		}

		Graph->MarkModifiedForCompile();
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		TSet<FString> TakenNames = MakeReservedPythonNames();
		TArray<FString> Setup;
		FString Expression;
		NodeDataToPython(static_cast<const FInstancedStruct&>(InDesc), *GetAnimTree(), TakenNames, Setup, Expression, /*bInWithNodeName*/ true);
		PrintPythonCommand(InRootNodeName.IsNone()
			? FString::Printf(TEXT("set_subtree_desc(%s)"), *Expression)
			: FString::Printf(TEXT("set_subtree_desc(%s, %s)"), *Expression, *EdGraphScripting::ToPythonString(InRootNodeName.ToString())), Setup);
	}

	return Names;
}

FName UUAFAnimTreeController::AddNodeFromAsset(UObject* InAsset, const FVector2D& InPosition, const FString& InNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr || InAsset == nullptr)
	{
		ReportError(Graph == nullptr ? TEXT("The controller has no anim tree graph to edit.") : TEXT("AddNodeFromAsset needs an asset."));
		return NAME_None;
	}

	FText RefusedReason;
	if (!CanReferenceAsset(MakeGraphReferenceFilter(Graph), FAssetData(InAsset), &RefusedReason))
	{
		ReportError(FString::Printf(TEXT("This anim tree cannot reference '%s': %s"), *InAsset->GetPathName(), *RefusedReason.ToString()));
		return NAME_None;
	}

	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(InAsset, TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>());
	if (!Desc.IsValid())
	{
		ReportError(FString::Printf(TEXT("No anim node can be made for '%s'. Its asset type has no registered node, or the editor module that registers them is not loaded."), *InAsset->GetPathName()));
		return NAME_None;
	}

	const FName NodeName = ResolveNewNodeName(InNodeName, InAsset->GetName());
	if (NodeName.IsNone())
	{
		return NAME_None;
	}

	{
		FEditScope Scope(*this, LOCTEXT("AddNodeFromAsset", "Add Anim Node"), bSetupUndoRedo);
		SpawnNode(ToInstancedStruct(Desc), InPosition, NodeName);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_node_from_asset(%s, %s, %s)"),
			*AssetToPython(InAsset), *Vector2DToPython(InPosition), *EdGraphScripting::ToPythonString(NodeName.ToString())));
	}

	return NodeName;
}

bool UUAFAnimTreeController::RemoveNode(FName InNodeName, bool bPreserveConnections, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	return RemoveNodes({ InNodeName }, bPreserveConnections, bSetupUndoRedo, bPrintPythonCommand);
}

bool UUAFAnimTreeController::RemoveNodes(const TArray<FName>& InNodeNames, bool bPreserveConnections, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	TArray<UEdGraphNode*> Nodes;
	for (const FName& NodeName : InNodeNames)
	{
		UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return false;
		}

		if (!Node->CanUserDeleteNode())
		{
			ReportError(FString::Printf(TEXT("Node '%s' cannot be removed."), *NodeName.ToString()));
			return false;
		}

		Nodes.AddUnique(Node);
	}

	if (Nodes.IsEmpty())
	{
		return true;
	}

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	{
		FEditScope Scope(*this, Nodes.Num() == 1 ? LOCTEXT("RemoveNode", "Remove Anim Node") : LOCTEXT("RemoveNodes", "Remove Anim Nodes"), bSetupUndoRedo);

		bool bRemovedAnimNode = false;
		for (UEdGraphNode* Node : Nodes)
		{
			UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node);
			bRemovedAnimNode |= AnimNode != nullptr;

			if (AnimNode != nullptr && bPreserveConnections)
			{
				AnimTreeGraph::RemoveNodePreservingConnections(*AnimNode);
			}
			else
			{
				AnimTreeGraph::RemoveNodeFromGraph(*Node);
			}
		}

		// A comment is not part of the compiled tree
		if (bRemovedAnimNode)
		{
			Graph->MarkModifiedForCompile();
		}
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(InNodeNames.Num() == 1
			? FString::Printf(TEXT("remove_node(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeNames[0].ToString()), *AnimTreeController::Private::BoolToPython(bPreserveConnections))
			: FString::Printf(TEXT("remove_nodes(%s, %s)"), *EdGraphScripting::ToPythonList(InNodeNames), *AnimTreeController::Private::BoolToPython(bPreserveConnections)));
	}

	return true;
}

FName UUAFAnimTreeController::RenameNode(FName InNodeName, const FString& InNewName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UEdGraphNode* Node = FindNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return NAME_None;
	}

	const FString OldName = InNodeName.ToString();
	if (InNewName.Equals(OldName, ESearchCase::CaseSensitive))
	{
		return InNodeName;
	}

	// Names compare without case, so the node would find itself taking a name that differs only in case
	const bool bCaseOnly = InNewName.Equals(OldName, ESearchCase::IgnoreCase);
	const FName NewName = bCaseOnly ? FName(*InNewName) : ResolveNewNodeName(InNewName, InNewName);
	if (NewName.IsNone())
	{
		return NAME_None;
	}

	{
		FEditScope Scope(*this, LOCTEXT("RenameNode", "Rename Anim Node"), bSetupUndoRedo);
		// The case the caller asked for, since the name table can hand back an FName with the old case
		const FString NewNameString = bCaseOnly ? InNewName : NewName.ToString();
		Node->Rename(*NewNameString, nullptr, REN_DontCreateRedirectors | (bSetupUndoRedo ? REN_None : REN_NonTransactional));
		Node->GetGraph()->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("rename_node(%s, %s)"), *EdGraphScripting::ToPythonString(OldName), *EdGraphScripting::ToPythonString(Node->GetName())));
	}

	return Node->GetFName();
}

bool UUAFAnimTreeController::SetNodeType(FName InNodeName, UScriptStruct* InNodeType, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return false;
	}

	if (InNodeType == nullptr)
	{
		ReportError(TEXT("SetNodeType needs a node type, such as unreal.UAFTwoWayBlendDesc.static_struct()."));
		return false;
	}

	const UScriptStruct* NodeType = InNodeType;
	FInstancedStruct NewData;
	NewData.InitializeAs(NodeType);
	if (!ValidateNodeData(NewData))
	{
		return false;
	}

	// Carry across every property the two types share, so a retyped node keeps the settings that still apply
	if (const UScriptStruct* OldType = Node->NodeData.GetScriptStruct())
	{
		for (TFieldIterator<FProperty> PropertyIt(NodeType); PropertyIt; ++PropertyIt)
		{
			const FProperty* OldProperty = OldType->FindPropertyByName(PropertyIt->GetFName());
			if (OldProperty != nullptr && OldProperty->SameType(*PropertyIt) && !AnimTreeGraph::IsChildNodeEntryProperty(*PropertyIt))
			{
				// Each type has its own layout, so the old value is read at the old property's offset.
				PropertyIt->CopyCompleteValue(PropertyIt->ContainerPtrToValuePtr<void>(NewData.GetMutableMemory()), OldProperty->ContainerPtrToValuePtr<void>(Node->NodeData.GetMemory()));
			}
		}
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetNodeType", "Set Anim Node Type"), bSetupUndoRedo);
		CommitNodeData(*Node, NewData);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_node_type(%s, %s.static_struct())"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *AnimTreeController::Private::StructToPythonType(*NodeType)));
	}

	return true;
}

bool UUAFAnimTreeController::SetNodeAsset(FName InNodeName, UObject* InAsset, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return false;
	}

	if (InAsset == nullptr)
	{
		ReportError(TEXT("SetNodeAsset needs an asset."));
		return false;
	}

	FText RefusedReason;
	if (!CanReferenceAsset(MakeGraphReferenceFilter(Node->GetGraph()), FAssetData(InAsset), &RefusedReason))
	{
		ReportError(FString::Printf(TEXT("This anim tree cannot reference '%s': %s"), *InAsset->GetPathName(), *RefusedReason.ToString()));
		return false;
	}

	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(InAsset, Node->NodeData);
	if (!Desc.IsValid())
	{
		ReportError(FString::Printf(TEXT("Node '%s' cannot use '%s'. Its asset type has no registered node, or the editor module that registers them is not loaded."), *InNodeName.ToString(), *InAsset->GetPathName()));
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetNodeAsset", "Set Node Asset"), bSetupUndoRedo);
		CommitNodeData(*Node, AnimTreeController::Private::ToInstancedStruct(Desc));
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_node_asset(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *AnimTreeController::Private::AssetToPython(InAsset)));
	}

	return true;
}

TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> UUAFAnimTreeController::GetNodeData(FName InNodeName) const
{
	const UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	return Node != nullptr ? Node->NodeData : TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>();
}

bool UUAFAnimTreeController::SetNodeData(FName InNodeName, const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InNodeData, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	FInstancedStruct NodeData = static_cast<const FInstancedStruct&>(InNodeData);
	if (Node == nullptr || !ValidateNodeData(NodeData))
	{
		return false;
	}
	RestoreSourceGuids(*NodeData.GetScriptStruct(), NodeData.GetMutableMemory(), *GetAnimTree());
	if (!CanShareBindingSources(NodeData))
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetNodeData", "Set Anim Node Properties"), bSetupUndoRedo);
		ShareBindingSources(NodeData, bSetupUndoRedo);
		CommitNodeData(*Node, NodeData);
	}

	if (bPrintPythonCommand)
	{
		TSet<FString> TakenNames = MakeReservedPythonNames();
		TArray<FString> Setup;
		FString Expression;
		NodeDataToPython(ToInstancedStruct(Node->NodeData), *GetAnimTree(), TakenNames, Setup, Expression);
		PrintPythonCommand(FString::Printf(TEXT("set_node_data(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *Expression), Setup);
	}

	return true;
}

bool UUAFAnimTreeController::SetNodeEnabled(FName InNodeName, bool bInEnabled, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetNodeEnabled", "Toggle Anim Node Enabled"), bSetupUndoRedo);
		Node->Modify();

		// bUserAction stays true: a node disabled without it reads as an automatically placed ghost node, which
		// connecting any pin would silently re-enable
		Node->SetEnabledState(bInEnabled ? ENodeEnabledState::Enabled : ENodeEnabledState::Disabled);
		Node->MarkGraphModifiedForCompile();
		Node->GetGraph()->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_node_enabled(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *AnimTreeController::Private::BoolToPython(bInEnabled)));
	}

	return true;
}

bool UUAFAnimTreeController::SetNodePropertiesExpanded(FName InNodeName, bool bInExpanded, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFAnimTreeEdGraphNode* Node = FindAnimNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return false;
	}

	{
		// Presentation only, so nothing to compile
		FEditScope Scope(*this, LOCTEXT("SetNodePropertiesExpanded", "Expand Anim Node Properties"), bSetupUndoRedo);
		Node->Modify();
		Node->bPropertiesExpanded = bInExpanded;
		Node->GetGraph()->NotifyNodeChanged(Node);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_node_properties_expanded(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *AnimTreeController::Private::BoolToPython(bInExpanded)));
	}

	return true;
}

FString UUAFAnimTreeController::ExportNodesToText(const TArray<FName>& InNodeNames) const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	if (!FUAFAnimTreeGraphEditorHooks::ExportNodesToText.IsBound())
	{
		ReportError(TEXT("Exporting nodes needs the anim node editor module, which is not loaded."));
		return FString();
	}

	TSet<UObject*> Nodes;
	for (const FName& NodeName : InNodeNames)
	{
		UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return FString();
		}
		Nodes.Add(Node);
	}

	return FUAFAnimTreeGraphEditorHooks::ExportNodesToText.Execute(Nodes);
}

TArray<FName> UUAFAnimTreeController::ImportNodesFromText(const FString& InText, const FVector2D& InPosition, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	TArray<FName> Names;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr || !FUAFAnimTreeGraphEditorHooks::PasteText.IsBound())
	{
		ReportError(Graph == nullptr ? TEXT("The controller has no anim tree graph to edit.") : TEXT("Importing nodes needs the anim node editor module, which is not loaded."));
		return Names;
	}

	TSet<const UEdGraphNode*> NodesBefore;
	for (const UEdGraphNode* Node : Graph->Nodes)
	{
		NodesBefore.Add(Node);
	}

	{
		FEditScope Scope(*this, LOCTEXT("ImportNodes", "Paste Anim Nodes"), bSetupUndoRedo);
		Graph->Modify();
		FUAFAnimTreeGraphEditorHooks::PasteText.Execute(*Graph, FVector2f(InPosition), InText, /*bRelayoutOnceMeasured*/ false);

		// The paste reports only the anim nodes it made, but comments come along too
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (Node != nullptr && !NodesBefore.Contains(Node))
			{
				Names.Add(Node->GetFName());
			}
		}

		if (Names.IsEmpty())
		{
			Scope.Cancel();
		}
		else
		{
			Graph->MarkModifiedForCompile();
			Graph->NotifyGraphChanged();
		}
	}

	if (Names.IsEmpty())
	{
		ReportError(TEXT("The text holds nothing an anim tree can paste."));
		return Names;
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("import_nodes_from_text(%s, %s)"), *EdGraphScripting::ToPythonString(InText), *AnimTreeController::Private::Vector2DToPython(InPosition)));
	}

	return Names;
}

TArray<FName> UUAFAnimTreeController::DuplicateNodes(const TArray<FName>& InNodeNames, const FVector2D& InOffset, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	if (InNodeNames.IsEmpty())
	{
		return {};
	}

	// The paste centres what it makes on the position it is given, so aim it at the offset centre of the originals.
	// Only nodes the export copies count: anim nodes and comments that allow duplication, as ExportNodesToText filters.
	FVector2D Center = FVector2D::ZeroVector;
	int32 NumCopied = 0;
	for (const FName& NodeName : InNodeNames)
	{
		const UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return {};
		}

		if ((Node->IsA<UUAFAnimTreeEdGraphNode>() || Node->IsA<UEdGraphNode_Comment>()) && Node->CanDuplicateNode())
		{
			Center += FVector2D(Node->NodePosX, Node->NodePosY);
			++NumCopied;
		}
	}

	const FString Text = NumCopied > 0 ? ExportNodesToText(InNodeNames) : FString();
	if (Text.IsEmpty())
	{
		ReportError(FString::Printf(TEXT("None of %s can be duplicated."), *EdGraphScripting::ToPythonList(InNodeNames)));
		return {};
	}
	Center /= NumCopied;

	const TArray<FName> Names = ImportNodesFromText(Text, Center + InOffset, bSetupUndoRedo, /*bPrintPythonCommand*/ false);

	if (bPrintPythonCommand && !Names.IsEmpty())
	{
		PrintPythonCommand(FString::Printf(TEXT("duplicate_nodes(%s, %s)"), *EdGraphScripting::ToPythonList(InNodeNames), *AnimTreeController::Private::Vector2DToPython(InOffset)));
	}

	return Names;
}

// Links

bool UUAFAnimTreeController::CanAddLink(const FString& InOutputPinPath, const FString& InInputPinPath) const
{
	return GetAddLinkError(InOutputPinPath, InInputPinPath).IsEmpty();
}

FString UUAFAnimTreeController::GetAddLinkError(const FString& InOutputPinPath, const FString& InInputPinPath) const
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	FString OutReason;
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		return TEXT("The controller has no anim tree graph to edit.");
	}

	const UEdGraphPin* OutputPin = ResolvePinPath(*Graph, InOutputPinPath, OutReason);
	const UEdGraphPin* InputPin = OutputPin != nullptr ? ResolvePinPath(*Graph, InInputPinPath, OutReason) : nullptr;
	if (OutputPin == nullptr || InputPin == nullptr)
	{
		return OutReason;
	}

	if (OutputPin->Direction != EGPD_Output || InputPin->Direction != EGPD_Input)
	{
		return FString::Printf(TEXT("'%s' must be an output pose and '%s' an input."), *InOutputPinPath, *InInputPinPath);
	}

	// Linking pins that are already linked asks for what is there, so a script can repeat an edit safely
	if (OutputPin->LinkedTo.Contains(InputPin))
	{
		return FString();
	}

	// The schema may refuse with no message, which still has to read as a refusal
	if (!CanLink(*OutputPin, *InputPin, OutReason))
	{
		return OutReason.IsEmpty() ? FString(TEXT("The schema does not allow this link.")) : OutReason;
	}

	return FString();
}

bool UUAFAnimTreeController::AddLink(const FString& InOutputPinPath, const FString& InInputPinPath, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	FString Reason = GetAddLinkError(InOutputPinPath, InInputPinPath);
	if (!Reason.IsEmpty())
	{
		ReportError(FString::Printf(TEXT("Cannot link '%s' to '%s': %s"), *InOutputPinPath, *InInputPinPath, *Reason));
		return false;
	}

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	UEdGraphPin* OutputPin = ResolvePinPath(*Graph, InOutputPinPath, Reason);
	UEdGraphPin* InputPin = ResolvePinPath(*Graph, InInputPinPath, Reason);
	if (OutputPin->LinkedTo.Contains(InputPin))
	{
		return true;
	}

	{
		FEditScope Scope(*this, LOCTEXT("AddLink", "Link Anim Nodes"), bSetupUndoRedo);
		if (!TryLink(*OutputPin, *InputPin, Reason))
		{
			Scope.Cancel();
			ReportError(Reason);
			return false;
		}
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_link(%s, %s)"), *ToPythonString(InOutputPinPath), *ToPythonString(InInputPinPath)));
	}

	return true;
}

bool UUAFAnimTreeController::BreakLink(const FString& InOutputPinPath, const FString& InInputPinPath, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return false;
	}

	FString Error;
	UEdGraphPin* OutputPin = ResolvePinPath(*Graph, InOutputPinPath, Error);
	UEdGraphPin* InputPin = OutputPin != nullptr ? ResolvePinPath(*Graph, InInputPinPath, Error) : nullptr;
	if (OutputPin == nullptr || InputPin == nullptr)
	{
		ReportError(Error);
		return false;
	}

	if (!OutputPin->LinkedTo.Contains(InputPin))
	{
		ReportError(FString::Printf(TEXT("'%s' is not linked to '%s'."), *InOutputPinPath, *InInputPinPath));
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("BreakLink", "Break Anim Node Link"), bSetupUndoRedo);
		Graph->GetSchema()->BreakSinglePinLink(OutputPin, InputPin);
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("break_link(%s, %s)"), *ToPythonString(InOutputPinPath), *ToPythonString(InInputPinPath)));
	}

	return true;
}

bool UUAFAnimTreeController::BreakAllLinks(const FString& InPinPath, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return false;
	}

	FString Error;
	UEdGraphPin* Pin = ResolvePinPath(*Graph, InPinPath, Error);
	if (Pin == nullptr)
	{
		ReportError(Error);
		return false;
	}

	if (Pin->LinkedTo.IsEmpty())
	{
		return true;
	}

	{
		FEditScope Scope(*this, LOCTEXT("BreakAllLinks", "Break Anim Node Links"), bSetupUndoRedo);
		Graph->GetSchema()->BreakPinLinks(*Pin, /*bSendsNodeNotification*/ true);
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("break_all_links(%s)"), *ToPythonString(InPinPath)));
	}

	return true;
}

bool UUAFAnimTreeController::SetOutputPose(FName InNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly::EdGraphScripting;

	const FName OutputNodeName = GetOutputNodeName();
	if (OutputNodeName.IsNone())
	{
		ReportError(TEXT("The anim tree graph has no output node."));
		return false;
	}

	const FString ResultPinPath = FString::Printf(TEXT("%s.%s"), *OutputNodeName.ToString(), *UUAFAnimTreeEdGraphOutputNode::ResultPinName.ToString());

	bool bResult = false;
	if (InNodeName.IsNone())
	{
		bResult = BreakAllLinks(ResultPinPath, bSetupUndoRedo, /*bPrintPythonCommand*/ false);
	}
	else
	{
		bResult = AddLink(FString::Printf(TEXT("%s.%s"), *InNodeName.ToString(), *UUAFAnimTreeEdGraphNode::PosePinName.ToString()), ResultPinPath, bSetupUndoRedo, /*bPrintPythonCommand*/ false);
	}

	if (bResult && bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_output_pose(%s)"), InNodeName.IsNone() ? TEXT("None") : *ToPythonString(InNodeName.ToString())));
	}

	return bResult;
}

// Positions and comments

bool UUAFAnimTreeController::SetNodePosition(FName InNodeName, const FVector2D& InPosition, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UEdGraphNode* Node = FindNodeChecked(InNodeName);
	if (Node == nullptr)
	{
		return false;
	}

	{
		// A move leaves the compiled tree as it was, and SNodePanel reads positions afresh every time it arranges
		FEditScope Scope(*this, LOCTEXT("SetNodePosition", "Move Anim Node"), bSetupUndoRedo);
		Node->Modify();
		Node->NodePosX = FMath::RoundToInt(InPosition.X);
		Node->NodePosY = FMath::RoundToInt(InPosition.Y);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_node_position(%s, %s)"), *EdGraphScripting::ToPythonString(InNodeName.ToString()), *AnimTreeController::Private::Vector2DToPython(InPosition)));
	}

	return true;
}

FName UUAFAnimTreeController::AddCommentNode(const FString& InCommentText, const FVector2D& InPosition, const FVector2D& InSize, const FLinearColor& InColor, const FString& InNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return NAME_None;
	}

	const FName NodeName = ResolveNewNodeName(InNodeName, TEXT("Comment"));
	if (NodeName.IsNone())
	{
		return NAME_None;
	}

	{
		// A comment is not part of the compiled tree, so the graph is not marked for compile
		FEditScope Scope(*this, LOCTEXT("AddComment", "Add Comment"), bSetupUndoRedo);
		EdGraphScripting::CreateCommentNode(*Graph, InCommentText, FVector2f(InPosition), FVector2f(InSize), InColor, NodeName);
		Graph->NotifyGraphChanged();
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_comment_node(%s, %s, %s, %s, %s)"),
			*EdGraphScripting::ToPythonString(InCommentText), *AnimTreeController::Private::Vector2DToPython(InPosition), *AnimTreeController::Private::Vector2DToPython(InSize),
			*UE::UAF::UncookedOnly::AnimTreeController::Private::LinearColorToPython(InColor), *EdGraphScripting::ToPythonString(NodeName.ToString())));
	}

	return NodeName;
}

FName UUAFAnimTreeController::AddCommentAroundNodes(const FString& InCommentText, const TArray<FName>& InNodeNames, const FLinearColor& InColor, float InPadding, const FString& InNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	TArray<TWeakObjectPtr<UEdGraphNode>> Nodes;
	for (const FName& NodeName : InNodeNames)
	{
		UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return NAME_None;
		}
		Nodes.Add(Node);
	}

	FSlateRect Bounds;
	if (!Layout::GetNodesBounds(Nodes, AnimTreeController::Private::MakeBestSizeProvider(), Bounds))
	{
		ReportError(TEXT("AddCommentAroundNodes needs at least one node."));
		return NAME_None;
	}

	Bounds = Bounds.ExtendBy(FMargin(InPadding));
	const FName CommentName = AddCommentNode(InCommentText, FVector2D(Bounds.Left, Bounds.Top), FVector2D(Bounds.GetSize()), InColor, InNodeName, bSetupUndoRedo, /*bPrintPythonCommand*/ false);

	if (!CommentName.IsNone() && bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("add_comment_around_nodes(%s, %s, %s, %f, %s)"),
			*EdGraphScripting::ToPythonString(InCommentText), *EdGraphScripting::ToPythonList(InNodeNames), *UE::UAF::UncookedOnly::AnimTreeController::Private::LinearColorToPython(InColor),
			InPadding, *EdGraphScripting::ToPythonString(CommentName.ToString())));
	}

	return CommentName;
}

bool UUAFAnimTreeController::SetCommentText(FName InCommentName, const FString& InCommentText, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UEdGraphNode_Comment* Comment = FindCommentChecked(InCommentName);
	if (Comment == nullptr)
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetCommentText", "Set Comment Text"), bSetupUndoRedo);
		Comment->Modify();
		Comment->NodeComment = InCommentText;
		Comment->GetGraph()->NotifyNodeChanged(Comment);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_comment_text(%s, %s)"), *EdGraphScripting::ToPythonString(InCommentName.ToString()), *EdGraphScripting::ToPythonString(InCommentText)));
	}

	return true;
}

bool UUAFAnimTreeController::SetCommentColor(FName InCommentName, const FLinearColor& InColor, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UEdGraphNode_Comment* Comment = FindCommentChecked(InCommentName);
	if (Comment == nullptr)
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetCommentColor", "Set Comment Color"), bSetupUndoRedo);
		Comment->Modify();
		Comment->CommentColor = InColor;
		Comment->GetGraph()->NotifyNodeChanged(Comment);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_comment_color(%s, %s)"), *EdGraphScripting::ToPythonString(InCommentName.ToString()), *UE::UAF::UncookedOnly::AnimTreeController::Private::LinearColorToPython(InColor)));
	}

	return true;
}

bool UUAFAnimTreeController::SetCommentSize(FName InCommentName, const FVector2D& InSize, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	using namespace UE::UAF::UncookedOnly;

	UEdGraphNode_Comment* Comment = FindCommentChecked(InCommentName);
	if (Comment == nullptr)
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("SetCommentSize", "Resize Comment"), bSetupUndoRedo);
		Comment->Modify();
		Comment->NodeWidth = FMath::RoundToInt(InSize.X);
		Comment->NodeHeight = FMath::RoundToInt(InSize.Y);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("set_comment_size(%s, %s)"), *EdGraphScripting::ToPythonString(InCommentName.ToString()), *AnimTreeController::Private::Vector2DToPython(InSize)));
	}

	return true;
}

// Layout

bool UUAFAnimTreeController::LayoutGraph(bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	const FName OutputNodeName = GetOutputNodeName();
	if (OutputNodeName.IsNone())
	{
		ReportError(TEXT("The anim tree graph has no output node."));
		return false;
	}

	if (!LayoutSubtree(OutputNodeName, bSetupUndoRedo, /*bPrintPythonCommand*/ false))
	{
		return false;
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(TEXT("layout_graph()"));
	}

	return true;
}

bool UUAFAnimTreeController::LayoutSubtree(FName InRootNodeName, bool bSetupUndoRedo, bool bPrintPythonCommand)
{
	UEdGraphNode* Root = FindNodeChecked(InRootNodeName);
	if (Root == nullptr)
	{
		return false;
	}

	{
		FEditScope Scope(*this, LOCTEXT("LayoutSubtree", "Auto-Layout"), bSetupUndoRedo);
		RunLayout(*Root, /*bInNewSubtree*/ false);
	}

	if (bPrintPythonCommand)
	{
		PrintPythonCommand(FString::Printf(TEXT("layout_subtree(%s)"), *UE::UAF::UncookedOnly::EdGraphScripting::ToPythonString(InRootNodeName.ToString())));
	}

	return true;
}

// Selection

bool UUAFAnimTreeController::SetNodeSelection(const TArray<FName>& InNodeNames)
{
	UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree graph to edit."));
		return false;
	}

	TSet<const UEdGraphNode*> Selection;
	for (const FName& NodeName : InNodeNames)
	{
		const UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return false;
		}
		Selection.Add(Node);
	}

	// Selection belongs to the panel, which only acts on a select action that claims to be user invoked
	Graph->SelectNodeSet(Selection, /*bFromUI*/ true);
	return true;
}

TArray<FName> UUAFAnimTreeController::GetSelectedNodes() const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	TArray<FName> Names;
	const UEdGraph* Graph = GetAnimTreeGraph();
	TArray<UEdGraphNode*> Selected;
	if (Graph == nullptr || !FUAFAnimTreeGraphEditorHooks::GetSelectedNodes.IsBound() || !FUAFAnimTreeGraphEditorHooks::GetSelectedNodes.Execute(*Graph, Selected))
	{
		return Names;
	}

	for (const UEdGraphNode* Node : Selected)
	{
		// A node deleted since it was selected leaves the graph without being destroyed
		if (Node != nullptr && Graph->Nodes.Contains(Node))
		{
			Names.Add(Node->GetFName());
		}
	}

	// The selection is a set, so give it an order a script can rely on
	Names.Sort(FNameLexicalLess());
	return Names;
}

bool UUAFAnimTreeController::FocusNodes(const TArray<FName>& InNodeNames)
{
	if (InNodeNames.IsEmpty())
	{
		ReportError(TEXT("Name at least one node to focus."));
		return false;
	}

	TArray<UEdGraphNode*> Nodes;
	for (const FName& NodeName : InNodeNames)
	{
		const UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return false;
		}
		Nodes.Add(const_cast<UEdGraphNode*>(Node));
	}

	using namespace UE::UAF::UncookedOnly::AnimTreeGraph;

	const UEdGraph* Graph = GetAnimTreeGraph();
	return Graph != nullptr && FUAFAnimTreeGraphEditorHooks::FocusNodes.IsBound() && FUAFAnimTreeGraphEditorHooks::FocusNodes.Execute(*Graph, Nodes);
}

// Undo and compile

bool UUAFAnimTreeController::OpenUndoBracket(const FString& InTitle)
{
	IRigVMClientHost* ClientHost = GetEditorData();
	if (ClientHost == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree to edit."));
		return false;
	}

	const bool bOutermost = UndoBrackets.IsEmpty();
	const bool bInsideOuterTransaction = GEditor != nullptr && GEditor->IsTransactionActive();

	const bool bTransacted = GEditor != nullptr;
	if (bTransacted)
	{
		GEditor->BeginTransaction(TEXT("UAFAnimTreeController"), FText::FromString(InTitle), nullptr);
	}

	if (bOutermost)
	{
		// A cancel reverts this transaction only, so it remembers which one it is.
		// Inside another transaction there is none of its own to revert.
		UndoBracketTransactionId = bTransacted && !bInsideOuterTransaction && GUndo != nullptr ? GUndo->GetContext().TransactionId : FGuid();

		// A script that raises between open and close never closes the bracket.
		// Left open, the editor transaction would swallow every later edit and block undo.
		DanglingUndoBracketTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			DanglingUndoBracketTicker.Reset();
			CloseDanglingUndoBrackets();
			return false;
		}));
	}

	UndoBrackets.Add(bTransacted);
	ClientHost->IncrementVMRecompileBracket();
	return true;
}

bool UUAFAnimTreeController::CloseUndoBracket()
{
	IRigVMClientHost* ClientHost = GetEditorData();
	if (UndoBrackets.IsEmpty() || ClientHost == nullptr)
	{
		ReportError(TEXT("There is no undo bracket open."));
		return false;
	}

	const bool bTransacted = UndoBrackets.Pop();
	if (bTransacted && GEditor != nullptr)
	{
		GEditor->EndTransaction();
	}

	bool bReverted = true;
	if (UndoBrackets.IsEmpty())
	{
		if (bUndoBracketCancelled)
		{
			bUndoBracketCancelled = false;
			bReverted = RevertUndoBracketTransaction(bTransacted);
		}

		UndoBracketTransactionId.Invalidate();
		if (DanglingUndoBracketTicker.IsValid())
		{
			FTSTicker::RemoveTicker(DanglingUndoBracketTicker);
			DanglingUndoBracketTicker.Reset();
		}
	}

	// After any revert, so the compile this triggers sees the graph as it ends up
	ClientHost->DecrementVMRecompileBracket();
	return bReverted;
}

bool UUAFAnimTreeController::RevertUndoBracketTransaction(bool bInTransacted)
{
	UTransactor* Transactor = GEditor != nullptr ? GEditor->Trans.Get() : nullptr;
	if (!bInTransacted || Transactor == nullptr)
	{
		ReportError(TEXT("The cancelled undo bracket could not be reverted, because it was not recorded for undo."));
		return false;
	}

	if (!UndoBracketTransactionId.IsValid())
	{
		ReportError(TEXT("The cancelled undo bracket could not be reverted, because it sits inside another transaction, which cannot be partly undone."));
		return false;
	}

	// The transaction buffer drops a transaction that changed nothing when it ends.
	// Then the bracket has nothing to revert, and the transaction on top belongs to an earlier edit.
	const int32 BracketIndex = Transactor->FindTransactionIndex(UndoBracketTransactionId);
	if (BracketIndex == INDEX_NONE)
	{
		return true;
	}

	const int32 TopUndoIndex = Transactor->GetQueueLength() - Transactor->GetUndoCount() - 1;
	if (BracketIndex != TopUndoIndex)
	{
		ReportError(TEXT("The cancelled undo bracket could not be reverted, because another transaction was recorded after it."));
		return false;
	}

	// bCanRedo false, so redo cannot bring back the cancelled edits.
	return GEditor->UndoTransaction(/*bCanRedo*/ false);
}

void UUAFAnimTreeController::CloseDanglingUndoBrackets()
{
	if (UndoBrackets.IsEmpty())
	{
		return;
	}

	UE_LOGF(LogUAFAnimTreeController, Warning, "%ls: closing %d undo bracket(s) left open, keeping their edits. Close each open_undo_bracket in a finally block.",
		*GetPathName(), UndoBrackets.Num());

	while (!UndoBrackets.IsEmpty())
	{
		if (!CloseUndoBracket())
		{
			// No editor data to close against: drop the bookkeeping rather than loop
			for (int32 NumTransactions = AbandonUndoBrackets(); NumTransactions > 0 && GEditor != nullptr; --NumTransactions)
			{
				GEditor->EndTransaction();
			}
		}
	}
}

int32 UUAFAnimTreeController::AbandonUndoBrackets()
{
	if (DanglingUndoBracketTicker.IsValid())
	{
		FTSTicker::RemoveTicker(DanglingUndoBracketTicker);
		DanglingUndoBracketTicker.Reset();
	}

	const int32 NumTransactions = Algo::Count(UndoBrackets, true);
	UndoBrackets.Reset();
	bUndoBracketCancelled = false;
	UndoBracketTransactionId.Invalidate();
	return NumTransactions;
}

void UUAFAnimTreeController::BeginDestroy()
{
	// The editor data goes with the controller, and its recompile brackets with it, but the editor transactions stay open.
	// Left open, every later edit in the editor would merge into them.
	if (const int32 NumTransactions = AbandonUndoBrackets(); NumTransactions > 0)
	{
		UE_LOGF(LogUAFAnimTreeController, Warning, "%ls: destroyed with %d undo bracket(s) open, so their transactions end, keeping their edits.",
			*GetPathName(), NumTransactions);

		// On the next tick rather than during the garbage collection destroying the controller, since ending a
		// transaction serializes the objects it recorded and tells its listeners
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([NumTransactions](float)
		{
			for (int32 Index = 0; Index < NumTransactions && GEditor != nullptr && GEditor->IsTransactionActive(); ++Index)
			{
				GEditor->EndTransaction();
			}
			return false;
		}));
	}

	Super::BeginDestroy();
}

bool UUAFAnimTreeController::CancelUndoBracket()
{
	if (UndoBrackets.IsEmpty())
	{
		ReportError(TEXT("There is no undo bracket open."));
		return false;
	}

	bUndoBracketCancelled = true;
	return CloseUndoBracket();
}

bool UUAFAnimTreeController::Compile()
{
	UE::UAF::UUAFAnimTree* AnimTree = GetAnimTree();
	if (AnimTree == nullptr)
	{
		ReportError(TEXT("The controller has no anim tree to compile."));
		return false;
	}

	UUAFRigVMAssetLibrary::RecompileVM(AnimTree);
	return UUAFRigVMAssetLibrary::GetCompilationState(AnimTree) != EAnimNextRigVMAssetState::CompiledWithErrors;
}

TArray<FUAFAnimTreeCompilerMessage> UUAFAnimTreeController::GetCompilerMessages() const
{
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	TArray<FUAFAnimTreeCompilerMessage> Messages;
	const UUAFAnimTree_EditorData* EditorData = GetEditorData();
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (EditorData == nullptr || Graph == nullptr)
	{
		return Messages;
	}

	// The badges on the anim tree graph's nodes. A compile writes each one to the log too, but the badge is the only
	// record of which node a message without an @@ belongs to, and edits after the compile add badges of their own.
	struct FBadge
	{
		const UEdGraphNode* Node = nullptr;
		int32 Severity = EMessageSeverity::Info;
		FString Text;
		bool bReported = false;
	};
	TArray<FBadge> Badges;
	for (const UEdGraphNode* Node : Graph->Nodes)
	{
		if (const UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
		{
			for (const FUAFAnimTreeNodeMessage& NodeMessage : AnimNode->GetCompilerMessages())
			{
				Badges.Add({ AnimNode, NodeMessage.Severity, NodeMessage.Message });
			}
		}
		else if (Node != nullptr && Node->bHasCompilerMessage && !Node->IsA<UEdGraphNode_Comment>())
		{
			// Other nodes, the output node, carry one message
			Badges.Add({ Node, Node->ErrorType, Node->ErrorMsg });
		}
	}

	auto AddBadge = [&Messages](FBadge& InBadge)
	{
		InBadge.bReported = true;
		FUAFAnimTreeCompilerMessage& Message = Messages.AddDefaulted_GetRef();
		Message.Severity = ToMessageSeverity(InBadge.Severity);
		Message.NodeName = InBadge.Node->GetFName();
		Message.Message = InBadge.Text;
	};

	for (const TSharedRef<FTokenizedMessage>& LogMessage : EditorData->GetLastCompileMessages())
	{
		FBadge* Badge = Badges.FindByPredicate([&LogMessage](const FBadge& InBadge)
		{
			return !InBadge.bReported && InBadge.Severity == LogMessage->GetSeverity() && InBadge.Text == GetMessageText(*LogMessage, InBadge.Node);
		});
		if (Badge != nullptr)
		{
			AddBadge(*Badge);
			continue;
		}

		FUAFAnimTreeCompilerMessage& Message = Messages.AddDefaulted_GetRef();
		Message.Severity = ToMessageSeverity(LogMessage->GetSeverity());
		Message.Message = GetMessageText(*LogMessage);
		for (const TSharedRef<IMessageToken>& Token : LogMessage->GetMessageTokens())
		{
			if (SetMessageNode(GetTokenObject(*Token), *Graph, Message))
			{
				break;
			}
		}
	}

	for (FBadge& Badge : Badges)
	{
		if (!Badge.bReported)
		{
			AddBadge(Badge);
		}
	}

	return Messages;
}

TArray<FString> UUAFAnimTreeController::GeneratePythonCommands(const TArray<FName>& InNodeNames, bool bIncludeFunctions) const
{
	using namespace UE::UAF::UncookedOnly;
	using namespace UE::UAF::UncookedOnly::AnimTreeController::Private;

	TArray<FString> Commands;
	const UUAFAnimTreeEdGraph* Graph = GetAnimTreeGraph();
	if (Graph == nullptr)
	{
		return Commands;
	}

	TSet<const UEdGraphNode*> Included;
	for (const FName NodeName : InNodeNames)
	{
		const UEdGraphNode* Node = FindNodeChecked(NodeName);
		if (Node == nullptr)
		{
			return Commands;
		}
		Included.Add(Node);
	}
	auto IsIncluded = [&Included](const UEdGraphNode* InNode) { return Included.IsEmpty() || Included.Contains(InNode); };

	TSet<FString> TakenNames = MakeReservedPythonNames();
	UE::UAF::UUAFAnimTree* AnimTree = GetAnimTree();
	if (bIncludeFunctions)
	{
		// The variables and functions the tree declares come first, so node data that binds to them finds them
		for (const FUAFVariableInfo& Variable : UUAFRigVMAssetLibrary::GetVariables(AnimTree))
		{
			TArray<FString> Arguments = { ToPythonString(Variable.Name.ToString()), EnumValueToPython(Variable.ValueType) };
			if (Variable.ContainerType != EPropertyBagContainerType::None)
			{
				Arguments.Add(FString::Printf(TEXT("container_type=%s"), *EnumValueToPython(Variable.ContainerType)));
			}
			if (Variable.ValueTypeObject != nullptr)
			{
				Arguments.Add(FString::Printf(TEXT("value_type_object=%s"), *TypeObjectToPython(*Variable.ValueTypeObject)));
			}
			if (!Variable.DefaultValue.IsEmpty())
			{
				Arguments.Add(FString::Printf(TEXT("default_value=%s"), *ToPythonString(Variable.DefaultValue)));
			}
			if (Variable.Scope != EUAFVariableScope::Internal)
			{
				Arguments.Add(FString::Printf(TEXT("scope=%s"), *EnumValueToPython(Variable.Scope)));
			}
			if (!Variable.Category.IsEmpty())
			{
				Arguments.Add(FString::Printf(TEXT("category=%s"), *ToPythonString(Variable.Category)));
			}
			Commands.Add(FString::Printf(TEXT("asset.add_variable(%s)"), *FString::Join(Arguments, TEXT(", "))));
		}

		if (const URigVMFunctionLibrary* FunctionLibrary = UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(AnimTree))
		{
			// Every function is declared before any body is built, since a body can call another function. A body's
			// function reference nodes name the function they call as function_<name>.
			const TArray<URigVMLibraryNode*> Functions = FunctionLibrary->GetFunctions();
			for (const URigVMLibraryNode* Function : Functions)
			{
				const FString FunctionName = ToPythonString(Function->GetName());
				const FString FunctionVariable = FString::Printf(TEXT("function_%s"), *ToPythonIdentifier(Function->GetContainedGraph()->GetGraphName()));
				TakenNames.Add(FunctionVariable);
				Commands.Add(FString::Printf(TEXT("%s = asset.add_function(%s, %s)"), *FunctionVariable, *FunctionName, *BoolToPython(Function->IsMutable())));

				for (const URigVMPin* Pin : Function->GetPins())
				{
					if (Pin->IsExecuteContext() || Pin->GetDirection() == ERigVMPinDirection::Hidden)
					{
						continue;
					}

					const UObject* TypeObject = Pin->GetCPPTypeObject();
					Commands.Add(FString::Printf(TEXT("asset.get_controller_by_name(%s).add_exposed_pin(%s, %s, %s, %s, %s)"),
						*FunctionName, *ToPythonString(Pin->GetName()), *EnumValueToPython(Pin->GetDirection()),
						*ToPythonString(Pin->GetCPPType()), *ToPythonString(TypeObject != nullptr ? TypeObject->GetPathName() : FString()),
						*ToPythonString(Pin->GetDefaultValue())));
				}
			}

			for (const URigVMLibraryNode* Function : Functions)
			{
				if (URigVMController* FunctionController = UUAFRigVMAssetLibrary::GetOrCreateController(AnimTree, Function->GetContainedGraph()))
				{
					Commands.Append(FunctionController->GeneratePythonCommands());
				}
			}
		}
	}

	// Nodes from the output inward, as the tree reads, each before the inputs that feed it; then any the output does not reach
	TArray<const UUAFAnimTreeEdGraphNode*> AnimNodes;
	{
		TSet<const UEdGraphNode*> Visited;
		auto VisitFrom = [&Visited, &AnimNodes](const UEdGraphNode* InRoot)
		{
			TArray<const UEdGraphNode*> Stack = { InRoot };
			while (!Stack.IsEmpty())
			{
				const UEdGraphNode* Node = Stack.Pop(EAllowShrinking::No);
				if (Node == nullptr || Visited.Contains(Node))
				{
					continue;
				}
				Visited.Add(Node);

				const UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node);
				if (AnimNode != nullptr && AnimNode->NodeData.GetScriptStruct() != nullptr)
				{
					AnimNodes.Add(AnimNode);
				}

				// Pushed last to first, so the first input is visited first
				for (int32 PinIndex = Node->Pins.Num() - 1; PinIndex >= 0; --PinIndex)
				{
					const UEdGraphPin* Pin = Node->Pins[PinIndex];
					if (Pin != nullptr && Pin->Direction == EGPD_Input && !Pin->LinkedTo.IsEmpty() && Pin->LinkedTo[0] != nullptr)
					{
						Stack.Push(Pin->LinkedTo[0]->GetOwningNode());
					}
				}
			}
		};

		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (Cast<UUAFAnimTreeEdGraphOutputNode>(Node) != nullptr)
			{
				VisitFrom(Node);
			}
		}
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			// The roots of what the output does not reach, then whatever a cycle leaves
			const bool bFeedsNothing = Node != nullptr && !Node->Pins.ContainsByPredicate([](const UEdGraphPin* InPin) { return InPin != nullptr && InPin->Direction == EGPD_Output && !InPin->LinkedTo.IsEmpty(); });
			if (bFeedsNothing)
			{
				VisitFrom(Node);
			}
		}
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			VisitFrom(Node);
		}

		AnimNodes.RemoveAll([&IsIncluded](const UUAFAnimTreeEdGraphNode* InNode) { return !IsIncluded(InNode); });
	}

	// Each node's name is kept in a variable, since a name already taken where the commands run is made unique
	TMap<const UEdGraphNode*, FString> NodeVariables;
	for (const UUAFAnimTreeEdGraphNode* AnimNode : AnimNodes)
	{
		NodeVariables.Add(AnimNode, MakeUniquePythonName(AnimTreeController::Private::ToPythonIdentifier(AnimNode->GetName()), TakenNames));
	}

	Commands.Add(TEXT("controller = asset.get_anim_tree_controller()"));

	for (const UUAFAnimTreeEdGraphNode* AnimNode : AnimNodes)
	{
		const FString& NodeVariable = NodeVariables[AnimNode];

		// The variables a node's data needs are its own, so the next node's can take the same names
		TSet<FString> NodeTakenNames = TakenNames;
		TArray<FString> Setup;
		FString Expression;
		NodeDataToPython(ToInstancedStruct(AnimNode->NodeData), *AnimTree, NodeTakenNames, Setup, Expression);
		Commands.Append(MoveTemp(Setup));
		Commands.Add(FString::Printf(TEXT("%s = controller.add_node(%s, %s, %s)"),
			*NodeVariable, *Expression, *Vector2DToPython(FVector2D(AnimNode->NodePosX, AnimNode->NodePosY)), *ToPythonString(AnimNode->GetName())));

		if (AnimNode->GetDesiredEnabledState() != ENodeEnabledState::Enabled)
		{
			Commands.Add(FString::Printf(TEXT("controller.set_node_enabled(%s, False)"), *NodeVariable));
		}
		if (AnimNode->bPropertiesExpanded)
		{
			Commands.Add(FString::Printf(TEXT("controller.set_node_properties_expanded(%s, True)"), *NodeVariable));
		}
	}

	// Links once every node exists, between the nodes written
	auto PinToPython = [&NodeVariables](const UEdGraphPin& InPin)
	{
		const FString PinName = InPin.PinName.ToString().Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("'"), TEXT("\\'")).Replace(TEXT("{"), TEXT("{{")).Replace(TEXT("}"), TEXT("}}"));
		return FString::Printf(TEXT("f'{%s}.%s'"), *NodeVariables[InPin.GetOwningNode()], *PinName);
	};
	for (const UUAFAnimTreeEdGraphNode* AnimNode : AnimNodes)
	{
		TArray<UEdGraphPin*> InputPins;
		AnimNode->GetInputPins(InputPins);
		for (const UEdGraphPin* InputPin : InputPins)
		{
			const UEdGraphPin* OutputPin = !InputPin->LinkedTo.IsEmpty() ? InputPin->LinkedTo[0] : nullptr;
			if (OutputPin != nullptr && NodeVariables.Contains(OutputPin->GetOwningNode()))
			{
				Commands.Add(FString::Printf(TEXT("controller.add_link(%s, %s)"), *PinToPython(*OutputPin), *PinToPython(*InputPin)));
			}
		}
	}

	// A selection sets the output only when it holds the output node
	const UEdGraphNode* OutputPoseNode = GetNode(GetOutputPoseNode());
	if (OutputPoseNode != nullptr && NodeVariables.Contains(OutputPoseNode) && IsIncluded(GetNode(GetOutputNodeName())))
	{
		Commands.Add(FString::Printf(TEXT("controller.set_output_pose(%s)"), *NodeVariables[OutputPoseNode]));
	}

	for (const UEdGraphNode* Node : Graph->Nodes)
	{
		const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node);
		if (Comment != nullptr && IsIncluded(Comment))
		{
			Commands.Add(FString::Printf(TEXT("controller.add_comment_node(%s, %s, %s, %s, %s)"),
				*ToPythonString(Comment->NodeComment), *Vector2DToPython(FVector2D(Comment->NodePosX, Comment->NodePosY)),
				*Vector2DToPython(FVector2D(Comment->NodeWidth, Comment->NodeHeight)), *LinearColorToPython(Comment->CommentColor),
				*ToPythonString(Comment->GetName())));
		}
	}

	return Commands;
}

#undef LOCTEXT_NAMESPACE
