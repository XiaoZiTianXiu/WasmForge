// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialEditingLibrary.h"
#include "Engine/Texture.h"
#include "Editor.h"
#include "MaterialEditor.h"
#include "MaterialInstanceEditor.h"
#include "MaterialEditorUtilities.h"
#include "MaterialShared.h"
#include "MaterialGraph/MaterialGraph.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialGraph/MaterialGraphNode_Root.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialFunctionInstance.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCollectionTransform.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionStaticComponentMaskParameter.h"
#include "Materials/MaterialExpressionTransformPosition.h"
#include "Materials/MaterialExpressionDynamicParameter.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "MaterialEditor/MaterialEditorInstanceConstant.h"
#include "MaterialStatsCommon.h"
#include "EditorSupportDelegates.h"
#include "Misc/RuntimeErrors.h"
#include "SceneTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "DebugViewModeHelpers.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectIterator.h"
#include "MaterialCachedData.h"
#include "GraphEditorSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialExpressionComment.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Misc/App.h"
#include "Misc/FeedbackContext.h"
#include "RenderUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialEditingLibrary)

DEFINE_LOG_CATEGORY_STATIC(LogMaterialEditingLibrary, Log, All);

/** The name scripts use for an input named InputName: the shortened name the graph shows on the pin, or InputName when the graph shows no name. */
static FName GetInputScriptName(FName InputName)
{
	const FName ShortenedName = UMaterialGraphNode::GetShortenPinName(InputName);
	// The graph hides the name of an expression's lone "Input" pin, which would leave scripts nothing to pass but "".
	return ShortenedName.IsNone() ? InputName : ShortenedName;
}

/** The name scripts use for an input: the shortened name the graph shows on the pin, or the property name when the graph shows no name. */
static FName GetExpressionInputScriptName(UMaterialExpression* Expression, int32 InputIndex)
{
	if (UMaterialExpressionMaterialFunctionCall* FuncCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
	{
		// If a function call, don't want to compare string with type postfix
		return FuncCall->GetInputNameWithType(InputIndex, false);
	}

	return GetInputScriptName(Expression->GetInputName(InputIndex));
}

/** Util to find expression  */
static FExpressionInput* GetExpressionInputByName(UMaterialExpression* Expression, const FName InputName)
{
	check(Expression);

	// Return first input if no name specified
	if (InputName.IsNone())
	{
		return Expression->GetInput(0);
	}

	for (FExpressionInputIterator It{ Expression }; It; ++It)
	{
		if (GetExpressionInputScriptName(Expression, It.Index) == InputName)
		{
			return It.Input;
		}
	}

	// Also accept the full property name of a shortened pin (e.g. "Coordinates" for "UVs"). Checked only after every
	// script name, so it can't take a match that worked before.
	if (!Expression->IsA<UMaterialExpressionMaterialFunctionCall>())
	{
		for (FExpressionInputIterator It{ Expression }; It; ++It)
		{
			if (Expression->GetInputName(It.Index) == InputName)
			{
				return It.Input;
			}
		}
	}

	return nullptr;
}

// The name of an output that has none of its own, from the channels it masks: "R", "G", "B" or "A" for one channel, and
// "RGB" for the first three, as on a VertexColor. Empty for any other output, such as a Constant's only output.
// GetExpressionOutputIndexByName and GetExpressionOutputName both use it, so a listed name always connects.
static const TCHAR* GetMaskedOutputName(const FExpressionOutput& Output)
{
	if (!Output.Mask)
	{
		return TEXT("");
	}

	const int32 Channels = (Output.MaskR ? 1 : 0) | (Output.MaskG ? 2 : 0) | (Output.MaskB ? 4 : 0) | (Output.MaskA ? 8 : 0);
	switch (Channels)
	{
	case 1: return TEXT("R");
	case 2: return TEXT("G");
	case 4: return TEXT("B");
	case 8: return TEXT("A");
	case 1 | 2 | 4: return TEXT("RGB");
	default: return TEXT("");
	}
}

static int32 GetExpressionOutputIndexByName(UMaterialExpression* Expression, const FName OutputName)
{
	check(Expression);
	
	int32 Result = INDEX_NONE;

	// GetOutputs, not Outputs: some expressions only name their outputs there (a Dynamic Parameter copies its ParamNames in),
	// so the stored names can be empty or stale.
	const TArray<FExpressionOutput>& ExpressionOutputs = Expression->GetOutputs();

	if (ExpressionOutputs.Num() == 0)
	{
		// leave as INDEX_NONE
	}
	// Return first output if no name specified
	else if (OutputName.IsNone())
	{
		Result = 0;
	}
	else
	{
		// Make sure custom channel names get priority over mask names. If channel G has custom name R,
		// it should be picked when R is used to get the output index.
		for (int OutIdx = 0; OutIdx < ExpressionOutputs.Num() && Result == INDEX_NONE; OutIdx++)
		{
			const FExpressionOutput& Output = ExpressionOutputs[OutIdx];
			if (!Output.OutputName.IsNone() && OutputName == Output.OutputName)
			{
				Result = OutIdx;
			}
		}
		// An output with no name of its own goes by the channels it masks.
		for (int OutIdx = 0; OutIdx < ExpressionOutputs.Num() && Result == INDEX_NONE; OutIdx++)
		{
			const FExpressionOutput& Output = ExpressionOutputs[OutIdx];
			if (Output.OutputName.IsNone() && OutputName == FName(GetMaskedOutputName(Output)))
			{
				Result = OutIdx;
			}
		}
	}

	return Result;
}

namespace MaterialEditingLibraryImpl
{
	struct FMaterialExpressionLayoutInfo
	{
		static const int32 LayoutWidth = 260;

		UMaterialExpression* Connected = nullptr;
		int32 Column = 0;
		int32 Row = 0;
	};

	void LayoutMaterialExpression( UMaterialExpression* MaterialExpression, UMaterialExpression* ConnectedExpression, TMap< UMaterialExpression*, FMaterialExpressionLayoutInfo >& MaterialExpressionsToLayout, int32 Row, int32 Depth )
	{
		if ( !MaterialExpression )
		{
			return;
		}

		FMaterialExpressionLayoutInfo LayoutInfo;

		if ( MaterialExpressionsToLayout.Contains( MaterialExpression ) )
		{
			LayoutInfo = MaterialExpressionsToLayout[ MaterialExpression ];
		}

		LayoutInfo.Row = FMath::Max( LayoutInfo.Row, Row );

		if ( Depth > LayoutInfo.Column )
		{
			LayoutInfo.Connected = ConnectedExpression;
		}

		LayoutInfo.Column = FMath::Max( LayoutInfo.Column, Depth );

		MaterialExpressionsToLayout.Add( MaterialExpression ) = MoveTemp( LayoutInfo );

		for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
		{
			LayoutMaterialExpression( It->Expression, MaterialExpression, MaterialExpressionsToLayout, Row, Depth + 1 );
		}
	}

	void LayoutMaterialExpressions( UObject* MaterialOrMaterialFunction )
	{
		if ( !MaterialOrMaterialFunction )
		{
			return;
		}

		TMap< UMaterialExpression*, FMaterialExpressionLayoutInfo > MaterialExpressionsToLayout;

		if ( UMaterial* Material = Cast< UMaterial >( MaterialOrMaterialFunction ) )
		{
			for ( int32 MaterialPropertyIndex = 0; MaterialPropertyIndex < MP_MAX; ++MaterialPropertyIndex )
			{
				FExpressionInput* ExpressionInput = Material->GetExpressionInputForProperty( EMaterialProperty(MaterialPropertyIndex) );
		
				if ( ExpressionInput  )
				{
					LayoutMaterialExpression( ExpressionInput->Expression, nullptr, MaterialExpressionsToLayout, MaterialPropertyIndex, 0 );
				}
			}
		}
		else if ( UMaterialFunction* MaterialFunction = Cast< UMaterialFunction >( MaterialOrMaterialFunction ) )
		{
			TArray< FFunctionExpressionInput > Inputs;
			TArray< FFunctionExpressionOutput > Outputs;
			
			MaterialFunction->GetInputsAndOutputs( Inputs, Outputs );

			int32 InputIndex = 0;

			if ( Inputs.Num() > 0 )
			{
				for ( FFunctionExpressionInput& FunctionExpressionInput : Inputs )
				{
					LayoutMaterialExpression( FunctionExpressionInput.ExpressionInput, nullptr, MaterialExpressionsToLayout, ++InputIndex, 0 );
				}
			}
			else
			{
				for ( FFunctionExpressionOutput& FunctionExpressionOutput : Outputs )
				{
					LayoutMaterialExpression( FunctionExpressionOutput.ExpressionOutput, nullptr, MaterialExpressionsToLayout, ++InputIndex, 0 );
				}
			}
		}

		TMap< int32, TMap< int32, bool > > UsedColumnRows;

		TMap< int32, int32 > ColumnsHeights;

		for ( TMap< UMaterialExpression*, FMaterialExpressionLayoutInfo >::TIterator It = MaterialExpressionsToLayout.CreateIterator(); It; ++It )
		{
			UMaterialExpression* MaterialExpression = It->Key;
			FMaterialExpressionLayoutInfo& LayoutInfo = It->Value;

			if ( !UsedColumnRows.Contains( LayoutInfo.Column ) )
			{
				UsedColumnRows.Add( LayoutInfo.Column );
			}

			while ( UsedColumnRows[ LayoutInfo.Column ].Contains( LayoutInfo.Row ) )
			{
				++LayoutInfo.Row;
			}

			UsedColumnRows[ LayoutInfo.Column ].Add( LayoutInfo.Row ) = true;

			if ( !ColumnsHeights.Contains( LayoutInfo.Column ) )
			{
				ColumnsHeights.Add( LayoutInfo.Column ) = 0;
			}

			int32& ColumnHeight = ColumnsHeights[ LayoutInfo.Column ];

			MaterialExpression->MaterialExpressionEditorX = -FMaterialExpressionLayoutInfo::LayoutWidth * ( LayoutInfo.Column + 1 );

			int32 ConnectedHeight = LayoutInfo.Connected ? LayoutInfo.Connected->MaterialExpressionEditorY : 0;
			MaterialExpression->MaterialExpressionEditorY = FMath::Max( ColumnHeight, ConnectedHeight );

			ColumnHeight = MaterialExpression->MaterialExpressionEditorY + MaterialExpression->GetHeight() + ME_STD_HPADDING;
		}
	}

	IMaterialEditor* FindMaterialEditorForAsset(UObject* InAsset)
	{
		if (InAsset != nullptr && GEditor != nullptr)
		{
			if (IAssetEditorInstance* AssetEditorInstance = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(InAsset, false))
			{
				// Ensure this is not a UMaterialInstanceDynamic, as that doesn't use IMaterialEditor as its editor
				if (!InAsset->IsA(UMaterialInstanceDynamic::StaticClass()))
				{
					return static_cast<IMaterialEditor*>(AssetEditorInstance);
				}
			}
		}

		return nullptr;
	}

	void NotifyMaterialEditorOfChange(UMaterialInterface* InAsset)
	{
		if (!InAsset)
		{
			return;
		}

		if (IMaterialEditor* MaterialEditor = FindMaterialEditorForAsset(InAsset))
		{
			MaterialEditor->NotifyExternalMaterialChange();
		}
	}

	FMaterialInstanceEditor* FindMaterialInstanceEditorForAsset(UObject* InAsset)
	{
		if (IAssetEditorInstance* AssetEditorInstance = (InAsset != nullptr && GEditor != nullptr) ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(InAsset, false) : nullptr)
		{
			// Ensure this is not a UMaterialInstanceDynamic, as that doesn't use FMaterialInstanceEditor as its editor
			if (!InAsset->IsA(UMaterialInstanceDynamic::StaticClass()))
			{
				return static_cast<FMaterialInstanceEditor*>(AssetEditorInstance);
			}
		}

		return nullptr;
	}

	static bool DoesEditedAssetDependOn(UObject* EditedAsset, UObject* ChangedAsset)
	{
		if (!EditedAsset || !ChangedAsset)
		{
			return false;
		}

		if (UMaterialInterface* EditedMaterial = Cast<UMaterialInterface>(EditedAsset))
		{
			if (UMaterialFunctionInterface* ChangedFunction = Cast<UMaterialFunctionInterface>(ChangedAsset))
			{
				TArray<UMaterialFunctionInterface*> DependentFunctions;
				EditedMaterial->GetDependentFunctions(DependentFunctions);
				return DependentFunctions.Contains(ChangedFunction);
			}

			if (UMaterialInterface* ChangedMaterial = Cast<UMaterialInterface>(ChangedAsset))
			{
				for (UMaterialInterface* Current = EditedMaterial; Current; )
				{
					UMaterialInstance* AsInstance = Cast<UMaterialInstance>(Current);
					if (!AsInstance)
					{
						break;
					}
					if (AsInstance->Parent == ChangedMaterial)
					{
						return true;
					}
					Current = AsInstance->Parent;
				}
			}
			return false;
		}

		if (UMaterialFunctionInterface* EditedFunction = Cast<UMaterialFunctionInterface>(EditedAsset))
		{
			if (UMaterialFunctionInterface* ChangedFunction = Cast<UMaterialFunctionInterface>(ChangedAsset))
			{
				TArray<UMaterialFunctionInterface*> DependentFunctions;
				EditedFunction->GetDependentFunctions(DependentFunctions);
				return DependentFunctions.Contains(ChangedFunction);
			}
		}

		return false;
	}

	// Refreshes the editor for ChangedAsset itself (if open) plus any open editors whose edited asset depends on it.
	static void RefreshAssetEditorAndDependents(UObject* ChangedAsset)
	{
		if (!ChangedAsset || !GEditor)
		{
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!Subsystem)
		{
			return;
		}

		TArray<UObject*> AssetsToRefresh;
		AssetsToRefresh.Add(ChangedAsset);

		for (UObject* EditedAsset : Subsystem->GetAllEditedAssets())
		{
			if (!EditedAsset || EditedAsset == ChangedAsset)
			{
				continue;
			}
			if (DoesEditedAssetDependOn(EditedAsset, ChangedAsset))
			{
				AssetsToRefresh.Add(EditedAsset);
			}
		}

		for (UObject* Asset : AssetsToRefresh)
		{
			if (Asset->IsA(UMaterialInstanceConstant::StaticClass()))
			{
				if (FMaterialInstanceEditor* InstanceEditor = FindMaterialInstanceEditorForAsset(Asset))
				{
					InstanceEditor->RebuildMaterialInstanceEditor();
					InstanceEditor->Refresh();
				}
			}
			else if (IMaterialEditor* MaterialEditor = FindMaterialEditorForAsset(Asset))
			{
				MaterialEditor->RefreshGraphFromOriginal();
			}
		}
	}


	// Node sizes exist only in Slate. These constants are tuned to over-estimate slightly, since a node
	// poking out of its comment is worse than a comment with some spare room.
	constexpr int32 MinNodeWidth = 140;
	constexpr int32 NodeWidthPerCaptionChar = 8;
	constexpr int32 NodeWidthMargin = 50;
	constexpr int32 NodeHeaderHeight = 50;
	constexpr int32 NodeHeightPerPinRow = 24;
	constexpr int32 NodePreviewHeight = 100;

	FMaterialExpressionCollection* GetExpressionCollection(UObject* MaterialOrFunction)
	{
		if (UMaterial* Material = Cast<UMaterial>(MaterialOrFunction))
		{
			return &Material->GetExpressionCollection();
		}
		if (UMaterialFunction* MaterialFunction = Cast<UMaterialFunction>(MaterialOrFunction))
		{
			return &MaterialFunction->GetExpressionCollection();
		}
		return nullptr;
	}

	// Raises and returns null unless the object is a Material or a MaterialFunction.
	FMaterialExpressionCollection* RequireExpressionCollection(UObject* MaterialOrFunction)
	{
		if (!MaterialOrFunction)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("MaterialOrFunction must not be null."));
			return nullptr;
		}

		FMaterialExpressionCollection* Collection = GetExpressionCollection(MaterialOrFunction);
		if (!Collection)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is a %s, not a Material or a MaterialFunction."), *MaterialOrFunction->GetPathName(), *MaterialOrFunction->GetClass()->GetName()));
		}
		return Collection;
	}

	// Raises and returns false if this editor has no renderer. Materials then never get a material resource, so
	// their compile results would read as a clean compile. Checked explicitly rather than inferred from a missing
	// resource, which with a renderer only means PostLoad compilation is disabled.
	bool RequireRenderer(const UMaterialInterface* Material)
	{
		if (!FApp::CanEverRender())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Cannot compile material '%s': this editor has no renderer, so materials can't be compiled. Run without -nullrhi, or pass -AllowCommandletRendering to a commandlet."), *Material->GetPathName()));
			return false;
		}
		return true;
	}

	// Raises and returns false if the size is unusable.
	bool RequirePositiveSize(int32 Width, int32 Height)
	{
		if (Width <= 0 || Height <= 0)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Width and Height must be positive, got %d x %d."), Width, Height));
			return false;
		}
		return true;
	}

	// Raises and returns false if the right or bottom edge does not fit in int32. Readers such as GetNodesInComment
	// add the size to the position.
	bool RequireEdgesFit(int32 X, int32 Y, int32 Width, int32 Height)
	{
		if ((int64)X + Width > TNumericLimits<int32>::Max() || (int64)Y + Height > TNumericLimits<int32>::Max())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The comment box at (%d, %d) with size %d x %d extends past the largest 32-bit graph coordinate."), X, Y, Width, Height));
			return false;
		}
		return true;
	}

	FIntPoint EstimateNodeSize(UMaterialExpression* Expression)
	{
		if (const UMaterialExpressionComment* Comment = Cast<UMaterialExpressionComment>(Expression))
		{
			return FIntPoint(Comment->SizeX, Comment->SizeY);
		}

		TArray<FString> Captions;
		Expression->GetCaption(Captions);
		int32 LongestCaption = 0;
		for (const FString& Caption : Captions)
		{
			LongestCaption = FMath::Max(LongestCaption, Caption.Len());
		}

		const int32 PinRows = FMath::Max(Expression->CountInputs(), Expression->GetOutputs().Num());
		const int32 PreviewHeight = Expression->bCollapsed ? 0 : NodePreviewHeight;
		return FIntPoint(
			FMath::Max(MinNodeWidth, LongestCaption * NodeWidthPerCaptionChar + NodeWidthMargin),
			NodeHeaderHeight + PinRows * NodeHeightPerPinRow + PreviewHeight);
	}

	// SubgraphExpression is the composite whose subgraph the comment is placed in, or null for the root graph.
	UMaterialExpressionComment* CreateCommentBox(UObject* MaterialOrFunction, FMaterialExpressionCollection& Collection, UMaterialExpression* SubgraphExpression, const FString& Text, int32 X, int32 Y, int32 Width, int32 Height)
	{
		MaterialOrFunction->Modify();

		UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(MaterialOrFunction, NAME_None, RF_Transactional);
		Collection.AddComment(Comment);
		Comment->Material = Cast<UMaterial>(MaterialOrFunction);
		Comment->SubgraphExpression = SubgraphExpression;
		Comment->MaterialExpressionEditorX = X;
		Comment->MaterialExpressionEditorY = Y;
		Comment->SizeX = Width;
		Comment->SizeY = Height;
		Comment->Text = Text;
		Comment->CommentColor = GetDefault<UGraphEditorSettings>()->DefaultCommentNodeTitleColor;
		Comment->UpdateMaterialExpressionGuid(true, true);

		MaterialOrFunction->MarkPackageDirty();
		return Comment;
	}

	// Raises and returns null if the comment is null, is not owned by a Material or MaterialFunction, or has been
	// removed from it (a Python handle to a removed comment still points at the same object).
	FMaterialExpressionCollection* RequireCommentOwnerCollection(const UMaterialExpressionComment* CommentBox)
	{
		if (!CommentBox)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("CommentBox must not be null."));
			return nullptr;
		}

		FMaterialExpressionCollection* Collection = IsValid(CommentBox) ? GetExpressionCollection(CommentBox->GetOuter()) : nullptr;
		if (!Collection)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Comment '%s' is not owned by a Material or a MaterialFunction."), *CommentBox->GetPathName()));
			return nullptr;
		}

		// A comment made through CreateMaterialExpression is stored with the other expressions.
		const bool bInCollection = Collection->EditorComments.ContainsByPredicate([CommentBox](const UMaterialExpressionComment* Item) { return Item == CommentBox; })
			|| Collection->Expressions.ContainsByPredicate([CommentBox](const UMaterialExpression* Item) { return Item == CommentBox; });
		if (!bInCollection)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Comment '%s' has been removed from its Material or MaterialFunction."), *CommentBox->GetPathName()));
			return nullptr;
		}
		return Collection;
	}

	// Raises and returns false if the function is null or is an instance whose parent chain does not reach a
	// MaterialFunction, since then it has no input or output nodes to read pins from.
	bool RequireFunctionWithPins(const UMaterialFunctionInterface* Function)
	{
		if (!Function)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Function must not be null."));
			return false;
		}

		if (!Function->GetBaseFunction())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MaterialFunctionInstance '%s' has no parent function, so it has no pins."), *Function->GetPathName()));
			return false;
		}
		return true;
	}

	// Raises and returns null if the expression is null, is not owned by a Material or MaterialFunction, or has been
	// deleted from it. A Python handle to a deleted expression still points at the same object, which keeps its outer.
	// ArgumentName is the parameter name used in the error.
	FMaterialExpressionCollection* RequireExpressionInCollection(const UMaterialExpression* Expression, const TCHAR* ArgumentName)
	{
		if (!Expression)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s must not be null."), ArgumentName));
			return nullptr;
		}

		FMaterialExpressionCollection* Collection = GetExpressionCollection(Expression->GetOuter());
		if (!Collection)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not in a Material or a MaterialFunction."), *Expression->GetPathName()));
			return nullptr;
		}

		if (!IsValid(Expression) || !Collection->Expressions.ContainsByPredicate([Expression](const UMaterialExpression* Item) { return Item == Expression; }))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' has been deleted from its Material or MaterialFunction."), *Expression->GetPathName()));
			return nullptr;
		}
		return Collection;
	}

	// Raises and returns null if the material has no input for the property. Some EMaterialProperty values, such as
	// MP_MAX, are not material inputs.
	FExpressionInput* RequireMaterialPropertyInput(UMaterial* Material, EMaterialProperty Property)
	{
		FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
		if (!Input)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Material '%s' has no input for property %s."), *Material->GetPathName(), *StaticEnum<EMaterialProperty>()->GetNameStringByValue(Property)));
		}
		return Input;
	}

	// Numbers Name, as the editor does, if another declaration in the same asset already has it.
	void SetNamedRerouteNameAndColor(UMaterialExpressionNamedRerouteDeclaration* Declaration, FName Name, const FLinearColor& NodeColor)
	{
		// SetEditableName finds the other declarations through the Material or Function back-pointer, and
		// CreateMaterialExpressionEx leaves Function null. The Material Editor links a function's expressions back to it
		// the same way when it saves the function.
		if (UMaterialFunction* MaterialFunction = Cast<UMaterialFunction>(Declaration->GetOuter()))
		{
			Declaration->Function = MaterialFunction;
		}
		Declaration->SetEditableName(Name.ToString());
		Declaration->NodeColor = NodeColor;
	}
}

