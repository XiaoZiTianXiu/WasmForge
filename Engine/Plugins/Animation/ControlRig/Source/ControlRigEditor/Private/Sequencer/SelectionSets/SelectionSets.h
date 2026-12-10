// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/AssetUserData.h"

#include "SelectionSets.generated.h"


class ISequencer;
class ULevelSequence;
class UControlRig;
class UAIESelectionSets;


//Type  of the selection set item
UENUM()
enum EAIESelectionSetItemType : int32
{
	/*Control Rig Type*/
	ControlRig = 0x0,
	/*Actor Type*/
	Actor = 0x1,
//causing mac issues not used yet so removing	Component = 0x2,
};
ENUM_CLASS_FLAGS(EAIESelectionSetItemType)

/* Individual 'Name" within a Seletion Set, maybe Actor Labe or Control Rig Control Name*/
USTRUCT(BlueprintType)
struct FAIESelectionSetItemName
{
	GENERATED_BODY();

	/* The Name of the selection set item*, maybe an Actor Label or a ControlRig Control Name */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	FString Name;

	/* The Name of the selection set mirrored item for Control Rig Controls that have them */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	FString MirrorName;

	/* The EAIESelectionSetItemType, 0 is a Control Rig Control, 1 is an Actor */
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	int32 Type = 1;

	//currently not used but maybe in future
	UPROPERTY()
	int32 Duplicates = 0;

	/* The Name of the Owner Actor for Multi-Sets containing multiple rigs, may not be set*/
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	FString OwnerActorName;
};

/* View Data for the set, contains location and color in the UI*/
USTRUCT(BlueprintType)
struct FAIESelectionSetItemViewData
{
	GENERATED_BODY();

	/* The Color of the Set*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	FLinearColor Color = FLinearColor::White;

	/* The logical row the set should be in, basically it's order. This is an internal order for just one set*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	int32 Row = 0;
	
	//currently not used but maybe in future
	UPROPERTY()
	int32 Column = 0;
};

/* Main selection set item, has it's name, it's view data, and array of names making up the set*/
USTRUCT(BlueprintType)
struct FAIESelectionSetItem
{
	GENERATED_BODY();

	/* Unique ID*/
	UPROPERTY()
	FGuid Guid;
	
	/* The Name of the Set*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	FText ItemName;

	/* The collection of set items that make up the set, basically an array of names with some metadata*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	TArray<FAIESelectionSetItemName> Names;

	/* Viewing Data for the set, like location and color*/
	UPROPERTY(BlueprintReadOnly, EditAnywhere, Category = "Data")
	FAIESelectionSetItemViewData ViewData;

	//currently not used but maybe in future
	UPROPERTY()
	FGuid Parent;
	//currently not used but maybe in future
	TArray<FGuid> Children;

	bool ContainsItem(const FString& Name) const;
	FAIESelectionSetItemName* GetItem(const FString& Name);
	bool RemoveItem(const FString& Name, const FString& ActorLabel);

	bool IsMultiAsset() const;
	bool ContainsOwnerActor(const FString& ActorLabel) const;
	void GetAllChildren(const UAIESelectionSets* SelectionSets, TArray<FGuid>& AllChildren) const;
	static FString GetMirror(const FString& InString);
};

/*  Internal Struct to specify a set of actors/control rigs and the sets they operate upon*/
struct FActorWithSelectionSet
{
	/*Name, usually the Actor Label*/
	FText Name;

	/*The Color in the UI*/
	FLinearColor Color;

	/*Actors in the level sequence that may be operated on by a Set*/
	TSet<TWeakObjectPtr<UObject>> Actors; 

	/*Set of selection sets that match up with these Actors*/
	TSet<FGuid> SetsThatMatch;

	/** If this Actor group is selected in the viewport*/
	bool IsSelectedInViewport(bool bOnlyInViewport = false) const;

	/** If this Actor group is a Control Rig Actor*/
	bool IsControlRig() const;

	/** Make all Controls visisable on this Control Rig Actor*/
	void ShowAllControlsOnThisActor() const;

	/** Make this Set Actor Selected, may not be Active though based upon UAIESelectionSets::bShowSelectedOnly filter etc..*/
	void SetSelected(bool bInSelected) { bIsSelected = bInSelected; }
	
	/** Get if this Set Actor is Selected. Note may be Selected by not Active for a set based upon UAIESelectionSets::bShowSelectedOnly filter*/
	bool GetSelected() const {return bIsSelected;}

