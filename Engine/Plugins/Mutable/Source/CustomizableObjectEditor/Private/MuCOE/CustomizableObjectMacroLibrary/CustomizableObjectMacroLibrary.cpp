// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectMacroLibrary/CustomizableObjectMacroLibrary.h"

#include "MuCOE/CustomizableObjectEditor_Deprecated.h"
#include "MuCOE/CustomizableObjectGraph.h"
#include "MuCOE/Nodes/CustomizableObjectNodeMacroInstance.h"
#include "MuCOE/Nodes/CustomizableObjectNodeTunnel.h"
#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCO/ICustomizableObjectEditorModule.h"
#include "MuCO/CustomizableObject.h"
#include "MuCO/CustomizableObjectCustomVersion.h"
#include "UObject/UObjectIterator.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectMacroLibrary)

#define LOCTEXT_NAMESPACE "CustomizableObjectMacroLibrary"


void UCustomizableObjectMacroLibrary::PostLoad()
{
	Super::PostLoad();

	const int32 CustomVersion = FMath::Max(GetLinkerCustomVersion(FCustomizableObjectCustomVersion::GUID), (int32)FCustomizableObjectCustomVersion::EnableMutableMacros);

	for (TObjectPtr<UCustomizableObjectMacro>& Macro : Macros)
	{
		if (ensure(Macro))
		{
			Macro->ConditionalPostLoad();

			// The passthrough texture pin category has been removed. The pins of the macro graph are converted by the graph fixup below.
			if (CustomVersion < FCustomizableObjectCustomVersion::PassthroughTexturePinsAsObjects)
			{
				for (UCustomizableObjectMacroInputOutput* Variable : Macro->InputOutputs)
				{
					if (Variable && Variable->PinCategoryType == UE::Mutable::Private::PC_Texture_Passthrough_DEPRECATED)
					{
						Variable->PinCategoryType = UEdGraphSchema_CustomizableObject::PC_Texture_Object;
					}
				}
			}

			if (ensure(Macro->Graph))
			{
				Macro->Graph->ConditionalPostLoad();
			}
		}
	}

	ICustomizableObjectEditorModule* Module = ICustomizableObjectEditorModule::Get();
	for (int32 Version = CustomVersion + 1; Version <= FCustomizableObjectCustomVersion::LatestVersion; ++Version)
	{
		BackwardsCompatibleFixup(Version);

		for (UCustomizableObjectMacro* Macro : Macros)
		{
			if (!Macro)
			{
				continue;
			}

			Macro->BackwardsCompatibleFixup(Version);

			// Execute backwards compatible code for all nodes. It requires all nodes to be loaded.
			if (Module && Macro->Graph)
			{
				Module->BackwardsCompatibleFixup(*Macro->Graph, Version);
			}
		}
	}

	if (Module)
	{
		for (UCustomizableObjectMacro* Macro : Macros)
		{
			if (Macro && Macro->Graph)
			{
				Module->PostBackwardsCompatibleFixup(*Macro->Graph);
			}
		}
	}
}


void UCustomizableObjectMacroLibrary::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::UniqueMacroAndVariableNames)
	{
		// Macro instance nodes reference macros by object, not by Name
		const FName LocalBaseName("NewMacro");
		TSet<FName> UsedNames;
		UsedNames.Reserve(Macros.Num());
		for (UCustomizableObjectMacro* Macro : Macros)
		{
			if (!Macro)
			{
				continue;
			}

			if (Macro->Name.IsNone() || UsedNames.Contains(Macro->Name))
			{
				const FName OldName = Macro->Name;
				FName BaseName = OldName;
				if (BaseName.IsNone())
				{
					BaseName = LocalBaseName;
				}

				Macro->Name = MakeUniqueMacroName(BaseName);
				UE_LOGF(LogMutable, Display, "Macro Library %ls: renamed the duplicated macro name '%ls' to '%ls'. Re-save the asset to keep the fix.",
					*GetPathName(), *OldName.ToString(), *Macro->Name.ToString());
			}

			UsedNames.Add(Macro->Name);
		}
	}
}

void UCustomizableObjectMacroLibrary::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

	Ar.UsingCustomVersion(FCustomizableObjectCustomVersion::GUID);
}