void UMaterialEditingLibrary::RebuildMaterialInstanceEditors(UMaterial* BaseMaterial)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMaterialEditingLibrary::RebuildMaterialInstanceEditors)

	// A commandlet has no editor, so no instance editor is open
	if (!GEditor)
	{
		return;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();

	TSet<FMaterialInstanceEditor*> InstanceEditorsToUpdate;

	for (int32 AssetIdx = 0; AssetIdx < EditedAssets.Num(); AssetIdx++)
	{
		UObject* EditedAsset = EditedAssets[AssetIdx];

		UMaterialInstance* SourceInstance = Cast<UMaterialInstance>(EditedAsset);
		if (!SourceInstance)
		{
			// Check to see if the EditedAssets are from material instance editor
			UMaterialEditorInstanceConstant* EditorInstance = Cast<UMaterialEditorInstanceConstant>(EditedAsset);
			if (EditorInstance && EditorInstance->SourceInstance)
			{
				SourceInstance = EditorInstance->SourceInstance;
			}
		}

		if (SourceInstance != nullptr)
		{
			UMaterial* MICOriginalMaterial = SourceInstance->GetMaterial();
			if (MICOriginalMaterial == BaseMaterial)
			{
				if (FMaterialInstanceEditor* MaterialInstanceEditor = MaterialEditingLibraryImpl::FindMaterialInstanceEditorForAsset(SourceInstance))
				{
					InstanceEditorsToUpdate.Add(MaterialInstanceEditor);
				}
			}
		}
	}

	// Update the unique list of instance editors.
	for (FMaterialInstanceEditor* MaterialInstanceEditor : InstanceEditorsToUpdate)
	{
		MaterialInstanceEditor->RebuildMaterialInstanceEditor();
	}
}

void UMaterialEditingLibrary::RefreshMaterialEditor(UMaterial* Material)
{
	MaterialEditingLibraryImpl::RefreshAssetEditorAndDependents(Material);
}

void UMaterialEditingLibrary::RefreshMaterialFunctionEditor(UMaterialFunction* MaterialFunction)
{
	MaterialEditingLibraryImpl::RefreshAssetEditorAndDependents(MaterialFunction);
}

void UMaterialEditingLibrary::RefreshMaterialInstanceEditor(UMaterialInstanceConstant* Instance)
{
	MaterialEditingLibraryImpl::RefreshAssetEditorAndDependents(Instance);
}

