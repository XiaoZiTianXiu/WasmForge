// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ChangelistFilter, FilterContext, Membership, changelistFilters } from '../targets'
const ini = require('ini')

// Authorized users come from an `allowlist=` key in a named section of an ini file stored in the depot.
// parameters[0] = depot path, parameters[1] = section name.
export class AllowListFilter extends ChangelistFilter {

	static {
		changelistFilters.set("allowlist", AllowListFilter)
	}

	static async isMember(user: string, parameters: string[], ctx: FilterContext): Promise<Membership> {
		const userLower = user.toLowerCase()
		const configFile = await ctx.p4.print(parameters[0])
		const config = ini.parse(configFile)
		const section = config[parameters[1]]
		const found = !!(section && section.allowlist &&
			section.allowlist.split(',').some((name: string) => name.trim().toLowerCase() === userLower))
		return found ? 'member' : 'nonmember'
	}

	static notMemberMessage(user: string, parameters: string[]): string {
		return `${user} not in allowlist of [${parameters[1]}]`
	}

	static describe(parameters: string[]): string {
		return `users in the '${parameters[1]}' allowlist of ${parameters[0]}`
	}

	static async validateParameters(parameters: string[], ctx: FilterContext, isPreviewing: boolean): Promise<[string[],string[]]> {
		const errors: string[] = []
		const warnings: string[] = []
		const warnWhenPreviewing = (message: string) => {
			if (isPreviewing)
			{
				warnings.push(message)
			}
			else
			{
				errors.push(message)
			}
		}

		if (parameters.length != 2) {
			errors.push("Expected exactly 2 parameters: perforcePath, sectionName")
		}

		if (parameters.length > 0) {
			const configFile = await ctx.p4.print(parameters[0])
			if (configFile.length > 0) {
				try {
					const config = ini.parse(configFile)
					if (parameters.length > 1) {
						const section = config[parameters[1]]
						if (section) {
							if (!section.allowlist) {
								warnings.push(`[${parameters[1]}] does not have allowlist in ${parameters[0]}`)
							}
						}
						else {
							warnWhenPreviewing(`[${parameters[1]}] not found in ${parameters[0]}`)
						}
					}
				}
				catch {
					errors.push(`Failed to parse ${parameters[0]}`)
				}
			}
			else {
				warnWhenPreviewing(`${parameters[0]} does not exist.`)
			}
		}

		return [errors, warnings]
	}

}