UCustomizableObjectMacro* UCustomizableObjectMacroLibrary::AddMacro()
{
	UCustomizableObjectMacro* NewMacro = nullptr;

	FName BaseName = "NewMacro";
	FName MacroName = MakeUniqueObjectName(this, UCustomizableObjectMacro::StaticClass(), FName(BaseName));
	
	NewMacro = NewObject<UCustomizableObjectMacro>(this, MacroName, RF_Transactional | RF_Public);
	UCustomizableObjectGraph* NewGraph = NewObject<UCustomizableObjectGraph>(NewMacro, NAME_None, RF_Transactional);

	NewGraph->AddEssentialGraphNodes();

	NewMacro->Graph = NewGraph;
	NewMacro->Name = MakeUniqueMacroName(BaseName);
	Macros.Add(NewMacro);

	return NewMacro;
}


void UCustomizableObjectMacroLibrary::RemoveMacro(UCustomizableObjectMacro* MacroToRemove)
{
	if (Macros.Contains(MacroToRemove))
	{
		Macros.Remove(MacroToRemove);
	}
}


UCustomizableObjectMacro* UCustomizableObjectMacroLibrary::FindMacro(FName Name) const
{
	for (UCustomizableObjectMacro* Macro : Macros)
	{
		if (Macro && Macro->Name == Name)
		{
			return Macro;
		}
	}

	return nullptr;
}


bool UCustomizableObjectMacroLibrary::IsValidMacroName(FName Name, const UCustomizableObjectMacro* Macro, FText& OutReason) const
{
	if (Name.IsNone())
	{
		OutReason = LOCTEXT("MacroNameEmpty", "A macro needs a name.");
		return false;
	}

	// Not FindMacro: after a direct rename, the first macro with the Name can be Macro itself
	for (const UCustomizableObjectMacro* Other : Macros)
	{
		if (Other && Other != Macro && Other->Name == Name)
		{
			const FText NameText = FText::FromName(Name);
			OutReason = FText::Format(LOCTEXT("MacroNameTaken", "Another macro of this library is named {0}."), NameText);
			return false;
		}
	}

	return true;
}


bool UCustomizableObjectMacroLibrary::TextToName(FStringView Text, FName& OutName, FText& OutReason)
{
	// Trimmed as the property editor sets a Name. A text too long for an FName would be fatal.
	const FStringView TrimmedText = Text.TrimStartAndEnd();
	if (TrimmedText.Len() >= NAME_SIZE)
	{
		const FText MaxLength = FText::AsNumber(NAME_SIZE - 1);
		OutReason = FText::Format(LOCTEXT("NameTooLong", "A name can have at most {0} characters."), MaxLength);
		return false;
	}

	OutName = FName(TrimmedText);
	return true;
}


FName UCustomizableObjectMacroLibrary::MakeUniqueMacroName(FName BaseName) const
{
	const FString BaseNameString = BaseName.ToString();
	FName Name = BaseName;
	for (int32 Suffix = 1; FindMacro(Name); ++Suffix)
	{
		// The base is shortened if needed: a name too long for an FName would be fatal
		const FString SuffixText = FString::Printf(TEXT("_%d"), Suffix);
		const FString SuffixedName = BaseNameString.Left(NAME_SIZE - 1 - SuffixText.Len()) + SuffixText;
		Name = FName(SuffixedName);
	}

	return Name;
}


UCustomizableObjectMacroInputOutput* UCustomizableObjectMacro::AddVariable(ECOMacroIOType VarType)
{
	const UEdGraphSchema_CustomizableObject* Schema = Cast<UEdGraphSchema_CustomizableObject>(Graph->GetSchema());
	check(Schema);

	FName BaseName = "NewVar";
	FName BaseType = Schema->PC_Mesh;
	FName VariableName = MakeUniqueObjectName(this, UCustomizableObjectMacroInputOutput::StaticClass(), FName(BaseName));

	UCustomizableObjectMacroInputOutput* NewVariable = NewObject<UCustomizableObjectMacroInputOutput>(this, VariableName, RF_Transactional);
	NewVariable->Type = VarType;
	NewVariable->PinCategoryType = BaseType;
	NewVariable->Name = MakeUniqueVariableName(BaseName, VarType);
	NewVariable->UniqueId = FGuid::NewGuid();

	InputOutputs.Add(NewVariable);

	return NewVariable;
}


void UCustomizableObjectMacro::RemoveVariable(UCustomizableObjectMacroInputOutput* Variable)
{
	if (InputOutputs.Contains(Variable))
	{
		InputOutputs.Remove(Variable);
	}
}