void UMaterialEditingLibrary::RebuildMaterialInstanceEditors(UMaterialFunction* BaseFunction)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMaterialEditingLibrary::RebuildMaterialInstanceEditors)

	// A commandlet has no editor, so no instance editor is open
	if (!GEditor)
	{
		return;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();

	TSet<FMaterialInstanceEditor*> InstanceEditorsToUpdate;

	for (int32 AssetIdx = 0; AssetIdx < EditedAssets.Num(); AssetIdx++)
	{
		UObject* EditedAsset = EditedAssets[AssetIdx];

		UMaterialFunctionInstance* FunctionInstance = Cast<UMaterialFunctionInstance>(EditedAsset);	
		UMaterialInstance* SourceInstance = Cast<UMaterialInstance>(EditedAsset);
	
		if (FunctionInstance)
		{
			// Update function instances that are children of this material function	
			if (BaseFunction && BaseFunction == FunctionInstance->GetBaseFunction())
			{
				if (FMaterialInstanceEditor* MaterialInstanceEditor = MaterialEditingLibraryImpl::FindMaterialInstanceEditorForAsset(EditedAsset))
				{
					InstanceEditorsToUpdate.Add(MaterialInstanceEditor);
				}
			}
		}
		else
		{
			if (!SourceInstance)
			{
				// Check to see if the EditedAssets are from material instance editor
				UMaterialEditorInstanceConstant* EditorInstance = Cast<UMaterialEditorInstanceConstant>(EditedAsset);
				if (EditorInstance && EditorInstance->SourceInstance)
				{
					SourceInstance = EditorInstance->SourceInstance;
				}
			}

			// Ensure the material instance is valid and not a UMaterialInstanceDynamic, as that doesn't use FMaterialInstanceEditor as its editor
			if (SourceInstance != nullptr && !SourceInstance->IsA(UMaterialInstanceDynamic::StaticClass()))
			{
				TArray<UMaterialFunctionInterface*> DependentFunctions;
				SourceInstance->GetDependentFunctions(DependentFunctions);

				if (BaseFunction && (DependentFunctions.Contains(BaseFunction) || DependentFunctions.Contains(BaseFunction->ParentFunction)))
				{
					if (FMaterialInstanceEditor* MaterialInstanceEditor = MaterialEditingLibraryImpl::FindMaterialInstanceEditorForAsset(EditedAsset))
					{
						InstanceEditorsToUpdate.Add(MaterialInstanceEditor);
					}
				}
			}
		}
	}

	// Update the unique list of instance editors.
	for (FMaterialInstanceEditor* MaterialInstanceEditor : InstanceEditorsToUpdate)
	{
		MaterialInstanceEditor->RebuildMaterialInstanceEditor();
	}
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetMaterialFunctionExpressions(const UMaterialFunction* MaterialFunction)
{
	if (MaterialFunction)
	{
		return TArray<UMaterialExpression*>(MaterialFunction->GetExpressions());
	}

	return {};
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetMaterialExpressions(const UMaterial* Material)
{
	if (Material)
	{
		return TArray<UMaterialExpression*>(Material->GetExpressions());
	}

	return {};
}

int32 UMaterialEditingLibrary::GetNumMaterialExpressions(const UMaterial* Material)
{
	int32 Result = 0;
	if (Material)
	{
		Result = Material->GetExpressions().Num();
	}
	return Result;
}

void UMaterialEditingLibrary::DeleteAllMaterialExpressions(UMaterial* Material)
{
	if (Material)
	{
		// Iterate a copy: each delete removes the expression from the material's array.
		const TArray<TObjectPtr<UMaterialExpression>> Expressions(Material->GetExpressions());
		for (UMaterialExpression* Expression : Expressions)
		{
			DeleteMaterialExpression(Material, Expression);
		}
	}
}

/** Util to iterate over list of expressions, and break any links to specified expression */
static void BreakLinksToExpression(TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions, UMaterialExpression* Expression)
{
	// Need to find any other expressions which are connected to this one, and break link
	for (UMaterialExpression* TestExp : Expressions)
	{
		// Don't check myself, though that shouldn't really matter...
		if (TestExp != Expression)
		{
			for (FExpressionInputIterator It{ TestExp }; It; ++It)
			{
				if (It->Expression == Expression)
				{
					It->Expression = nullptr;
				}
			}
		}
	}
}

void UMaterialEditingLibrary::DeleteMaterialExpression(UMaterial* Material, UMaterialExpression* Expression)
{
	if (Material && Expression && Expression->GetOuter() == Material)
	{
		// Break any links to this expression
		BreakLinksToExpression(Material->GetExpressions(), Expression);

		// Check material parameter inputs, to make sure expression is not connected to it
		for (int32 InputIndex = 0; InputIndex < MP_MAX; InputIndex++)
		{
			FExpressionInput* Input = Material->GetExpressionInputForProperty((EMaterialProperty)InputIndex);
			if (Input && Input->Expression == Expression)
			{
				Input->Expression = nullptr;
			}
		}

		Material->RemoveExpressionParameter(Expression);

		Material->GetExpressionCollection().RemoveExpression(Expression);

		Expression->MarkAsGarbage();

		Material->MarkPackageDirty();

		MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);
	}
}

void UMaterialEditingLibrary::DeleteUnusedExpressions(UMaterial* Material)
{
	if (!ensureAsRuntimeWarning(Material != nullptr))
	{
		return;
	}
	TArray<UMaterialExpression*> Unused;
	UMaterialGraph::GetUnusedMaterialExpressions(Material, Unused);
	for (UMaterialExpression* Expression : Unused)
	{
		DeleteMaterialExpression(Material, Expression);
	}
}


UMaterialExpression* UMaterialEditingLibrary::CreateMaterialExpression(UMaterial* Material, TSubclassOf<UMaterialExpression> ExpressionClass, int32 NodePosX, int32 NodePosY)
{
	return CreateMaterialExpressionEx(Material, nullptr, ExpressionClass, nullptr, NodePosX, NodePosY);
}

UMaterialExpression* UMaterialEditingLibrary::DuplicateMaterialExpression(UMaterial* Material, UMaterialFunction* MaterialFunction, UMaterialExpression* Expression)
{
	UMaterialExpression* NewExpression = nullptr;
	if (Material || MaterialFunction)
	{
		UObject* ExpressionOuter = Material;
		if (MaterialFunction)
		{
			ExpressionOuter = MaterialFunction;
		}

		NewExpression = DuplicateObject(Expression, ExpressionOuter);

		if (Material)
		{
			Material->GetExpressionCollection().AddExpression(NewExpression);
			NewExpression->Material = Material;
		}

		if (MaterialFunction && !Material)
		{
			MaterialFunction->GetExpressionCollection().AddExpression(NewExpression);
		}

		// Create a GUID for the node
		NewExpression->UpdateMaterialExpressionGuid(true, true);

		if (Material)
		{
			Material->AddExpressionParameter(NewExpression, Material->EditorParameters);
		}

		NewExpression->MarkPackageDirty();
	}
	return NewExpression;
}

UMaterialExpression* UMaterialEditingLibrary::CreateMaterialExpressionInFunction(UMaterialFunction* MaterialFunction, TSubclassOf<UMaterialExpression> ExpressionClass, int32 NodePosX, int32 NodePosY)
{
	return CreateMaterialExpressionEx(nullptr, MaterialFunction, ExpressionClass, nullptr, NodePosX, NodePosY);
}


UMaterialExpression* UMaterialEditingLibrary::CreateMaterialExpressionEx(UMaterial* Material, UMaterialFunction* MaterialFunction, TSubclassOf<UMaterialExpression> ExpressionClass,
	UObject* SelectedAsset, int32 NodePosX, int32 NodePosY, bool bAllowMarkingPackageDirty)
{
	UMaterialExpression* NewExpression = nullptr;
	if (Material || MaterialFunction)
	{
		UObject* ExpressionOuter = Material;
		if (MaterialFunction)
		{
			ExpressionOuter = MaterialFunction;
		}

		NewExpression = NewObject<UMaterialExpression>(ExpressionOuter, ExpressionClass.Get(), NAME_None, RF_Transactional);

		if (Material)
		{
			Material->GetExpressionCollection().AddExpression(NewExpression);
			NewExpression->Material = Material;
		}

		if (MaterialFunction && !Material)
		{
			MaterialFunction->GetExpressionCollection().AddExpression(NewExpression);
		}

		NewExpression->MaterialExpressionEditorX = NodePosX;
		NewExpression->MaterialExpressionEditorY = NodePosY;

		// Create a GUID for the node
		NewExpression->UpdateMaterialExpressionGuid(true, bAllowMarkingPackageDirty);

		if (SelectedAsset)
		{
			// If the user is adding a texture, automatically assign the currently selected texture to it.
			UMaterialExpressionTextureBase* METextureBase = Cast<UMaterialExpressionTextureBase>(NewExpression);
			if (METextureBase)
			{
				if (UTexture* SelectedTexture = Cast<UTexture>(SelectedAsset))
				{
					METextureBase->Texture = SelectedTexture;
				}
				METextureBase->AutoSetSampleType();
			}

			UMaterialExpressionMaterialFunctionCall* MEMaterialFunction = Cast<UMaterialExpressionMaterialFunctionCall>(NewExpression);
			if (MEMaterialFunction)
			{
				MEMaterialFunction->SetMaterialFunction(Cast<UMaterialFunction>(SelectedAsset));
			}

			UMaterialExpressionCollectionParameter* MECollectionParameter = Cast<UMaterialExpressionCollectionParameter>(NewExpression);
			if (MECollectionParameter)
			{
				MECollectionParameter->Collection = Cast<UMaterialParameterCollection>(SelectedAsset);
			}

			UMaterialExpressionCollectionTransform* MECollectionTransform = Cast<UMaterialExpressionCollectionTransform>(NewExpression);
			if (MECollectionTransform)
			{
				MECollectionTransform->Collection = Cast<UMaterialParameterCollection>(SelectedAsset);
			}
		}

		UMaterialExpressionFunctionInput* FunctionInput = Cast<UMaterialExpressionFunctionInput>(NewExpression);
		if (FunctionInput)
		{
			FunctionInput->ConditionallyGenerateId(true);
			FunctionInput->ValidateName();
		}

		UMaterialExpressionFunctionOutput* FunctionOutput = Cast<UMaterialExpressionFunctionOutput>(NewExpression);
		if (FunctionOutput)
		{
			FunctionOutput->ConditionallyGenerateId(true);
			FunctionOutput->ValidateName();
		}

		NewExpression->UpdateParameterGuid(true, bAllowMarkingPackageDirty);

		if (NewExpression->HasAParameterName())
		{
			NewExpression->ValidateParameterName(false);
		}

		UMaterialExpressionComponentMask* ComponentMaskExpression = Cast<UMaterialExpressionComponentMask>(NewExpression);
		// Setup defaults for the most likely use case
		// Can't change default properties as that will affect existing content
		if (ComponentMaskExpression)
		{
			ComponentMaskExpression->R = true;
			ComponentMaskExpression->G = true;
		}

		UMaterialExpressionStaticComponentMaskParameter* StaticComponentMaskExpression = Cast<UMaterialExpressionStaticComponentMaskParameter>(NewExpression);
		// Setup defaults for the most likely use case
		// Can't change default properties as that will affect existing content
		if (StaticComponentMaskExpression)
		{
			StaticComponentMaskExpression->DefaultR = true;
		}

		// Setup defaults for the most likely use case
		// Can't change default properties as that will affect existing content
		UMaterialExpressionTransformPosition* PositionTransform = Cast<UMaterialExpressionTransformPosition>(NewExpression);
		if (PositionTransform)
		{
			PositionTransform->TransformSourceType = TRANSFORMPOSSOURCE_Local;
			PositionTransform->TransformType = TRANSFORMPOSSOURCE_World;
		}

		// Make sure the dynamic parameters are named based on existing ones
		UMaterialExpressionDynamicParameter* DynamicExpression = Cast<UMaterialExpressionDynamicParameter>(NewExpression);
		if (DynamicExpression)
		{
			DynamicExpression->UpdateDynamicParameterProperties();
		}

		if (Material)
		{
			Material->AddExpressionParameter(NewExpression, Material->EditorParameters);
		}

		if (bAllowMarkingPackageDirty)
		{
			NewExpression->MarkPackageDirty();
		}

		MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);
	}
	return NewExpression;
}

bool UMaterialEditingLibrary::SetMaterialUsage(UMaterial* Material, EMaterialUsage Usage, bool& bNeedsRecompile)
{
	bool bResult = false;
	bNeedsRecompile = false;
	if (Material)
	{
		bResult = Material->SetMaterialUsage(Usage);
	}
	return bResult;
}

bool UMaterialEditingLibrary::HasMaterialUsage(UMaterialInterface* Material, EMaterialUsage Usage)
{
	return Material ? Material->GetUsageByFlag(Usage) : false;
}

void UMaterialEditingLibrary::SetBaseMaterialUsage(UMaterial* Material, EMaterialUsage Usage, bool bValue)
{
	if (Material == nullptr)
	{
		return;
	}

	if (bValue == Material->GetUsageByFlag(Usage))
	{
		return;
	}

	Material->SetUsageByFlag(Usage, bValue);
	RecompileMaterialInternal( { Material }, nullptr);

	FEditorSupportDelegates::MaterialUsageFlagsChanged.Broadcast(Material, Usage);
}

bool UMaterialEditingLibrary::HasMaterialUsageOverride(UMaterialInstanceConstant* MaterialInstance, EMaterialUsage Usage)
{
	return MaterialInstance ? (MaterialInstance->BasePropertyOverrides.bOverride_UsageFlags & (1u << Usage)) != 0 : false;
}

void UMaterialEditingLibrary::SetMaterialUsageOverride(UMaterialInstanceConstant* MaterialInstance, EMaterialUsage Usage, bool bOverride, bool bValue)
{
	if (MaterialInstance == nullptr)
	{
		return;
	}
		
	FMaterialInstanceBasePropertyOverrides BasePropertyOverrides = MaterialInstance->BasePropertyOverrides;
		
	if (bOverride)
	{
		BasePropertyOverrides.bOverride_UsageFlags |= 1u << Usage;
	}
	else
	{
		BasePropertyOverrides.bOverride_UsageFlags &= ~(1u << Usage);

		// Get value from parent.		
		if (UMaterialInterface* Parent = MaterialInstance->Parent)
		{
			bValue = Parent->GetUsageByFlag(Usage);
		}
	}

	if (bValue)
	{
		BasePropertyOverrides.UsageFlags |= 1u << Usage;
	}
	else
	{
		BasePropertyOverrides.UsageFlags &= ~(1u << Usage);
	}

	if (BasePropertyOverrides.bOverride_UsageFlags == MaterialInstance->BasePropertyOverrides.bOverride_UsageFlags &&
		BasePropertyOverrides.UsageFlags == MaterialInstance->BasePropertyOverrides.UsageFlags)
	{
		return;
	}
		
	{
		FMaterialInstanceParameterUpdateContext UpdateContext(MaterialInstance);
		UpdateContext.SetBasePropertyOverrides(BasePropertyOverrides);
	}
			
	MaterialInstance->MarkPackageDirty();
		
	if (UMaterial* Material = MaterialInstance->GetMaterial())
	{
		RebuildMaterialInstanceEditors(Material);
	}
}

bool UMaterialEditingLibrary::ConnectMaterialProperty(UMaterialExpression* FromExpression, FString FromOutputName, EMaterialProperty Property)
{
	bool bResult = false;
	if (FromExpression)
	{
		// Get material that owns this expression
		UMaterial* Material = Cast<UMaterial>(FromExpression->GetOuter());
		if (Material)
		{
			FExpressionInput* Input = MaterialEditingLibraryImpl::RequireMaterialPropertyInput(Material, Property);
			int32 FromIndex = GetExpressionOutputIndexByName(FromExpression, *FromOutputName);
			if (Input && FromIndex != INDEX_NONE)
			{
				Input->Connect(FromIndex, FromExpression);
				bResult = true;

				MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);
			}
		}
	}
	return bResult;
}

bool UMaterialEditingLibrary::ConnectMaterialExpressions(UMaterialExpression* FromExpression, FString FromOutputName, UMaterialExpression* ToExpression, FString ToInputName)
{
	bool bResult = false;
	if (FromExpression && ToExpression)
	{
		FExpressionInput* Input = GetExpressionInputByName(ToExpression, *ToInputName);
		int32 FromIndex = GetExpressionOutputIndexByName(FromExpression, *FromOutputName);
		if (Input && FromIndex != INDEX_NONE)
		{
			Input->Connect(FromIndex, FromExpression);
			bResult = true;
			MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Cast<UMaterial>(FromExpression->GetOuter()));
		}
	}
	return bResult;
}

bool UMaterialEditingLibrary::DisconnectMaterialExpressions(UMaterialExpression* ToExpression, FString ToInputName)
{
	if (!ToExpression)
	{
		return false;
	}
	FExpressionInput* Input = GetExpressionInputByName(ToExpression, *ToInputName);
	if (!Input || !Input->IsConnected())
	{
		return false;
	}
	Input->Expression = nullptr;
	Input->OutputIndex = 0;

	MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Cast<UMaterial>(ToExpression->GetOuter()));

	return true;
}

bool UMaterialEditingLibrary::DisconnectMaterialProperty(UMaterial* Material, EMaterialProperty Property)
{
	if (!Material)
	{
		return false;
	}
	FExpressionInput* Input = MaterialEditingLibraryImpl::RequireMaterialPropertyInput(Material, Property);
	if (!Input || !Input->IsConnected())
	{
		return false;
	}
	Input->Expression = nullptr;
	Input->OutputIndex = 0;

	MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);

	return true;
}


