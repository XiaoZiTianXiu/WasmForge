// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/Interface.h"
#include "MovieSceneSignedObject.h"
#include "Serialization/StructuredArchive.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/SubclassOf.h"
#include "Templates/Tuple.h"
#include "MovieSceneDecorationContainer.generated.h"

class UMovieScene;
class UMovieSceneSection;

namespace UE::MovieScene
{

/** Resolve the UClass used to search for a decoration of the given UObject type */
template<typename DecorationType>
UClass* GetDecorationClass()
{
	static_assert(TModels_V<CStaticClassProvider, DecorationType>, "Decoration type must provide StaticClass()");
	return DecorationType::StaticClass();
}

/** True when the decoration type is stored as a UObject rather than an instanced struct */
template<typename DecorationType>
inline constexpr bool IsObjectDecoration = TIsDerivedFrom<DecorationType, UObject>::Value || TIsIInterface<DecorationType>::Value;

} // namespace UE::MovieScene

/** Holds a UObject decoration inside a decoration entry, so that object and struct decorations can share one array */
USTRUCT()
struct FMovieSceneDecorationObject
{
	GENERATED_BODY()

	FMovieSceneDecorationObject() = default;
	explicit FMovieSceneDecorationObject(UObject* const InDecoration)
		: Decoration(InDecoration)
	{}

	UPROPERTY()
	TObjectPtr<UObject> Decoration;
};

/**
 * A single entry in a decoration container. Struct decorations are stored directly, while UObject
 * decorations are wrapped in an FMovieSceneDecorationObject. An entry may also be empty, which
 * happens when a null decoration is upgraded from the legacy object array.
 */
USTRUCT()
struct FMovieSceneDecorationEntry
{
	GENERATED_BODY()

	/**
	 * Load an entry that was saved as a plain object pointer, from before decorations were stored as
	 * instanced structs. A saved null pointer leaves the entry empty. Returns false for any other
	 * saved type, which leaves the entry untouched.
	 */
	bool SerializeFromMismatchedTag(const FPropertyTag& InPropertyTag, FStructuredArchive::FSlot InSlot);

	/**
	 * Retrieve the UObject decoration held by this entry. Returns null when the entry is empty or holds a struct decoration.
	 */
	MOVIESCENE_API UObject* GetDecorationObject() const;

	UPROPERTY()
	FInstancedStruct Struct;
};

template<>
struct TStructOpsTypeTraits<FMovieSceneDecorationEntry> : public TStructOpsTypeTraitsBase2<FMovieSceneDecorationEntry>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true
	};
};

/**
 * Storage for the decorations on a movie scene, track or section. At most one decoration of any given
 * type is held.
 *
 * A pointer to a struct decoration is only valid until that decoration is removed, because removal frees
 * the storage the instanced struct owns.
 */
USTRUCT()
struct FMovieSceneDecorationContainer
{
	GENERATED_BODY()

	/**
	 * Find the UObject decoration of a particular class. Struct decorations are never returned.
	 * @param InClass - The class of the decoration to find.
	 * @return The first decoration that is of that class or derives from it, otherwise null.
	 */
	MOVIESCENE_API UObject* FindDecoration(const TSubclassOf<UObject>& InClass) const;

	/**
	 * Find the decoration of a particular type, which may be a UObject class or a USTRUCT.
	 * A UObject decoration comes back mutable because it owns its own transactional state, but a struct
	 * decoration lives inside this container, so a const container only hands one out for reading.
	 * A UObject decoration also matches derived classes, but a struct decoration only matches its exact type.
	 * @return The decoration, otherwise null.
	 */
	template<typename DecorationType>
	auto FindDecoration() const
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be looked up. Name the concrete decoration class instead.");