UCustomizableObjectMacroInputOutput* UCustomizableObjectMacro::FindVariable(FName VariableName, ECOMacroIOType Type) const
{
	for (UCustomizableObjectMacroInputOutput* Variable : InputOutputs)
	{
		if (Variable && Variable->Type == Type && Variable->Name == VariableName)
		{
			return Variable;
		}
	}

	return nullptr;
}


bool UCustomizableObjectMacro::IsValidVariableName(FName VariableName, ECOMacroIOType Type, const UCustomizableObjectMacroInputOutput* Variable, FText& OutReason) const
{
	if (VariableName.IsNone())
	{
		OutReason = LOCTEXT("VariableNameEmpty", "A variable needs a name.");
		return false;
	}

	// Not FindVariable: after a direct rename, the first variable with the Name can be Variable itself
	for (const UCustomizableObjectMacroInputOutput* Other : InputOutputs)
	{
		if (Other && Other != Variable && Other->Type == Type && Other->Name == VariableName)
		{
			const FText NameText = FText::FromName(VariableName);
			if (Type == ECOMacroIOType::COMVT_Input)
			{
				OutReason = FText::Format(LOCTEXT("InputNameTaken", "Another input of this macro is named {0}."), NameText);
			}
			else
			{
				OutReason = FText::Format(LOCTEXT("OutputNameTaken", "Another output of this macro is named {0}."), NameText);
			}

			return false;
		}
	}

	return true;
}


FName UCustomizableObjectMacro::MakeUniqueVariableName(FName BaseName, ECOMacroIOType Type) const
{
	const FString BaseNameString = BaseName.ToString();
	FName VariableName = BaseName;
	for (int32 Suffix = 1; FindVariable(VariableName, Type); ++Suffix)
	{
		// The base is shortened if needed: a name too long for an FName would be fatal
		const FString SuffixText = FString::Printf(TEXT("_%d"), Suffix);
		const FString SuffixedName = BaseNameString.Left(NAME_SIZE - 1 - SuffixText.Len()) + SuffixText;
		VariableName = FName(SuffixedName);
	}

	return VariableName;
}


void UCustomizableObjectMacro::BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion)
{
	if (CustomizableObjectCustomVersion == FCustomizableObjectCustomVersion::UniqueMacroAndVariableNames)
	{
		// The pins of the input and output nodes, and of the Macro Instance nodes, take the new names at MacroPinsFollowUniqueVariableNames
		const FName LocalBaseName("NewVar");
		TSet<FName> UsedInputNames;
		TSet<FName> UsedOutputNames;
		for (UCustomizableObjectMacroInputOutput* Variable : InputOutputs)
		{
			if (!Variable)
			{
				continue;
			}

			Variable->ConditionalPostLoad();

			TSet<FName>* UsedNames = &UsedOutputNames;
			if (Variable->Type == ECOMacroIOType::COMVT_Input)
			{
				UsedNames = &UsedInputNames;
			}

			if (Variable->Name.IsNone() || UsedNames->Contains(Variable->Name))
			{
				const FName OldName = Variable->Name;
				FName BaseName = OldName;
				if (BaseName.IsNone())
				{
					BaseName = LocalBaseName;
				}

				Variable->Name = MakeUniqueVariableName(BaseName, Variable->Type);
				UE_LOGF(LogMutable, Warning, "Macro '%ls' of %ls: renamed the duplicated variable name '%ls' to '%ls'. Re-save the asset to keep the fix.",
					*Name.ToString(), *GetOuter()->GetPathName(), *OldName.ToString(), *Variable->Name.ToString());
			}

			UsedNames->Add(Variable->Name);
		}
	}
}


void UCustomizableObjectMacro::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);

	NameBeforeEdit = Name;
}


void UCustomizableObjectMacro::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	// The details panel only sets names the library accepts, but anything setting the property directly (e.g. a Python
	// script) can set any. Restored before the base class notifies the change.
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UCustomizableObjectMacro, Name))
	{
		const UCustomizableObjectMacroLibrary* Library = Cast<UCustomizableObjectMacroLibrary>(GetOuter());
		FText Reason;
		if (Library && !Library->IsValidMacroName(Name, this, Reason))
		{
			UE_LOGF(LogMutable, Warning, "Macro '%ls' of %ls keeps its name: %ls", *NameBeforeEdit.ToString(), *Library->GetPathName(), *Reason.ToString());
			Name = NameBeforeEdit;
		}
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}


