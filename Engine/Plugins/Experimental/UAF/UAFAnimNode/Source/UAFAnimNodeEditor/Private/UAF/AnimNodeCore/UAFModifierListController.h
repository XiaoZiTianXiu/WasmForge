// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "IDetailDragDropHandler.h" // for IDetailDragDropHandler and EItemDropZone
#include "InstancedStructDetails.h" // for FInstancedStructDataDetails base
#include "Templates/SharedPointer.h"

class FDetailWidgetRow;
class FDragDropOperation;
class IPropertyHandle;
class IPropertyHandleArray;
class IPropertyUtilities;
class SWidget;
class UScriptStruct;

namespace UE::UAF::AnimNodeEditor
{
	class FModifierListController;

	/**
	 * Collapsible node builder for a single modifier entry in a FUAFAnimNodeDescEx ModifierNodes array.
	 * The header row shows the type icon + name and delete button; reordering is handled by a drag/drop handler attached to the row 
	 */
	class FModifierNodeDetails : public FInstancedStructDataDetails
	{
	public:
		FModifierNodeDetails(TSharedPtr<IPropertyHandle> InElementHandle, TWeakPtr<FModifierListController> InOwner, int32 InIndex);

		//~ Begin FInstancedStructDataDetails / IDetailCustomNodeBuilder interface
		virtual void GenerateHeaderRowContent(FDetailWidgetRow& NodeRow) override;
		virtual FName GetName() const override;
		//~ End interface

	private:
		const UScriptStruct* GetModifierStruct() const;

		TSharedPtr<IPropertyHandle> ElementHandle;
		TWeakPtr<FModifierListController> Owner;
		int32 Index = INDEX_NONE;
	};

	/**
	 * Shared controller for the FUAFAnimNodeDescEx ModifierNodes array.
	 */
	class FModifierListController : public TSharedFromThis<FModifierListController>
	{
	public:
		FModifierListController(TSharedRef<IPropertyHandle> InArrayHandle, TSharedPtr<IPropertyUtilities> InPropUtils, FSimpleDelegate InOnModifiersChanged);

		// Number of modifiers currently in the array
		int32 GetNumModifiers() const;

		TSharedPtr<IPropertyHandle> GetElementHandle(int32 Index) const;
		TSharedRef<SWidget> MakeAddModifierButton();
		TSharedPtr<FDragDropOperation> CreateReorderDragOp(int32 Index) const;
		int32 ComputeReorderIndex(int32 SourceIndex, int32 TargetIndex, EItemDropZone DropZone) const;
		void MoveModifier(int32 SourceIndex, int32 NewIndex);
		void OnDeleteModifier(int32 Index);

		// copy/paste for a single modifier (exposed via the row's right-click context menu).
		void CopyModifier(int32 Index) const;
		bool CanPasteModifier() const;
		void PasteModifier(int32 Index);

	private:
		// Builds the struct-picker menu listing all FUAFModifierAnimNodeDesc child types
		TSharedRef<SWidget> GenerateAddModifierMenu();
		void OnAddModifierPicked(const UScriptStruct* InStruct);

		// Returns the modifier struct type held on the clipboard, or null
		const UScriptStruct* GetClipboardModifierStruct() const;

		// Returns the modifier struct type at the given array index, or null
		const UScriptStruct* GetModifierStructAt(int32 Index) const;

		TSharedRef<IPropertyHandle> ArrayHandle;
		TSharedPtr<IPropertyHandleArray> ArrayInterface;
		TSharedPtr<IPropertyUtilities> PropUtils;
		FSimpleDelegate OnModifiersChanged;
	};
}
