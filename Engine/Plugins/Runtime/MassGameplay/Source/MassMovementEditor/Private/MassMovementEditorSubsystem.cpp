// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassMovementEditorSubsystem.h"

#include "Kismet/KismetSystemLibrary.h"
#include "MassMovementDelegates.h"
#include "MassMovementSettings.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassMovementEditorSubsystem)

#define LOCTEXT_NAMESPACE "MassMovementEditorSubsystem"

namespace UE::MassMovementEditor::Private
{
	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		}
	}

	FArrayProperty& GetMovementStylesProperty()
	{
		FArrayProperty* Property = FindFProperty<FArrayProperty>(UMassMovementSettings::StaticClass(), TEXT("MovementStyles"));
		check(Property);
		return *Property;
	}

	// The settings' movement style list (private), edited on the class default object as Project Settings edits it
	TArray<FMassMovementStyle>& GetMutableMovementStyles()
	{
		return *GetMovementStylesProperty().ContainerPtrToValuePtr<TArray<FMassMovementStyle>>(GetMutableDefault<UMassMovementSettings>());
	}

	int32 CountStyles(const FName StyleName)
	{
		int32 Count = 0;
		for (const FMassMovementStyle& Style : GetDefault<UMassMovementSettings>()->GetMovementStyles())
		{
			Count += Style.Name == StyleName ? 1 : 0;
		}
		return Count;
	}

	const FMassMovementStyle* FindStyle(const FName StyleName)
	{
		return GetDefault<UMassMovementSettings>()->GetMovementStyles().FindByPredicate([StyleName](const FMassMovementStyle& Style)
		{
			return Style.Name == StyleName;
		});
	}

	// Project Settings doesn't keep style names unique; returns false and raises when the name doesn't pick one style
	bool IsUniqueStyleOrRaise(const FName StyleName, const TCHAR* FunctionName)
	{
		const int32 Count = CountStyles(StyleName);
		if (Count == 0)
		{
			RaiseScriptError(FString::Printf(TEXT("%s: the project defines no movement style '%s' (GetMovementStyleNames lists them)"), FunctionName, *StyleName.ToString()));
		}
		else if (Count > 1)
		{
			RaiseScriptError(FString::Printf(TEXT("%s: %d movement styles are named '%s'; rename them in Project Settings > Mass Movement so the name picks one"),
				FunctionName, Count, *StyleName.ToString()));
		}
		return Count == 1;
	}

	/** Records an edit of the movement style list for undo and tells the style pickers the names changed, as a Project Settings edit does. */
	class FScopedMovementStylesEdit
	{
	public:
		explicit FScopedMovementStylesEdit(const FText& Description)
			: Transaction(Description)
		{
			UMassMovementSettings* Settings = GetMutableDefault<UMassMovementSettings>();
			Settings->SetFlags(RF_Transactional);
			Settings->Modify();
		}

		~FScopedMovementStylesEdit()
		{
			UE::MassMovement::Delegates::OnMassMovementNamesChanged.Broadcast();
		}

	private:
		FScopedTransaction Transaction;
	};
}

TArray<FName> UMassMovementEditorSubsystem::GetMovementStyleNames() const
{
	TArray<FName> Names;
	for (const FMassMovementStyle& Style : GetDefault<UMassMovementSettings>()->GetMovementStyles())
	{
		Names.Add(Style.Name);
	}
	return Names;
}

FMassMovementStyleRef UMassMovementEditorSubsystem::MakeMovementStyleRef(const FName StyleName) const
{
	using namespace UE::MassMovementEditor::Private;

	FMassMovementStyleRef StyleRef;
	if (IsUniqueStyleOrRaise(StyleName, TEXT("MakeMovementStyleRef")))
	{
		const FMassMovementStyle* Style = FindStyle(StyleName);
		StyleRef.Name = Style->Name;
		StyleRef.ID = Style->ID;
	}
	return StyleRef;
}

FName UMassMovementEditorSubsystem::GetMovementStyleName(const FMassMovementStyleRef& StyleRef) const
{
	if (!StyleRef.ID.IsValid())
	{
		return NAME_None;
	}
	const FMassMovementStyle* Style = GetDefault<UMassMovementSettings>()->GetMovementStyleByID(StyleRef.ID);
	return Style ? Style->Name : NAME_None;
}

void UMassMovementEditorSubsystem::AddMovementStyle(const FName StyleName)
{
	using namespace UE::MassMovementEditor::Private;

	if (StyleName.IsNone())
	{
		RaiseScriptError(TEXT("AddMovementStyle: needs a style name"));
		return;
	}
	if (FindStyle(StyleName))
	{
		RaiseScriptError(FString::Printf(TEXT("AddMovementStyle: the project already defines a movement style '%s'"), *StyleName.ToString()));
		return;
	}

	const FScopedMovementStylesEdit Edit(LOCTEXT("AddMovementStyle", "Add Mass movement style"));
	FMassMovementStyle& Style = GetMutableMovementStyles().AddDefaulted_GetRef();
	Style.Name = StyleName;
	// As UMassMovementSettings::PostEditChangeChainProperty gives an entry added in Project Settings
	Style.ID = FGuid::NewGuid();
}

void UMassMovementEditorSubsystem::RemoveMovementStyle(const FName StyleName)
{
	using namespace UE::MassMovementEditor::Private;

	if (!IsUniqueStyleOrRaise(StyleName, TEXT("RemoveMovementStyle")))
	{
		return;
	}
	TArray<FMassMovementStyle>& Styles = GetMutableMovementStyles();
	const int32 Index = Styles.IndexOfByPredicate([StyleName](const FMassMovementStyle& Style)
	{
		return Style.Name == StyleName;
	});

	const FScopedMovementStylesEdit Edit(LOCTEXT("RemoveMovementStyle", "Remove Mass movement style"));
	Styles.RemoveAt(Index);
}

void UMassMovementEditorSubsystem::SaveMovementStyles()
{
	using namespace UE::MassMovementEditor::Private;

	if (!GetMutableDefault<UMassMovementSettings>()->TryUpdateDefaultConfigFile())
	{
		RaiseScriptError(TEXT("SaveMovementStyles: could not write the project's default Mass config; check that it is writable or checked out"));
	}
}

#undef LOCTEXT_NAMESPACE
