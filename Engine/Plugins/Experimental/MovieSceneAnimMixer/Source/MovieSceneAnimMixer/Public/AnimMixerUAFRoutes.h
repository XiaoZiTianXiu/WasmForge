// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Internationalization/Text.h"
#include "MovieSceneAnimMixerModule.h"
#include "UObject/NameTypes.h"
#include "Variables/AnimNextVariableReference.h"

#include "AnimMixerUAFRoutes.generated.h"

class UUAFSystem;
struct FMovieSceneAnimNextInjectionTarget;

/** How the mixer's result reaches a UAF system. */
UENUM(meta=(PythonType))
enum class EMovieSceneAnimMixerUAFRoute : uint8
{
	/** Picked from what the system supports. A target may ask for this, but a resolved route is never automatic. */
	Automatic,

	/** Written as an override request to the variable a Sequencer layer (an Override Asset Slot layer) in the system reads. */
	Layer,

	/** Appended as an evaluation program at one of the system's anim graph injection sites. */
	LegacyInjection,

	/** Run over the pose the system writes, in one of the phases it writes it. */
	Takeover,
};

namespace UE::MovieScene
{

/** Where one UAF target delivers the mixer's result, and so which single delivery path it drives. */
struct FAnimMixerUAFRoute
{
	EMovieSceneAnimMixerUAFRoute Kind = EMovieSceneAnimMixerUAFRoute::Automatic;

	/** The anim graph injection site to inject at, for LegacyInjection. */
	FAnimNextVariableReference InjectionSite;

	/** Whether a LegacyInjection whose site the system lacks uses the system's default site instead. */
	bool bUseModuleFallback = false;

	/** The phase whose output is taken over, for Takeover. */
	ETickingGroup Phase = TG_PrePhysics;

	/** The override request variable the tree is written to, for Layer. */
	FAnimNextVariableReference RequestVariable;

	/** Which form of the mixer's result this route consumes. Only LegacyInjection takes a program. */
	MOVIESCENEANIMMIXER_API EAnimMixerBackend GetBackend() const;

	MOVIESCENEANIMMIXER_API bool operator==(const FAnimMixerUAFRoute& Other) const;
};

/** The routes a UAF system supports, read from the asset without running it. */
struct FAnimMixerUAFRoutes
{
	/**
	 * The system's Sequencer layer request variables: its input variables of type FUAFOverrideAssetRequest,
	 * which an Override Asset Slot layer reads. Each names the asset declaring it, as a write needs.
	 */
	TArray<FAnimNextVariableReference> LayerRequests;

	/** The system's anim graph injection sites, which are its variables of type FAnimNextAnimGraph. */
	TArray<FAnimNextVariableReference> InjectionSites;

	/** The injection site the system names as its default. None when it names none. */
	FAnimNextVariableReference DefaultInjectionSite;

	/**
	 * The phases the system writes its output in, earliest first.
	 *
	 * Holds the project's takeover phase when none can be found, since a system is expected to write
	 * somewhere and that is the phase the project chose.
	 */
	TArray<ETickingGroup> TakeoverPhases;
};

/**
 * Returns the routes a system supports.
 *
 * Read from the compiled asset alone, so this works in a cooked build and before the system has run,
 * and gives the same answer for every actor running the same system.
 */
MOVIESCENEANIMMIXER_API FAnimMixerUAFRoutes GatherUAFRoutes(const UUAFSystem* System);

/** The project settings resolution depends on, gathered separately so resolving a route is a pure function. */
struct FAnimMixerUAFRouteSettings
{
	/** Whether the mixer produces a node tree at all. Without one only LegacyInjection can deliver anything. */
	bool bUseAnimOps = false;

	/** The injection site a target naming none asks for, from Sequencer.AnimNext.DefaultInjectionSite. */
	FName DefaultInjectionSite;

	/** The phase taken over when a system has no other route, from the project settings. */
	ETickingGroup TakeoverPhase = TG_PrePhysics;

	/** Returns the settings the project currently has. */
	static MOVIESCENEANIMMIXER_API FAnimMixerUAFRouteSettings FromProject();
};

/**
 * Returns the route a target uses on a system supporting Routes.
 *
 * A route the target asks for is used when the system supports it. Otherwise, and for an automatic target,
 * the first the system supports of: its Sequencer layer, an anim graph injection site, and taking over
 * its output.
 *
 * Without the node backend, every target injects a program at the site it names, or at the default site
 * with fallback to the system's own default.
 */
MOVIESCENEANIMMIXER_API FAnimMixerUAFRoute ResolveUAFRoute(
	const FMovieSceneAnimNextInjectionTarget& Target,
	const FAnimMixerUAFRoutes& Routes,
	const FAnimMixerUAFRouteSettings& Settings);

#if WITH_EDITOR
/** Returns the name a tick group is shown with. */
MOVIESCENEANIMMIXER_API FText GetUAFPhaseDisplayName(ETickingGroup Phase);
#endif

} // namespace UE::MovieScene