	/** Get if this Set Actor is Active and may be operated upon by a Set Selection, takes into account filters/settings etc*/
	bool IsActive(bool bShowSelectedOnly) const;

	//if the set contains owned actors but they came from a different control rig we mark that. This is done in SetUpFromSequencer
	void SetUpOwnedActors(const TWeakObjectPtr<AActor>& ActorOwner, TSharedPtr<ISequencer>& InSequencer, UAIESelectionSets* SelectionSets);
	TMap <FGuid,FString> OwnedActors;

	// it was previously selected but no more
	mutable bool bWasSelectedInViewport = false;

private:
	bool bIsSelected = false;
public:
	static AActor* GetControlRigActor(const UControlRig* InControlRig);

};

/* Internal struct containing all ofthe actor sets*/
struct FActorsWithSelectionSets
{
	TMap<TWeakObjectPtr<AActor>, FActorWithSelectionSet> ActorsWithSet;
	bool ContainsActor(const FString& ActorLabel, bool bShowSelectedOnly) const;
	void SetUpFromSequencer(TSharedPtr<ISequencer>& InSequencer,  UAIESelectionSets* SelectionSets, const TSet<TWeakObjectPtr<UObject>>& MakeSelectedIfPresent);
};


/**
 * Named sets of controls and actors stored as asset user data on a level sequence. Selecting, showing, hiding, and keying act on
 * the actors bound in the level sequence focused in Sequencer. Functions that need Sequencer raise a script error when none is
 * open or when these sets don't belong to the focused level sequence. Set ids that don't exist raise a script error.
 */
UCLASS(BlueprintType, MinimalAPI)
class UAIESelectionSets : public UAssetUserData
{
	GENERATED_UCLASS_BODY()

public:

	virtual bool IsEditorOnly() const override { return true; }

	UPROPERTY(BlueprintReadOnly, Category = SelectionSet)
	TMap<FGuid, FAIESelectionSetItem> SelectionSets;

	/** Whether sets only act on actors selected in the viewport (true) rather than on actors marked active with SetActorAsActive. */
	UFUNCTION(BlueprintPure, Category = "State")
	bool GetShowAndSetSelectedOnly() const
	{
		return bShowSelectedOnly;
	}

	/** Set whether sets only act on actors selected in the viewport (true) rather than on actors marked active with SetActorAsActive. */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetShowAndSetSelectedOnly(bool bInShowSelectedOnly);

	/**
	 * Ids of the sets that match the currently active actors, sorted by row. With show-selected-only on and nothing selected,
	 * returns the sets that were last active.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	TArray<FGuid> GetActiveSelectionSets();

	/**
	 * Mark an actor as active or inactive, so sets do or don't act on it. Ignored while GetShowAndSetSelectedOnly() is true,
	 * where viewport selection decides instead. Raises a script error if the actor is null.
	 * @return True if the actor is bound in the focused level sequence, false if not
	 */
	UFUNCTION(BlueprintCallable, Category = "Actor")
	bool SetActorAsActive(AActor* InActor, bool bSetActive);

	/** Actors bound in the focused level sequence that sets can act on. */
	UFUNCTION(BlueprintPure, Category = "Actor")
	TArray<AActor*> GetAllActors() const;

	/** Actors that sets currently act on: viewport-selected with show-selected-only on, otherwise those marked active. */
	UFUNCTION(BlueprintPure, Category = "Actor")
	TArray<AActor*> GetActiveActors() const;

	/**
	 * Create a set from the controls and actors selected in Sequencer.
	 * Raises a script error if no level sequence is open in Sequencer or nothing is selected.
	 * @return Id of the new set
	 */
	UFUNCTION(BlueprintCallable, Category = "Sets")
	FGuid CreateSetItemFromSelection();
	FGuid CreateSetItemFromSelection(TSharedPtr<ISequencer>& InSequencer);

	/**
	 * Create a set with the mirrored control names of an existing set, including its children.
	 * Raises a script error if no level sequence is open in Sequencer or the set doesn't exist.
	 * @return Id of the new set
	 */
	UFUNCTION(BlueprintCallable, Category = "Sets")
	FGuid CreateMirror(const FGuid& InGuid);
	FGuid CreateMirror(TSharedPtr<ISequencer>& InSequencer, const FGuid& InGuid);

