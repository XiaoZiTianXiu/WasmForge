// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger, sanitizeError } from '../common/logger';
import { DescribeEntry, DescribeResult, IntegratedRecord, isExecP4Error, PerforceContext } from '../common/perforce';
import { Graph, Node } from './graph';
import { NodeBotInterface } from './bot-interfaces';
import { RoboMerge } from './robo';
import { backoutDisabledReason } from './backout-policy';
import { isMergeOf, sourceChainCLs } from './source-tags';
import { Status } from './status';

const RobomergeMethodStrings = ['initialSubmit','merge_with_conflict','automerge','transfer'] as const;
type RobomergeMethods = typeof RobomergeMethodStrings[number];
type MergeMethod = RobomergeMethods|'populate'|'manual_merge'

interface TrackFilters {
    streams?: string
    bots?: string
    depots?: string
}

interface TrackedCL {
    cl: number
    serverId?: string
}

function compareTrackedCL(a: TrackedCL, b: TrackedCL) {
    return a.cl == b.cl && PerforceContext.sameServerID(a.serverId, b.serverId)
}

interface TrackedChange {
    desc: DescribeResult
    mergeMethod: MergeMethod
    node?: Node
    sourceCL?: TrackedCL
    destCLs: TrackedCL[]
}

interface TrackChangeResults {
    originalCL: TrackedCL,
    swarmURL?: string,
    changes: any,
    // Set when the deadline tripped before the trace finished. Presence implies
    // the trace is incomplete; the UI uses it as both flag and user-facing copy.
    partialMessage?: string
}

// Wall-clock budget before trackChange returns whatever it has gathered so far.
// Kept under the typical 60s upstream proxy timeout so users get a friendly
// partial response from Robomerge instead of an nginx 504 page.
const TRACKCHANGE_DEADLINE_MS = 45_000

interface GatherOptions {
    parentCL?: TrackedCL,
    lastCL?: TrackedCL,
    initialSubmit?: boolean
    inSourceChain?: boolean
}

export function getStreamFromPath(path: string) {
    const match = path.match(/\/\/[^\/]*\/[^\/]*/)
    return (match ? match[0] : null)
}

// getStreamFromPath only ever returns two path components, which is wrong for deeper stream
// depots and for nodes defined by rootPath. Ask the node instead: mergeRoot is the prefix a
// merge maps by for a plain stream pair and for transfer(). It is still wrong for a
// branchspec edge, and for a cross-depot pair where p4 integrates rootPath to rootPath.
export function nodeMergeRoot(node?: Node) {
    return node && node.mergeRoot.startsWith('//') ? node.mergeRoot : null
}

export function isUnderPrefix(path: string, prefix: string) {
    return path.toLowerCase().startsWith(prefix.toLowerCase() + '/')
}

export function mapPathToRoot(path: string, prefix: string, targetRoot: string) {
    return isUnderPrefix(path, prefix) ? targetRoot + path.slice(prefix.length) : null
}

export function isSameRootIntegration(record: {toFile: string, fromFile: string}, root: string | null) {
    return root && isUnderPrefix(record.toFile, root)
        ? isUnderPrefix(record.fromFile, root)
        : sameTwoComponentStream(record.fromFile, record.toFile)
}

function sameTwoComponentStream(a: string, b: string) {
    const sa = getStreamFromPath(a), sb = getStreamFromPath(b)
    return !!sa && !!sb && sa.toLowerCase() === sb.toLowerCase()
}

function isBotVisibleToUser(botName: string, graph: Graph, userTags: Set<string>, logger: ContextualLogger) {
    const bg = graph.branchGraphAliases.get(botName.toUpperCase())
    return bg ? Status.includeBranch(bg.config.visibility, userTags, logger) : false
}

