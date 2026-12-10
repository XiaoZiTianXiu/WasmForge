// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

class FlowOptions{
    showOnlyForced = false;
    showFiltered = false;
    showGroups = false;
    hideDisconnected = false;
}


function setDefault(map, key, def) {
    const val = map.get(key);
    if (val) {
        return val;
    }
    map.set(key, def);
    return def;
}

function renderGraph(src) {
    return Viz.instance().then(function (viz) {
        try {
            return viz.renderSVGElement(src);
        }
        catch (err) {
            console.log(src)
            throw err
        }
    })
}

function parseOptions(search) {

    let options = new FlowOptions();
    
    options.showOnlyForced = !!search.match(/showOnlyForced/i);
    options.showFiltered = !!search.match(/showFiltered/i);
    options.showGroups = !!search.match(/showGroups/i);
    options.hideDisconnected = !!search.match(/hideDisconnected/i);

    return options;

}

// Returns { lines, usedEdgeStyles } where `lines` is the dot source as a
// string array and `usedEdgeStyles` is a Set of the edge-style keys the
// builder actually emitted (used by showFlowGraph to prune the legend).
function makeGraph(data, args) {
    const options = args;
    const singleBotName = args.singleBotName;
    if (singleBotName) {
        return (new Graph(data, options)).singleBot(singleBotName);
    }
    const botNames = args.botNames;
    if (botNames.length > 0) {
        options.botsToShow = botNames.map(s => s.toUpperCase());
    }
    return (new Graph(data, options)).allBots();
}

// Map from edge-style keys (EDGE_STYLES in flow.graph.js) to the legend row's
// `.arrow` CSS class. Rows whose class isn't matched by any actually-used
// style get pruned from the cloned legend.
const _LEGEND_CLASS_BY_EDGE_STYLE = {
    forced:      'auto-merge-arrow',
    gated:       'gated-auto-merge-arrow',
    onRequest:   'on-request-arrow',
    blockAssets: 'block-assets-arrow',
    defaultFlow: 'default-flow-arrow',
    roboshelf:   'roboshelf-arrow'
};

// Prune legend rows whose .arrow class isn't in `keepClasses`. Header rows
// without an .arrow cell are left alone. Used by both showFlowGraph (which
// passes classes derived from used edge styles) and trackchange.js (which
// passes classes derived from used mergeMethod keys).
function pruneLegendByClasses($legend, keepClasses) {
    if (!keepClasses || !keepClasses.size) return;
    $legend.find('tr').each(function () {
        const $row = $(this);
        const $arrow = $row.find('td.arrow');
        if ($arrow.length === 0) return;
        let match = false;
        keepClasses.forEach(cls => { if ($arrow.hasClass(cls)) match = true; });
        if (!match) $row.remove();
    });
}

function pruneLegendByUsedStyles($legend, usedEdgeStyles) {
    if (!usedEdgeStyles || !usedEdgeStyles.size) return;
    const keep = new Set();
    usedEdgeStyles.forEach(style => {
        const cls = _LEGEND_CLASS_BY_EDGE_STYLE[style];
        if (cls) keep.add(cls);
    });
    pruneLegendByClasses($legend, keep);
}

// Per-branch graphNodeColor (yellow, lightcoral, ...) gets baked into the
// rendered SVG as a `fill` attribute on the node polygon. In light mode these
// saturated fills work fine; in dark mode they fight the page. To keep the
// color information without the eye-piercing fill, dark mode repurposes the
// custom color as the node's *stroke* and replaces the fill with a single
// dark surface. The original fill/stroke get stashed on data-* attributes so
// we can restore on toggle without re-running viz-js.
const _NODE_DEFAULT_FILLS = new Set([
    'moccasin', '#ffe4b5', 'white', '#ffffff', '#fff', 'none', 'transparent', ''
]);
const _DARK_NODE_BG = '#2a2d33';