void UMaterialEditingLibrary::RecompileMaterialInternal(const TArray<UMaterial*>& Materials, const FOnItemComplete* OnItemComplete)
{
	// 1. Update all children Material Instances via the update context
	{
		FMaterialUpdateContext UpdateContext;

		for (UMaterial* Material : Materials)
		{
			// A class default material has no render proxy, so PostEditChange would dereference a null one
			if (ensureAsRuntimeWarning(Material != nullptr) && !Material->HasAnyFlags(RF_ClassDefaultObject))
			{
				UpdateContext.AddMaterial(Material);

				// Propagate the change to this material
				Material->PreEditChange(nullptr);
				Material->PostEditChange();

				Material->MarkPackageDirty();

				// Force particle components to update their view relevance.
				FEditorSupportDelegates::OnFXSystemRefreshNeeded.Broadcast();

				// Update parameter names on any child material instances
				for (TObjectIterator<UMaterialInstance> It(/*AdditionalExclusionFlags = */RF_ClassDefaultObject, /*InInternalExclusionFlags = */EInternalObjectFlags::Garbage); It; ++It)
				{
					if (It->Parent == Material)
					{
						It->UpdateParameterNames();
					}
				}

				if (OnItemComplete)
				{
					OnItemComplete->Execute();
				}
			}
		}
	}

	// 2. Once the MIs are updated, update the opened MI Editors.
	for (UMaterial* Material : Materials)
	{
		if (Material)
		{
			UMaterialEditingLibrary::RebuildMaterialInstanceEditors(Material);
		}
	}
}

TArray<FString> UMaterialEditingLibrary::RecompileMaterial(UMaterial* Material)
{
	if (!ensureAsRuntimeWarning(Material != nullptr))
	{
		return { TEXT("Cannot compile a null material.") };
	}

	if (Material->HasAnyFlags(RF_ClassDefaultObject))
	{
		return { FString::Printf(TEXT("Cannot compile '%s': it is a class default object, not a material asset."), *Material->GetPathName()) };
	}

	// Graph edits reach the material and its instances (PostEditChange, instance parameter names) with or without a
	// renderer; only the compile results below need one.
	RecompileMaterialInternal( { Material }, nullptr);

	// Notify any open Material Editor so it refreshes its graph view
	MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);

	if (!MaterialEditingLibraryImpl::RequireRenderer(Material))
	{
		return {};
	}

	// Update the world's viewports
	FEditorDelegates::RefreshEditor.Broadcast();
	FEditorSupportDelegates::RedrawAllViewports.Broadcast();

	// Update streaming data
	FMaterialEditorUtilities::BuildTextureStreamingData(Material);

	if (FMaterialResource* Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform))
	{
		// PostEditChange translates synchronously but submits no shader jobs, so errors raised by the shader
		// compiler rather than the translator (e.g. invalid Custom node HLSL) are not on the resource yet.
		if (!Resource->IsGameThreadShaderMapComplete())
		{
			Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::High);
		}
		Resource->FinishCompilation();

		return Resource->GetCompileErrors();
	}

	return {};
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetMaterialErrorExpressions(UMaterial* Material)
{
	if (Material && !MaterialEditingLibraryImpl::RequireRenderer(Material))
	{
		return {};
	}

	// Read the same resource RecompileMaterial reports errors from, so the returned expressions
	// stay index-aligned with that call's error array.
	if (const FMaterialResource* Resource = Material ? Material->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr)
	{
		return Resource->GetErrorExpressions();
	}

	return {};
}

void UMaterialEditingLibrary::RecompileMaterials(TArray<UMaterial*>& Materials, const FOnItemComplete& OnItemComplete)
{
	if (Materials.Num() == 0)
	{
		return;
	}

	RecompileMaterialInternal(Materials, &OnItemComplete);

	// Update the world's viewports
	FEditorDelegates::RefreshEditor.Broadcast();
	FEditorSupportDelegates::RedrawAllViewports.Broadcast();

	// Update streaming data
	for (UMaterial* Material : Materials)
	{
		if (Material != nullptr)
		{
			FMaterialEditorUtilities::BuildTextureStreamingData(Material);
		}
	}
}

void UMaterialEditingLibrary::LayoutMaterialExpressions(UMaterial* Material)
{
	MaterialEditingLibraryImpl::LayoutMaterialExpressions( Material );
	MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Material);
}

float UMaterialEditingLibrary::GetMaterialDefaultScalarParameterValue(UMaterial* Material, FName ParameterName)
{
	float Result = 0.f;
	if (Material)
	{
		Material->GetScalarParameterDefaultValue(ParameterName, Result);
	}
	return Result;
}

UTexture* UMaterialEditingLibrary::GetMaterialDefaultTextureParameterValue(UMaterial* Material, FName ParameterName)
{
	UTexture* Result = nullptr;
	if (Material)
	{
		Material->GetTextureParameterDefaultValue(ParameterName, Result);
	}
	return Result;
}

FLinearColor UMaterialEditingLibrary::GetMaterialDefaultVectorParameterValue(UMaterial* Material, FName ParameterName)
{
	FLinearColor Result = FLinearColor::Black;
	if (Material)
	{
		Material->GetVectorParameterDefaultValue(ParameterName, Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::GetMaterialDefaultStaticSwitchParameterValue(UMaterial* Material, FName ParameterName)
{
	bool bResult = false;
	if (Material)
	{
		FGuid OutGuid;
		Material->GetStaticSwitchParameterDefaultValue(ParameterName, bResult, OutGuid);
	}
	return bResult;
}

TSet<UObject*> UMaterialEditingLibrary::GetMaterialSelectedNodes(UMaterial* Material)
{
	if (IMaterialEditor* MaterialEditor = MaterialEditingLibraryImpl::FindMaterialEditorForAsset(Material))
	{
		TSet<UObject*> SelectedMaterialObjects;
		for (const FFieldVariant SelectedNode : MaterialEditor->GetSelectedNodes())
		{
			check(SelectedNode.IsUObject());
			SelectedMaterialObjects.Add(SelectedNode.ToUObject());
		}
		return SelectedMaterialObjects;
	}

	return TSet<UObject*>();
}

UMaterialExpression* UMaterialEditingLibrary::GetMaterialPropertyInputNode(UMaterial* Material, EMaterialProperty Property)
{
	if (Material)
	{
		if (const FExpressionInput* ExpressionInput = MaterialEditingLibraryImpl::RequireMaterialPropertyInput(Material, Property))
		{
			return ExpressionInput->Expression;
		}
	}

	return nullptr;
}

static FString GetExpressionOutputName(const FExpressionOutput& Output)
{
	return Output.OutputName.IsNone() ? FString(GetMaskedOutputName(Output)) : Output.OutputName.ToString();
}

FString UMaterialEditingLibrary::GetMaterialPropertyInputNodeOutputName(UMaterial* Material, EMaterialProperty Property)
{
	if (Material)
	{
		const FExpressionInput* ExpressionInput = MaterialEditingLibraryImpl::RequireMaterialPropertyInput(Material, Property);
		if (ExpressionInput && ExpressionInput->Expression)
		{
			const TArray<FExpressionOutput>& SourceOutputs = ExpressionInput->Expression->GetOutputs();
			if (SourceOutputs.IsValidIndex(ExpressionInput->OutputIndex))
			{
				return GetExpressionOutputName(SourceOutputs[ExpressionInput->OutputIndex]);
			}
		}
	}
	return FString();
}

TArray<FString> UMaterialEditingLibrary::GetMaterialExpressionInputNames(UMaterialExpression* MaterialExpression)
{
	TArray<FString> InputNames;

	for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
	{
		InputNames.Add(GetExpressionInputScriptName(MaterialExpression, It.Index).ToString());
	}

	return InputNames;
}

TArray<int32> UMaterialEditingLibrary::GetMaterialExpressionInputTypes(UMaterialExpression* MaterialExpression)
{
	TArray<int32> InputTypes;

	for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
	{
		UMaterialExpression* Expression = It->Expression;
		if (Expression != nullptr)
		{
			InputTypes.Add(Expression->GetOutputValueType(It->OutputIndex));
		}
		else
		{
			InputTypes.Add(MaterialExpression->GetInputValueType(It.Index));
		}
	}
	return InputTypes;
}

TArray<FString> UMaterialEditingLibrary::GetMaterialExpressionOutputNames(UMaterialExpression* MaterialExpression)
{
	TArray<FString> OutputNames;

	if (MaterialExpression)
	{
		for (const FExpressionOutput& Output : MaterialExpression->GetOutputs())
		{
			OutputNames.Add(GetExpressionOutputName(Output));
		}
	}

	return OutputNames;
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetInputsForMaterialExpression(UMaterial* Material, UMaterialExpression* MaterialExpression)
{
	TArray<UMaterialExpression*> MaterialExpressions;
	if (Material)
	{
		for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
		{
			MaterialExpressions.Add(It->Expression);
		}
	}

	return MaterialExpressions;
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetInputsForMaterialFunctionExpression(UMaterialFunction* MaterialFunction, UMaterialExpression* MaterialExpression)
{
	TArray<UMaterialExpression*> MaterialExpressions;
	if (MaterialFunction)
	{
		for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
		{
			MaterialExpressions.Add(It->Expression);
		}
	}

	return MaterialExpressions;
}

bool UMaterialEditingLibrary::GetInputNodeOutputNameForMaterialExpression(UMaterialExpression* MaterialExpression, UMaterialExpression* InputNode, FString& OutputName)
{
	OutputName = TEXT("");
	for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
	{
		if (It->Expression == InputNode)
		{
			const TArray<FExpressionOutput>& SourceOutputs = InputNode->GetOutputs();
			if (SourceOutputs.IsValidIndex(It->OutputIndex))
			{
				OutputName = GetExpressionOutputName(SourceOutputs[It->OutputIndex]);
				return true;
			}
		}
	}
	return false;
}

TArray<FString> UMaterialEditingLibrary::GetInputNodeOutputNamesForMaterialExpression(UMaterialExpression* MaterialExpression)
{
	TArray<FString> OutputNames;

	// Same walk as GetMaterialExpressionInputNames and GetInputsForMaterialExpression, so the result is index-aligned with theirs.
	for (FExpressionInputIterator It{ MaterialExpression }; It; ++It)
	{
		FString& OutputName = OutputNames.AddDefaulted_GetRef();
		if (UMaterialExpression* Source = It->Expression)
		{
			const TArray<FExpressionOutput>& SourceOutputs = Source->GetOutputs();
			if (SourceOutputs.IsValidIndex(It->OutputIndex))
			{
				OutputName = GetExpressionOutputName(SourceOutputs[It->OutputIndex]);
			}
		}
	}

	return OutputNames;
}

void UMaterialEditingLibrary::GetMaterialExpressionNodePosition(UMaterialExpression* MaterialExpression, int32& NodePosX, int32& NodePosY)
{
	if (MaterialExpression)
	{
		NodePosX = MaterialExpression->MaterialExpressionEditorX;
		NodePosY = MaterialExpression->MaterialExpressionEditorY;
	}
}

void UMaterialEditingLibrary::GetMaterialRootNodePosition(UMaterial* Material, int32& OutX, int32& OutY)
{
	OutX = 0;
	OutY = 0;

	if (!Material)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Material must not be null."));
		return;
	}

	OutX = Material->EditorX;
	OutY = Material->EditorY;
}

void UMaterialEditingLibrary::SetMaterialRootNodePosition(UMaterial* Material, int32 X, int32 Y)
{
	if (!Material)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Material must not be null."));
		return;
	}

	Material->Modify();
	Material->EditorX = X;
	Material->EditorY = Y;
	Material->MarkPackageDirty();

	// An open Material Editor draws the root node of its working copy and writes that node's position back to the
	// asset on Apply, so the working copy has to move as well.
	if (IMaterialEditor* MaterialEditor = MaterialEditingLibraryImpl::FindMaterialEditorForAsset(Material))
	{
		UMaterial* WorkingMaterial = Cast<UMaterial>(MaterialEditor->GetMaterialInterface());
		if (WorkingMaterial && WorkingMaterial != Material)
		{
			WorkingMaterial->Modify();
			WorkingMaterial->EditorX = X;
			WorkingMaterial->EditorY = Y;

			UMaterialGraph* WorkingGraph = WorkingMaterial->MaterialGraph;
			if (WorkingGraph && WorkingGraph->RootNode)
			{
				WorkingGraph->RootNode->Modify();
				WorkingGraph->RootNode->NodePosX = X;
				WorkingGraph->RootNode->NodePosY = Y;
				WorkingGraph->NotifyGraphChanged();
			}
		}
	}
}

TArray<UTexture*> UMaterialEditingLibrary::GetUsedTextures(UMaterial* Material)
{
	return UMaterialEditingLibrary::GetMaterialUsedTextures(Material);
}

TArray<UTexture*> UMaterialEditingLibrary::GetMaterialUsedTextures(UMaterialInterface* MaterialInterface)
{
	TArray<UTexture*> OutTextures;
	if (MaterialInterface)
	{
		MaterialInterface->GetUsedTextures(OutTextures, GetCurrentMaterialQualityLevelChecked());
	}
	return OutTextures;
}

//////////////////////////////////////////////////////////////////////////

int32 UMaterialEditingLibrary::GetNumMaterialExpressionsInFunction(const UMaterialFunction* MaterialFunction)
{
	int32 Result = 0;
	if (MaterialFunction)
	{
		Result = MaterialFunction->GetExpressions().Num();
	}
	return Result;
}

void UMaterialEditingLibrary::DeleteAllMaterialExpressionsInFunction(UMaterialFunction* MaterialFunction)
{
	if (MaterialFunction)
	{
		// Iterate a copy: each delete removes the expression from the function's array.
		const TArray<TObjectPtr<UMaterialExpression>> Expressions(MaterialFunction->GetExpressions());
		for (UMaterialExpression* Expression : Expressions)
		{
			DeleteMaterialExpressionInFunction(MaterialFunction, Expression);
		}
	}
}


void UMaterialEditingLibrary::DeleteMaterialExpressionInFunction(UMaterialFunction* MaterialFunction, UMaterialExpression* Expression)
{
	if (MaterialFunction && Expression && Expression->GetOuter() == MaterialFunction)
	{
		// Break any links to this expression
		BreakLinksToExpression(MaterialFunction->GetExpressions(), Expression);

		MaterialFunction->GetExpressionCollection().RemoveExpression(Expression);

		Expression->MarkAsGarbage();

		MaterialFunction->MarkPackageDirty();
	}
}

void UMaterialEditingLibrary::UpdateMaterialFunctionInternal(FMaterialUpdateContext& UpdateContext, UMaterialFunctionInterface* MaterialFunction, UMaterial* PreviewMaterial)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UMaterialEditingLibrary::UpdateMaterialFunction)

	// mark the function as changed
	MaterialFunction->ForceRecompileForRendering(UpdateContext, PreviewMaterial);
	MaterialFunction->MarkPackageDirty();

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UpdateAllMaterialInstances)

		// Go through all function instances in memory and recompile them if they are children
		for (TObjectIterator<UMaterialFunctionInstance> It(/*AdditionalExclusionFlags = */RF_ClassDefaultObject, /*InInternalExclusionFlags = */EInternalObjectFlags::Garbage); It; ++It)
		{
			UMaterialFunctionInstance* FunctionInstance = *It;

			TArray<UMaterialFunctionInterface*> Functions;
			FunctionInstance->GetDependentFunctions(Functions);
			if (Functions.Contains(MaterialFunction))
			{
				FunctionInstance->UpdateParameterSet();
				FunctionInstance->ForceRecompileForRendering(UpdateContext, PreviewMaterial);

				// ForceRecompileForRendering will update StateId, so need to mark the package as dirty
				FunctionInstance->MarkPackageDirty();
			}
		}
	}

	// Notify material editor for any materials that we are updating
	TSet<IMaterialEditor*> NotifiedEditors;
	for (UMaterialInterface* CurrentMaterial : UpdateContext.GetUpdatedMaterials())
	{
		if (IMaterialEditor* MaterialEditor = MaterialEditingLibraryImpl::FindMaterialEditorForAsset(CurrentMaterial))
		{
			MaterialEditor->NotifyExternalMaterialChange();
			NotifiedEditors.Add(MaterialEditor);
		}
	}

	// The update context above only collects persistent in-memory materials.  An open material editor (material or
	// material-function) edits a transient working UMaterial that isn't reached that way, so its wire-coloring
	// insights wouldn't refresh.  Notify all open material editors whose working material uses the applied function.
	if (GEditor)
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			for (UObject* EditedAsset : AssetEditorSubsystem->GetAllEditedAssets())
			{
				IAssetEditorInstance* EditorInstance = AssetEditorSubsystem->FindEditorForAsset(EditedAsset, /*bFocusIfOpen=*/false);
				if (!EditorInstance || EditorInstance->GetEditorName() != "MaterialEditor")
				{
					continue;
				}

				IMaterialEditor* MaterialEditor = static_cast<IMaterialEditor*>(EditorInstance);
				if (NotifiedEditors.Contains(MaterialEditor))
				{
					continue;
				}

				// GetMaterialInterface() returns the editor's working material (also the wrapper material for a
				// material function editor, whose expressions are the function's).
				UMaterial* WorkingMaterial = Cast<UMaterial>(MaterialEditor->GetMaterialInterface());
				if (!WorkingMaterial)
				{
					continue;
				}

				// Search for material function usage (also handles recursively referenced material functions).
				bool bUsesFunction = false;
				WorkingMaterial->IterateDependentFunctions(
					[MaterialFunction, &bUsesFunction](UMaterialFunctionInterface* InFunction)
					{
						if (InFunction == MaterialFunction)
						{
							bUsesFunction = true;
							return false;
						}
						return true;
					});

				if (bUsesFunction)
				{
					MaterialEditor->NotifyExternalMaterialChange();
					NotifiedEditors.Add(MaterialEditor);
				}
			}
		}
	}

	UMaterialFunction* BaseFunction = MaterialFunction->GetBaseFunction();
	UMaterialEditingLibrary::RebuildMaterialInstanceEditors(BaseFunction);
}