function buildReconsiderInfo(node: Node, graph: Graph, userTags: Set<string>, botFilter: string[], logger: ContextualLogger) {
    const byBot = new Map<string, {node: string, targets: {edgeName: string, stream: string}[]}>()
    for (const edge of graph.getEdgesBySource(node)) {
        const nodeBot = edge.sourceAnnotation as NodeBotInterface
        const botName = edge.bot as string
        if (botFilter.length > 0 && !botFilter.includes(botName)) continue

        // Use the authoritative branchGraphAliases registry to check source bot visibility
        if (!isBotVisibleToUser(botName, graph, userTags, logger)) continue

        // Also check the target stream is visible: it must appear as a source in at least
        // one visible bot. If the target has no outgoing edges (leaf node) we allow it
        // through since the source bot visibility check above is sufficient.
        const targetOutEdges = [...graph.getEdgesBySource(edge.target)]
        if (targetOutEdges.length > 0) {
            const targetVisible = targetOutEdges.some(te =>
                isBotVisibleToUser(te.bot as string, graph, userTags, logger))
            if (!targetVisible) continue
        }

        if (!byBot.has(botName)) {
            byBot.set(botName, {node: nodeBot.branch.name, targets: []})
        }
        byBot.get(botName)!.targets.push({
            edgeName: edge.targetName,
            stream: edge.target.stream as string
        })
    }
    if (byBot.size === 0) return undefined
    return [...byBot.entries()].map(([bot, info]) => ({bot, node: info.node, targets: info.targets}))
}

