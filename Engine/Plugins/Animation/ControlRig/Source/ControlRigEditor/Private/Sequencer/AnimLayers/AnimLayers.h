// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/SparseDelegate.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/AssetUserData.h"
#include "Rigs/RigHierarchyDefines.h"
#include "ControlRig.h"
#include "Styling/SlateTypes.h"
#include "ISequencerPropertyKeyedStatus.h"
#include "BakingAnimationKeySettings.h"
#include "Misc/Guid.h"
#include "AnimLayers.generated.h"

class ULevelSequence;
class UControlRig;
class UMovieSceneTrack;
class UMovieSceneSection;
class ISequencer;
class UMovieSceneControlRigParameterTrack;
class UMovieSceneControlRigParameterSection;
struct FMovieSceneFloatChannel;
class IPropertyHandle;
namespace UE::Sequencer { class FOutlinerSelection; }

USTRUCT(BlueprintType)
struct FMergeAnimLayerSettings
{
	GENERATED_BODY();

	FMergeAnimLayerSettings()
	{
		BakingKeySettings = EBakingKeySettings::KeysOnly;
		FrameIncrement = 1;
		bReduceKeys = false;
		TolerancePercentage = 5.0;
	}
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Bake")
	EBakingKeySettings BakingKeySettings;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Bake", meta = (ClampMin = "1", UIMin = "1", EditCondition = "BakingKeySettings == EBakingKeySettings::AllFrames"))
	int32 FrameIncrement;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Bake", meta = (EditCondition = "BakingKeySettings == EBakingKeySettings::AllFrames"))
	bool bReduceKeys;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Bake", meta = (EditCondition = "BakingKeySettings == EBakingKeySettings::AllFrames && bReduceKeys"))
	float TolerancePercentage;
};



USTRUCT(BlueprintType)
// Name of a property and control and the specific channels that make up the layer
struct FAnimLayerPropertyAndChannels
{
	GENERATED_BODY()

	FAnimLayerPropertyAndChannels() : Name(NAME_None) , Channels((uint32)EControlRigContextChannelToKey::AllTransform) {};
	
	//Name of the property or control
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	FName Name; 

	//Mask of channels for that property/control, currently not used
	uint32 Channels;
};

//Bound object/control rig and the properties/channels it is made of
//A layer will consist of a bunch of these
USTRUCT(BlueprintType)
struct FAnimLayerSelectionSet
{
	GENERATED_BODY()
	FAnimLayerSelectionSet() :BoundObject(nullptr) {};

	FAnimLayerSelectionSet& operator = (const FAnimLayerSelectionSet& Other)
	{
		BoundObject = Other.BoundObject;
		for (const TPair<FName, FAnimLayerPropertyAndChannels>& Pair : Other.Names)
		{
			Names.Add(Pair.Key, Pair.Value);
		}
		return *this;
	}

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TWeakObjectPtr<UObject> BoundObject; //bound object is either a CR or a bound sequencer object

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TMap<FName, FAnimLayerPropertyAndChannels> Names; //property/control name and channels

	bool MergeWithAnotherSelection(const FAnimLayerSelectionSet& Selection);
};

//The set with it's section
USTRUCT(BlueprintType)
struct FAnimLayerSectionItem
{
	GENERATED_BODY()
	FAnimLayerSectionItem() : Section(nullptr) {};

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	FAnimLayerSelectionSet AnimLayerSet;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TWeakObjectPtr<UMovieSceneSection> Section;
};

//individual layer items that make up the layer
USTRUCT(BlueprintType)
struct FAnimLayerItem
{
	GENERATED_BODY()
	FAnimLayerItem()  {};

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TArray< FAnimLayerSectionItem>  SectionItems;

	UPROPERTY()
	FGuid SequencerGuid;

	//make copy with new guid
	void MakeCopy(const FGuid& NewGuid, const TWeakObjectPtr<UObject>& NewObject,  FAnimLayerItem& OutCopy) const;

	//find section that matches based upon incoming section (same type and property)
	FAnimLayerSectionItem* FindMatchingSectionItem(UMovieSceneSection* InMovieSceneSection);

	void SetSectionsActive(bool bIsActive);
};

UENUM()
enum EAnimLayerType : uint32
{
	Base = 0x0,
	Additive = 0x1,
	Override = 0x2,
};
ENUM_CLASS_FLAGS(EAnimLayerType)

//state and properties of a layer
USTRUCT(BlueprintType)
struct FAnimLayerState
{

	GENERATED_BODY()