void UMaterialEditingLibrary::UpdateMaterialFunction(UMaterialFunctionInterface* MaterialFunction, UMaterial* PreviewMaterial)
{
	if (MaterialFunction == nullptr)
	{
		return;
	}
	
	{
		// Create a material update context so we can safely update materials using this function.
		FMaterialUpdateContext UpdateContext;
	
		UpdateMaterialFunctionInternal(UpdateContext, MaterialFunction, PreviewMaterial);
	}

	// Update the world's viewports	
	FEditorDelegates::RefreshEditor.Broadcast();
	FEditorSupportDelegates::RedrawAllViewports.Broadcast();
}

void UMaterialEditingLibrary::UpdateMaterialFunctions(TArray<UMaterialFunctionInterface*>& MaterialFunctions, const FOnItemComplete& OnItemComplete)
{
	if (MaterialFunctions.Num() == 0)
	{
		return;
	}

	{
		// Create a material update context so we can safely update materials using this function.
		FMaterialUpdateContext UpdateContext;

		for (UMaterialFunctionInterface* MaterialFunction : MaterialFunctions)
		{
			if (MaterialFunction != nullptr)
			{
				UpdateMaterialFunctionInternal(UpdateContext, MaterialFunction, nullptr);
				OnItemComplete.Execute();
			}
		}
	}

	// Update the world's viewports	
	FEditorDelegates::RefreshEditor.Broadcast();
	FEditorSupportDelegates::RedrawAllViewports.Broadcast();
}

void UMaterialEditingLibrary::LayoutMaterialFunctionExpressions(UMaterialFunction* MaterialFunction)
{
	MaterialEditingLibraryImpl::LayoutMaterialExpressions( MaterialFunction );
}

void UMaterialEditingLibrary::SetMaterialInstanceParent(UMaterialInstanceConstant* Instance, UMaterialInterface* NewParent)
{
	if (Instance)
	{
		FMaterialUpdateContext UpdateContext;
		Instance->SetParentEditorOnly(NewParent);
	}
}

void UMaterialEditingLibrary::ClearAllMaterialInstanceParameters(UMaterialInstanceConstant* Instance)
{
	if (Instance)
	{
		Instance->ClearParameterValuesEditorOnly();
	}
}


float UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	float Result = 0.f;
	if (Instance)
	{
		Instance->GetScalarParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, float Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


UTexture* UMaterialEditingLibrary::GetMaterialInstanceTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	UTexture* Result = nullptr;
	if (Instance)
	{
		Instance->GetTextureParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, UTexture* Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


URuntimeVirtualTexture* UMaterialEditingLibrary::GetMaterialInstanceRuntimeVirtualTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	URuntimeVirtualTexture* Result = nullptr;
	if (Instance)
	{
		Instance->GetRuntimeVirtualTextureParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceRuntimeVirtualTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, URuntimeVirtualTexture* Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetRuntimeVirtualTextureParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


USparseVolumeTexture* UMaterialEditingLibrary::GetMaterialInstanceSparseVolumeTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	USparseVolumeTexture* Result = nullptr;
	if (Instance)
	{
		Instance->GetSparseVolumeTextureParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceSparseVolumeTextureParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, USparseVolumeTexture* Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetSparseVolumeTextureParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


UToonProfile* UMaterialEditingLibrary::GetMaterialInstanceToonProfileParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	UToonProfile* Result = nullptr;
	if (Instance)
	{
		Instance->GetToonProfileParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceToonProfileParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, UToonProfile* Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetToonProfileParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


FLinearColor UMaterialEditingLibrary::GetMaterialInstanceVectorParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	FLinearColor Result = FLinearColor::Black;
	if (Instance)
	{
		Instance->GetVectorParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Result);
	}
	return Result;
}

bool UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, FLinearColor Value, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);
		UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		bResult = true;
	}
	return bResult;
}


bool UMaterialEditingLibrary::GetMaterialInstanceStaticSwitchParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	bool bResult = false;
	if (Instance)
	{
		FGuid OutGuid;
		Instance->GetStaticSwitchParameterValue(FHashedMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), bResult, OutGuid);
	}
	return bResult;
}

bool UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(UMaterialInstanceConstant* Instance, FName ParameterName, bool Value, EMaterialParameterAssociation Association, bool bUpdateMaterialInstance)
{
	bool bResult = false;
	if (Instance)
	{
		Instance->SetStaticSwitchParameterValueEditorOnly(FMaterialParameterInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE), Value);

		// The material instance editor window puts MaterialLayersParameters into our StaticParameters, if we don't do this, our settings could get wiped out on first launch of the material editor.
		// If there's ever a cleaner and more isolated way of populating MaterialLayersParameters, we should do that instead.
		UMaterialEditorInstanceConstant* MaterialEditorInstance = NewObject<UMaterialEditorInstanceConstant>(GetTransientPackage(), NAME_None, RF_Transactional);
		MaterialEditorInstance->SetSourceInstance(Instance);

		if (bUpdateMaterialInstance)
		{
			UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		}
		bResult = true;
	}
	return bResult;
}

bool UMaterialEditingLibrary::IsMaterialInstanceParameterOverridden(UMaterialInstanceConstant* Instance, FName ParameterName, EMaterialParameterAssociation Association)
{
	if (!Instance)
	{
		return false;
	}

	const FMaterialParameterInfo ParamInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE);
	FMaterialParameterMetadata OutResult;

	for (int32 TypeIndex = 0; TypeIndex < NumMaterialParameterTypes; ++TypeIndex)
	{
		const EMaterialParameterType Type = static_cast<EMaterialParameterType>(TypeIndex);
		if (Instance->GetParameterOverrideValue(Type, ParamInfo, OutResult))
		{
			return true;
		}
	}

	return false;
}

bool UMaterialEditingLibrary::SetMaterialInstanceParameterOverride(UMaterialInstanceConstant* Instance, FName ParameterName, bool bOverride, EMaterialParameterAssociation Association)
{
	if (!Instance)
	{
		return false;
	}

	const FMaterialParameterInfo ParamInfo(ParameterName, Association, Association == EMaterialParameterAssociation::LayerParameter ? 0 : INDEX_NONE);
	FMaterialParameterMetadata Meta;
	EMaterialParameterType FoundType = EMaterialParameterType::None;

	for (int32 TypeIndex = 0; TypeIndex < NumMaterialParameterTypes; ++TypeIndex)
	{
		const EMaterialParameterType Type = static_cast<EMaterialParameterType>(TypeIndex);
		if (Instance->GetParameterValue(Type, ParamInfo, Meta))
		{
			FoundType = Type;
			break;
		}
	}

	if (FoundType == EMaterialParameterType::None)
	{
		UE_LOGF(LogMaterialEditingLibrary, Warning, "SetMaterialInstanceParameterOverride: Parameter '%ls' not found in material hierarchy.", *ParameterName.ToString());
		return false;
	}

	// Already in the desired state — nothing to do.
	if (bOverride == Meta.bOverride)
	{
		return true;
	}


	if (bOverride)
	{
		// Enabling override: set the parameter on this instance using the inherited value from parent.
		switch (FoundType)
		{
		case EMaterialParameterType::Scalar:				Instance->SetScalarParameterValueEditorOnly(ParamInfo, Meta.Value.AsScalar()); break;
		case EMaterialParameterType::Vector:				Instance->SetVectorParameterValueEditorOnly(ParamInfo, Meta.Value.AsLinearColor()); break;
		case EMaterialParameterType::DoubleVector:			Instance->SetDoubleVectorParameterValueEditorOnly(ParamInfo, Meta.Value.AsVector4d()); break;
		case EMaterialParameterType::Texture:				Instance->SetTextureParameterValueEditorOnly(ParamInfo, Meta.Value.Texture); break;
		case EMaterialParameterType::TextureCollection:		Instance->SetTextureCollectionParameterValueEditorOnly(ParamInfo, Meta.Value.TextureCollection); break;
		case EMaterialParameterType::Font:					Instance->SetFontParameterValueEditorOnly(ParamInfo, Meta.Value.Font.Value, Meta.Value.Font.Page); break;
		case EMaterialParameterType::RuntimeVirtualTexture: Instance->SetRuntimeVirtualTextureParameterValueEditorOnly(ParamInfo, Meta.Value.RuntimeVirtualTexture); break;
		case EMaterialParameterType::SparseVolumeTexture:	Instance->SetSparseVolumeTextureParameterValueEditorOnly(ParamInfo, Meta.Value.SparseVolumeTexture); break;
		case EMaterialParameterType::ToonProfile:			Instance->SetToonProfileParameterValueEditorOnly(ParamInfo, Meta.Value.ToonProfile); break;
		case EMaterialParameterType::StaticSwitch:			Instance->SetStaticSwitchParameterValueEditorOnly(ParamInfo, Meta.Value.AsStaticSwitch()); break;
		case EMaterialParameterType::ParameterCollection:	Instance->SetParameterCollectionParameterValueEditorOnly(ParamInfo, Meta.Value.ParameterCollection); break;
		case EMaterialParameterType::StaticComponentMask:	Instance->SetStaticComponentMaskParameterValueEditorOnly(ParamInfo, Meta.Value.AsStaticComponentMask()); break;
		default:
			UE_LOGF(LogMaterialEditingLibrary, Warning, "SetMaterialInstanceParameterOverride: Unsupported parameter type for '%ls'.", *ParameterName.ToString());
			return false;
		}
	}
	else
	{
		bool bRemoved = false;

		// Disabling override: remove the parameter from the appropriate array.
		auto RemoveParameterByInfo = [&ParamInfo](auto& ParameterArray) -> bool
		{
			const int32 Index = ParameterArray.IndexOfByPredicate([&ParamInfo](const auto& Param)
			{
				return Param.ParameterInfo == ParamInfo;
			});

			if (Index != INDEX_NONE)
			{
				ParameterArray.RemoveAt(Index);
				return true;
			}
			return false;
		};

		auto RemoveStaticParameter = [&ParamInfo](auto& StaticParameterArray) -> bool
		{
			for (auto& Param : StaticParameterArray)
			{
				if (Param.ParameterInfo == ParamInfo)
				{
					Param.bOverride = false;
					return true;
				}
			}
			return false;
		};

		switch (FoundType)
		{
		case EMaterialParameterType::Scalar:				bRemoved = RemoveParameterByInfo(Instance->ScalarParameterValues); break;
		case EMaterialParameterType::Vector:				bRemoved = RemoveParameterByInfo(Instance->VectorParameterValues); break;
		case EMaterialParameterType::DoubleVector:			bRemoved = RemoveParameterByInfo(Instance->DoubleVectorParameterValues); break;
		case EMaterialParameterType::Texture:				bRemoved = RemoveParameterByInfo(Instance->TextureParameterValues); break;
		case EMaterialParameterType::TextureCollection:		bRemoved = RemoveParameterByInfo(Instance->TextureCollectionParameterValues); break;
		case EMaterialParameterType::ParameterCollection:	bRemoved = RemoveParameterByInfo(Instance->ParameterCollectionParameterValues); break;
		case EMaterialParameterType::Font:					bRemoved = RemoveParameterByInfo(Instance->FontParameterValues); break;
		case EMaterialParameterType::RuntimeVirtualTexture: bRemoved = RemoveParameterByInfo(Instance->RuntimeVirtualTextureParameterValues); break;
		case EMaterialParameterType::SparseVolumeTexture:	bRemoved = RemoveParameterByInfo(Instance->SparseVolumeTextureParameterValues); break;
		case EMaterialParameterType::ToonProfile:			bRemoved = RemoveParameterByInfo(Instance->ToonProfileParameterValues); break;
		case EMaterialParameterType::StaticSwitch:			bRemoved = RemoveStaticParameter(Instance->StaticParametersRuntime.StaticSwitchParameters); break;
		case EMaterialParameterType::StaticComponentMask:	bRemoved = RemoveStaticParameter(Instance->GetEditorOnlyData()->StaticParameters.StaticComponentMaskParameters); break;
		default:
			UE_LOGF(LogMaterialEditingLibrary, Warning, "SetMaterialInstanceParameterOverride: Unsupported parameter type for '%ls'.", *ParameterName.ToString());
		}

		if (!bRemoved)
		{
			return false;
		}
	}

	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	if (FMaterialInstanceEditor* MaterialInstanceEditor = MaterialEditingLibraryImpl::FindMaterialInstanceEditorForAsset(Instance))
	{
		// Rebuild the editor's parameter proxies so the UI reflects the override change.
		MaterialInstanceEditor->RebuildMaterialInstanceEditor();
	}

	return true;
}