void UCustomizableObjectMacro::NotifyVariablesChanged()
{
	for (const ECOMacroIOType Type : { ECOMacroIOType::COMVT_Input, ECOMacroIOType::COMVT_Output })
	{
		if (UCustomizableObjectNodeTunnel* IONode = GetIONode(Type))
		{
			IONode->ReconstructNode();
		}
		else
		{
			const TCHAR* NodeName = TEXT("Outputs");
			if (Type == ECOMacroIOType::COMVT_Input)
			{
				NodeName = TEXT("Inputs");
			}

			UE_LOGF(LogMutable, Error, "Macro '%ls' of %ls has no %ls node.", *Name.ToString(), *GetPathNameSafe(GetOuter()), NodeName);
		}
	}

	if (Graph)
	{
		Graph->NotifyGraphChanged();
	}
	else
	{
		UE_LOGF(LogMutable, Error, "Macro '%ls' of %ls has no graph.", *Name.ToString(), *GetPathNameSafe(GetOuter()));
	}
}


TArray<UCustomizableObjectNodeMacroInstance*> UCustomizableObjectMacro::FindLoadedInstances() const
{
	TArray<UCustomizableObjectNodeMacroInstance*> Instances;
	for (TObjectIterator<UCustomizableObjectNodeMacroInstance> It; It; ++It)
	{
		UCustomizableObjectNodeMacroInstance* Instance = *It;
		if (IsValid(Instance) && Instance->ParentMacro == this && !Instance->HasAnyFlags(RF_ClassDefaultObject))
		{
			Instances.Add(Instance);
		}
	}

	return Instances;
}


TArray<UEdGraphPin*> UCustomizableObjectMacro::FindVariablePins(const UCustomizableObjectMacroInputOutput& Variable) const
{
	TArray<UEdGraphPin*> VariablePins;
	if (const UCustomizableObjectNodeTunnel* IONode = GetIONode(Variable.Type))
	{
		for (UEdGraphPin* Pin : IONode->Pins)
		{
			const UCustomizableObjectNodePinData* NodePinData = IONode->GetPinData(*Pin);
			const UCustomizableObjectNodeTunnelPinData* PinData = Cast<UCustomizableObjectNodeTunnelPinData>(NodePinData);
			if (PinData && PinData->VariableId == Variable.UniqueId)
			{
				VariablePins.Add(Pin);
			}
		}
	}
	else
	{
		UE_LOGF(LogMutable, Error, "Macro '%ls' of %ls has no node for its variable '%ls'.", *Name.ToString(), *GetPathNameSafe(GetOuter()), *Variable.Name.ToString());
	}

	const TArray<UCustomizableObjectNodeMacroInstance*> Instances = FindLoadedInstances();
	for (const UCustomizableObjectNodeMacroInstance* Instance : Instances)
	{
		for (UEdGraphPin* Pin : Instance->Pins)
		{
			const UCustomizableObjectNodePinData* NodePinData = Instance->GetPinData(*Pin);
			const UCustomizableObjectNodeMacroInstancePinData* PinData = Cast<UCustomizableObjectNodeMacroInstancePinData>(NodePinData);
			if (PinData && PinData->VariableId == Variable.UniqueId)
			{
				VariablePins.Add(Pin);
			}
		}
	}

	return VariablePins;
}


UCustomizableObjectNodeTunnel* UCustomizableObjectMacro::GetIONode(ECOMacroIOType Type) const
{
	UCustomizableObjectNodeTunnel* OutNode = nullptr;

	if (Graph)
	{
		TArray<UCustomizableObjectNodeTunnel*> IONodes;
		Graph->GetNodesOfClass<UCustomizableObjectNodeTunnel>(IONodes);
		check(IONodes.Num() == 2);

		for (UCustomizableObjectNodeTunnel* IONode : IONodes)
		{
			if (IONode->bIsInputNode && Type == ECOMacroIOType::COMVT_Input)
			{
				OutNode = IONode;
				break;
			}
			else if(!IONode->bIsInputNode && Type == ECOMacroIOType::COMVT_Output)
			{
				OutNode = IONode;
				break;
			}
		}
	}

	return OutNode;
}

#undef LOCTEXT_NAMESPACE