		if constexpr (UE::MovieScene::IsObjectDecoration<DecorationType>)
		{
			UObject* const Found = FindDecoration(UE::MovieScene::GetDecorationClass<DecorationType>());
			return CastChecked<DecorationType>(Found, ECastCheckedType::NullAllowed);
		}
		else
		{
			const DecorationType* Result = nullptr;
			for (const FMovieSceneDecorationEntry& DecorationEntry : Decorations)
			{
				if (DecorationEntry.Struct.GetScriptStruct() == DecorationType::StaticStruct())
				{
					Result = DecorationEntry.Struct.GetPtr<DecorationType>();
					break;
				}
			}

			return Result;
		}
	}

	/**
	 * Find the decoration of a particular type in order to write to it.
	 * Writing to a struct decoration through the returned pointer neither transacts the change nor marks
	 * the owner as changed, so the caller is responsible for both.
	 * A UObject decoration also matches derived classes, but a struct decoration only matches its exact type.
	 * @return The decoration, otherwise null.
	 */
	template<typename DecorationType>
	DecorationType* FindDecoration()
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be looked up. Name the concrete decoration class instead.");

		if constexpr (UE::MovieScene::IsObjectDecoration<DecorationType>)
		{
			UObject* const Found = FindDecoration(UE::MovieScene::GetDecorationClass<DecorationType>());
			return CastChecked<DecorationType>(Found, ECastCheckedType::NullAllowed);
		}
		else
		{
			for (FMovieSceneDecorationEntry& DecorationEntry : Decorations)
			{
				if (DecorationEntry.Struct.GetScriptStruct() == DecorationType::StaticStruct())
				{
					return DecorationEntry.Struct.GetMutablePtr<DecorationType>();
				}
			}

			return nullptr;
		}
	}

	/**
	 * Add an existing UObject as a decoration. Does nothing if a decoration of the same class is already
	 * present, or if the decoration does not live in the same package as Outer.
	 * @param InDecoration - The decoration to add. Must not be null.
	 * @param InOuter - The object that owns this container. Must not be null.
	 * @param InEvent - Called with the decoration once it has been added.
	 */
	MOVIESCENE_API void AddDecoration(UObject* InDecoration, UObject* InOuter, TFunctionRef<void(UObject*)> InEvent);

	/**
	 * Find the UObject decoration of a particular class, creating a transactional one if there is none.
	 * @param InClass - The class of the decoration to find or create.
	 * @param InOuter - The object that will own a newly created decoration.
	 * @param InEvent - Called with the decoration only when one had to be created.
	 * @return The decoration that was found or created.
	 */
	MOVIESCENE_API UObject* GetOrCreateDecoration(const TSubclassOf<UObject>& InClass, UObject* InOuter, TFunctionRef<void(UObject*)> InEvent);

	/**
	 * Find the UObject decoration of a particular type, creating a transactional one inside InOuter if
	 * there is none.
	 * @param InOuter - The object that will own a newly created decoration.
	 * @param InEvent - Called with the decoration only when one had to be created.
	 * @param bOutCreated - Optionally receives whether a decoration had to be created.
	 * @return The decoration that was found or created, which is never null.
	 */
	template<typename DecorationType>
	DecorationType* GetOrCreateDecoration(UObject* InOuter, TFunctionRef<void(UObject*)> InEvent, bool* bOutCreated = nullptr)
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be created. Add the concrete decoration class instead.");
		static_assert(UE::MovieScene::IsObjectDecoration<DecorationType>, "A struct decoration has no outer and no event. Call the overload that takes neither.");

		const TSubclassOf<UObject> SearchClass = UE::MovieScene::GetDecorationClass<DecorationType>();

		bool bCreated = false;

		UObject* const DecorationObject = GetOrCreateDecoration(SearchClass, InOuter, [&InEvent, &bCreated](UObject* NewDecoration)
			{
				bCreated = true;
				InEvent(NewDecoration);
			});

		if (bOutCreated)
		{
			*bOutCreated = bCreated;
		}

		return CastChecked<DecorationType>(DecorationObject);
	}

	/**
	 * Find the struct decoration of a particular type, adding a default-constructed one if there is none.
	 * @param bOutCreated - Optionally receives whether a decoration had to be created.
	 * @return The decoration that was found or created, which is never null.
	 */
	template<typename DecorationType>
	DecorationType* GetOrCreateDecoration(bool* bOutCreated = nullptr)
	{
		static_assert(!UE::MovieScene::IsObjectDecoration<DecorationType>, "A UObject decoration needs an outer to be created in. Call the overload that takes one.");
		static_assert(TModels_V<CStaticStructProvider, DecorationType>, "Decoration type must provide StaticStruct()");

		if (DecorationType* const ExistingDecoration = FindDecoration<DecorationType>())
		{
			if (bOutCreated)
			{
				*bOutCreated = false;
			}

			return ExistingDecoration;
		}

		FMovieSceneDecorationEntry& AddedDecorationEntry = Decorations.AddDefaulted_GetRef();
		DecorationType& OutStruct = AddedDecorationEntry.Struct.InitializeAs<DecorationType>();

		if (bOutCreated)
		{
			*bOutCreated = true;
		}

		return &OutStruct;
	}

	/**
	 * Remove every UObject decoration of a particular class, if any are present. The remaining
	 * decorations may end up in a different order.
	 * @param InClass - The class of the decorations to remove.
	 * @param InEvent - Called with each decoration once every one of them has been removed.
	 */
	MOVIESCENE_API void RemoveDecoration(const TSubclassOf<UObject>& InClass, TFunctionRef<void(UObject*)> InEvent);

	/**
	 * Remove every struct decoration of a particular type, if any are present. The remaining decorations
	 * may end up in a different order.
	 * @param InStruct - The struct type of the decorations to remove.
	 * @return True if a decoration was removed
	 */
	MOVIESCENE_API bool RemoveDecoration(const UScriptStruct* const InStruct);

	/**
	 * Remove every UObject decoration of a particular type, if any are present, including those of derived
	 * classes. The remaining decorations may end up in a different order.
	 * @param InEvent - Called with each decoration once every one of them has been removed.
	 */
	template<typename DecorationType>
	void RemoveDecoration(TFunctionRef<void(UObject*)> InEvent)
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be removed. Name the concrete decoration class instead.");
		static_assert(UE::MovieScene::IsObjectDecoration<DecorationType>, "A struct decoration has no event. Call the overload that takes none.");

		RemoveDecoration(UE::MovieScene::GetDecorationClass<DecorationType>(), InEvent);
	}

	/**
	 * Remove every struct decoration of a particular type, if any are present. The remaining decorations may
	 * end up in a different order. A struct decoration only matches its exact type.
	 */
	template<typename DecorationType>
	void RemoveDecoration()
	{
		static_assert(!UE::MovieScene::IsObjectDecoration<DecorationType>, "A UObject decoration removal has to be notified. Call the overload that takes an event.");
		static_assert(TModels_V<CStaticStructProvider, DecorationType>, "Decoration type must provide StaticStruct()");

		RemoveDecoration(DecorationType::StaticStruct());
	}

	/**
	 * Retrieve a copy of the UObject decorations. Struct decorations are excluded and null
	 * entries are skipped. Prefer ForEachObjectDecoration where the copy is not needed.
	 */
	MOVIESCENE_API TArray<TObjectPtr<UObject>> GetDecorationObjects() const;

	UE_DEPRECATED(5.9, "Decorations are no longer stored as a contiguous object array. Use GetDecorationObjects, which returns a copy.")
	MOVIESCENE_API TArray<TObjectPtr<UObject>> GetDecorations() const;

	/**
	 * Invoke a callback for every UObject decoration, skipping struct and null entries.
	 * The callback must not add or remove decorations, because the entries are walked in place.
	 */
	MOVIESCENE_API void ForEachObjectDecoration(TFunctionRef<void(UObject*)> InCallback) const;

	/**
	 * Invoke a callback for every UObject decoration matching the given class or interface, skipping
	 * struct, null and non-matching entries. The callback must not add or remove decorations,
	 * because the entries are walked in place.
	 */
	template<typename DecorationType>
	void ForEachObjectDecoration(TFunctionRef<void(DecorationType*)> InCallback) const
	{
		static_assert(UE::MovieScene::IsObjectDecoration<DecorationType>, "Only a UObject class or an interface can be matched. A struct decoration is not stored as an object.");

		ForEachObjectDecoration([&InCallback](UObject* const InDecoration)
			{
				if (DecorationType* const TypedDecoration = Cast<DecorationType>(InDecoration))
				{
					InCallback(TypedDecoration);
				}
			});
	}

	/**
	 * Invoke a callback for every UObject decoration, skipping struct and null entries. Return false
	 * from the callback to stop the walk early. The callback must not add or remove decorations,
	 * because the entries are walked in place.
	 */
	MOVIESCENE_API void ForEachObjectDecorationBreakable(TFunctionRef<bool(UObject*)> InCallback) const;

	/**
	 * Retrieve all decoration entries, including struct decorations. Entries may be empty,
	 * so check FMovieSceneDecorationEntry::Struct before dereferencing it.
	 */
	TConstArrayView<FMovieSceneDecorationEntry> GetDecorationEntries() const
	{
		return Decorations;
	}

	/**
	 * Remove every entry holding a null UObject decoration, along with any empty entry left behind by an
	 * older save. Struct decorations are kept.
	 * @return True if an entry was removed
	 */
	MOVIESCENE_API bool RemoveNulls();