void UMaterialEditingLibrary::UpdateMaterialInstance(UMaterialInstanceConstant* Instance)
{
	if (Instance)
	{
		Instance->MarkPackageDirty();
		Instance->PreEditChange(nullptr);
		Instance->PostEditChange();

		Instance->UpdateStaticPermutation();
		Instance->UpdateParameterNames();

		// Refresh the material instance editor to reflect parameter value changes in the property window.
		MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Instance);

		// update the world's viewports
		FEditorDelegates::RefreshEditor.Broadcast();
		FEditorSupportDelegates::RedrawAllViewports.Broadcast();
	}
}

void UMaterialEditingLibrary::GetChildInstances(UMaterialInterface* Parent, TArray< FAssetData>& ChildInstances)
{
	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> AssetList;
	TMultiMap<FName, FString> TagsAndValues;
	const FString ParentNameString = FAssetData(Parent).GetExportTextName();
	TagsAndValues.Add(GET_MEMBER_NAME_CHECKED(UMaterialInstance, Parent), ParentNameString);
	AssetRegistryModule.Get().GetAssetsByTagValues(TagsAndValues, AssetList);
	
	for (const FAssetData& MatInstRef : AssetList)
	{
		ChildInstances.Add(MatInstRef);
	}
}

void UMaterialEditingLibrary::GetMaterialsReferencingFunction(UMaterialFunction* InFunction, TArray<FAssetData>& OutMaterials)
{
	if (InFunction == nullptr)
	{
		return;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	const FAssetData FunctionAssetData = AssetRegistry.GetAssetByObjectPath(InFunction->GetPathName());
	if (!FunctionAssetData.IsValid())
	{
		return;
	}

	TArray<FName> Visited;
	TArray<FName> ToVisit;
	ToVisit.Push(FunctionAssetData.PackageName);

	while (!ToVisit.IsEmpty())
	{
		const FName FunctionPackageName = ToVisit.Pop(EAllowShrinking::No);

		TArray<FName> ReferencerPackageNames;
		AssetRegistry.GetReferencers(FunctionPackageName, ReferencerPackageNames);

		for (const FName& PackageName : ReferencerPackageNames)
		{
			if (Visited.Contains(PackageName))
			{
				continue;
			}
			Visited.Add(PackageName);

			TArray<FAssetData> AssetDatas;
			AssetRegistry.GetAssetsByPackageName(PackageName, AssetDatas, true);

			for (FAssetData const& AssetData : AssetDatas)
			{
				if (!AssetData.IsValid())
				{
					continue;
				}
				else if (AssetData.IsInstanceOf(UMaterial::StaticClass()))
				{
					OutMaterials.Add(AssetData);
				}
				else if (AssetData.IsInstanceOf(UMaterialFunction::StaticClass()))
				{
					ToVisit.Push(PackageName);
				}
			}
		}
	}
}

void UMaterialEditingLibrary::GetScalarParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames)
{
	ParameterNames.Empty();
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllScalarParameterInfo(MaterialInfo, MaterialGuids);

		for (const FMaterialParameterInfo& Info : MaterialInfo)
		{
			ParameterNames.Add(Info.Name);
		}
	}
}

void UMaterialEditingLibrary::GetVectorParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames)
{
	ParameterNames.Empty();
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllVectorParameterInfo(MaterialInfo, MaterialGuids);

		for (const FMaterialParameterInfo& Info : MaterialInfo)
		{
			ParameterNames.Add(Info.Name);
		}
	}
}

void UMaterialEditingLibrary::GetTextureParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames)
{
	ParameterNames.Empty();
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllTextureParameterInfo(MaterialInfo, MaterialGuids);

		for (const FMaterialParameterInfo& Info : MaterialInfo)
		{
			ParameterNames.Add(Info.Name);
		}
	}
}

void UMaterialEditingLibrary::GetStaticSwitchParameterNames(UMaterialInterface* Material, TArray<FName>& ParameterNames)
{
	ParameterNames.Empty();
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllStaticSwitchParameterInfo(MaterialInfo, MaterialGuids);

		for (const FMaterialParameterInfo& Info : MaterialInfo)
		{
			ParameterNames.Add(Info.Name);
		}
	}
}

static bool GetParameterSource(UMaterialInterface* Material, const TArray<FMaterialParameterInfo>& Info, const TArray<FGuid>& Guids, const FName& ParameterName, FSoftObjectPath& OutParameterSource)
{
	bool bResult = false;
	for (int32 Index = 0; Index < Info.Num(); ++Index)
	{
		if (Info[Index].Name == ParameterName)
		{
			UMaterial* BaseMaterial = Material->GetBaseMaterial();
			UMaterialExpression* Expression = BaseMaterial->FindExpressionByGUID<UMaterialExpression>(Guids[Index]);
			if (Expression)
			{
				bResult = true;
				OutParameterSource = Expression->GetAssetOwner();
			}
			break;
		}
	}
	return bResult;
}

bool UMaterialEditingLibrary::GetScalarParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource)
{
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllScalarParameterInfo(MaterialInfo, MaterialGuids);
		return GetParameterSource(Material, MaterialInfo, MaterialGuids, ParameterName, ParameterSource);
	}
	return false;
}

bool UMaterialEditingLibrary::GetVectorParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource)
{
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllVectorParameterInfo(MaterialInfo, MaterialGuids);
		return GetParameterSource(Material, MaterialInfo, MaterialGuids, ParameterName, ParameterSource);
	}
	return false;
}

bool UMaterialEditingLibrary::GetTextureParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource)
{
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllTextureParameterInfo(MaterialInfo, MaterialGuids);
		return GetParameterSource(Material, MaterialInfo, MaterialGuids, ParameterName, ParameterSource);
	}
	return false;
}

template <typename AssetType>
static bool RenameInternal(AssetType* Asset, const FName OldGroupName, const FName NewGroupName)
{
	if (!Asset)
	{
		UE_LOGF(LogMaterialEditingLibrary, Warning, "Invalid asset");
		return false;
	}

	if (Asset->HasAnyFlags(RF_ClassDefaultObject))
	{
		UE_LOGF(LogMaterialEditingLibrary, Warning, "Can't rename groups on a Class Default Object.");
		return false;
	}

	if (OldGroupName == NewGroupName)
	{
		UE_LOGF(LogMaterialEditingLibrary, Log, "Old and new group names are identical: %ls. Nothing to do.", *NewGroupName.ToString());
		return false;
	}

	int NumModified = 0;
	for (UMaterialExpression* Expression : Asset->GetExpressions())
	{
		if (!Expression)
		{
			continue;
		}

		// Use the property system to look for the `Group` parameter since many distinct parameter expressions
		// can have a `Group`.
		if (FProperty* Prop = Expression->GetClass()->FindPropertyByName(TEXT("Group")))
		{
			if (FNameProperty* NameProp = CastField<FNameProperty>(Prop))
			{
				FName* CurrentGroupName = NameProp->ContainerPtrToValuePtr<FName>(Expression);
				if (CurrentGroupName && *CurrentGroupName == OldGroupName)
				{
					*CurrentGroupName = NewGroupName;
					UE_LOGF(LogMaterialEditingLibrary, Verbose, "Moved %ls to %ls.", *Expression->GetClass()->GetName(), *NewGroupName.ToString());
					NumModified++;
				}
			}
		}
	}

	if (NumModified > 0)
	{
		UE_LOGF(LogMaterialEditingLibrary, Log, "Moved %d parameters from %ls into group %ls", NumModified, *OldGroupName.ToString(), *NewGroupName.ToString());
	}
	else
	{
		UE_LOGF(LogMaterialEditingLibrary, Log, "No parameters found with the group name: %ls", *OldGroupName.ToString());
	}

	return NumModified > 0;
}

bool UMaterialEditingLibrary::RenameMaterialParameterGroup(UMaterial* Material, const FName OldGroupName, const FName NewGroupName)
{
	if (RenameInternal(Material, OldGroupName, NewGroupName))
	{
		UMaterialEditingLibrary::RecompileMaterial(Material);
		return true;
	}

	return false;
}

bool UMaterialEditingLibrary::RenameMaterialFunctionParameterGroup(UMaterialFunctionInterface* MaterialFunction, const FName OldGroupName, const FName NewGroupName)
{
	if (RenameInternal(MaterialFunction, OldGroupName, NewGroupName))
	{
		UMaterialEditingLibrary::UpdateMaterialFunction(MaterialFunction, nullptr);
		return true;
	}

	return false;
}

bool UMaterialEditingLibrary::GetStaticSwitchParameterSource(UMaterialInterface* Material, const FName ParameterName, FSoftObjectPath& ParameterSource)
{
	if (Material)
	{
		TArray<FMaterialParameterInfo> MaterialInfo;
		TArray<FGuid> MaterialGuids;
		Material->GetAllStaticSwitchParameterInfo(MaterialInfo, MaterialGuids);
		return GetParameterSource(Material, MaterialInfo, MaterialGuids, ParameterName, ParameterSource);
	}
	return false;
}

int32 UMaterialEditingLibrary::GetNumShaderTypes(UMaterialInterface* Material)
{
	return UMaterialEditingLibrary::ListShaders(Material).Num();
}

TArray<FDebugShaderInfo> UMaterialEditingLibrary::GetShaderInfoFromTypeInfo(const TArray<FDebugShaderTypeInfo>& InShaderTypeInfos)
{
	TArray<FDebugShaderInfo> OutShaderInfos;

	for (FDebugShaderTypeInfo const& ShaderInfo : InShaderTypeInfos)
	{
		for (FShaderType* ShaderType : ShaderInfo.ShaderTypes)
		{
			if (ShaderType)
			{
				OutShaderInfos.Add({
					ShaderInfo.VFType ? ShaderInfo.VFType->GetFName() : NAME_None,
					ShaderType->GetFName()
					});
			}
		}

		for (FDebugShaderPipelineInfo const& PipelineInfo : ShaderInfo.Pipelines)
		{
			for (FShaderType* ShaderType : PipelineInfo.ShaderTypes)
			{
				if (ShaderType)
				{
					OutShaderInfos.Add({
						ShaderInfo.VFType ? ShaderInfo.VFType->GetFName() : NAME_None,
						ShaderType->GetFName()
						});
				}
			}
		}
	}

	return OutShaderInfos;
}

TArray<FDebugShaderInfo> UMaterialEditingLibrary::ListShaders(UMaterialInterface* Material)
{
	if (!Material)
	{
		return {};
	}

	TArray<FDebugShaderTypeInfo> ValidationShaderTypeInfos = GetShadersUsingCompilationParameters_GameThread(Material);
	const TArray<FDebugShaderInfo> ValidationShaderDebugInfo = GetShaderInfoFromTypeInfo(ValidationShaderTypeInfos);

	return ValidationShaderDebugInfo;
}

FMaterialStatistics UMaterialEditingLibrary::GetStatistics(class UMaterialInterface* Material)
{
	FMaterialStatistics Result;

	if (Material && !MaterialEditingLibraryImpl::RequireRenderer(Material))
	{
		return Result;
	}

	FMaterialResource* Resource = Material ? Material->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
	if (Resource)
	{
		if (!Resource->IsGameThreadShaderMapComplete())
		{
			Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::High);
		}
		Resource->FinishCompilation();

		// A failed compile leaves no shader map, so every count below would read as zero (and samplers as -1).
		const TArray<FString>& CompileErrors = Resource->GetCompileErrors();
		if (!CompileErrors.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Material '%s' failed to compile:\n%s"), *Material->GetPathName(), *FString::Join(CompileErrors, TEXT("\n"))));
			return Result;
		}

		TArray<FMaterialStatsUtils::FShaderInstructionsInfo> InstructionInfos;
		FMaterialStatsUtils::GetRepresentativeInstructionCounts(InstructionInfos, Resource);
		for (const FMaterialStatsUtils::FShaderInstructionsInfo& Info : InstructionInfos)
		{
			const int32 ShaderType = (int32)Info.ShaderType;
			if (ShaderType >= (int32)ERepresentativeShader::FirstFragmentShader && ShaderType <= (int32)ERepresentativeShader::LastFragmentShader)
			{
				Result.NumPixelShaderInstructions = FMath::Max(Result.NumPixelShaderInstructions, Info.InstructionCount);
			}
			else if (ShaderType >= (int32)ERepresentativeShader::FirstVertexShader && ShaderType <= (int32)ERepresentativeShader::LastVertexShader)
			{
				Result.NumVertexShaderInstructions = FMath::Max(Result.NumVertexShaderInstructions, Info.InstructionCount);
			}
		}

		Result.NumSamplers = Resource->GetSamplerUsage();

		uint32 NumVSTextureSamples = 0, NumPSTextureSamples = 0;
		Resource->GetEstimatedNumTextureSamples(NumVSTextureSamples, NumPSTextureSamples);
		Result.NumVertexTextureSamples = (int32)NumVSTextureSamples;
		Result.NumPixelTextureSamples = (int32)NumPSTextureSamples;

		Result.NumVirtualTextureSamples = Resource->GetEstimatedNumVirtualTextureLookups();

		uint32 UVScalarsUsed, CustomInterpolatorScalarsUsed;
		Resource->GetUserInterpolatorUsage(UVScalarsUsed, CustomInterpolatorScalarsUsed);
		Result.NumUVScalars = (int32)UVScalarsUsed;
		Result.NumInterpolatorScalars = (int32)CustomInterpolatorScalarsUsed;
	}

	return Result;
}

UMaterialInterface* UMaterialEditingLibrary::GetNaniteOverrideMaterial(UMaterialInterface* Material)
{
	return Material ? Material->GetNaniteOverride() : nullptr;
}

UMaterialExpressionComment* UMaterialEditingLibrary::AddCommentBox(UObject* MaterialOrFunction, const FString& Text, int32 X, int32 Y, int32 Width, int32 Height)
{
	using namespace MaterialEditingLibraryImpl;

	FMaterialExpressionCollection* Collection = RequireExpressionCollection(MaterialOrFunction);
	if (!Collection || !RequirePositiveSize(Width, Height) || !RequireEdgesFit(X, Y, Width, Height))
	{
		return nullptr;
	}

	return CreateCommentBox(MaterialOrFunction, *Collection, nullptr, Text, X, Y, Width, Height);
}

