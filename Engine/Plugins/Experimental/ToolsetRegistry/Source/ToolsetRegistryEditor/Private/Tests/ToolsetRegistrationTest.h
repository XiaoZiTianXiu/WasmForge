// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/CoreMiscDefines.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"

#include "ToolsetRegistrationTest.generated.h"

// A subsystem-shaped toolset provider: its class default object and its live instance are
// different objects, which is the case instance dispatch exists for.
//
// The spec drives registration, not Initialize - an engine subsystem registering itself would
// put this fake toolset into every editor session. Do not move it into Initialize.
UCLASS(Hidden, MinimalAPI)
class UToolsetRegistrationTestSubsystem : public UEngineSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual UObject* ResolveToolDispatchTarget() const override;

	/** Returns the incremented count, so a caller can tell which object ran the tool. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	int32 BumpAndRead();

	/** Spec-driven registration. Deliberately not called from Initialize; see the class note. */
	void BeginToolsetRegistration();
	void EndToolsetRegistration();

	UPROPERTY()
	int32 BumpCount = 0;

private:
	TUniquePtr<UE::Toolset::FToolsetRegistration> Registration;
};

// The same shape, but registering from its own Initialize - the case the helper is designed
// for, where resolving the dispatch target re-enters an owner still building itself. World
// scoped so the spec's own world bounds it, on the same FSubsystemCollectionBase machinery.
//
// Models the hazard, not the shape to copy: a production world-scoped toolset registers its
// class once from its module, like UToolsetRegistrationTestWorldPatternSubsystem below.
UCLASS(Hidden, MinimalAPI)
class UToolsetRegistrationTestWorldSubsystem : public UWorldSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	// Answered on the class default object, which belongs to no world, so this hands back the
	// instance that published itself in LiveInstance rather than returning `this`.
	virtual UObject* ResolveToolDispatchTarget() const override;

	/** Returns the incremented count, so a caller can tell which object ran the tool. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	int32 BumpAndRead();

	// Worlds this fixture is allowed to attach to. The spec names its world with this prefix and
	// nothing else does, which keeps the fixture out of real editor and game worlds.
	static const TCHAR* const TestWorldNamePrefix;

	UPROPERTY()
	int32 BumpCount = 0;

	// Written only once Initialize has run past the registration call, so anything that observes
	// it false was looking at an owner still partway through initializing itself.
	bool bInitializeCompleted = false;

	// What the resolver read off the half-built instance while Initialize was still on the stack,
	// and how many times it got there. INDEX_NONE until the resolver runs in that window, so a
	// spec asserting on it fails if registration ever stops resolving synchronously.
	int32 BumpCountSeenDuringInitialize = INDEX_NONE;
	int32 InitializeCompletedSeenDuringInitialize = INDEX_NONE;
	int32 ResolveCountDuringInitialize = 0;

private:
	// Static so the class default object, which is what the registry asks, can hand back the
	// instance owned by whichever world is currently up.
	static TWeakObjectPtr<UToolsetRegistrationTestWorldSubsystem> LiveInstance;

	bool bInsideInitialize = false;
	TUniquePtr<UE::Toolset::FToolsetRegistration> Registration;
};

// The shape a production world-scoped toolset should have: nothing here registers itself. The
// spec registers the class once, standing in for the owning module's StartupModule, and every
// call resolves the world's own instance. One registration outlives any number of worlds, so no
// world's teardown can drop a claim another world still needs.
//
// ResolveToolDispatchTarget carries the production body with one substitution: production reads
// the world from UE::Toolset::ResolveWorldContext(), which only sees worlds the engine
// knows about, and the spec builds a standalone world it names in DesignatedWorld instead.
UCLASS(Hidden, MinimalAPI)
class UToolsetRegistrationTestWorldPatternSubsystem
	: public UWorldSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual UObject* ResolveToolDispatchTarget() const override;

	/** Returns the incremented count, so a caller can tell which object ran the tool. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	int32 BumpAndRead();

	// Worlds this fixture is allowed to attach to; see the sibling fixture's note.
	static const TCHAR* const TestWorldNamePrefix;

	// Stands in for the engine's notion of the world in play. The spec points this at the world it
	// wants tools to reach, which is what lets one case hand off from one world to the next.
	static TWeakObjectPtr<UWorld> DesignatedWorld;

	UPROPERTY()
	int32 BumpCount = 0;
};
