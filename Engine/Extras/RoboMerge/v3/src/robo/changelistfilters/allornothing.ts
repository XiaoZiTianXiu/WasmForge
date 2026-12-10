// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ChangelistFilter, FilterContext, SubmitFilterContext, ChangelistFilterResult, changelistFilters } from '../targets'

// Submit-phase filter: the target change must include every file from the source change. If the
// branchmap/stream view drops any file the merge is "partial" and routes to the configured mode
// (AllowOrApprove sends it into the edge's approval workflow so the change can be managed there;
// AllowOrBlock/AllowOrSkip give the old behaviours).
//
// "Includes all the files" is decided by a plain file-count comparison: the source change's file
// count vs the files opened in the integration CL. Equal counts is good enough. A file already at
// head on the target opens nothing, so counts can differ on a merge that was in fact complete --
// that only ever over-routes a complete merge to the mode (e.g. approval), which is safe.
// Known blind spot we accept: exotic branchmaps (overlay/ditto mappings, or a rename that crosses
// the view boundary) can make the counts coincide on a genuinely partial merge, letting it submit.
// Rare and hard to detect without full path-set mapping; deliberately not handled.
export class AllOrNothingFilter extends ChangelistFilter {

	static {
		changelistFilters.set("allornothing", AllOrNothingFilter)
	}

	static readonly submitPhase = true

	static async shouldFilterAtSubmit(ctx: SubmitFilterContext): Promise<ChangelistFilterResult> {
		// Bounded, summary-only describe: a populate/very large source CL can overflow an unbounded
		// describe (see the oversized-CL crash fix). -s omits diffs; read one past the cap to tell
		// "exactly cap" from "more".
		const source = await ctx.sourceP4.describe(ctx.sourceCl, { maxFiles: ctx.maxFiles + 1, summaryOnly: true })
		const sourceCount = source.entries ? source.entries.length : 0
		if (sourceCount > ctx.maxFiles) {
			// Can't verify completeness on an over-cap CL. A large CL is MORE likely to span a view
			// boundary, so fail closed: route by mode rather than silently submitting.
			ctx.logger.warn(`all-or-nothing: source CL ${ctx.sourceCl} exceeds ${ctx.maxFiles} files; cannot verify, routing as partial`)
			return this.partialResult(ctx.mode, `Source CL too large to verify (> ${ctx.maxFiles} files)`)
		}

		const targetCount = (await ctx.targetP4.opened(ctx.targetWorkspace, ctx.targetCl)).length

		if (sourceCount === targetCount) {
			return { result: 'allow' }
		}

		return this.partialResult(ctx.mode, `Partial integration: ${targetCount} of ${sourceCount} source files map to the target`)
	}

	// Map a partial (or unverifiable) merge to the action for this mode.
	private static partialResult(mode: string, message: string): ChangelistFilterResult {
		switch (mode) {
			case 'AllowOrBlock':
				return { result: 'block', message }
			case 'AllowOrSkip':
				return { result: 'skip', message }
			case 'AllowOrApprove':
			default:
				return { result: 'approve', message }
		}
	}

	static describe(_parameters: string[]): string {
		return 'all source files must integrate to the target'
	}

	static async validateParameters(parameters: string[], _ctx: FilterContext, _isPreviewing: boolean): Promise<[string[],string[]]> {
		const warnings: string[] = []
		if (parameters && parameters.length > 0) {
			warnings.push("all-or-nothing filter takes no parameters; ignoring them")
		}
		return [[], warnings]
	}

}