UMaterialExpressionComment* UMaterialEditingLibrary::AddCommentBoxAroundNodes(UObject* MaterialOrFunction, const FString& Text, const TArray<UMaterialExpression*>& Nodes, int32 Padding)
{
	using namespace MaterialEditingLibraryImpl;

	FMaterialExpressionCollection* Collection = RequireExpressionCollection(MaterialOrFunction);
	if (!Collection)
	{
		return nullptr;
	}

	if (Nodes.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Nodes must not be empty."));
		return nullptr;
	}

	if (Padding < 0)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Padding must not be negative, got %d."), Padding));
		return nullptr;
	}

	// Accumulate in 64 bits: node coordinates and Padding come from script and can be arbitrarily large.
	int64 MinX = TNumericLimits<int64>::Max();
	int64 MinY = TNumericLimits<int64>::Max();
	int64 MaxX = TNumericLimits<int64>::Lowest();
	int64 MaxY = TNumericLimits<int64>::Lowest();
	UMaterialExpression* SubgraphExpression = nullptr;
	for (UMaterialExpression* Node : Nodes)
	{
		// A node removed with DeleteMaterialExpression is garbage but keeps its outer, so test validity, not just null.
		if (!IsValid(Node))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Nodes must not contain a null or deleted entry."));
			return nullptr;
		}
		if (Node->GetOuter() != MaterialOrFunction)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Node '%s' does not belong to '%s'."), *Node->GetName(), *MaterialOrFunction->GetPathName()));
			return nullptr;
		}
		// Each composite's subgraph has its own coordinate space, so a box can only enclose nodes from one graph.
		if (Node == Nodes[0])
		{
			SubgraphExpression = Node->SubgraphExpression;
		}
		else if (Node->SubgraphExpression != SubgraphExpression)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Node '%s' is in a different graph than node '%s'."), *Node->GetName(), *Nodes[0]->GetName()));
			return nullptr;
		}

		const FIntPoint Size = EstimateNodeSize(Node);
		MinX = FMath::Min<int64>(MinX, Node->MaterialExpressionEditorX);
		MinY = FMath::Min<int64>(MinY, Node->MaterialExpressionEditorY);
		MaxX = FMath::Max<int64>(MaxX, (int64)Node->MaterialExpressionEditorX + Size.X);
		MaxY = FMath::Max<int64>(MaxY, (int64)Node->MaterialExpressionEditorY + Size.Y);
	}

	const int64 Left = MinX - Padding;
	const int64 Top = MinY - Padding;
	const int64 Right = MaxX + Padding;
	const int64 Bottom = MaxY + Padding;
	// The right and bottom edges must fit too, since readers such as GetNodesInComment add the size to the position.
	constexpr int64 IntMin = TNumericLimits<int32>::Lowest();
	constexpr int64 IntMax = TNumericLimits<int32>::Max();
	if (Left < IntMin || Top < IntMin || Right > IntMax || Bottom > IntMax || Right - Left > IntMax || Bottom - Top > IntMax)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("The comment box around these nodes with Padding %d does not fit in 32-bit graph coordinates."), Padding));
		return nullptr;
	}

	const int32 Width = (int32)(Right - Left);
	const int32 Height = (int32)(Bottom - Top);
	if (!RequirePositiveSize(Width, Height))
	{
		return nullptr;
	}

	return CreateCommentBox(MaterialOrFunction, *Collection, SubgraphExpression, Text, (int32)Left, (int32)Top, Width, Height);
}

void UMaterialEditingLibrary::RemoveCommentBox(UMaterialExpressionComment* CommentBox)
{
	using namespace MaterialEditingLibraryImpl;

	FMaterialExpressionCollection* Collection = RequireCommentOwnerCollection(CommentBox);
	if (!Collection)
	{
		return;
	}

	UObject* Owner = CommentBox->GetOuter();
	Owner->Modify();
	// A comment made through CreateMaterialExpression is stored with the other expressions, so clear both lists.
	Collection->RemoveComment(CommentBox);
	Collection->RemoveExpression(CommentBox);
	// Recorded so that undo also clears the garbage flag on the revived comment.
	CommentBox->Modify();
	CommentBox->MarkAsGarbage();
	Owner->MarkPackageDirty();
}

void UMaterialEditingLibrary::ResizeCommentBox(UMaterialExpressionComment* CommentBox, int32 X, int32 Y, int32 Width, int32 Height)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireCommentOwnerCollection(CommentBox) || !RequirePositiveSize(Width, Height) || !RequireEdgesFit(X, Y, Width, Height))
	{
		return;
	}

	CommentBox->Modify();
	CommentBox->MaterialExpressionEditorX = X;
	CommentBox->MaterialExpressionEditorY = Y;
	CommentBox->SizeX = Width;
	CommentBox->SizeY = Height;
	CommentBox->GetOuter()->MarkPackageDirty();
}

TArray<UMaterialExpressionComment*> UMaterialEditingLibrary::GetCommentBoxes(UObject* MaterialOrFunction)
{
	using namespace MaterialEditingLibraryImpl;

	TArray<UMaterialExpressionComment*> CommentBoxes;

	FMaterialExpressionCollection* Collection = RequireExpressionCollection(MaterialOrFunction);
	if (!Collection)
	{
		return CommentBoxes;
	}

	for (UMaterialExpressionComment* CommentBox : Collection->EditorComments)
	{
		if (CommentBox)
		{
			CommentBoxes.Add(CommentBox);
		}
	}

	// Comments made through CreateMaterialExpression or DuplicateMaterialExpression land in Expressions instead.
	for (UMaterialExpression* Expression : Collection->Expressions)
	{
		if (UMaterialExpressionComment* CommentBox = Cast<UMaterialExpressionComment>(Expression))
		{
			CommentBoxes.Add(CommentBox);
		}
	}
	return CommentBoxes;
}

void UMaterialEditingLibrary::GetCommentBoxBounds(UMaterialExpressionComment* CommentBox, int32& OutX, int32& OutY, int32& OutWidth, int32& OutHeight)
{
	using namespace MaterialEditingLibraryImpl;

	OutX = 0;
	OutY = 0;
	OutWidth = 0;
	OutHeight = 0;

	if (!RequireCommentOwnerCollection(CommentBox))
	{
		return;
	}

	OutX = CommentBox->MaterialExpressionEditorX;
	OutY = CommentBox->MaterialExpressionEditorY;
	OutWidth = CommentBox->SizeX;
	OutHeight = CommentBox->SizeY;
}

TArray<UMaterialExpression*> UMaterialEditingLibrary::GetNodesInComment(UMaterialExpressionComment* CommentBox)
{
	using namespace MaterialEditingLibraryImpl;

	TArray<UMaterialExpression*> NodesInComment;

	FMaterialExpressionCollection* Collection = RequireCommentOwnerCollection(CommentBox);
	if (!Collection)
	{
		return NodesInComment;
	}

	// Positions and sizes can be any int32 (comments authored in the editor or loaded from disk are not range checked),
	// so add them in 64 bits.
	const int64 Left = CommentBox->MaterialExpressionEditorX;
	const int64 Top = CommentBox->MaterialExpressionEditorY;
	const int64 Right = Left + CommentBox->SizeX;
	const int64 Bottom = Top + CommentBox->SizeY;
	const auto AddIfInside = [CommentBox, Left, Top, Right, Bottom, &NodesInComment](UMaterialExpression* Node)
	{
		// A comment always fits inside itself. Nodes in other subgraphs share the flat lists but not the comment's
		// coordinate space.
		if (!Node || Node == CommentBox || Node->SubgraphExpression != CommentBox->SubgraphExpression)
		{
			return;
		}

		const FIntPoint Size = EstimateNodeSize(Node);
		if (Node->MaterialExpressionEditorX >= Left
			&& Node->MaterialExpressionEditorY >= Top
			&& (int64)Node->MaterialExpressionEditorX + Size.X <= Right
			&& (int64)Node->MaterialExpressionEditorY + Size.Y <= Bottom)
		{
			NodesInComment.Add(Node);
		}
	};

	// Nested comments count too, as the editor's group movement carries them. Comments authored in the editor are kept
	// in EditorComments; one made through CreateMaterialExpression is in Expressions.
	for (UMaterialExpression* Node : Collection->Expressions)
	{
		AddIfInside(Node);
	}
	for (UMaterialExpressionComment* NestedComment : Collection->EditorComments)
	{
		AddIfInside(NestedComment);
	}
	return NodesInComment;
}

TArray<FMaterialFunctionLibraryEntry> UMaterialEditingLibrary::GetMaterialFunctionLibrary()
{
	TArray<FMaterialFunctionLibraryEntry> Library;

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();

	TArray<FAssetData> AssetDataList;
	AssetRegistry.GetAssetsByClass(UMaterialFunction::StaticClass()->GetClassPathName(), AssetDataList);

	for (const FAssetData& AssetData : AssetDataList)
	{
		if (!AssetData.GetTagValueRef<bool>("bExposeToLibrary"))
		{
			continue;
		}

		if (AssetData.IsAssetLoaded() && AssetData.GetAsset()->GetOutermost() == GetTransientPackage())
		{
			continue;
		}

		if (!AssetTools.IsAssetVisible(AssetData))
		{
			continue;
		}

		TArray<FString> LibraryCategories;
		{
			const FString LibraryCategoriesString = AssetData.GetTagValueRef<FString>("LibraryCategories");
			if (!LibraryCategoriesString.IsEmpty())
			{
				if (FArrayProperty* LibraryCategoriesProperty = FindFieldChecked<FArrayProperty>(UMaterialFunction::StaticClass(), TEXT("LibraryCategories")))
				{
					uint8* DestAddr = (uint8*)(&LibraryCategories);
					LibraryCategoriesProperty->ImportText_Direct(*LibraryCategoriesString, DestAddr, nullptr, PPF_None, GWarn);
				}
			}
		}

		FMaterialFunctionLibraryEntry Entry;
		{
			const FString LibraryCategoriesString = AssetData.GetTagValueRef<FString>("LibraryCategoriesText");
			if (!LibraryCategoriesString.IsEmpty())
			{
				FArrayProperty* LibraryCategoriesProperty = FindFieldChecked<FArrayProperty>(UMaterialFunction::StaticClass(), GET_MEMBER_NAME_CHECKED(UMaterialFunction, LibraryCategoriesText));
				uint8* DestAddr = (uint8*)(&Entry.Categories);
				LibraryCategoriesProperty->ImportText_Direct(*LibraryCategoriesString, DestAddr, nullptr, PPF_None, GWarn);
			}

			for (const FString& Category : LibraryCategories)
			{
				if (!Entry.Categories.ContainsByPredicate([&Category](const FText& Text) { return Text.ToString() == Category; }))
				{
					Entry.Categories.Add(FText::FromString(Category));
				}
			}

			if (Entry.Categories.IsEmpty())
			{
				Entry.Categories.Add(NSLOCTEXT("MaterialGraphSchema", "UncategorizedMaterialFunction", "Uncategorized"));
			}
		}

		// SUBSTRATE_TODO: remove this when Substrate becomes the only shading path
		const bool bIsSubstrateFunction = Entry.Categories.ContainsByPredicate([](const FText& Category) { return Category.ToString().Contains(TEXT("Substrate")); });
		if (bIsSubstrateFunction && !Substrate::IsSubstrateEnabled())
		{
			continue;
		}

		const FString UserExposedCaption = AssetData.GetTagValueRef<FString>("UserExposedCaption");
		Entry.Caption = UserExposedCaption.IsEmpty() ? AssetData.AssetName.ToString() : UserExposedCaption;
		Entry.Description = AssetData.GetTagValueRef<FText>("Description");
		Entry.Asset = AssetData;
		Library.Add(MoveTemp(Entry));
	}

	return Library;
}

UMaterialExpressionMaterialFunctionCall* UMaterialEditingLibrary::CreateMaterialFunctionCall(UObject* MaterialOrFunction, UMaterialFunctionInterface* Function, int32 NodePosX, int32 NodePosY)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionCollection(MaterialOrFunction))
	{
		return nullptr;
	}

	if (!RequireFunctionWithPins(Function))
	{
		return nullptr;
	}

	// Checked here because SetMaterialFunction reports a circular call with a modal dialog and leaves the node empty.
	UMaterialFunction* CallingFunction = Cast<UMaterialFunction>(MaterialOrFunction);
	if (CallingFunction && Function->IsDependent(CallingFunction))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("MaterialFunction '%s' cannot call '%s': '%s' is that function, an instance of it, or already calls it, so the call would be circular."), *CallingFunction->GetPathName(), *Function->GetPathName(), *Function->GetPathName()));
		return nullptr;
	}

	MaterialOrFunction->Modify();

	// The function is set afterwards, as the editor does for an asset dropped on the graph, because CreateMaterialExpressionEx
	// only applies a selected UMaterialFunction and would leave a call to a MaterialFunctionInstance empty.
	UMaterial* Material = Cast<UMaterial>(MaterialOrFunction);
	UMaterialExpressionMaterialFunctionCall* FunctionCall = CastChecked<UMaterialExpressionMaterialFunctionCall>(
		CreateMaterialExpressionEx(Material, CallingFunction, UMaterialExpressionMaterialFunctionCall::StaticClass(), nullptr, NodePosX, NodePosY));
	FunctionCall->SetMaterialFunction(Function);
	NotifyMaterialEditorOfChange(Material);
	return FunctionCall;
}

TArray<FMaterialFunctionInputInfo> UMaterialEditingLibrary::GetMaterialFunctionInputs(UMaterialFunctionInterface* Function)
{
	using namespace MaterialEditingLibraryImpl;

	TArray<FMaterialFunctionInputInfo> InputInfos;
	if (!RequireFunctionWithPins(Function))
	{
		return InputInfos;
	}

	TArray<FFunctionExpressionInput> FunctionInputs;
	TArray<FFunctionExpressionOutput> FunctionOutputs;
	Function->GetInputsAndOutputs(FunctionInputs, FunctionOutputs);

	for (const FFunctionExpressionInput& FunctionInput : FunctionInputs)
	{
		const UMaterialExpressionFunctionInput* InputExpression = FunctionInput.ExpressionInput;

		FMaterialFunctionInputInfo& InputInfo = InputInfos.AddDefaulted_GetRef();
		InputInfo.Name = InputExpression->InputName;
		InputInfo.Description = InputExpression->Description;
		InputInfo.InputType = InputExpression->InputType;
		InputInfo.bOptional = InputExpression->bUsePreviewValueAsDefault;
		InputInfo.DefaultValue = FVector4(InputExpression->PreviewValue);
		InputInfo.bDefaultIsExpression = InputInfo.bOptional && InputExpression->Preview.IsConnected();
	}
	return InputInfos;
}