	/**
	 * Add the controls and actors selected in Sequencer to a set.
	 * Raises a script error if no level sequence is open in Sequencer, the set doesn't exist, or nothing is selected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool AddSelectionToSetItem(const FGuid& InGuid);
	bool AddSelectionToSetItem(const FGuid& InGuid, TSharedPtr<ISequencer>& InSequencer);

	/**
	 * Remove the controls and actors selected in Sequencer from a set.
	 * Raises a script error if no level sequence is open in Sequencer, the set doesn't exist, or nothing is selected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool RemoveSelectionFromSetItem(const FGuid& InGuid);
	bool RemoveSelectionFromSetItem(const FGuid& InGuid, TSharedPtr<ISequencer>& InSequencer);

	/**
	 * Rename a set. Spaces in the name are replaced with underscores.
	 * Raises a script error if the set doesn't exist or the name is empty.
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool RenameSetItem(const FGuid& InGuid,const  FText& NewName);

	/** Get a set's name. Raises a script error if the set doesn't exist. */
	UFUNCTION(BlueprintPure, Category = "Set")
	bool GetItemName(const FGuid& InGuid, FText& OutName) const;

	/**
	 * Whether a set spans more than one actor, so its entries record their owning actor.
	 * Raises a script error if the set doesn't exist.
	 */
	UFUNCTION(BlueprintPure, Category = "Set")
	bool IsMultiAsset(const FGuid& InGuid) const;

	/** Get the ids of the sets with exactly this name; empty if none match. */
	UFUNCTION(BlueprintPure, Category = "State")
	void GetItemGuids(const FText& ItemName, TArray<FGuid>& OutGuids) const;

	/**
	 * Delete a set, showing its controls first.
	 * Raises a script error if no level sequence is open in Sequencer or the set doesn't exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool DeleteSetItem(const FGuid& InGuid);
	bool DeleteSetItem(const FGuid& InGuid, TSharedPtr<ISequencer>& InSequencer);

	/**
	 * Delete every set, showing their controls first.
	 * Raises a script error if no level sequence is open in Sequencer.
	 * @return True if any sets were deleted, false if there were none
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool DeleteAllSetItems();
	bool DeleteAllSetItems(TSharedPtr<ISequencer>& InSequencer);

	/** Get a set's button color. Raises a script error if the set doesn't exist. */
	UFUNCTION(BlueprintPure, Category = "Set")
	bool GetItemColor(const FGuid& InGuid, FLinearColor& OutColor) const;

	/** Set a set's button color. Raises a script error if the set doesn't exist. */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool SetItemColor(const FGuid& InGuid, const FLinearColor& InColor);

	/** Get a set's display row, where 0 is first. Raises a script error if the set doesn't exist. */
	UFUNCTION(BlueprintPure, Category = "Set")
	bool GetItemRow(const FGuid& InGuid, int32& OutRow) const;

	/**
	 * Move a set to a display row, shifting the sets in between. Raises a script error if the set doesn't exist or the row is negative.
	 * @return True if the row changed, false if the set was already on that row
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool SetItemRow(const FGuid& InGuid, int32 InRow);

	/**
	 * Select or deselect a set's controls and actors on the active actors.
	 * Raises a script error if no level sequence is open in Sequencer or the set doesn't exist.
	 * @param bDoMirror Use the mirrored control names
	 * @param bAdd Add to the current selection instead of replacing it
	 * @param bToggle Toggle each item's selection instead of setting it
	 * @param bSelect Select (true) or deselect (false)
	 * @return True if any active actor matched the set, false if none did
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool SelectItem(const FGuid& InGuid, bool bDoMirror, bool bAdd, bool bToggle,bool bSelect = true) const;

	/**
	 * Show or hide a set's controls on the actors selected in the viewport. Not undoable.
	 * Raises a script error if Animation Mode is not active or the set doesn't exist.
	 * @return True if any selected actor matched the set, false if none did
	 */
	UFUNCTION(BlueprintCallable, Category = "Visibility")
	bool ShowOrHideControls(const FGuid& InGuid, bool bShow, bool bDoMirror) const;

	/**
	 * Show only a set's controls on the actors selected in the viewport, hiding their other controls. Not undoable.
	 * Raises a script error if Animation Mode is not active or the set doesn't exist.
	 * @return True if any selected actor matched the set, false if none did
	 */
	UFUNCTION(BlueprintCallable, Category = "Visibility")
	bool IsolateControls(const FGuid& InGuid) const;

