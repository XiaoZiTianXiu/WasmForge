// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ChangelistFilter, FilterContext, Membership, changelistFilters } from '../targets'

const GROUP_MEMBER_TYPES = ['owners', 'users', 'any'] as const
type GroupMemberType = typeof GROUP_MEMBER_TYPES[number]

function toGroupMemberType(value: string): GroupMemberType {
  if ((GROUP_MEMBER_TYPES as readonly string[]).includes(value)) {
    return value as GroupMemberType;
  }
  throw new Error(`Invalid group member type: ${value}`);
}

// Authorized users are members of a P4 group (Subgroups are followed)
// parameters[0] = group name, parameters[1] = 'owners' | 'users' | 'any'
export class PerforceGroupFilter extends ChangelistFilter {

	static {
		changelistFilters.set("perforcegroup", PerforceGroupFilter)
	}

	static async isMember(user: string, parameters: string[], ctx: FilterContext): Promise<Membership> {
		const memberType = toGroupMemberType(parameters[1])
		const groups = [ctx.p4.getGroup(parameters[0])]
		for (const groupPromise of groups) {
			const group = (await groupPromise)?.[0]
			if (group && group.entries) {
				const matched = group.entries.some((entry: any) => {
					switch (memberType) {
						case 'owners': return entry.Owners === user
						case 'users': return entry.Users === user
						case 'any': return entry.Owners === user || entry.Users === user
					}
				})
				if (matched) {
					return 'member'
				}
				group.entries.forEach((entry: any) => { if (entry.Subgroups) { groups.push(ctx.p4.getGroup(entry.Subgroups)) } })
			}
		}
		return 'nonmember'
	}

	static notMemberMessage(user: string, parameters: string[]): string {
		const memberType = toGroupMemberType(parameters[1])
		const phrase = memberType === 'owners' ? 'an owner of' : memberType === 'users' ? 'a user of' : 'in'
		return `${user} not ${phrase} group ${parameters[0]}`
	}

	static describe(parameters: string[]): string {
		return `${parameters[1]} of Perforce group '${parameters[0]}'`
	}

	static async validateParameters(parameters: string[], ctx: FilterContext, isPreviewing: boolean): Promise<[string[],string[]]> {
		const errors: string[] = []
		const warnings: string[] = []
		const warnWhenPreviewing = (message: string) => {
			if (isPreviewing) { 
				warnings.push(message)
			}
			else { 
				errors.push(message)
			}
		}

		if (parameters.length != 2) {
			errors.push("Expected exactly 2 parameters: groupName, groupMemberType")
		}

		if (parameters.length > 1) {
			try {
				toGroupMemberType(parameters[1])
			}
			catch {
				errors.push("Parameter 2 is expected to be one of 'owners', 'users', or 'any'")
			}
		}

		if (parameters.length > 0) {
			if (!(await ctx.p4.getGroup(parameters[0]))) {
				warnWhenPreviewing(`Group ${parameters[0]} does not exist.`)
			}
		}

		return [errors, warnings]
	}

}