protected:

	UPROPERTY()
	TArray<FMovieSceneDecorationEntry> Decorations;

private:

	friend class UMovieSceneDecorationContainerObject;

	/**
	 * Move every entry holding an RF_Transient UObject decoration out of this container, keeping the
	 * order of the rest.
	 * @return The removed entries, each paired with the index it was removed from, in ascending index order
	 */
	TArray<TPair<int32, FMovieSceneDecorationEntry>> ExtractTransientDecorations();

	/**
	 * Put entries from ExtractTransientDecorations back at the indices they came from, clamped to the
	 * current size.
	 * @param bInDropReloadedClasses - Set after the container has been reloaded, to drop an entry when a
	 *                                 decoration of exactly the same class was loaded in its place.
	 * @return The decorations that were dropped
	 */
	TArray<UObject*> RestoreTransientDecorations(TArray<TPair<int32, FMovieSceneDecorationEntry>>&& InEntries, const bool bInDropReloadedClasses);
};

/**
 * An object that can own decorations, either as UObjects or as plain USTRUCTs.
 *
 * Only UObject decorations participate in the add/remove notifications, the muted and disabled
 * sets, and the editor's decoration UI. Struct decorations are storage only, and are reached
 * through the templated FindDecoration, GetOrCreateDecoration and RemoveDecoration overloads.
 *
 * Adding or removing a decoration marks this object as changed, but does not transact the change, so a
 * caller that needs undo to restore it calls Modify on this object first. Writing to an existing
 * decoration does neither.
 */
