// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EditorSubsystem.h"
#include "Scripting/BlackboardScriptingTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/NameTypes.h"
#include "UObject/ScriptInterface.h"

#include "BlackboardEditingSubsystem.generated.h"

class UBlackboardData;
class UBlackboardKeyType;
class UScriptStruct;

/**
 * Script and MCP access to Blackboard asset authoring: the key operations the Blackboard editor offers.
 * Every edit is one undo transaction, propagates to derived blackboards, and refreshes open editors.
 * Every failure raises a script error and leaves the asset untouched.
 * Every edit raises while Play In Editor or Simulate runs, as the Blackboard editor disables editing then.
 * Every edit that sets a reference (a parent, an enum, a struct or struct default, a base class, a default object or class, a copied or
 * applied key's settings) raises for an asset the project's asset reference filter refuses the blackboard, as the editor's pickers do.
 * SetParent, SetEnumKeyType, SetEnumKeyTypeByName, SetObjectKeyBaseClass, SetObjectKeyDefaultValue, SetClassKeyBaseClass,
 * SetClassKeyDefaultValue and SetStructKeyType also raise, unless the blackboard is itself in the transient package, for an object
 * that belongs to no asset (a transient one).
 * Every edit that adds keys to a chain (AddKey, CopyKey, SetParent) raises when the blackboard or a loaded blackboard deriving from it
 * would hold FBlackboard::InvalidKey keys or more with its parent chain.
 *
 * The blackboard's Keys and Parent properties are not exposed to script: read keys with GetKeys, GetKeyInfo and GetKeyType, and edit
 * them with the setters here, which validate what the raw properties would have accepted silently. The engine's key types have a typed
 * setter for every setting (Bool, Int, Float, String, Name, Vector, Rotator, Enum, Object, Class and Struct defaults, the enum, struct
 * and base class); any other editable setting, a plugin key type's included, goes through a script copy and ApplyKeyType.
 * Every key-type object the subsystem hands back (GetKeyType, AddKey, CopyKey, SetKeyType) is such a copy: an editable transient
 * template, named <KeyName>_ScriptCopy_<N>, whose writes reach the blackboard only through ApplyKeyType.
 * Those functions and ApplyKeyType are not exposed to AI tools: they pass objects as paths, and nothing keeps a transient copy alive
 * between two calls. AI tools read keys with GetKeys and GetKeyInfo.
 * C++ code that needs the blackboard's own object uses GetLiveKeyTypeUnsafe.
 * Rename through RenameKey so the behavior trees selecting the key follow, and copy through CopyKey so type settings survive.
 */
