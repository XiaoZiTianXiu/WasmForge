// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ChangelistFilter, FilterContext, Membership, changelistFilters } from '../targets'

// The authorized users are listed inline as the filter parameters. This is the
// simplest filter (no depot file, no P4 group) and is what an approver list uses
// when the names are known up front.
export class UserListFilter extends ChangelistFilter {

	static {
		changelistFilters.set("userlist", UserListFilter)
	}

	static async isMember(user: string, parameters: string[], _ctx: FilterContext): Promise<Membership> {
		const userLower = user.toLowerCase()
		return parameters.some(name => name.trim().toLowerCase() === userLower) ? 'member' : 'nonmember'
	}

	static notMemberMessage(user: string, _parameters: string[]): string {
		return `${user} not in user list`
	}

	static describe(parameters: string[]): string {
		return parameters.join(', ')
	}

	static async validateParameters(parameters: string[], _ctx: FilterContext, _isPreviewing: boolean): Promise<[string[],string[]]> {
		const errors: string[] = []
		if (!parameters || parameters.length === 0) {
			errors.push("Expected at least one username parameter")
		}
		else if (parameters.some(name => name.trim().length === 0)) {
			errors.push("User list contains a blank username")
		}
		return [errors, []]
	}

}