	FAnimLayerState();
	FText AnimLayerTypeToText()const;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	mutable ECheckBoxState bKeyed = ECheckBoxState::Unchecked;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	mutable ECheckBoxState bSelected = ECheckBoxState::Unchecked;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	mutable bool bActive;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	mutable bool bLock;
	
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	FText Name;
	
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	mutable double Weight;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data", meta = (Bitmask, BitmaskEnum = "/Script/ControlRigEditor.EAnimLayerType"))
	mutable int32 Type;

};

USTRUCT(BlueprintType)
struct FAnimLayerControlRigObject
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TWeakObjectPtr<UControlRig> ControlRig;
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TArray<FName>  ControlNames;
};

USTRUCT(BlueprintType)
struct FAnimLayerSceneObject
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TWeakObjectPtr<UObject> SceneObjectOrComponent;
	
	//just doing transform for now
	//UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	//TArray<FName>  PropertyNames;
};



USTRUCT(BlueprintType)
struct FAnimLayerObjects
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TArray<FAnimLayerControlRigObject> ControlRigObjects;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
	TArray<FAnimLayerSceneObject> SceneObjects;
};

UCLASS(EditInlineNew, CollapseCategories, HideDropdown)
class UAnimLayerWeightProxy : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, Interp, DisplayName = "", Category = "NoCategory", meta = (SliderExponent = "1.0"))
	double Weight = 1.0;

	//UObect overrides for setting values when weight changes
	virtual void PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent) override;
#if WITH_EDITOR
	virtual void PostEditUndo() override;
#endif
};

//for friend access to State variables directly
class UAnimLayers;
struct FAnimLayerSourceUIEntry;
struct FAnimLayersScopedSelection;

UCLASS(BlueprintType, MinimalAPI)
class UAnimLayer : public UObject
{
	GENERATED_UCLASS_BODY()
public:
	UAnimLayer() {};
	virtual void PostLoad() override;

	void GetAnimLayerObjects(FAnimLayerObjects& InLayerObjects) const;

	/** The sections that make up this layer */
	UFUNCTION(BlueprintPure, Category = "State")
	void GetSections(TArray<UMovieSceneSection*>& OutSections) const;

	/** Whether any of this layer's items reference the given section */
	bool HasSection(const UMovieSceneSection& InSection) const;

	/**
	 * Whether this layer's sections are the sections new keys go to.
	 * @return Checked if every item keys into this layer, Unchecked if none do, Undetermined if mixed. An empty Base layer is Checked.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	ECheckBoxState GetKeyed() const;

	/** Make this layer's sections the sections that new keys go to, for every control and object in the layer. */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetKeyed();

	/**
	 * Whether this layer's controls and objects are selected in the editor.
	 * @return Checked if all are selected, Unchecked if none are, Undetermined if some are.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	ECheckBoxState GetSelected() const;

	/**
	 * Select or deselect this layer's controls and objects in the editor.
	 * Raises a script error if the layer has no controls or objects.
	 * @param bInSelected Whether to select or deselect them
	 * @param bClearSelection Whether to clear the current actor, component, and control selection first
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetSelected(bool bInSelected, bool bClearSelection);

	/**
	 * Whether this layer is evaluated (not muted).
	 * Also re-syncs the layer's track rows to a single active state if they differ.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	bool GetActive() const;

	/** Mute or unmute this layer by enabling or disabling evaluation of its track rows. */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetActive(bool bInActive);

	/**
	 * Whether this layer's sections are locked.
	 * Also re-syncs the layer's sections to a single lock state if they differ.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	bool GetLock() const;

	/** Lock or unlock all of this layer's sections. */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetLock(bool bInLock);

	/** Display name of the layer, also used as its track row names. */
	UFUNCTION(BlueprintCallable, Category = "State", meta = (ScriptName = "get_display_name"))
	FText GetName() const;

	/**
	 * Rename the layer and its track rows.
	 * Raises a script error if the name is empty.
	 */
	UFUNCTION(BlueprintCallable, Category = "State", meta = (ScriptName = "set_display_name"))
	void SetName(const FText& InName);