UCLASS(DefaultToInstanced, MinimalAPI)
class UMovieSceneDecorationContainerObject
	: public UMovieSceneSignedObject
{
	GENERATED_BODY()

public:

	/**
	 * Find the UObject decoration of a particular class. Struct decorations are never returned.
	 * @param InClass - The class of the decoration to find.
	 * @return The first decoration that is of that class or derives from it, otherwise null.
	 */
	UObject* FindDecoration(const TSubclassOf<UObject>& InClass) const
	{
		return Decorations.FindDecoration(InClass);
	}

	/**
	 * Find the decoration of a particular type, which may be a UObject class or a USTRUCT.
	 * A UObject decoration comes back mutable because it owns its own transactional state, but a struct
	 * decoration lives inside this object, so a const object only hands one out for reading.
	 * A UObject decoration also matches derived classes, but a struct decoration only matches its exact type.
	 * @return The decoration, otherwise null.
	 */
	template<typename DecorationType>
	auto FindDecoration() const
	{
		return Decorations.FindDecoration<DecorationType>();
	}

	/**
	 * Find the decoration of a particular type in order to write to it.
	 * Writing to a struct decoration through the returned pointer does not mark this object as changed,
	 * so the caller is responsible for calling MarkAsChanged itself.
	 * A UObject decoration also matches derived classes, but a struct decoration only matches its exact type.
	 * @return The decoration, otherwise null.
	 */
	template<typename DecorationType>
	DecorationType* FindDecoration()
	{
		return Decorations.FindDecoration<DecorationType>();
	}

	/**
	 * Add an existing UObject as a decoration, marking this object as changed once it has been added.
	 * Does nothing if a decoration of the same class is already present, or if the decoration does not
	 * live in this object's package.
	 */
	MOVIESCENE_API void AddDecoration(UObject* const InDecoration);

	/**
	 * Find the UObject decoration of a particular class, creating a transactional one owned by this
	 * object if there is none. Creating one marks this object as changed.
	 * @param InClass - The class of the decoration to find or create.
	 * @return The decoration that was found or created.
	 */
	MOVIESCENE_API UObject* GetOrCreateDecoration(const TSubclassOf<UObject>& InClass);

	/**
	 * Find the decoration of a particular type, adding one if there is none. Adding a struct decoration
	 * marks this object as changed.
	 * @return The decoration that was found or created, which is never null.
	 */
	template<typename DecorationType>
	DecorationType* GetOrCreateDecoration()
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be created. Add the concrete decoration class instead.");

		if constexpr (UE::MovieScene::IsObjectDecoration<DecorationType>)
		{
			return CastChecked<DecorationType>(GetOrCreateDecoration(UE::MovieScene::GetDecorationClass<DecorationType>()));
		}
		else
		{
			static_assert(TModels_V<CStaticStructProvider, DecorationType>, "Decoration type must provide StaticStruct()");

			bool bCreated = false;

			DecorationType* const Result = Decorations.GetOrCreateDecoration<DecorationType>(&bCreated);
			if (bCreated)
			{
				MarkAsChanged();
			}

			return Result;
		}
	}

	/**
	 * Remove every UObject decoration of a particular class, if any are present, dropping each one from
	 * the muted and disabled sets. A removal marks this object as changed.
	 * @param InClass - The class of the decorations to remove.
	 */
	MOVIESCENE_API void RemoveDecoration(const TSubclassOf<UObject>& InClass);

	/**
	 * Remove one section hosted by a section-provider decoration on this container. A decoration that hosts
	 * several sections keeps the others; removing the only section, or a section of a decoration limited to one,
	 * removes the decoration.
	 * @return False, changing nothing, when the section is not hosted by a decoration on this container.
	 */
	MOVIESCENE_API bool RemoveDecorationSection(UMovieSceneSection& Section);

	/**
	 * Remove every decoration of a particular type, if any are present. Removing a struct decoration
	 * marks this object as changed.
	 * UObject decorations of derived classes are removed too, but a struct decoration only matches its exact type.
	 */
	template<typename DecorationType>
	void RemoveDecoration()
	{
		static_assert(!TIsIInterface<DecorationType>::Value, "Interface types cannot be removed. Name the concrete decoration class instead.");

		if constexpr (UE::MovieScene::IsObjectDecoration<DecorationType>)
		{
			RemoveDecoration(UE::MovieScene::GetDecorationClass<DecorationType>());
		}
		else
		{
			static_assert(TModels_V<CStaticStructProvider, DecorationType>, "Decoration type must provide StaticStruct()");

			if (Decorations.RemoveDecoration(DecorationType::StaticStruct()))
			{
				MarkAsChanged();
			}
		}
	}

	/**
	 * Retrieve a copy of the UObject decorations. Struct decorations are excluded and null
	 * entries are skipped. Prefer ForEachObjectDecoration where the copy is not needed.
	 */
	TArray<TObjectPtr<UObject>> GetDecorationObjects() const
	{
		return Decorations.GetDecorationObjects();
	}

	UE_DEPRECATED(5.9, "Decorations are no longer stored as a contiguous object array. Use GetDecorationObjects, which returns a copy.")
	TArray<TObjectPtr<UObject>> GetDecorations() const
	{
		return Decorations.GetDecorationObjects();
	}

	/**
	 * Invoke a callback for every UObject decoration, skipping struct and null entries.
	 * The callback must not add or remove decorations, because the entries are walked in place.
	 */
	void ForEachObjectDecoration(TFunctionRef<void(UObject*)> InCallback) const
	{
		Decorations.ForEachObjectDecoration(InCallback);
	}

	/**
	 * Invoke a callback for every UObject decoration matching the given class or interface, skipping
	 * struct, null and non-matching entries. The callback must not add or remove decorations,
	 * because the entries are walked in place.
	 */
	template<typename DecorationType>
	void ForEachObjectDecoration(TFunctionRef<void(DecorationType*)> InCallback) const
	{
		Decorations.ForEachObjectDecoration<DecorationType>(InCallback);
	}

	/**
	 * Invoke a callback for every UObject decoration, skipping struct and null entries. Return false
	 * from the callback to stop the walk early. The callback must not add or remove decorations,
	 * because the entries are walked in place.
	 */
	void ForEachObjectDecorationBreakable(TFunctionRef<bool(UObject*)> InCallback) const
	{
		Decorations.ForEachObjectDecorationBreakable(InCallback);
	}

	/**
	 * Retrieve all decoration entries, including struct decorations. Entries may be empty,
	 * so check FMovieSceneDecorationEntry::Struct before dereferencing it.
	 */
	TConstArrayView<FMovieSceneDecorationEntry> GetDecorationEntries() const
	{
		return Decorations.GetDecorationEntries();
	}

	/**
	 * Add the classes of decoration that a user is allowed to add to this object to OutClasses. Existing
	 * entries are left alone.
	 */
	void GetCompatibleUserDecorations(TSet<UClass*>& OutClasses) const
	{
		GetCompatibleUserDecorationsImpl(OutClasses);
	}

	// Returns true if the decoration is muted. Muting is not saved, so it only lasts for the session.
	MOVIESCENE_API bool IsDecorationMuted(const UObject* const InDecoration) const;

	// Mute or unmute a decoration, marking this object as changed if that changed anything
	MOVIESCENE_API void SetDecorationMuted(UObject* const InDecoration, const bool bInMuted);

	// Returns true if the decoration is disabled. Disabling is saved with this object.
	MOVIESCENE_API bool IsDecorationDisabled(const UObject* const InDecoration) const;

	// Disable or enable a decoration. A change is transacted and marks this object as changed.
	MOVIESCENE_API void SetDecorationDisabled(UObject* const InDecoration, const bool bInDisabled);

	// Returns true if the decoration is neither muted nor disabled
	MOVIESCENE_API bool IsDecorationActive(const UObject* const InDecoration) const;

	// Returns only decorations that are neither muted nor disabled
	MOVIESCENE_API TArray<UObject*> GetActiveDecorations() const;

	/**
	 * Call OnReconstruct on every decoration that implements IMovieSceneLifetimeDecoration.
	 * @note This may get called multiple times on the same decorations
	 */
	MOVIESCENE_API void ReconstructLifetimeDecorations(UMovieScene* const InMovieScene);

	/** Call OnDestroy on every decoration that implements IMovieSceneLifetimeDecoration */
	MOVIESCENE_API void DestroyLifetimeDecorations(UMovieScene* const InMovieScene);

protected:
	//~ Begin UObject
	MOVIESCENE_API virtual void Serialize(FArchive& Ar) override;
	//~ End UObject

	// Called once a UObject decoration has been added to this object
	virtual void OnDecorationAdded(UObject* const InDecoration) {}

	// Called once a UObject decoration has been removed from this object
	virtual void OnDecorationRemoved(UObject* const InDecoration) {}

	// Add the classes of decoration that a user is allowed to add to this object to OutClasses
	virtual void GetCompatibleUserDecorationsImpl(TSet<UClass*>& OutClasses) const {}

	/** Array of decorations for this movie scene */
	UPROPERTY(EditAnywhere, Category = "Modifiers")
	FMovieSceneDecorationContainer Decorations;

	UPROPERTY(Transient)
	TSet<TObjectPtr<UObject>> MutedDecorations;

	UPROPERTY()
	TSet<TObjectPtr<UObject>> DisabledDecorations;
};
