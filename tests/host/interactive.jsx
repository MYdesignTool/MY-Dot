// Run only in a fresh, owned AE process. $.global.myDotRun ends in '/'.
// Write "1 mode 4" to command.txt, wait for that ID in state.tsv, then send
// a new ID. Manual edits are logged as "observed", never simulated here.
(function (root) {
    if (!root || !new Folder(root).exists) throw Error("Missing run directory");
    function write(name, data, append) {
        var f = new File(root + name);
        f.encoding = "UTF-8";
        if (!f.open(append ? "a" : "w")) throw Error("Cannot write " + name);
        try { f.writeln(data); } finally { f.close(); }
    }
    function problem(e) {
        return ("line " + e.line + " " + String(e)).replace(/[\t\r\n]+/g," ");
    }
    if (!app.project || app.project.file || app.project.dirty || app.project.numItems ||
        $.global.myDotPoll || new File(root+"ready.txt").exists) {
        write("error.txt","Expected an empty project and a new run");
        return;
    }
    app.exitAfterLaunchAndEval = false;
    var comp, layer, map, effect, compId, layerId, itemCount;
    var lastID = 0, previous = "", running = true;
    var header = "id\tevent\tviewer\tzoom\tselected\ttime\tE01\tE06\tE02\tE03\tE04\tG04" +
                 "\tposition\tscale\trotation\tkeysE02\tkeysE03\tkeysE04\tresolution\tms";

    function ownProject() {
        try {
            return app.project && !app.project.file && app.project.numItems === itemCount &&
                comp.id === compId && layer.id === layerId && comp.numLayers === 2 &&
                app.project.itemByID(compId) != null && comp.layer(layer.index).id === layerId;
        } catch (e) { return false; }
    }
    function prop(n) {
        var name = $.global.myDotName + "-" + ("0000" + n).slice(-4);
        var p = effect.property(name);
        if (!p || p.matchName !== name) throw Error("Missing " + name);
        return p;
    }
    function tr(name) { return layer.property("ADBE Transform Group").property("ADBE " + name); }
    function set(n, v) {
        var p = prop(n);
        if (p.numKeys) p.setValueAtTime(comp.time, v);
        else p.setValue(v);
    }
    function selectEffect() {
        app.project.toolType = ToolType.Tool_Arrow;
        map.selected = false;
        layer.selected = true;
        effect.selected = true;
    }
    function show(host) {
        var view = host.openInViewer();
        if (!view) throw Error("Cannot open viewer");
        selectEffect();
        view.setActive();
        return view;
    }
    function transform(enabled) {
        tr("Position").setValue(enabled ? [352,196] : [320,180]);
        tr("Scale").setValue(enabled ? [125,75] : [100,100]);
        tr("Rotate Z").setValue(enabled ? 30 : 0);
    }
    function keySummary(p) {
        var keys = [];
        for (var i = 1; i <= p.numKeys; ++i) keys.push(p.keyTime(i) + "=" + String(p.keyValue(i)));
        return keys.join(";") || "-";
    }
    function record(event) {
        var v = app.activeViewer, view = "none", zoom = "-";
        if (v) {
            if (v.type === ViewerType.VIEWER_COMPOSITION) view = "comp";
            else if (v.type === ViewerType.VIEWER_LAYER) view = "layer";
            else view = "other";
            if (v.views.length) zoom = v.views[v.activeViewIndex].options.zoom;
        }
        var data = [view,zoom,Number(effect.selected),comp.time,prop(701).value,prop(706).value,
            String(prop(702).value),prop(703).value,prop(704).value,String(prop(204).value),
            String(tr("Position").value),String(tr("Scale").value),tr("Rotate Z").value,
            keySummary(prop(702)),keySummary(prop(703)),keySummary(prop(704)),String(comp.resolutionFactor)].join("\t");
        if (!event && data === previous) return;
        previous = data;
        var row = [lastID,event || "observed",data,new Date().getTime()].join("\t");
        write("events.tsv",row,true);
        write("state.tsv",header + "\n" + row);
    }
    function readCommand() {
        var file = new File(root + "command.txt");
        if (!file.exists || !file.open("r")) return null;
        var line;
        try { line = file.readln(); } finally { file.close(); }
        var words = line.replace(/^[\uFEFF\s]+|\s+$/g, "").split(/\s+/);
        if (words.length < 2 || !/^\d+$/.test(words[0]) || Number(words[0]) <= lastID) return null;
        lastID = Number(words.shift());
        return words;
    }
    function number(s, min, max) {
        var value = Number(s);
        if (!isFinite(value) || value < min || value > max) throw Error("Bad argument " + s);
        return value;
    }
    function setupKeys(add) {
        var p, value;
        for (var i = 702; i <= 704; ++i) {
            p = prop(i);
            value = p.value;
            while (p.numKeys) p.removeKey(p.numKeys);
            if (add) {
                p.setValueAtTime(0, value);
                p.setValueAtTime(2, value);
            } else p.setValue(value);
        }
        comp.time = add ? 1 : 0;
    }
    function command(args) {
        var action = args[0], v, n;
        switch (action) {
        case "read": return;
        case "select": selectEffect(); return;
        case "deselect": effect.selected = false; layer.selected = false; return;
        case "comp": show(comp); return;
        case "layer": show(layer); return;
        case "zoom":
            v = app.activeViewer;
            if (!v || !v.views.length) throw Error("Expected active viewer");
            v.views[v.activeViewIndex].options.zoom = number(args[1],0.01,16);
            return;
        case "resolution":
            n = number(args[1],1,4);
            if (n !== 1 && n !== 2 && n !== 4) throw Error("Expected 1, 2 or 4");
            comp.resolutionFactor = [n,n];
            return;
        case "undo": app.executeCommand(16); return;
        case "redo": app.executeCommand(2035); return;
        case "time": comp.time = number(args[1],0,3); return;
        case "frame":
            comp.saveFrameToPng(comp.time,new File(root+"frame-"+lastID+".png"));
            return;
        case "quit":
            record("quit");
            running = false;
            if (!ownProject() || !app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES))
                throw Error("Test project not closed");
            write("finished.txt","Closed test project");
            app.quit();
            return;
        }
        app.beginUndoGroup("MY Dot fixture " + action);
        try {
            switch (action) {
            case "mode":
                n = number(args[1],1,5);
                if (n !== Math.floor(n)) throw Error("Expected integer mode");
                set(706,n); break;
            case "on": set(701,1); break;
            case "off": set(701,0); break;
            case "move": set(702,[number(args[1],-10000,10000),number(args[2],-10000,10000)]); break;
            case "diameter": set(703,number(args[1],0,60000)); break;
            case "angle": set(704,number(args[1],-3600,3600)); break;
            case "transform": transform(true); break;
            case "normal": transform(false); break;
            case "key": setupKeys(true); break;
            case "unkey": setupKeys(false); break;
            case "reset":
                setupKeys(false);
                transform(false);
                set(701,1); set(706,2); set(702,[320,180]); set(703,160); set(704,0);
                comp.resolutionFactor = [1,1];
                break;
            default: throw Error("Unknown action " + action);
            }
            selectEffect();
        } finally { app.endUndoGroup(); }
    }
    function poll() {
        if (!running) return;
        try {
            if (!ownProject()) throw Error("No longer in owned test project");
            var args = readCommand();
            if (args) {
                try { command(args); }
                catch (e) {
                    write("errors.tsv",lastID + "\t" + problem(e),true);
                    if (running) record("error");
                    args = null;
                }
            }
            if (!running) return;
            record(args ? args.join(" ") : "");
            app.scheduleTask("$.global.myDotPoll()",180,false);
        } catch (e) {
            running = false;
            write("error.txt",problem(e));
        }
    }
    try {
        app.project.bitsPerChannel = 8;
        comp = app.project.items.addComp("MY Dot - T18 T19",640,360,1,4,24);
        var pattern = app.project.items.addComp("Weight map",640,360,1,4,24);
        pattern.layers.addSolid([1,1,1],"White field",240,160,1);
        map = comp.layers.add(pattern);
        map.enabled = false;
        layer = comp.layers.addSolid([0.05,0.07,0.12],"MY Dot test",640,360,1);
        effect = layer.property("ADBE Effect Parade").addProperty($.global.myDotName);
        if (!effect || effect.matchName !== $.global.myDotName) throw Error("MY Dot missing");
        set(104,[0.23,0.51,0.83,1]); set(105,4); set(202,20); set(203,20);
        set(601,0); set(602,[0.03,0.065,0.12,1]);
        set(701,1); set(703,160); set(704,0); set(706,1); set(707,map.index); set(706,2);
        set(709,240);
        compId = comp.id; layerId = layer.id; itemCount = app.project.numItems;
        var initial = show(comp);
        initial.views[initial.activeViewIndex].options.zoom = 1;
        write("events.tsv",header);
        record("ready");
        $.global.myDotPoll = poll;
        app.scheduleTask("$.global.myDotPoll()",180,false);
        write("ready.txt",app.version + " " + app.buildNumber + " " + app.isoLanguage);
    } catch (e) {
        write("error.txt",problem(e));
    }
})($.global.myDotRun);