function applyThemeToNodeColors(svgEl) {
    if (!svgEl) return;
    const isDark = document.documentElement.classList.contains('dark');
    const nodes = svgEl.querySelectorAll('.node');
    nodes.forEach(nodeGroup => {
        const p = nodeGroup.querySelector('polygon');
        if (!p) return;
        const texts = nodeGroup.querySelectorAll('text');

        if (!p.hasAttribute('data-original-fill')) {
            p.setAttribute('data-original-fill', p.getAttribute('fill') || '');
        }
        if (!p.hasAttribute('data-original-stroke')) {
            p.setAttribute('data-original-stroke', p.getAttribute('stroke') || '');
        }
        const origFill = p.getAttribute('data-original-fill');
        const origStroke = p.getAttribute('data-original-stroke');
        const isCustom = !_NODE_DEFAULT_FILLS.has(origFill.toLowerCase());

        if (isDark && isCustom) {
            // Color survives as the border + label color — fill becomes the
            // dark surface. The bumped stroke width keeps the identity color
            // legible at a glance; tinting the text makes it unmistakable.
            p.setAttribute('fill', _DARK_NODE_BG);
            p.setAttribute('stroke', origFill);
            p.setAttribute('stroke-width', '3');
            // CSS sets .branch-graph text { fill: #e4e6eb } in dark mode,
            // so we have to win on specificity via inline style.
            texts.forEach(t => { t.style.fill = origFill; });
        } else {
            // Light mode (or default-colored node) — restore originals so the
            // light look is untouched. Default-colored fills are handled in
            // dark mode by CSS attribute selectors (see darkmode.css).
            p.setAttribute('fill', origFill);
            p.setAttribute('stroke', origStroke);
            p.removeAttribute('stroke-width');
            texts.forEach(t => { t.style.fill = ''; });
        }
    });
}

// Re-skin every rendered flow graph when the user toggles the theme.
// dark-mode.js fires `rm-theme-change` after applying the new theme class to
// <html>, so by the time this runs the new theme is already in effect.
document.addEventListener('rm-theme-change', function () {
    document.querySelectorAll('svg.branch-graph').forEach(applyThemeToNodeColors);
});

function getAllBots(data) {
    let allBots = new Set();

    for (branch of data) {
        allBots.add(branch.bot);
    }

    return allBots;
}

function savePNG() {
    const svg = document.getElementById("svgSpan").querySelector('svg');
    const svgBoundingRect = svg.getBoundingClientRect();

    var canvas = document.getElementById("cnvs");
    canvas.width = svgBoundingRect.width*1.02; // 2% wider seems to be needed to actually fit the image on the canvas
    canvas.height = svgBoundingRect.height;

    const svgData = new XMLSerializer().serializeToString(svg);
    const imgBlob = new Blob([svgData], { type: 'image/svg+xml' });
    var img = new Image();
    img.onload = function () {
        canvas.getContext('2d').drawImage(img, 0, 0);
        var a = document.createElement('a');
        a.href = canvas.toDataURL('image/png').replace('image/png', 'octet/stream');
        a.download = 'botGraph.png'; // TODO: Dynamic Name Generation
        a.click();
    };
    const win = window.URL || window.webkitURL || window;
    img.src = win.createObjectURL(imgBlob);
}

function showFlowGraph(data, args, addlegend) {
    const { lines, usedEdgeStyles } = makeGraph(data, args);
    const graphContainer = $('<div class="clearfix">');
    const flowGraph = $('<div class="flow-graph" style="display:inline-block;">').appendTo(graphContainer);
    flowGraph.append($('<div>').css('text-align', 'center').text("Building graph..."));
    renderGraph(lines.join('\n'))
        .then(svg => {

        if(addlegend)
        {
            const $legend = $('#graph-key-template')
                .clone()
                .removeAttr('id')
                .css('display', 'inline-block');
            // Only show legend rows whose arrow type actually appears in the graph.
            pruneLegendByUsedStyles($legend, usedEdgeStyles);
            $legend.appendTo(graphContainer);
        }


        $('#graph-loading-text').hide();
        const span = $('<span id="svgSpan">').css('margin', 'auto').html(svg);
        const svgEl = $('svg', span).addClass('branch-graph').removeAttr('width');
        // scale graph to 70% of default size, but never smaller than MIN_GRAPH_HEIGHT
        // (single-node graphs render tiny without a floor)
        const MIN_GRAPH_HEIGHT = 60;
        const height = Math.max(Math.round(parseInt(svgEl.attr('height')) * .7), MIN_GRAPH_HEIGHT);
        svgEl.attr('height', height + 'px').css('vertical-align', 'top');
        flowGraph.empty();
        flowGraph.append($('<img src="/img/save.png" style="position:absolute" onclick="savePNG()" title="Save Graph as PNG" width="16">'));
        flowGraph.append(span);
        flowGraph.append($('<canvas id="cnvs" class="hidden"></canvas>'))
        // Apply theme-aware node coloring (turns custom fills into outlines
        // under dark mode) once the SVG is in the DOM.
        applyThemeToNodeColors(svgEl[0]);
    });
    return graphContainer;
}