	/**
	 * Show every control on the selected actors that match a set. Not undoable.
	 * Raises a script error if Animation Mode is not active or the set doesn't exist.
	 * @return True if any selected actor matched the set, false if none did
	 */
	UFUNCTION(BlueprintCallable, Category = "Visibility")
	bool ShowAllControls(const FGuid& InGuid) const;

	/**
	 * Key a set's controls and actors on the active actors at the current Sequencer time.
	 * Raises a script error if no level sequence is open in Sequencer, the set doesn't exist, or Animation Mode is not active.
	 * @return True if anything was keyed, false if no active actor matched the set
	 */
	UFUNCTION(BlueprintCallable, Category = "Set")
	bool KeyAll(const FGuid& InGuid) const;
	bool KeyAll(TSharedPtr<ISequencer>& InSequencer, const FGuid& InGuid) const;

	/**
	 * Add the sets from a JSON file written by ExportAsJsonFile.
	 * Raises a script error if no level sequence is open in Sequencer, the path is empty, the file doesn't exist, or it isn't valid selection sets JSON.
	 */
	UFUNCTION(BlueprintCallable, Category = "ImportExport")
	bool LoadFromJsonFile(const FFilePath& JsonFilePath);
	bool LoadFromJsonFile(TSharedPtr<ISequencer>& InSequencer, const FFilePath& JsonFilePath);

	/** Write every set to a JSON file. Raises a script error if the path is empty or the file can't be written. */
	UFUNCTION(BlueprintCallable, Category = "ImportExport")
	bool ExportAsJsonFile(const FFilePath& JsonFilePath)  const;

	/**
	 * Add the sets from a JSON string written by ExportAsJsonString.
	 * Raises a script error if no level sequence is open in Sequencer or the string isn't valid selection sets JSON.
	 */
	UFUNCTION(BlueprintCallable, Category = "ImportExport")
	bool LoadFromJsonString(const FString& JsonString);
	bool LoadFromJsonString(TSharedPtr<ISequencer>& InSequencer, const FString& JsonString);

	/** Write every set to a JSON string with a top-level "sets" array. Always returns true. */
	UFUNCTION(BlueprintCallable, Category = "ImportExport")
	bool ExportAsJsonString(FString& OutJsonString) const;

	//Get updated visibility for the actor selections, using settings and properties
	bool IsVisible(const FActorWithSelectionSet& ActorWithSelectionSet) const;

	//utility functions
	void SequencerBindingsAdded(TSharedPtr<ISequencer>& InSequencer);
	//tbd
	bool AddChildToItem(const FGuid& InParentGuid, const FGuid& InChildGuid);
	bool RemoveChildFromItem(const FGuid& InParentGuid, const FGuid& InChildGuid);

	static UAIESelectionSets* GetSelectionSets(const TSharedPtr<ISequencer>& InSequencer, bool bAddIfDoesNotExist = false);
	static UAIESelectionSets* GetSelectionSets(ULevelSequence* InLevelSequence, bool bAddIfDoesNotExist = false);
	static 	TSharedPtr<ISequencer> GetSequencerFromAsset();

public:
	//current set of actors we can work on
	FActorsWithSelectionSets  ActorsWithSelectionSets;

	
public:
	DECLARE_EVENT_OneParam(UAIESelectionSets, FSelectionSetsChanged, UAIESelectionSets*);

	FSelectionSetsChanged& SelectionListChanged() { return OnSelectionSetsChanged; };


	void SelectionSetsChangedBroadcast();
	FSelectionSetsChanged OnSelectionSetsChanged;

	FLinearColor GetNextSelectionSetColor();
	FLinearColor GetNextActorColor();


	friend struct FActorsWithSelectionSets;

private:
	/** Shows or hides a set's controls without the Animation Mode and set id checks that ShowOrHideControls raises. */
	bool ShowOrHideControlsInternal(const FGuid& InGuid, bool bShow, bool bDoMirror) const;

	TArray<FGuid> SortSelectionSetsByRow(TArray<FGuid>& InSelectionSets);

	//starting from StartRow going to EndRow(inclusive) increase or decrease row values, used for when changing row value or deleting the item
	void UpdateRowValues(int32 StartRow, int32 EndRow, bool bIncrease);
private:
	//to handle selecting last selected object when none are selected
	mutable TSet<FGuid> LastActiveSelectionSetsSet;

	//store it but don't expose it, use ufunctions

	UPROPERTY()
	bool bShowSelectedOnly = true;
};