UCLASS(MinimalAPI)
class UBlackboardEditingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/**
	 * Adds a key to the blackboard.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName Name for the new key.
	 *   Raises when a key of that name exists in this blackboard, is inherited from a parent blackboard,
	 *   or is declared by a blackboard deriving from this one.
	 * @param KeyType A concrete key-type class the Blackboard editor's key type picker offers.
	 * @param bInstanceSynced Whether the key's value is synchronized across all instances of the blackboard.
	 * @return A script copy of the new key's key-type object, as GetKeyType returns it; configure the key through the setters or
	 *   ApplyKeyType.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardKeyType* AddKey(
		UBlackboardData* Blackboard
		, FName KeyName
		, TSubclassOf<UBlackboardKeyType> KeyType
		, bool bInstanceSynced = false);

	/**
	 * Removes one of the blackboard's own keys.
	 * Raises for an inherited or unknown key, for the AI system's persistent key while it adds one (SelfActor), and for a key the game's
	 * key update handlers (UBlackboardData::OnUpdateKeys) would re-add.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The key to remove.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void RemoveKey(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Copies a key, with its type settings, from Source's parent chain into Target.
	 * Raises for an unknown or typeless key, for a name taken in Target (own, inherited, or declared by a derived blackboard),
	 * and when Source is Target and no NewName is given.
	 * @param Source The blackboard that declares or inherits the key.
	 * @param KeyName The key to copy.
	 * @param Target The blackboard that receives the copy.
	 * @param NewName Name of the copy; None keeps KeyName, which needs Target to differ from Source.
	 * @return A script copy of the new key's key-type object, as GetKeyType returns it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardKeyType* CopyKey(
		UBlackboardData* Source
		, FName KeyName
		, UBlackboardData* Target
		, FName NewName = NAME_None);

	/**
	 * Renames one of the blackboard's own keys.
	 * Repoints the key selectors and value-or-key bindings of the behavior trees bound to it or to a derived blackboard, found through
	 * the asset registry and among the loaded assets, including selectors nested in structs and containers.
	 * Raises before any change for an inherited or unknown key, for the AI system's persistent key while it adds one (SelfActor),
	 * for a new name taken by this blackboard, inherited, or declared by a derived blackboard, when the game's key update handlers
	 * (UBlackboardData::OnUpdateKeys) would re-add the old name or drop the new one, when a bound tree is hidden or read-only, and when
	 * loading the bound trees changed the blackboard's keys.
	 * @param Blackboard The blackboard to modify.
	 * @param OldName The key to rename.
	 * @param NewName Its new name.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void RenameKey(UBlackboardData* Blackboard, FName OldName, FName NewName);

	/**
	 * Sets the blackboard's parent, whose keys it inherits; null clears it.
	 * Raises when Parent is the blackboard or derives from it, and when a key of the blackboard or of a blackboard deriving from it
	 * is already declared in the new parent chain.
	 * @param Blackboard The blackboard to modify.
	 * @param Parent The new parent, or null for none.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetParent(UBlackboardData* Blackboard, UBlackboardData* Parent);

	/**
	 * The blackboard's parent, whose keys it inherits; null when it has none.
	 * @param Blackboard The blackboard to query.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardData* GetParent(UBlackboardData* Blackboard);

	/**
	 * Sets the enum one of the blackboard's own Enum keys holds; the key's default value resets to 0.
	 * Raises for an unknown or inherited key, a key that is not an Enum key, a null enum, and an enum with entries an Enum key cannot
	 * hold (outside 0..255), naming them.
	 * @param Blackboard The blackboard declaring the key.
	 * @param KeyName The Enum key.
	 * @param Enum The enum to hold. A C++ enum is also recorded by name, as the editor's EnumName field does; a user-defined enum asset is not.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetEnumKeyType(UBlackboardData* Blackboard, FName KeyName, UEnum* Enum);

	/**
	 * Sets the enum one of the blackboard's own Enum keys holds to a C++ enum found by name, as the editor's EnumName field finds it;
	 * the key records the enum's name.
	 * Raises as SetEnumKeyType does, and when no enum of that name exists.
	 * @param Blackboard The blackboard declaring the key.
	 * @param KeyName The Enum key.
	 * @param EnumName Name of the enum, "EMyEnum" or its full path; a short name finds the native enum first.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetEnumKeyTypeByName(UBlackboardData* Blackboard, FName KeyName, const FString& EnumName);

	/**
	 * Sets the default value of one of the blackboard's own Enum keys to an entry of its enum.
	 * Raises for an unknown or inherited key, a key that is not an Enum key or holds no enum, an entry the enum does not have (listing
	 * its entries), an entry hidden from the editor's enum pickers (Hidden metadata), and an entry whose value the key cannot hold.
	 * @param Blackboard The blackboard declaring the key.
	 * @param KeyName The Enum key.
	 * @param EntryName The entry, "Succeeded" or "EBTNodeResult::Succeeded".
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetEnumKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, FName EntryName);

	/**
	 * The enum an Enum key of the blackboard, own or inherited, holds; null when it holds none.
	 * Raises for an unknown key and a key that is not an Enum key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Enum key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UEnum* GetEnumKeyType(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The default value of an Enum key of the blackboard, own or inherited, as the qualified name of the first entry of its enum with
	 * that value ("EBTNodeResult::Succeeded"); None when the key holds no enum or the value matches no entry.
	 * Raises for an unknown key and a key that is not an Enum key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Enum key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API FName GetEnumKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Describes one key of the blackboard, own or inherited.
	 * Raises when no blackboard in the chain declares it.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API FBlackboardKeyInfo GetKeyInfo(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Describes the blackboard's keys.
	 * @param Blackboard The blackboard to query.
	 * @param bIncludeInherited Whether the parent chain's keys are included, after this blackboard's own.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API TArray<FBlackboardKeyInfo> GetKeys(UBlackboardData* Blackboard, bool bIncludeInherited = false);

	/**
	 * A copy of the key-type object of one key of the blackboard, own or inherited, to read its settings or edit them for ApplyKeyType.
	 * Raises when no blackboard in the chain declares the key; null for a key without a type.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The key.
	 * @return A script copy in the transient package, a new one per call: an editable template whose writes reach the blackboard only
	 *   through ApplyKeyType. A set_editor_property on it inside an open editor transaction records the copy in that transaction,
	 *   which keeps it alive as long as the undo history does.
	 *   C++ code that needs the blackboard's own object uses GetLiveKeyTypeUnsafe.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardKeyType* GetKeyType(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The key-type object one key of the blackboard, own or inherited, holds: the blackboard's own subobject, not a copy. Not exposed to
	 * script, which reads through GetKeyType's copy.
	 * A write to it gets none of the setters' validation, transaction, write-access check or notification of the blackboard and its
	 * derived blackboards; edit keys through the setters.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The key.
	 * @return The key-type object; null for a null blackboard, a key no blackboard in the chain declares, and a key without a type.
	 */
	static BEHAVIORTREEEDITOR_API UBlackboardKeyType* GetLiveKeyTypeUnsafe(const UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Writes the settings edited on Edited, a script copy GetKeyType, AddKey, CopyKey or SetKeyType returned, onto one of the
	 * blackboard's own keys, as one undoable edit that propagates to derived blackboards.
	 * A copy pushes only its own edits: a setting is written when the copy changed it since it was made or since it last applied it,
	 * and the key does not already hold that value; each write is followed by the key type's PostEditChangeProperty on the key.
	 * A property that is not an editable setting (no CPF_Edit), such as derived state the copy's own PostEditChangeProperty computed, is
	 * ignored however it differs: it is never written, and the key recomputes its own.
	 * A copy can be edited and applied again. A setting it applied and did not edit since is written again only when the key holds
	 * the value it had just before that apply, which is taken as the apply undone, whoever set it back, provided that apply changed
	 * the key; any other value on the key, an external change or the key type normalising the applied value, is kept. So an
	 * unchanged copy re-writes a setting only after its most recent apply of it was undone.
	 * The copy keeps transient duplicates of the key type as baselines, for as long as the copy lives; a copy held by the undo
	 * history keeps them that long too.
	 * Raises, writing nothing, for a null Blackboard or Edited; for a blackboard hidden or read-only in this editor, and while Play In
	 * Editor or Simulate runs; for an unknown or inherited key; for an Edited that is not a script copy, copies another key, or
	 * predates a retype of this one; for an edited setting someone else changed on the key since the copy was made or last applied
	 * it, unless the key is back at its value from before this copy's last apply, which counts as that apply undone, as above;
	 * for a setting to write that has its own setter (ScriptNoExport), is not an editable key-type setting, is the deprecated
	 * NativeEnum key's EnumName, or that the property editor would not let the user edit in the copy's state (CanEditChange,
	 * EditCondition); and for a reference the project's asset reference filter refuses.
	 * @param Blackboard The blackboard declaring the key; a copy of an inherited key applies on the blackboard that declares it.
	 * @param KeyName The key.
	 * @param Edited The script copy holding the new settings.
	 * @return Whether any setting was written: false when there was nothing to write, which opens no transaction.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API bool ApplyKeyType(UBlackboardData* Blackboard, FName KeyName, UBlackboardKeyType* Edited);

	/**
	 * Retypes one of the blackboard's own keys: a new key-type object of KeyType, with that class's default settings, replaces the old one.
	 * Raises for an unknown or inherited key, for the AI system's persistent key while it adds one (SelfActor), and for a class that is
	 * not a concrete BlackboardKeyType the Blackboard editor's key type picker offers.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The key.
	 * @param KeyType A concrete key-type class the Blackboard editor's key type picker offers.
	 * @return A script copy of the new key-type object, as GetKeyType returns it; configure the key through the setters or ApplyKeyType.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardKeyType* SetKeyType(UBlackboardData* Blackboard, FName KeyName, TSubclassOf<UBlackboardKeyType> KeyType);

	/**
	 * Sets whether one of the blackboard's own keys is synchronized across all instances of the blackboard.
	 * Raises for an unknown or inherited key and for the AI system's persistent key while it adds one (SelfActor).
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The key.
	 * @param bInstanceSynced The new setting.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetKeyInstanceSynced(UBlackboardData* Blackboard, FName KeyName, bool bInstanceSynced);

	/**
	 * Sets the description of one of the blackboard's own keys, shown in the Blackboard editor.
	 * Raises for an unknown or inherited key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The key.
	 * @param Description The new description; empty clears it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetKeyDescription(UBlackboardData* Blackboard, FName KeyName, const FString& Description);

	/**
	 * Sets the category of one of the blackboard's own keys, which groups keys in the Blackboard editor.
	 * Raises for an unknown or inherited key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The key.
	 * @param Category The new category; None clears it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetKeyCategory(UBlackboardData* Blackboard, FName KeyName, FName Category);

	/**
	 * Sets the default value of one of the blackboard's own Bool keys.
	 * Raises for an unknown or inherited key and a key that is not a Bool key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Bool key.
	 * @param Default The new default.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetBoolKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, bool Default);

	/**
	 * Sets the default value of one of the blackboard's own Int keys.
	 * Raises for an unknown or inherited key and a key that is not an Int key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Int key.
	 * @param Default The new default.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetIntKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, int32 Default);

	/**
	 * Sets the default value of one of the blackboard's own Float keys.
	 * Raises for an unknown or inherited key and a key that is not a Float key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Float key.
	 * @param Default The new default.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetFloatKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, float Default);

	/**
	 * Sets the default value of one of the blackboard's own String keys.
	 * Raises for an unknown or inherited key and a key that is not a String key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The String key.
	 * @param Default The new default.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetStringKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, const FString& Default);

	/**
	 * Sets the default value of one of the blackboard's own Name keys.
	 * Raises for an unknown or inherited key and a key that is not a Name key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Name key.
	 * @param Default The new default.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetNameKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, FName Default);

	/**
	 * Sets the default value of one of the blackboard's own Vector keys, and whether the key starts with it.
	 * Raises for an unknown or inherited key and a key that is not a Vector key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Vector key.
	 * @param Default The new default.
	 * @param bUseDefaultValue Whether the key starts with Default; false leaves it unset (invalid) until written, as the editor's toggle does.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetVectorKeyDefaultValue(
		UBlackboardData* Blackboard
		, FName KeyName
		, const FVector& Default
		, bool bUseDefaultValue = true);

	/**
	 * Sets the default value of one of the blackboard's own Rotator keys, and whether the key starts with it.
	 * Raises for an unknown or inherited key and a key that is not a Rotator key.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Rotator key.
	 * @param Default The new default.
	 * @param bUseDefaultValue Whether the key starts with Default; false leaves it unset (invalid) until written, as the editor's toggle does.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetRotatorKeyDefaultValue(
		UBlackboardData* Blackboard
		, FName KeyName
		, const FRotator& Default
		, bool bUseDefaultValue = true);

	/**
	 * The base class of an Object key of the blackboard, own or inherited.
	 * Raises for an unknown key and a key that is not an Object key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Object key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UClass* GetObjectKeyBaseClass(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The default object of an Object key of the blackboard, own or inherited; null when it has none.
	 * Raises for an unknown key and a key that is not an Object key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Object key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UObject* GetObjectKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The base class of a Class key of the blackboard, own or inherited.
	 * Raises for an unknown key and a key that is not a Class key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Class key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UClass* GetClassKeyBaseClass(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The default class of a Class key of the blackboard, own or inherited; null when it has none.
	 * Raises for an unknown key and a key that is not a Class key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Class key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UClass* GetClassKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Sets the base class of one of the blackboard's own Object keys; a default object no longer of that class is cleared.
	 * Raises for an unknown or inherited key, a key that is not an Object key, the AI system's persistent key while it adds one
	 * (SelfActor), and a null class.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Object key.
	 * @param BaseClass The class the key's values must be instances of.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetObjectKeyBaseClass(UBlackboardData* Blackboard, FName KeyName, UClass* BaseClass);

	/**
	 * Sets the default object of one of the blackboard's own Object keys.
	 * Raises for an unknown or inherited key, a key that is not an Object key, a default that is not an instance of the key's base class,
	 * and a default that is not an asset (a transient object, an actor or a subobject), which the editor's picker does not offer.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Object key.
	 * @param Default The new default; null clears it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetObjectKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, UObject* Default);

	/**
	 * Sets the base class of one of the blackboard's own Class keys; a default class no longer deriving from it is cleared.
	 * Raises for an unknown or inherited key, a key that is not a Class key, and a null class.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Class key.
	 * @param BaseClass The class the key's values must derive from.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetClassKeyBaseClass(UBlackboardData* Blackboard, FName KeyName, UClass* BaseClass);

	/**
	 * Sets the default class of one of the blackboard's own Class keys.
	 * Raises for an unknown or inherited key, a key that is not a Class key, a default that does not derive from the key's base class,
	 * and a class the editor's class picker does not offer (deprecated, hidden, transient, or a Blueprint compilation intermediate).
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Class key.
	 * @param Default The new default; null clears it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetClassKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, UClass* Default);

	/**
	 * The struct a Struct key of the blackboard, own or inherited, holds; null when it holds none.
	 * Raises for an unknown key and a key that is not a Struct key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Struct key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UScriptStruct* GetStructKeyType(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * The default value of a Struct key of the blackboard, own or inherited; empty when the key holds no struct.
	 * Raises for an unknown key and a key that is not a Struct key.
	 * @param Blackboard The blackboard to query.
	 * @param KeyName The Struct key.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API FInstancedStruct GetStructKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName);

	/**
	 * Sets the struct one of the blackboard's own Struct keys holds; the default value becomes that struct's defaults, and a key that
	 * already holds Struct is left as it is.
	 * Raises for an unknown or inherited key, a key that is not a Struct key, and a null struct.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Struct key.
	 * @param Struct The struct the key's values are instances of.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetStructKeyType(UBlackboardData* Blackboard, FName KeyName, UScriptStruct* Struct);

	/**
	 * Sets the default value of one of the blackboard's own Struct keys.
	 * Raises for an unknown or inherited key, a key that is not a Struct key or holds no struct, and an empty default or one of another
	 * struct than the key's.
	 * @param Blackboard The blackboard to modify.
	 * @param KeyName The Struct key.
	 * @param Default The new default, an instance of the key's struct.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API void SetStructKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, const FInstancedStruct& Default);

	/**
	 * Lists the blackboard's key names.
	 * @param Blackboard The blackboard to query.
	 * @param bIncludeInherited Whether the parent chain's keys are included, after this blackboard's own.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API TArray<FName> GetKeyNames(UBlackboardData* Blackboard, bool bIncludeInherited = false);

	/**
	 * Finds the blackboard in the parent chain, Blackboard included, that declares the key.
	 * Raises when no blackboard in the chain declares it.
	 * @param Blackboard The blackboard whose chain is searched.
	 * @param KeyName The key to find.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Blackboard")
	static BEHAVIORTREEEDITOR_API UBlackboardData* GetKeyOwner(UBlackboardData* Blackboard, FName KeyName);

	//~ Begin IToolsetProvider
	BEHAVIORTREEEDITOR_API virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider
};
