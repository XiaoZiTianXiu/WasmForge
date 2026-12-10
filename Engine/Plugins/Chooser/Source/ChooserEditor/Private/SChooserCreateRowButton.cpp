// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SChooserCreateRowButton.h"
#include "ChooserTableEditing.h"
#include "ChooserTableEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "SPositiveActionButton.h"
#include "UObject/UObjectIterator.h"

#include "ScopedTransaction.h"
#include "ObjectChooser_Class.h"

#define LOCTEXT_NAMESPACE "AddColumnButton"

namespace UE::ChooserEditor
{
	struct FResultTypeInfoStruct
	{
		bool ObjectOnly = false;
		bool ClassOnly = false;
		FString Category;
		UScriptStruct* Type = nullptr;
		
		bool operator < (const FResultTypeInfoStruct& Other) const
		{
			if (Category == Other.Category)
			{
				return Type->GetDisplayNameText().ToString() < Other.Type->GetDisplayNameText().ToString();
			}
			else
			{
				return Category < Other.Category;
			}
		}
	};

	DECLARE_DELEGATE_OneParam(FCreateStructDelegate, UScriptStruct*);

	void MakeCreateResultMenu(FMenuBuilder& MenuBuilder, EObjectChooserResultType ChooserResultType, FCreateStructDelegate CreateStruct)
	{
		static TArray<FResultTypeInfoStruct> ResultTypes;

		if (ResultTypes.IsEmpty())
		{
			UScriptStruct* BaseType = FObjectChooserBase::StaticStruct();
			for (TObjectIterator<UScriptStruct> StructIt; StructIt; ++StructIt)
			{
				if (*StructIt != BaseType && StructIt->IsChildOf(BaseType))
				{
					if (!StructIt->HasMetaData("Hidden"))
					{
						FResultTypeInfoStruct Info;
						Info.Type = *StructIt;
						Info.Category = StructIt->HasMetaData("Category") ? StructIt->GetMetaData("Category") : "Other";

						if (StructIt->HasMetaData("ResultType"))
						{
							FString ResultTypeString = StructIt->GetMetaData("ResultType");
							Info.ClassOnly = ResultTypeString == "Class";
							Info.ObjectOnly = ResultTypeString == "Object";
						}
						
						ResultTypes.Add(Info);
					}
				}
			}
			ResultTypes.Sort();
		}

		FString Section = "";
		for(FResultTypeInfoStruct& Type : ResultTypes)
		{
			if (Section != Type.Category)
			{
				if (Section != "")
				{
					MenuBuilder.EndSection();
				}
				Section = Type.Category;
				MenuBuilder.BeginSection(FName(Section), FText::FromString(Section));
			}
			
			MenuBuilder.AddMenuEntry(Type.Type->GetDisplayNameText(), Type.Type->GetToolTipText(), FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([Type, CreateStruct]()
					{
						CreateStruct.Execute(Type.Type);
					}),
					FCanExecuteAction::CreateLambda([Type, ChooserResultType]()
					{
						if (Type.ClassOnly && ChooserResultType == EObjectChooserResultType::ObjectResult)
						{
							return false;
						}
						if (Type.ObjectOnly && ChooserResultType == EObjectChooserResultType::ClassResult)
						{
							return false;
						}
						return true;
					})
					)
				);
								
		}
	}

	

	TSharedRef<SWidget>	SChooserCreateRowButton::MakeCreateRowMenu()
    {
		FMenuBuilder MenuBuilder(true, nullptr);
	 
		UChooserTable* Chooser = ChooserViewModel->GetChooser();
		if (!Chooser->FallbackResult.IsValid() && GroupIndex == INDEX_NONE)
		{
			if (Chooser->GetResultType() == EObjectChooserResultType::NoPrimaryResult)
			{
				MenuBuilder.AddMenuEntry(
					LOCTEXT("Add Fallback Output", "Add Fallback Output"),
					LOCTEXT("Add Fallback Output Tooltip", "Add a Fallback row to the chooser, which will be used in the case where no other rows passed all filter columns"),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([this]()
					{
						UChooserTable* Chooser = ChooserViewModel->GetChooser();
						const FScopedTransaction Transaction(LOCTEXT("Add Fallback Row Transaction", "Add Fallback Row"));
						Chooser->Modify(true);

						// Just construct a dummy result to make sure all rows always have "valid results"
						// You can't just leave a null result otherwise rows don't apply their output.
						Chooser->FallbackResult.InitializeAs(FClassChooser::StaticStruct());
						Chooser->FallbackResult.GetMutable<FClassChooser>().Class = UClass::StaticClass();
						Chooser->PostEditChange();

						ChooserViewModel->UpdateTableRows();
					}))
				);
			}
			else
			{
				MenuBuilder.AddSubMenu(
					LOCTEXT("Add Fallback", "Add Fallback Result"),
						LOCTEXT("Add Fallback Tooltip", "Add a Fallback row to the chooser, which will be used in the case where no other rows passed all filter columns"),
						FNewMenuDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder)
						{
							UChooserTable* Chooser = ChooserViewModel->GetChooser();
							MakeCreateResultMenu(MenuBuilder, Chooser->GetResultType(), FCreateStructDelegate::CreateLambda([this](UScriptStruct* Type)
							{
								UChooserTable* Chooser = ChooserViewModel->GetChooser();
								const FScopedTransaction Transaction(LOCTEXT("Add Fallback Row Transaction", "Add Fallback Row"));
								Chooser->Modify(true);

								Chooser->FallbackResult.InitializeAs(Type);
								Chooser->PostEditChange();

								ChooserViewModel->UpdateTableRows();
							}));
						})
					);
			}
		}
		
		if (Chooser->GetResultType() == EObjectChooserResultType::NoPrimaryResult)
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("Add Output Row", "Add Output Row"),
				LOCTEXT("Add Output Row Tooltip", "Add a regular row to the chooser"),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]()
				{
					// Just construct a dummy result to make sure all rows always have "valid results"
					// You can't just leave a null result otherwise rows don't apply their output.
					FInstancedStruct NewResult;
					NewResult.InitializeAs(FClassChooser::StaticStruct());
					NewResult.GetMutable<FClassChooser>().Class = UClass::StaticClass();
					AddRow(MoveTemp(NewResult));
				}))
			);
		}
		else
		{
			MakeCreateResultMenu(MenuBuilder, Chooser->GetResultType(), FCreateStructDelegate::CreateLambda([this](UScriptStruct* Type)
			{
				FInstancedStruct NewResult;
				NewResult.InitializeAs(Type);
				AddRow(MoveTemp(NewResult));
			}));
		}

		return MenuBuilder.MakeWidget();
    }

	void SChooserCreateRowButton::AddRow(FInstancedStruct&& NewResult)
	{
		UChooserTable* Chooser = ChooserViewModel->GetChooser();
		const FScopedTransaction Transaction(LOCTEXT("Add Row Transaction", "Add Row"));
		Chooser->Modify(true);

		if (Chooser->Groups.IsValidIndex(GroupIndex))
		{
			TableEditing::AddRowToGroup(Chooser, GroupIndex, MoveTemp(NewResult));
			// Expand the group so the new row is visible.
			Chooser->Groups[GroupIndex].bExpanded = true;
		}
		else
		{
			Chooser->ResultsStructs.Add(MoveTemp(NewResult));
		}
		Chooser->PostEditChange();

		ChooserViewModel->UpdateTableRows();
	}
		
	void SChooserCreateRowButton::Construct(const FArguments& InArgs)
	{
		ChooserViewModel = InArgs._ViewModel;
		GroupIndex = InArgs._GroupIndex;
		check(ChooserViewModel);

		ChildSlot
		[
			SNew(SPositiveActionButton)
				.Text(GroupIndex == INDEX_NONE ? LOCTEXT("Add Row", "Add Row") : FText())
				.ToolTipText(GroupIndex == INDEX_NONE ? FText() : LOCTEXT("Add Row To Group Tooltip", "Add a row to the end of this group"))
            	.OnGetMenuContent(this, &SChooserCreateRowButton::MakeCreateRowMenu)
		];

	}

	SChooserCreateRowButton::~SChooserCreateRowButton()
	{
	}

}

#undef LOCTEXT_NAMESPACE