	/**
	 * Weight of the layer at the current Sequencer time. Returns the last cached weight when no Sequencer is open.
	 * @return Weight, where 1.0 is full contribution
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	double GetWeight() const;

	/**
	 * Set the layer's weight at the current Sequencer time, keying the weight channel if it already has keys or auto-set track defaults is off.
	 * Raises a script error if no level sequence is open in Sequencer.
	 * @param InWeight Weight, where 1.0 is full contribution
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetWeight(double InWeight);

	/**
	 * Blend type of the layer: Base for the first layer, Additive or Override for the others.
	 * Also re-syncs the layer's sections to a single blend type if they differ.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	EAnimLayerType GetType() const;

	/**
	 * Set the layer's blend type.
	 * Raises a script error for an invalid type, for any type other than Base on the Base layer, or for Base on any other layer.
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SetType(EAnimLayerType LayerType);

	/**
	 * Add the controls and objects selected in Sequencer to this layer.
	 * Raises a script error if no level sequence is open in Sequencer or nothing is selected.
	 * @return True if anything was added, false if everything selected was already in the layer
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	bool AddSelectedInSequencer();

	/**
	 * Remove the controls and objects selected in Sequencer from this layer. The layer is deleted if it becomes empty.
	 * Raises a script error if no level sequence is open in Sequencer, if this is the Base layer, or if nothing is selected.
	 * @return True if anything was removed, false if nothing selected was in the layer
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	bool RemoveSelectedInSequencer();

	/**
	 * Select the weight channels of this layer's sections in Sequencer.
	 * Raises a script error if no level sequence is open in Sequencer.
	 * @param bClearSelection Whether to clear the Sequencer selection first
	 */
	UFUNCTION(BlueprintCallable, Category = "State")
	void SelectWeightChannel(bool bClearSelection);

	int32 GetAnimLayerIndex() const { return LayerIndex; }
	bool RemoveAnimLayerItem(UObject* InObject);
	void SetSelectedInList(const FAnimLayersScopedSelection& ScopedSelection, bool bInValue);
	bool GetSelectedInList() const { return bIsSelectedInList; }
	ECheckBoxState GetSelected(TSet<UObject*>& OutSelectedObjects, TMap<UControlRig*, TArray<FName>>& OutSelectedControls) const;

	//for key property status for weights
	void SetKey(TSharedPtr<ISequencer>& Sequencer, const IPropertyHandle& KeyedPropertyHandle);
	EPropertyKeyedStatus GetPropertyKeyedStatus(TSharedPtr<ISequencer>& Sequencer, const IPropertyHandle& PropertyHandle);
	
	//function to make sure we have Guids stored on the anim layers now so we can correctly keep track of spawned actors.
	void UpdateSceneObjectorGuidsForItems(ISequencer* InSequencer);

	/** Sets sequencer selection for this layer's currently selected controls */
	void ApplyControlSelectionToSequencer(bool bSelect = true) const;
	
	/** Returns true if the layer has sections that match the current editor selection */
	bool HasSectionsInCurrentEditorSelection() const;

private:

	UPROPERTY(VisibleAnywhere, Category = "Data")
	TMap<TWeakObjectPtr<UObject>, FAnimLayerItem> AnimLayerItems;

	UPROPERTY(VisibleAnywhere, Category = "Data")
	FAnimLayerState State;

	UPROPERTY(Transient)
	TObjectPtr<UAnimLayerWeightProxy> WeightProxy;
	
	//cache of index in layer array
	UPROPERTY()
	int32 LayerIndex = INDEX_NONE;

	void SetSectionToKey() const;

	/** Sets the weight without validation or a transaction; used by the weight proxy during interactive edits and undo. */
	void SetWeightInternal(double InWeight);

	/** Sets the blend type without the Base layer rules that SetType enforces. */
	void SetTypeInternal(EAnimLayerType LayerType);

	//static helper functions
	static bool IsAccepableNonControlRigObject(UObject* InObject);

	bool bIsSelectedInList = false;

	friend class UAnimLayers;
	friend class UAnimLayerWeightProxy;
	friend struct FAnimLayerSourceUIEntry;
};

/** Ordered list of the anim layers on a level sequence, stored as asset user data. Index 0 is the Base layer. */
UCLASS(BlueprintType, MinimalAPI)
class UAnimLayers : public UAssetUserData
{
	GENERATED_UCLASS_BODY()

public:
#if WITH_EDITOR
	virtual void PostEditUndo() override;
#endif
	virtual bool IsEditorOnly() const override { return true; }
	virtual void PostLoad() override;

	UPROPERTY(BlueprintReadWrite, Category = Layers)
	TArray<TObjectPtr<UAnimLayer>> AnimLayers;

	UPROPERTY()
	bool bOpenUIOnOpen = true;

	int32 GetAnimLayerIndex(UAnimLayer* InAnimLayer) const;
	//Delete the layer at Index (the Base layer at index 0 is never deleted directly). If bRemoveIfOnlyBaseLeft
	//is true and only the Base layer remains afterwards, the Base layer is removed too (its absolute sections
	//are kept). Compound operations that manage the Base layer themselves (e.g. merge/extract) pass false.
	bool DeleteAnimLayer(ISequencer* InSequencer, int32 Index, bool bRemoveIfOnlyBaseLeft = true);
	int32 DuplicateAnimLayer(ISequencer* InSequencer, int32 Index);
	//Extract the controls/objects currently selected in the editor out of the layer at Index into a new layer.
	//For a normal layer the selected items (and their keys) are removed from the source layer; for the Base Layer
	//the items are duplicated into a new Override layer and only their keys are removed from the Base Layer.
	int32 ExtractSelectedObjects(ISequencer* InSequencer, int32 Index);
	int32 AddAnimLayerFromSelection(ISequencer* InSequencer);

