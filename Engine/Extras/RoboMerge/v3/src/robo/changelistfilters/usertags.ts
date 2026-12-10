// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ChangelistFilter, FilterContext, Membership, changelistFilters } from '../targets'

// Authorized users are those holding any of the given RoboMerge tags (fte, admin, ...).
// parameters = the accepted tag names. Tags come from ctx.userTags, which is the caller's
// signed session tags: available on the web approve path (threaded from the web request),
// but NOT on the Slack path (Slack has no RoboMerge session), so a tag-based approval
// declines on Slack and the approver uses the web page instead. Intended for approverFilter
// use; as an edge changelistFilter there are no tags for the change author, so it authorizes
// no one.
export class UserTagsFilter extends ChangelistFilter {

	static {
		changelistFilters.set("usertags", UserTagsFilter)
	}

	static async isMember(_user: string, parameters: string[], ctx: FilterContext): Promise<Membership> {
		// No tags supplied (e.g. the Slack path has no session) -> can't decide.
		if (ctx.userTags === undefined) {
			return 'unknown'
		}
		return parameters.some(tag => ctx.userTags!.has(tag.trim())) ? 'member' : 'nonmember'
	}

	static notMemberMessage(user: string, parameters: string[]): string {
		return `${user} does not hold any of the required tag(s): ${parameters.join(', ')}`
	}

	static describe(parameters: string[]): string {
		return `users with tag: ${parameters.join(', ')}`
	}

	static async validateParameters(parameters: string[], _ctx: FilterContext, _isPreviewing: boolean): Promise<[string[],string[]]> {
		const errors: string[] = []
		if (!parameters || parameters.length === 0) {
			errors.push("Expected at least one tag parameter")
		}
		else if (parameters.some(tag => tag.trim().length === 0)) {
			errors.push("Tag list contains a blank tag")
		}
		return [errors, []]
	}

}
