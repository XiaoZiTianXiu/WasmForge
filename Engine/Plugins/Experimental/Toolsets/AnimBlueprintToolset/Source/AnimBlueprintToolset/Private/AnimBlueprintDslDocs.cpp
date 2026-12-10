// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslDocs.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	const FString& UsageDocs()
	{
		static const FString Docs =
			TEXT(R"ABPDSL(ANIMATION BLUEPRINT DIALECT

An Animation Blueprint is read and written as entries: its AnimGraph and each state machine. An
AnimGraph (and the graph inside every state) is dataflow: nodes are binds and a pose link is a keyword
whose value is the bind that feeds it. Transition logic is a pure expression. Preserve graph-owned
names exactly as Read returns them.

ENTRIES

    (animgraph `AnimGraph` bind...)
    (statemachine `Locomotion` (entry `Idle`) (state ...)... (conduit ...)... (transition ...)...)

An AnimGraph is named by its graph name, such as `AnimGraph`. A state machine is named by a path,
because machine names are unique only inside one AnimGraph: `Locomotion` for a machine in the
AnimGraph, `Locomotion/Walk/Foot` for the machine `Foot` in the state `Walk` of `Locomotion`, and
`FootLayer/Plant` for a machine in a layer graph other than the AnimGraph. Scope is empty for the
whole asset or one entry name; write a path one backtick-quoted segment at a time:
`Locomotion`/`Walk`/`Foot`.

Write upserts: an entry you omit is kept and reported. An AnimGraph is edited in place; it cannot be
created or deleted here. A new state machine is created by a node in an AnimGraph, then described by
its own entry:

    (animgraph `AnimGraph`
      (bind Loco (`StateMachine` :`Machine` `Locomotion`))
      (bind Output (`Root` :`Result` Loco)))
    (statemachine `Locomotion` ...)

ANIMGRAPH NODES

    (bind Name (`NodeType` :`PoseInput` OtherBind :`Property` value ... :!pos [x y]))

NodeType is the anim graph node class without its AnimGraphNode_ prefix: `Root`, `SequencePlayer`,
`Slot`, `StateMachine`, `StateResult`, `TwoWayBlend`, `BlendListByBool`... A class without that prefix,
such as one from a game module, is written with its whole name, or with its class path when a
prefixed class has the same short name. Call Schema with a node type
to see its pose inputs and properties before using it. A pose link names the bind that feeds the
input. Most nodes have one Pose output, and the Root and state result nodes have none. Properties are
those of the node's anim node, written `:`Name` value`. A property you omit returns to its default.
Binds appear producers first.

The AnimGraph needs one `Root` whose `:`Result` is the final pose, and every state needs one
`StateResult` whose `:`Result` is the state's pose. Both already exist; naming them keeps them, and
their bind names may differ from the object's. Nodes you leave out of the text are deleted.

    (state `Walk`
      (bind Clip (`SequencePlayer` :`Sequence` "/Game/Anim/A_Walk.A_Walk" :`PlayRate` 1.2))
      (bind Out (`StateResult` :`Result` Clip)))

A node with an array of poses (BlendPose, BlendPoses, InputPoses...) has one input per element, named
`<Array>_<Index>`: `:`BlendPose_0` A :`BlendPose_1` B :`BlendPose_2` C`. Writing an index past the end
grows the array. The index can be at most 63. Schema lists the array as `BlendPose_N`. Arrays that go
with the poses (blend times, layer setups) are properties and are written in full beside them.

A `LinkedAnimLayer` node names its layer with :`Layer`, and its pose and data inputs are the layer's own,
so they exist once the layer is named, in any keyword order: `(`LinkedAnimLayer` :`InPose` A :`Layer` MyLayer)`.
A layer comes from an interface the Blueprint implements, or is one of its own. The node is set up for either.

The graph of a layer starts with a (params ...) form. It lists the inputs of the layer, and the expressions
in the layer read them by name:

    (animgraph `MyLayer`
      (params (Alpha :type "Float (double-precision)"))
      (bind In (`LinkedInputPose`))
      ...)

Write the (params ...) form back as Read gives it. A write cannot create a parameter: a name the layer
does not have is refused.

A `SaveCachedPose` node is named by :`CacheName`. A `UseCachedPose` node names the cache it reads with :`Cache`:

    (bind Saved (`SaveCachedPose` :`Pose` A :`CacheName` "Base"))
    (bind Use (`UseCachedPose` :`Cache` "Base"))

Cache names are unique in the Animation Blueprint. The save node can come before or after the use node in
the same graph, or be in a graph written earlier in the text.

NESTED STATE MACHINES

A state's own graph is dataflow like an AnimGraph, so it can hold a `StateMachine` node. That machine is
named by its path, and one write can create both: the node in the state, then the machine's entry.

    (statemachine `Locomotion`
      (entry `Walk`)
      (state `Walk`
        (bind Foot (`StateMachine` :`Machine` `Foot`))
        (bind Out (`StateResult` :`Result` Foot))))
    (statemachine `Locomotion/Walk/Foot` (entry `Plant`) (state `Plant` ...))

Machines are written outer first, so the entry of the nested machine can follow in the same text.

BLEND STACK GRAPHS

A blend stack node and a motion matching node hold a graph that runs on each animation they play: orientation
warping, steering, and the like. It is an entry of its own, named by the graph that holds the node and the node's
bind: `AnimGraph/MotionMatching_0`, or `Locomotion/Walk/MotionMatching_0` for a node in a state's graph.

    (blendstack `AnimGraph/MotionMatching_0`
      (bind In (`BlendStackInput` :`PlayRate` (`self.Get_DynamicPlayRate` Ref)))
      (bind Out (`BlendStackResult` :`Result` In)))

It reads like an AnimGraph: binds, pose links, data pin expressions and comment boxes. Its input node and result node
are the graph's own and are never deleted. A node written in the AnimGraph creates its graph, so the node and its
`blendstack` entry can be written in one text.

CHILD ANIMATION BLUEPRINTS

A child of another Animation Blueprint has no AnimGraph of its own. It reads as the parent and the assets it
swaps in for the parent's nodes. Read the parent to see the graphs.

    (inherits "/Game/Anim/Parent.Parent"
      (override "AnimGraph/Locomotion/Idle/SequencePlayer_0" "/Game/Anim/Run.Run"))

An override names the parent node by the graphs around it, from the AnimGraph down, and its bind, or by its
guid when no parent holds it. The form is read and written for the whole asset, never with a scope. It is
read-only: write it back as it was read, or leave it out. A changed form is refused.

COMMENT BOXES

A comment box is a (comment ...) form in the entry it sits in: an AnimGraph, a state's body or a
state machine. Its text comes first, then the names of the nodes it encloses, then its place and size:

    (comment "Fade in over the first half second" Idle Walk :!pos [-100 -60] :`Width` 700 :`Height` 360
      :`CommentColor` (struct :`R` 0.2 :`G` 0.5 :`B` 1.0 :`A` 1.0) :`FontSize` 24)

In a state machine the members are states, conduits and aliases. Without :!pos a new box goes round its
members; give it :!pos and :`Width` and :`Height` to place it by hand. A box matches an existing one by
its text. A matched box takes only the properties the text names, and one you leave out returns to its
default. A box you leave out is deleted, so keep the ones Read gives. Boxes in a transition or conduit rule
graph follow its rule (see RULES).

)ABPDSL") TEXT(R"ABPDSL(DATA PINS

An anim node's data inputs (a blend alpha, a bone name, a bool) are fed by pure expressions, written
in the Blueprint dialect's grammar like a rule. The keyword is the pin and the value is the expression:

    (bind Blend (`TwoWayBlend` :`A` Idle :`B` Walk :`Alpha` (* (`self.Speed`) 0.1)))

A sub-expression that two pins read is bound once, ahead of the nodes, and named where it is used:

    (bind Fast (* (`self.Speed`) 0.1))
    (bind Blend1 (`TwoWayBlend` :`A` Idle :`B` Walk :`Alpha` Fast))

A call with several outputs is bound once, with one name for each output:

    (bind (x y) (`KismetMathLibrary.BreakVector` (`self.Velocity`)))
    (bind Blend2 (`TwoWayBlend` :`A` Idle :`B` Walk :`Alpha` x))

A pin that takes a literal is a property, as before. A property that can show a pin gets one when an
expression feeds it. Leave a keyword out and the pin is no longer fed; the nodes that fed it are
deleted unless something else reads them. Writing an expression replaces the nodes that fed the pin;
a pin you leave as Read gave it is not touched. An expression the dialect cannot spell reads as a
marker, and writing the marker back leaves that pin wired as it is:

    :`Alpha` (opaque unspellable "reason")

A pin can also be bound to a property or function of the Animation Blueprint, as in the details panel.
It reads as that property access, and a property access on its own binds the pin when written:

    (bind Blend (`TwoWayBlend` :`A` Idle :`B` Walk :`Alpha` (`PropertyAccess|Speed`)))

Any other value written for a bound pin, a literal or an expression, replaces the binding, and a keyword you leave
out unbinds it. A pin you leave as Read gave it keeps its binding. The path has to resolve in this Animation
Blueprint, a function has to be pure, and the type has to fit the pin; otherwise the write is refused with the reason.
A property of a rig or a linked graph that the node keeps hidden is shown when an expression or a binding feeds it.

Reroute nodes on a pose link are not kept; the link is.

STATE MACHINES

    (entry `Idle`)                  the state the machine starts in
    (state `Name` :`bAlwaysResetOnEntry` true animgraph-binds...)
    (conduit `Name` (rule expression))
    (alias `Name` :`bGlobalAlias` false (of `State` ...))   one node standing for several states
    (transition `From` `To` :`CrossfadeDuration` 0.2 :`PriorityOrder` 1 (rule expression))

States, conduits, aliases and transitions are matched by name; those you leave out are deleted along with the
transitions that touch them. Several transitions may connect the same pair; they match by order of
priority. A transition's :`Property` values are the properties of the transition node, for example
`CrossfadeDuration`, `BlendMode`, `PriorityOrder`, `Bidirectional`, `bDisabled`.

Property access nodes and animation node references are spelled by name inside an expression:

    (`PropertyAccess|TryGetPawnOwner.GetVelocity`)    a property path of this Blueprint, divided by '.'
    (`AnimNodeReference|Foot IK`)                      the reference to the animation node tagged Foot IK
)ABPDSL") TEXT(R"ABPDSL(
RULES

A rule is (rule bind... expression): one boolean expression, with a (bind Name expression) form before
it for a sub-expression used twice. Rules are written in the Blueprint dialect's expression grammar, so
read the Blueprint DSL docs for the operators, literals and calls:

    (rule (bind fast (> (`self.Speed`) 5.0))
          (and fast (not (`self.bIsFalling`))))

    (`self.Name`)                   a variable of this Animation Blueprint
    (`self.IsMoving`)               a function of this Animation Blueprint, its inputs in order
    (`KismetMathLibrary.Abs` x)     a static pure function: `Class.Function` and its inputs in order

Transition getters read time and blend state:

    (`TransitionGetter|ElapsedStateTime`)   CrossfadeDuration, StateBlendWeight likewise
    (`TransitionGetter|TimeRemaining@Clip`) CurrentTime, Length, CurrentTimeRatio, TimeRemainingRatio likewise;
                                            Clip is the bind of an asset player in the transition's source state
    (`TransitionGetter|ArbitraryStateBlendWeight@Locomotion/Walk`)   a state's blend weight, in an AnimGraph

Animation getters read the state machine and asset players, in a rule or in an event graph:

    (`AnimGetter|GetInstanceCurrentStateElapsedTime@Locomotion`)   the target is the state machine's name
    (`AnimGetter|GetInstanceStateWeight@Locomotion/Walk`)          a state, as Machine/State
    (`AnimGetter|GetInstanceAssetPlayerTime@AnimGraph/Clip`)       an asset player, as Graph/Bind

Transitions that share a rule graph in the editor name the share, and each of them reads the rule:

    (transition `Walk` `Run` :`SharedRules` "Moves" (rule ...))

Spell a shared rule the same way on every transition that names it: they are one graph. Leaving the name off
a transition gives it a rule of its own, and a name used on a transition makes it share that rule. An
automatic transition and one with a custom blend read their rule like any other; the blend graph itself is
not spelled.

A transition whose crossfade settings the editor shares with others reads them as usual, and names the share:

    (transition `Walk` `Run` :`SharedCrossfade` "Moves" (rule ...))

The text cannot make or end that sharing. Write the name back as it was read. A write whose name differs from
the transition's is refused until it is changed in the editor.

The comment boxes of a rule graph follow its rule inside the transition or conduit:

    (transition `Walk` `Run` (rule (> (`self.Speed`) 5.0)) (comment "Speed gate" :`Width` 500 :`Height` 200))

A box there names no members, since the nodes of a rule have no names; it keeps its place and size (:!pos is
given when positions are asked for). A new text for a box that has no members and no :!pos renames a box
the text does not otherwise name. Transitions that share a rule spell its boxes the same way.

A rule can be bound to a property or function of the Animation Blueprint, as in the details panel.
It reads as that property access, and the same form binds it when written:

    (transition `Walk` `Run` (rule (`PropertyAccess|bIsFalling`)))

The path names are divided by '.', and the type has to fit a bool. Any other rule written over a bound one
replaces the binding with nodes.

Writing a rule replaces the nodes that fed the result. A node of the new rule that is like a replaced one
(same kind, same title) takes its place; the rest are laid out left of the result. A rule you leave as Read
gave it is not touched. The same holds for the expression on a data pin of an AnimGraph node.

A rule the dialect cannot spell reads as a marker, and the rest of the text reads as usual:

    (transition `Walk` `Run` (rule (opaque unspellable "reason")))

The kind is bound (a binding whose path is gone) or unspellable. Write the marker back unchanged to
leave that rule alone. It has to match what Read gives now, or the write is refused as out of date.
A marker cannot be turned into an expression: change that rule in the editor, then Read it again.

EVENT GRAPHS AND FUNCTIONS

The event graphs and function graphs of an Animation Blueprint are written with the `blueprint` domain
on the same asset, not here. Use its entries `(event ...)` and `(fn ...)`. A property access node is
`PropertyAccess|<path>` there too, and a reference to an animation node is `AnimNodeReference|<Tag>`.

METADATA

    :!pos [x y]         node position; new nodes without one are laid out automatically
    :!pinned true       keep a node's note bubble visible
A note is the comment after a bind, state, conduit or transition on the same line.
)ABPDSL");
		return Docs;
	}
}