	//Create anim layers from the rows of the selected tracks; first Absolute section goes to the Base Layer and same-named rows share a layer.
	//If bAddToExistingLayers is unset, shows dialogs for errors and name conflicts; if set, uses it for conflicts and logs errors instead.
	static bool CreateAnimLayersFromSelectedTracks(ISequencer* InSequencer, TOptional<bool> bAddToExistingLayers = TOptional<bool>());

	void GetAnimLayerStates(TArray<FAnimLayerState>& OutStates);
	bool MergeAnimLayers(TSharedPtr<ISequencer>& InSequencerPtr, const TArray<int32>& Indices, const FMergeAnimLayerSettings* InSettings);
	bool SetPassthroughKey(ISequencer* InSequencer, int32 Index);
	bool SetKey(ISequencer* InSequencer, int32 Index);
	bool ReorderAnimLayers(ISequencer* InSequencer, int32 OldIndex, int32 NewIndex);
	//will always blend to base for now
	bool AdjustmentBlendLayers(ISequencer* InSequencer, int32 LayerIndex);

	bool IsTrackOnSelectedLayer(const UMovieSceneTrack* InTrack)const;
	
	TArray<UMovieSceneSection*> GetSelectedLayerSections() const;

	//Get
	static UAnimLayers* GetAnimLayers(ISequencer* InSequencer, bool bAddIfDoesNotExist = false);
	static UAnimLayers* GetAnimLayers(ULevelSequence* InLevelSequence, bool bAddIfDoesNotExist = false);
	static bool HasAnimLayers(ISequencer* InSequencer);

	static 	TSharedPtr<ISequencer> GetSequencerFromAsset();

public:
	DECLARE_EVENT_OneParam(UAnimLayers, FAnimLayerListChanged, UAnimLayers*);

	FAnimLayerListChanged& AnimLayerListChanged() { return OnAnimLayerListChanged; };

	/** Returns a delegate broadcast when anim outliner changed selection, both for anim layers self as well as for sequencer. */
	FSimpleMulticastDelegate& GetOnSelectionChanged() { return OnSelectionChanged; }

private:
	void AnimLayerListChangedBroadcast();
	FAnimLayerListChanged OnAnimLayerListChanged;
	void AddBaseLayer();
	bool SetKeyValueOrPassthrough(ISequencer* InSequencer, int32 Index, bool bJustValue);
	//Set the anim layer index values, if bResetSectionOrders is true we will also go through and make sure the sections are
	//also in order
	void SetAnimLayerIndices(bool bResetSectionOrders);
	//get set of tracks and their sections for each anim layer
	void GetTracksAndSections(TMap<UMovieSceneTrack*, TArray<TPair<UAnimLayer*, UMovieSceneSection*>>>& OutTracksAndOrderedSections);
	//setup track information (name, mute state etc), for sections on the track per anim layer
	void SetTrackRowForSections(const TMap<UMovieSceneTrack*, TArray<TPair<UAnimLayer*, UMovieSceneSection*>>>& TracksAndOrderedSections);
	/** A delegate broadcast when the selected layer sections changed */
	FSimpleMulticastDelegate OnSelectionChanged;

public:
	void SetUpBaseLayerSections();

	static void SetUpSectionDefaults(ISequencer* SequencerPtr, UAnimLayer* Layer, UMovieSceneTrack* InTrack, UMovieSceneSection* InSection, FMovieSceneFloatChannel* FloatChannel);
	static void SetUpControlRigSection(UMovieSceneControlRigParameterSection* InSection, TArray<FName>& ControlNames);

	/**
	 * Merge the per-control values of Section into BaseSection over Range, respecting control and transform masks.
	 * @param Increment Frame step to bake every N frames; nullptr merges on keys only.
	 */
	static void MergeControlRigSections(UMovieSceneControlRigParameterSection* BaseSection, UMovieSceneControlRigParameterSection* Section,
		const TRange<FFrameNumber>& Range, const int32* Increment);
};

/** A scope in which selection can occur in anim layers. Raises OnSelectionChanged when destructed. */
struct FAnimLayersScopedSelection
{
	FAnimLayersScopedSelection(UAnimLayers & AnimLayers)
		: WeakAnimLayers(&AnimLayers)
	{
	}

	~FAnimLayersScopedSelection()
	{
		if (WeakAnimLayers.IsValid())
		{
			WeakAnimLayers->GetOnSelectionChanged().Broadcast();
		}
	}

private:
	TWeakObjectPtr<UAnimLayers> WeakAnimLayers;
};