TArray<FMaterialFunctionOutputInfo> UMaterialEditingLibrary::GetMaterialFunctionOutputs(UMaterialFunctionInterface* Function)
{
	using namespace MaterialEditingLibraryImpl;

	TArray<FMaterialFunctionOutputInfo> OutputInfos;
	if (!RequireFunctionWithPins(Function))
	{
		return OutputInfos;
	}

	TArray<FFunctionExpressionInput> FunctionInputs;
	TArray<FFunctionExpressionOutput> FunctionOutputs;
	Function->GetInputsAndOutputs(FunctionInputs, FunctionOutputs);

	for (const FFunctionExpressionOutput& FunctionOutput : FunctionOutputs)
	{
		FMaterialFunctionOutputInfo& OutputInfo = OutputInfos.AddDefaulted_GetRef();
		OutputInfo.Name = FunctionOutput.ExpressionOutput->OutputName;
		OutputInfo.Description = FunctionOutput.ExpressionOutput->Description;
	}
	return OutputInfos;
}

UMaterialExpressionNamedRerouteDeclaration* UMaterialEditingLibrary::CreateNamedRerouteDeclaration(UObject* MaterialOrFunction, FName Name, FLinearColor NodeColor, int32 NodePosX, int32 NodePosY)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionCollection(MaterialOrFunction))
	{
		return nullptr;
	}

	if (Name.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Name must not be None."));
		return nullptr;
	}

	MaterialOrFunction->Modify();

	UMaterial* Material = Cast<UMaterial>(MaterialOrFunction);
	UMaterialExpressionNamedRerouteDeclaration* Declaration = CastChecked<UMaterialExpressionNamedRerouteDeclaration>(
		CreateMaterialExpressionEx(Material, Cast<UMaterialFunction>(MaterialOrFunction), UMaterialExpressionNamedRerouteDeclaration::StaticClass(), nullptr, NodePosX, NodePosY));
	SetNamedRerouteNameAndColor(Declaration, Name, NodeColor);
	NotifyMaterialEditorOfChange(Material);
	return Declaration;
}

void UMaterialEditingLibrary::UpdateNamedRerouteDeclaration(UMaterialExpressionNamedRerouteDeclaration* Declaration, FName Name, FLinearColor NodeColor)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Declaration, TEXT("Declaration")))
	{
		return;
	}

	if (Name.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Name must not be None."));
		return;
	}

	Declaration->Modify();
	SetNamedRerouteNameAndColor(Declaration, Name, NodeColor);
	Declaration->MarkPackageDirty();
	NotifyMaterialEditorOfChange(Cast<UMaterial>(Declaration->GetOuter()));
}

UMaterialExpressionNamedRerouteUsage* UMaterialEditingLibrary::CreateNamedRerouteUsage(UMaterialExpressionNamedRerouteDeclaration* Declaration, int32 NodePosX, int32 NodePosY)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Declaration, TEXT("Declaration")))
	{
		return nullptr;
	}

	UObject* MaterialOrFunction = Declaration->GetOuter();
	MaterialOrFunction->Modify();

	UMaterial* Material = Cast<UMaterial>(MaterialOrFunction);
	UMaterialExpressionNamedRerouteUsage* Usage = CastChecked<UMaterialExpressionNamedRerouteUsage>(
		CreateMaterialExpressionEx(Material, Cast<UMaterialFunction>(MaterialOrFunction), UMaterialExpressionNamedRerouteUsage::StaticClass(), nullptr, NodePosX, NodePosY));
	Usage->SubgraphExpression = Declaration->SubgraphExpression;
	Usage->SetDeclaration(Declaration);
	NotifyMaterialEditorOfChange(Material);
	return Usage;
}

void UMaterialEditingLibrary::SetNamedRerouteDeclaration(UMaterialExpressionNamedRerouteUsage* Usage, UMaterialExpressionNamedRerouteDeclaration* Declaration)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Usage, TEXT("Usage")) || !RequireExpressionInCollection(Declaration, TEXT("Declaration")))
	{
		return;
	}

	// Copy and paste only looks for a usage's declaration in the usage's own asset, and a pointer into another asset's
	// graph would make that asset a hidden dependency of this one.
	if (Usage->GetOuter() != Declaration->GetOuter())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Usage '%s' and Declaration '%s' are in different assets ('%s' and '%s')."),
			*Usage->GetName(), *Declaration->GetName(), *Usage->GetOuter()->GetPathName(), *Declaration->GetOuter()->GetPathName()));
		return;
	}

	Usage->Modify();
	Usage->SetDeclaration(Declaration);
	Usage->MarkPackageDirty();
	NotifyMaterialEditorOfChange(Cast<UMaterial>(Usage->GetOuter()));
}

UMaterialExpressionNamedRerouteDeclaration* UMaterialEditingLibrary::GetNamedRerouteDeclaration(UMaterialExpressionNamedRerouteUsage* Usage)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Usage, TEXT("Usage")))
	{
		return nullptr;
	}

	// Deleting a declaration marks it as garbage but leaves its usages pointing at it.
	return IsValid(Usage->Declaration) ? Usage->Declaration.Get() : nullptr;
}

TArray<UMaterialExpressionNamedRerouteUsage*> UMaterialEditingLibrary::GetNamedRerouteUsages(UMaterialExpressionNamedRerouteDeclaration* Declaration)
{
	using namespace MaterialEditingLibraryImpl;

	TArray<UMaterialExpressionNamedRerouteUsage*> Usages;

	FMaterialExpressionCollection* Collection = RequireExpressionInCollection(Declaration, TEXT("Declaration"));
	if (!Collection)
	{
		return Usages;
	}

	for (UMaterialExpression* Expression : Collection->Expressions)
	{
		UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression);
		if (Usage && Usage->Declaration == Declaration)
		{
			Usages.Add(Usage);
		}
	}
	return Usages;
}

// Adds the names a Custom node's code gives an input or additional output to OutNames. Each gets a parameter under its
// own name, and an input also gets one more, depending on what is connected to it: <Input>Sampler when a texture is,
// and LWC<Input> when a large world coordinate value is.
static void GetCustomCodeNames(FName Name, bool bIsInput, TArray<FString, TInlineAllocator<3>>& OutNames)
{
	const FString NameString = Name.ToString();
	OutNames.Add(NameString);
	if (bIsInput)
	{
		OutNames.Add(NameString + TEXT("Sampler"));
		OutNames.Add(TEXT("LWC") + NameString);
	}
}

// Raises and returns false unless Name can name a new input (bIsInput) or additional output of Custom. The node's code
// becomes an HLSL function whose parameters are a first one named Parameters, then those of the named inputs and
// additional outputs, and whose return value is the main output. Connecting by name has to be able to find the new
// pin, and the graph has to be able to tell it from the other pins. Names are compared ignoring case, as connecting by
// name does. HLSL keywords other than return aren't checked; compiling the material names them.
static bool CheckCustomPinName(const UMaterialExpressionCustom* Custom, FName Name, bool bIsInput)
{
	const TCHAR* Argument = bIsInput ? TEXT("InputName") : TEXT("OutputName");

	// The code can't read an input with no name, and an additional output with no name gets no pin.
	if (Name.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s must not be empty."), Argument));
		return false;
	}

	const FString NameString = Name.ToString();
	for (int32 Index = 0; Index < NameString.Len(); ++Index)
	{
		const TCHAR Char = NameString[Index];
		const bool bLetter = (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('A') && Char <= TEXT('Z')) || Char == TEXT('_');
		const bool bDigit = Char >= TEXT('0') && Char <= TEXT('9');
		if (!bLetter && !(bDigit && Index > 0))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s '%s' can't be a name in the node's code: use letters, digits and underscores, starting with a letter or underscore."), Argument, *NameString));
			return false;
		}
	}

	// An additional output named return would also share its pin name with the main output.
	if (Name == FName(TEXT("return")) || Name == FName(TEXT("Parameters")))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s '%s' is a name the node's code already uses."), Argument, *NameString));
		return false;
	}

	// The graph names an input's pin by the input's shortened name. An input whose name shortens to nothing, which is one
	// with no name or one named Input, gets a pin that shows no name, named after the first of Input, Input2, Input3...
	// that no earlier pin has. Connecting by name looks an input up by the name its pin shows, and the graph moves wires
	// by pin name when it rebuilds the node's pins, so two pins of one name could swap their wires.
	if (bIsInput && UMaterialGraphNode::GetShortenPinName(Name).IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("An input named '%s' would show no name on its pin, as an input with no name does."), *NameString));
		return false;
	}

	const FName ScriptName = GetInputScriptName(Name);
	TArray<FName, TInlineAllocator<8>> PinNames;
	for (int32 InputIndex = 0; InputIndex < Custom->Inputs.Num(); ++InputIndex)
	{
		const FName InputName = Custom->Inputs[InputIndex].InputName;
		if (InputName == Name)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' already has an input named '%s'."), *Custom->GetPathName(), *InputName.ToString()));
			return false;
		}

		FName PinName = UMaterialGraphNode::GetShortenPinName(InputName);
		const bool bShowsNoName = PinName.IsNone();
		if (bShowsNoName)
		{
			PinName = FName(TEXT("Input"));
			for (int32 Suffix = 2; PinNames.Contains(PinName); ++Suffix)
			{
				PinName = FName(*FString::Printf(TEXT("Input%d"), Suffix));
			}
		}
		PinNames.Add(PinName);

		if (bIsInput && PinName == ScriptName)
		{
			if (bShowsNoName)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("An input named '%s' would have the same pin name as input %d of '%s', which shows no name on its pin and which the graph names '%s', so the graph could move the new input's wires to that input."),
					*NameString, InputIndex, *Custom->GetPathName(), *PinName.ToString()));
			}
			else
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("An input named '%s' would be shown on its pin as '%s', as input '%s' of '%s' is, so connecting by name couldn't tell them apart."),
					*NameString, *ScriptName.ToString(), *InputName.ToString(), *Custom->GetPathName()));
			}
			return false;
		}
	}

	for (const FCustomOutput& Output : Custom->AdditionalOutputs)
	{
		if (Output.OutputName == Name)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' already has an output named '%s'."), *Custom->GetPathName(), *Output.OutputName.ToString()));
			return false;
		}
	}

	// What is connected to an input is known only once the material compiles, so the new name is checked against the
	// extra parameters any input could get, and the extra parameters of a new input against every name.
	TArray<FString, TInlineAllocator<3>> NewCodeNames;
	GetCustomCodeNames(Name, bIsInput, NewCodeNames);
	const auto CheckCodeNames = [Custom, Argument, &NameString, &NewCodeNames](FName OtherName, bool bOtherIsInput)
	{
		if (OtherName.IsNone())
		{
			return true;
		}

		TArray<FString, TInlineAllocator<3>> OtherCodeNames;
		GetCustomCodeNames(OtherName, bOtherIsInput, OtherCodeNames);
		for (const FString& NewCodeName : NewCodeNames)
		{
			for (const FString& OtherCodeName : OtherCodeNames)
			{
				if (NewCodeName.Equals(OtherCodeName, ESearchCase::IgnoreCase))
				{
					UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s '%s' could clash with %s '%s' of '%s', as the node's code could give both a parameter named '%s'. An input also gets a parameter named <input>Sampler when a texture is connected to it, and LWC<input> when a large world coordinate value is."),
						Argument, *NameString, bOtherIsInput ? TEXT("input") : TEXT("output"), *OtherName.ToString(), *Custom->GetPathName(), *OtherCodeName));
					return false;
				}
			}
		}
		return true;
	};

	for (const FCustomInput& Input : Custom->Inputs)
	{
		if (!CheckCodeNames(Input.InputName, /*bOtherIsInput*/ true))
		{
			return false;
		}
	}

	for (const FCustomOutput& Output : Custom->AdditionalOutputs)
	{
		if (!CheckCodeNames(Output.OutputName, /*bOtherIsInput*/ false))
		{
			return false;
		}
	}

	return true;
}

// Adds an entry to the Custom node's Inputs or AdditionalOutputs with AddEntry, then rebuilds the node's outputs and the
// pins of its graph node, if it has one, as adding an entry in the details panel does. Unlike the details panel, it
// doesn't recompile the material, as creating and connecting nodes doesn't, so a script adding several pins compiles
// once, when it's done.
static void AddToCustomExpressionList(UMaterialExpressionCustom* Custom, TFunctionRef<void()> AddEntry)
{
	Custom->Modify();
	AddEntry();
	Custom->RebuildOutputs();
	if (Custom->GraphNode)
	{
		Custom->GraphNode->ReconstructNode();
	}

	Custom->MarkPackageDirty();
	MaterialEditingLibraryImpl::NotifyMaterialEditorOfChange(Cast<UMaterial>(Custom->GetOuter()));
}

int32 UMaterialEditingLibrary::AddCustomInput(UMaterialExpressionCustom* Custom, FName InputName)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Custom, TEXT("Custom")))
	{
		return INDEX_NONE;
	}

	// The node's code reads the input as a variable of this name, so the details panel removes its spaces.
	const FName Name(InputName.ToString().Replace(TEXT(" "), TEXT("")));
	if (!CheckCustomPinName(Custom, Name, /*bIsInput*/ true))
	{
		return INDEX_NONE;
	}

	AddToCustomExpressionList(Custom, [Custom, Name]()
	{
		Custom->Inputs.AddDefaulted_GetRef().InputName = Name;
	});
	return Custom->Inputs.Num() - 1;
}

int32 UMaterialEditingLibrary::AddCustomOutput(UMaterialExpressionCustom* Custom, FName OutputName, ECustomMaterialOutputType OutputType)
{
	using namespace MaterialEditingLibraryImpl;

	if (!RequireExpressionInCollection(Custom, TEXT("Custom")))
	{
		return INDEX_NONE;
	}

	if (!CheckCustomPinName(Custom, OutputName, /*bIsInput*/ false))
	{
		return INDEX_NONE;
	}

	if (OutputType < 0 || OutputType >= CMOT_MAX)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("OutputType %d is not an output type."), static_cast<int32>(OutputType)));
		return INDEX_NONE;
	}

	AddToCustomExpressionList(Custom, [Custom, OutputName, OutputType]()
	{
		FCustomOutput& Output = Custom->AdditionalOutputs.AddDefaulted_GetRef();
		Output.OutputName = OutputName;
		Output.OutputType = OutputType;
	});
	return Custom->AdditionalOutputs.Num() - 1;
}