export async function trackChange(robo: RoboMerge, logger: ContextualLogger, initialCL: TrackedCL, userTags: Set<string>, filters: TrackFilters) {

    const streamFilter = (() => {
        return (filters.streams ? filters.streams.toUpperCase().replace('*','.*').split(',').map(s => new RegExp(s)) : [])
    })() 
    const botFilter = (() => { 
        return (filters.bots ? filters.bots.toUpperCase().split(',') : [])
    })()
    const depotFilter = (() => { 
        return (filters.depots ? filters.depots.toUpperCase().split(',').map(depot => `//${depot}`) : [])
    })()

    const graph = robo.graph.graph
    let data: TrackChangeResults = {originalCL: initialCL, swarmURL: PerforceContext.getServerContext(robo.roboMergeLogger).swarmURL, changes: {}}

    // First error from a parallel considerCL; once set, no new lookups start.
    let traceError: unknown = undefined

    const deadlineStart = Date.now()
    let timedOut = false
    const deadlineReached = () => {
        if (traceError !== undefined) return true
        if (timedOut) return true
        if (Date.now() - deadlineStart > TRACKCHANGE_DEADLINE_MS) {
            timedOut = true
            logger.warn(`trackChange deadline (${TRACKCHANGE_DEADLINE_MS}ms) exceeded for CL# ${initialCL.cl} — returning partial results`)
            return true
        }
        return false
    }

    const getNode = (desc: DescribeResult) => {
        if (desc.path) {
            const stream = getStreamFromPath(desc.path)
            if (stream) {
                try {
                    return graph.findNodeForStream(stream, desc.path)
                }
                catch {
                }
            }
        }
        return undefined
    }

    const getMergeMethod = (desc: string, cl: TrackedCL, opts?: GatherOptions): MergeMethod => {
        if (opts?.parentCL && !PerforceContext.sameServerID(cl.serverId, opts.parentCL.serverId)) {
            return 'transfer'
        } else if (desc.includes("#ROBOMERGE-CONFLICT")) {
            return 'merge_with_conflict'
        } else if (desc.includes("#ROBOMERGE-SOURCE")) {
            return 'automerge'
        } else if (opts?.initialSubmit) {
            return 'initialSubmit'
        } else if (desc.includes("Populate")) {
            return 'populate'
        } else {
            return 'manual_merge'
        }
    }

    const getMoreDescEntries = async (p4: PerforceContext, clToConsider: TrackedCL, desc: DescribeResult) => {
        // If the path is a root directory try and get a sampling 
        // of files, otherwise just get an additional block to evaluate
        if (desc.path.endsWith("/...")) {
            const rootDir = `${desc.path.slice(0,-3)}*@=${clToConsider.cl}`
            const FILES_PER_DIR = 5
            const DIRS_PER_SLICE = 5
            const filesPromises = [p4.files(rootDir, FILES_PER_DIR).catch(() => { return []})]
            const dirs = await p4.dirs(rootDir)
            let fpIndex = 0
            let dirSliceBegin = 0
            while (true) {
                filesPromises.push(...dirs.slice(dirSliceBegin, dirSliceBegin+DIRS_PER_SLICE).map(dir => {
                    const files = p4.files(`${dir}/...@=${clToConsider.cl}`, FILES_PER_DIR)
                    // The await below still throws the first failure. This only quiets the
                    // ones behind it, which nothing awaits once that throw has left the loop.
                    files.catch(() => {})
                    return files
                }))
                while (fpIndex < filesPromises.length) {
                    desc.entries.push(...(await filesPromises[fpIndex]))
                    fpIndex++
                }
                desc.entries = desc.entries.filter(e => e.action != 'move/delete')
                dirSliceBegin += DIRS_PER_SLICE
                if (desc.entries.length > 1 || dirSliceBegin >= dirs.length) {
                    break
                }
            }
        }
        else {
            desc.entries = (await p4.describe(clToConsider.cl, { maxFiles: 100 })).entries
        }
    }

    class Changes {
        private changes = new Map<string, TrackedChange>()

        static changeKey(cl: TrackedCL) {
            return JSON.stringify({cl: `${cl.cl}`, serverId: cl.serverId || 'default'})
        }

        public get(cl: TrackedCL) {
            return this.changes.get(Changes.changeKey(cl))
        }

        public set(cl: TrackedCL, tc: TrackedChange) {
            this.changes.set(Changes.changeKey(cl), tc)

        }
    }
    const changes = new Changes

    let determineSourceServer = (node: Node) => {
        let edges = graph.getEdgesForNode(node)
        const possibleServers = new Set([...edges].filter(e => e.target.stream === node.stream).map(e => e.source.serverID))
        if (possibleServers.size == 1) {
            return [...possibleServers][0]
        } 
        else {
            // TODO: figure out which one it is
        }
        return undefined
    }

    let sourceChain: TrackedCL[] = []
    let gatherCLInfo = async (cl: TrackedCL, opts?: GatherOptions) => {

        // Always finish the initial submit (we need a starting point or the
        // whole call is meaningless). After that, drop new work past the deadline.
        if (!opts?.initialSubmit && deadlineReached()) {
            return true
        }

        if (cl.serverId === undefined && opts?.lastCL) {
            const lastChange = changes.get(opts.lastCL)
            if (lastChange?.node) {
                cl.serverId = determineSourceServer(lastChange.node)
            }
        }

        let p4 = PerforceContext.getServerContext(robo.roboMergeLogger, cl.serverId)
        try {
            let desc = await p4.describe(cl.cl, { maxFiles: 1 })
            if (opts?.initialSubmit && desc.status !== 'submitted') {
                const statusDesc = desc.status ? `is ${desc.status}` : `has no status (unexpected describe response)`
                throw new Error(`Cannot trace CL# ${cl.cl}: changelist ${statusDesc}. Only submitted changelists can be traced.`)
            }
            const clNode = getNode(desc)
            let initialSubmit = false
            if (!opts?.parentCL) {
                // A source tag names the original first and each later hop after it, so
                // reverse to walk back nearest-first.
                const taggedSources = sourceChainCLs(desc.description).reverse()
                if (taggedSources.length > 0) {
                    const newSources: TrackedCL[] = taggedSources.map(sourceCl => { return {cl: sourceCl} })
                    // TODO: this only solves the first step, if the server transfer is 2nd or further back then this will still fail to properly identify it
                    if (clNode) {
                        newSources[0].serverId = determineSourceServer(clNode)
                    }
                    sourceChain.push(...newSources)
                    opts = { ...opts, parentCL: newSources[0] }
                }
                else {
                    const isPopulate = desc.description.includes("Populate")

                    // Look at one file's integration records and, if any of them describe an
                    // inbound merge into this CL, fstat the source side to discover the parent
                    // CL and record it as the source. Side effect: on success, mutates the
                    // enclosing `opts.parentCL` and pushes to `sourceChain`.
                    const clPrefix = nodeMergeRoot(clNode)
                    const evaluateEntry = async (entry: typeof desc.entries[0], records: IntegratedRecord[]) => {
                        const matches = records.filter(x => x.how.includes('from')
                                && x.toFile == entry.depotFile
                                && x.endToRev == `#${entry.rev}`
                                && !isSameRootIntegration(x, clPrefix))
                        if (matches.length === 0) return false
                        const fstat = await p4.fstat(null, `${matches[0].fromFile}${matches[0].endFromRev}`)
                        opts = { ...opts, parentCL: {cl: fstat[0].headChange, serverId: p4.serverID } }
                        sourceChain.push(opts.parentCL!)
                        return true
                    }

                    let parentFound = false
                    if (desc.entries.length > 0 && desc.entries[0].action != 'move/delete') {
                        const entry = desc.entries[0]
                        const records = await p4.integrated(null, entry.depotFile)
                        parentFound = await evaluateEntry(entry, records)
                    }

                    if (!parentFound) {
                        // If we only have one entry and this isn't a populate, expand to get
                        // more files to check. Populates touch the whole stream — fanning into
                        // hundreds of files isn't going to find a source that entry 0 didn't.
                        if (desc.entries.length == 1 && !isPopulate) {
                            await getMoreDescEntries(p4, cl, desc)
                        }

                        const remainingEntries = desc.entries.slice(1)
                            .filter(e => e.action != 'move/delete')

                        if (remainingEntries.length > 0) {
                            const allRecords = await p4.integrated(null, remainingEntries.map(e => e.depotFile))
                            const recordsByFile = new Map<string, IntegratedRecord[]>()
                            for (const r of allRecords) {
                                const bucket = recordsByFile.get(r.toFile)
                                if (bucket) bucket.push(r)
                                else recordsByFile.set(r.toFile, [r])
                            }

                            for (const entry of remainingEntries) {
                                const fileRecords = recordsByFile.get(entry.depotFile)
                                if (!fileRecords) continue
                                if (await evaluateEntry(entry, fileRecords)) break
                            }
                        }
                    }
                }
                initialSubmit = opts?.parentCL === undefined
            }
            const mergeMethod = getMergeMethod(desc.description, cl, {...opts, initialSubmit} )
            if (clNode || opts?.inSourceChain || (RobomergeMethodStrings as readonly string[]).includes(mergeMethod)) {
                changes.set(cl, {desc, mergeMethod, node: clNode, sourceCL: opts?.parentCL, destCLs: (opts && opts.lastCL ? [opts.lastCL] : []) })
            }
        } 
        catch (reason) {
            if (!isExecP4Error(reason)) {
                throw reason
            }

            let [_, output] = reason
            // try to be resilient to a missing change
            if (output.includes("no such changelist.")) {
                return false
            }
            throw reason
        }
        return true
    }

    // The raw p4 error names the server and service user, so only the log gets it
    const perforceFailure = (err: [Error, string]) => {
        logger.warn(sanitizeError(`trackChange for CL# ${initialCL.cl} failed: ${err[0].message}`))
        return {success: false, message: `Tracking CL# ${initialCL.cl} failed on a Perforce error. Please try again later.`}
    }

    let lastCL = initialCL
    let originCL = initialCL
    try {
        if (!(await gatherCLInfo(initialCL, {initialSubmit: true}))) {
            return {success: false, message: `Unable to lookup CL# ${initialCL.cl}`}
        }

        for (let i=0; i < sourceChain.length; i++) {
            const sourceCL = sourceChain[i]
            const parentCL = sourceChain[i+1]
            if (await gatherCLInfo(sourceCL, {parentCL, lastCL, inSourceChain: true})) {
                // Fix up the initial changes merge method and source now that we know it is not
                // the initial submit. gatherCLInfo only records a change with a node, in the
                // source chain, or robomerge-authored, so an unattributed manual merge is absent
                // and has nothing to fix up.
                const initialChange = i == 0 ? changes.get(initialCL) : undefined
                if (initialChange) {
                    initialChange.mergeMethod = getMergeMethod(initialChange.desc.description, initialCL, {parentCL: sourceCL})
                    initialChange.sourceCL = sourceCL
                }
                originCL = sourceCL
            }
            lastCL = sourceCL
        }
    }
    catch (reason) {
        if (isExecP4Error(reason)) {
            return perforceFailure(reason)
        }
        throw reason
    }
    // We've now determined the earliest CL we are going to start tracking from
    data.originalCL = originCL

    const isFTE = userTags.has("fte")

    let changePromises: Promise<void>[] = []
    let clsToConsider: TrackedCL[] = [data.originalCL]

    const considerCL = async (clToConsider: TrackedCL) => {
        if (deadlineReached()) {
            return
        }
        let changeToConsider = changes.get(clToConsider)
        if (!changeToConsider) {
            return
        }

        const externalServerTargets: Node[] = []
        let sameServerTargets: Node[] = []
        let includeInResults = false
        let hasAutomergeTarget = false
        let streamDisplayName = ""
        if (changeToConsider.node) {
            let edges = graph.getEdgesForNode(changeToConsider.node)
            for (let edge of edges) {
                if (!includeInResults) {
                    const bot = edge.sourceAnnotation as NodeBotInterface
                    if (botFilter.length == 0 || botFilter.includes(bot.branchGraph.botname)) {
                        if (Status.includeBranch(bot.branchGraph.config.visibility, userTags, logger)) {
                            streamDisplayName = changeToConsider.node.stream
                            includeInResults = true
                        }
                    }
                }
                if (!hasAutomergeTarget && edge.flags.has('automatic')) {
                    if (typeof changeToConsider.node === 'string') {
                        hasAutomergeTarget = edge.source.stream == changeToConsider.node
                    }
                    else {
                        hasAutomergeTarget = edge.source.stream == changeToConsider.node.stream
                    }
                }
                // getEdgesForNode is bidirectional, so an inbound edge's target is this node
                // itself. On the same server that is never a target: a later CL in the change's
                // own stream is a backout/revert, not a forward merge. Cross-server it can be
                // real, since one path on two servers collapses to a single node.
                if (PerforceContext.sameServerID(clToConsider.serverId, edge.target.serverID)) {
                    if (edge.target !== changeToConsider.node) {
                        sameServerTargets.push(edge.target)
                    }
                }
                else {
                    externalServerTargets.push(edge.target)
                }
            }
        } else if (isFTE) {
            hasAutomergeTarget = true // we can't know this from the graph, but it doesn't hurt (much) to look
            if (botFilter.length == 0) {
                includeInResults = true
                if (changeToConsider.desc.path) {
                    streamDisplayName = getStreamFromPath(changeToConsider.desc.path) || changeToConsider.desc.path
                } else if (changeToConsider.desc.entries.length > 0) {
                    streamDisplayName = getStreamFromPath(changeToConsider.desc.entries[0].depotFile) || streamDisplayName
                }
            }
        }

        if (streamDisplayName.length == 0) {
            streamDisplayName = "//****/****"
        }

        if (includeInResults)
        {
            const upperSteamDisplayName = streamDisplayName.toUpperCase()
            includeInResults = depotFilter.length == 0 || depotFilter.some(depot => upperSteamDisplayName.startsWith(depot))
            includeInResults = includeInResults && (streamFilter.length == 0 || streamFilter.some(re => upperSteamDisplayName.match(re)))
        }

        const p4 = PerforceContext.getServerContext(logger, clToConsider.serverId)

        const srcPrefix = nodeMergeRoot(changeToConsider.node)
        const integratedByFile = new Map<string, IntegratedRecord[]>()
        const batchIntegratedFor = async (entries: DescribeEntry[]) => {
            const filteredEntries = entries.filter(e => e.action != 'move/delete')
            if (filteredEntries.length === 0) return
            const integrated = await p4.integrated(null, filteredEntries.map(e => e.depotFile), {intoOnly: true, startCL: clToConsider.cl})
            for (const r of integrated) {
                const bucket = integratedByFile.get(r.toFile)
                if (bucket) {
                    bucket.push(r)
                }
                else {
                     integratedByFile.set(r.toFile, [r])
                }
            }
        }

        await batchIntegratedFor(changeToConsider.desc.entries)

        let runIntegrated = true
        for (let i=0; i < changeToConsider.desc.entries.length; i++) {
            if (deadlineReached()) {
                break
            }
            const entry = changeToConsider.desc.entries[i]
            // integrated for move/delete will point at the paired move/add not where it was merged to in another stream, so not useful to evaluate it
            if (entry.action != 'move/delete') {
                // External-target changes() queries hit different P4 servers and still
                // need to run per-entry; fire them in parallel. Splicing happens after
                // results come back, using indices captured at fire time.
                const externalQueries = [] as Promise<{idx: number, ext: Node, changes: Awaited<ReturnType<typeof p4.changes>>}>[]
                for (let i=externalServerTargets.length-1; i>=0; i--) {
                    const externalTarget = externalServerTargets[i]
                    // Distinct nodes can share a merge root, so identity is not enough to keep
                    // this off the change's own files (see the same-server dedup below).
                    const targetRoot = nodeMergeRoot(externalTarget)
                    const targetPath = targetRoot && srcPrefix && targetRoot !== srcPrefix
                        ? mapPathToRoot(entry.depotFile, srcPrefix, targetRoot) : null
                    if (targetPath) {
                        const externalP4 = PerforceContext.getServerContext(logger, externalTarget.serverID)
                        externalQueries.push(externalP4.changes(targetPath).then(changes => ({idx: i, ext: externalTarget, changes})))
                    }
                }
                const externalResults = await Promise.all(externalQueries)

                // Pre-fetched integrated results (one batched call covered every entry).
                const integrated: IntegratedRecord[] = runIntegrated ? (integratedByFile.get(entry.depotFile) || []) : []

                // Process matches in descending idx so splice indices stay valid.
                externalResults.sort((a, b) => b.idx - a.idx)
                for (const {idx, ext, changes: extChanges} of externalResults) {
                    for (let change of extChanges) {
                        if (isMergeOf(change.desc, clToConsider.cl)) {
                            const newChangeToConsider = {cl: change.change, serverId: ext.serverID}
                            changeToConsider.destCLs.push(newChangeToConsider)
                            await gatherCLInfo(newChangeToConsider, {parentCL: clToConsider})
                            externalServerTargets.splice(idx, 1)
                            break
                        }
                    }
                }

                if (runIntegrated && integrated.length > 0) {
                    for (let integ of integrated) {
                        if (isSameRootIntegration(integ, srcPrefix)) {
                            continue
                        }
                        const startToRev = integ.startToRev == "#none" ? 0 : parseInt(integ.startToRev.slice(1))
                        const endToRev = parseInt(integ.endToRev.slice(1))
                        if (entry.rev <= endToRev && entry.rev > startToRev)
                        {
                            runIntegrated = false
                            // p4 gives back a string; isMergeOf below needs a number to match source tags
                            const newChangeToConsider = {cl: Number(integ.change), serverId: clToConsider.serverId}
                            const destChange = changes.get(newChangeToConsider)
                            if (destChange) {
                                const newChangeKey = Changes.changeKey(newChangeToConsider)
                                if (!changeToConsider.destCLs.some(cl => Changes.changeKey(cl) === newChangeKey)) {
                                    changeToConsider.destCLs.push(newChangeToConsider)
                                }
                                destChange.sourceCL = clToConsider
                            } else {
                                changeToConsider.destCLs.push(newChangeToConsider)
                                await gatherCLInfo(newChangeToConsider, {parentCL: clToConsider})
                            }
                        }
                    }
                }

                if (!runIntegrated && externalServerTargets.length == 0) {
                    break
                }
            }
            if (hasAutomergeTarget && changeToConsider.desc.entries.length == 1 &&
                        (RobomergeMethodStrings as readonly string[]).includes(changeToConsider.mergeMethod)) {
                // Only one entry and the graph predicts more — fetch more files,
                // then batch the integrated lookups for the newly-revealed entries.
                await getMoreDescEntries(p4, clToConsider, changeToConsider.desc)
                await batchIntegratedFor(changeToConsider.desc.entries.slice(1))
            }
        }

        // Fallback for same-server targets not found via p4 integrated (e.g. conflict resolutions
        // where the user converted integrated files to edits, leaving no p4 integration records).
        sameServerTargets = sameServerTargets.filter(target =>
            !changeToConsider.destCLs.some(cl => { const n = changes.get(cl)?.node; return n && typeof n !== 'string' && n.stream === target.stream })
        )
        if (sameServerTargets.length > 0 && !deadlineReached()) {
            const entries = changeToConsider.desc.entries
                .filter(e => e.action != 'move/delete')

            const targetQueries = [] as Promise<{idx: number, cls: Awaited<ReturnType<typeof p4.changes>>}>[]
            for (let i = sameServerTargets.length - 1; i >= 0; i--) {
                const target = sameServerTargets[i]
                const targetRoot = nodeMergeRoot(target)
                // Equal roots would map every path to itself and search the change's own
                // stream, where a later backout or follow-up mentioning the CL reads as a
                // destination. Distinct nodes can share a root, so identity is not enough.
                if (!targetRoot || !srcPrefix || targetRoot === srcPrefix) continue

                const targetPaths: string[] = []
                for (const entry of entries) {
                    // Entries outside the change's own root (a change spanning streams) can't
                    // be mapped, so leave them out rather than search them as-is.
                    const targetPath = mapPathToRoot(entry.depotFile, srcPrefix, targetRoot)
                    if (targetPath) {
                        targetPaths.push(targetPath)
                    }
                }
                if (targetPaths.length === 0) continue

                targetQueries.push(p4.changes(targetPaths, {since: clToConsider.cl}).then(cls => ({idx: i, cls})))
            }

            const targetResults = await Promise.all(targetQueries)
            // Process in descending idx so splice indices stay valid.
            targetResults.sort((a, b) => b.idx - a.idx)
            for (const {idx, cls} of targetResults) {
                // p4 changes returns one record per (CL, path); dedup by CL number.
                const seen = new Set<number>()
                for (const targetCL of cls) {
                    if (seen.has(targetCL.change)) continue
                    seen.add(targetCL.change)
                    if (isMergeOf(targetCL.desc, clToConsider.cl)) {
                        const newCL = {cl: targetCL.change, serverId: clToConsider.serverId}
                        if (!changeToConsider.destCLs.some(cl => compareTrackedCL(cl, newCL))) {
                            changeToConsider.destCLs.push(newCL)
                            const existingChange = changes.get(newCL)
                            if (existingChange) {
                                existingChange.sourceCL = clToConsider
                            }
                            else {
                                await gatherCLInfo(newCL, {parentCL: clToConsider})
                            }
                        }
                        sameServerTargets.splice(idx, 1)
                        break
                    }
                }
            }
        }
        for (const destCL of changeToConsider.destCLs) {
            if (!clsToConsider.find(cl => compareTrackedCL(cl, destCL))) {
                clsToConsider.push(destCL)
                startConsiderCL(destCL)
            }
        }

        if (includeInResults) {
            const swarmLink = p4.swarmURL ? `${p4.swarmURL}/changes/${clToConsider.cl}` : undefined
            const reconsiderInfo = changeToConsider.node ? buildReconsiderInfo(changeToConsider.node, graph, userTags, botFilter, logger) : undefined
            const backoutReason = changeToConsider.node?.stream
                ? backoutDisabledReason(robo.graphBots.values(), changeToConsider.node.mergeRoot)
                : null
            data.changes[`${clToConsider.cl}`] = {streamDisplayName, swarmLink, mergeMethod: changeToConsider.mergeMethod, sourceCL: changeToConsider.sourceCL?.cl, ...(reconsiderInfo && {reconsiderInfo}), ...(backoutReason && {backoutDisabledReason: backoutReason})}
        }
    }

    // considerCL calls run in parallel and add more as they find destinations, so
    // each catches its own error here: one awaited behind another would otherwise
    // be an unhandled rejection and take down the whole process.
    const startConsiderCL = (cl: TrackedCL) => {
        changePromises.push(considerCL(cl).catch(err => {
            if (traceError === undefined) {
                traceError = err
            }
        }))
    }

    startConsiderCL(clsToConsider[0])
    for (const cp of changePromises) {
        await cp
    }

    if (traceError !== undefined) {
        if (isExecP4Error(traceError)) {
            return perforceFailure(traceError)
        }
        logger.printException(traceError, `trackChange for CL# ${initialCL.cl} failed`)
        throw traceError
    }

    if (timedOut) {
        data.partialMessage = `Trace exceeded ${TRACKCHANGE_DEADLINE_MS / 1000}s — showing partial results. Try narrowing by bots/streams/depots filter, or retry to extend the trace.`
    }

    return {success: true, data}
}