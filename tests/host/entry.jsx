// Run only through run.ps1 in a fresh -m process. All fixtures are generated in this project.
(function () {
    var root = $.global.myDotRun;
    var effectName = $.global.myDotName;
    function engine() {
        if (effectName !== "MY Dot QA") return;
        var type = $.global.myDotCuda ? GpuAccelType.CUDA : GpuAccelType.SOFTWARE;
        app.project.gpuAccelType = type;
        if (app.project.gpuAccelType !== type) throw Error("Requested rendering engine unavailable");
    }
    function log(s) {
        var f = new File(root + "steps.tsv");
        f.encoding = "UTF-8";
        if (!f.open("a")) throw Error("Could not write test evidence");
        f.writeln(s);
        f.close();
    }
    if (!app.project || app.project.file || app.project.dirty || app.project.numItems !== 0) {
        log("ABORT\tExpected an empty, unmodified project");
        return;
    }
    app.beginSuppressDialogs();
    var comp, fx, layer;
    function prop(id) {
        var key = effectName + "-" + ("0000" + id).slice(-4);
        var p = fx.property(key);
        if (!p || p.matchName !== key) throw Error("Missing " + key);
        return p;
    }
    function set(id, value) {
        var p = prop(id);
        p.setValue(value);
        log("set\t" + id + "\t" + String(value) + "\t" + String(p.value));
    }
    function frame(name, t) {
        var f = new File(root + "frames/" + name + ".png");
        comp.saveFrameToPng(t || 0, f);
        log("frame\t" + name + "\t" + app.project.bitsPerChannel + "\t" + (t || 0));
    }
    function selectionState(label) {
        var active = app.project.activeItem, viewer = app.activeViewer;
        log(["selection",label,comp.id,active ? active.id : -1,
             Number(!!viewer && viewer.type === ViewerType.VIEWER_COMPOSITION),
             Number(layer.selected),Number(fx.selected),comp.time].join("\t"));
    }
    function sub(name) {
        return app.project.items.addComp(name, 192, 128, 1, 2, 24);
    }
    function rect(c, w, h, x, y, opacity) {
        var l = c.layers.addSolid([1,0,0], "red", w, h, 1);
        l.property("ADBE Transform Group").property("ADBE Position").setValue([x,y]);
        l.property("ADBE Transform Group").property("ADBE Opacity").setValue(opacity);
        return l;
    }
    function attach(l) {
        layer = l;
        fx = l.property("ADBE Effect Parade").addProperty(effectName);
        if (!fx || fx.matchName !== effectName) throw Error("MY Dot not loaded");
    }
    function keyValues(step) {
        var size = prop(105);
        log(step + "\t" + size.valueAtTime(0,false) + "\t" + size.valueAtTime(0.5,false)
            + "\t" + size.valueAtTime(1,false) + "\t" + prop(503).value);
    }
    try {
        log("host\t" + app.version + "\t" + app.buildNumber + "\t" + app.isoLanguage);
        engine();
        app.project.bitsPerChannel = 8;
        comp = sub("MY Dot - grid");
        attach(comp.layers.addSolid([1,1,1], "target", 192, 128, 1));
        for (var j = 1; j <= fx.numProperties; ++j) {
            var p = fx.property(j), value = "";
            try { value = String(p.value); } catch (e) {}
            log("param\t" + j + "\t" + p.matchName + "\t" + p.name + "\t" + value);
        }
        frame("default");
        set(202,64); set(203,64); set(105,40);
        for (var shape = 1; shape <= 6; ++shape) {
            set(101,shape);
            if (shape === 3) set(102,50);
            frame("shape" + shape);
        }
        var stamp = sub("MY Dot - alpha stamp");
        rect(stamp,40,8,52,20,100);
        rect(stamp,40,8,52,52,50);
        rect(stamp,8,24,36,36,100);
        rect(stamp,8,24,68,36,100);
        rect(stamp,24,24,52,36,100).inPoint = 1;
        var stampLayer = comp.layers.add(stamp);
        stampLayer.enabled = false;
        set(103,stampLayer.index);
        set(104,[0,0,1,1]);
        frame("custom");
        frame("stampFilled",1.25);
        frame("stampRewind");
        var mask = sub("MY Dot - left alpha");
        rect(mask,96,128,48,64,100);
        var maskLayer = comp.layers.add(mask);
        maskLayer.enabled = false;
        set(401,3);
        frame("unassignedMask");
        set(402,maskLayer.index);
        frame("mask");
        set(404,1);
        frame("inverted");
        set(401,2);
        frame("unmasked");
        set(101,1);
        set(601,2);
        frame("background");
        set(601,1);
        log(["backgroundMenu",prop(601).minValue,prop(601).maxValue,prop(601).value].join("\t"));

        var probe = comp.layers.addNull();
        var slider = probe.property("ADBE Effect Parade").addProperty("ADBE Slider Control").property(1);
        set(109,37.123);
        var nativeBlue = sub("MY Dot - reference blue");
        nativeBlue.layers.addSolid([0,0,1], "blue", 192,128,1).property("ADBE Transform Group")
            .property("ADBE Opacity").setValue(37.123);
        var nativeWhite = nativeBlue.layers.addSolid([1,1,1], "white", 192,128,1);
        nativeWhite.moveToEnd();
        var white = comp.layers.addSolid([1,1,1], "white",192,128,1);
        white.moveToEnd();
        white.enabled = false;
        var depths = [8,16,32];
        for (j = 0; j < depths.length; ++j) {
            app.project.bitsPerChannel = depths[j];
            frame("depth" + depths[j]);
            nativeWhite.enabled = false;
            nativeBlue.saveFrameToPng(0, new File(root+"frames/native"+depths[j]+".png"));
            nativeWhite.enabled = true;
            nativeBlue.saveFrameToPng(0, new File(root+"frames/nativeOver"+depths[j]+".png"));
            white.enabled = true;
            frame("overWhite" + depths[j]);
            white.enabled = false;
            slider.expression = 'thisComp.layer("target").sampleImage([96,64],[1,1],true,time)[3] * 10000 + ' + j;
            var numeric = slider.valueAtTime(0,false);
            log("alpha\t" + app.project.bitsPerChannel + "\t" + (numeric-j)/10000 + "\t" +
                prop(109).value + "\t" + slider.expressionError);
            set(109,100);
            prop(104).setValue([0.38917,0.76253,0.17851,1]);
            var rgb = [];
            for (var channel = 0; channel < 3; ++channel) {
                slider.expression = 'thisComp.layer("target").sampleImage([96,64],[1,1],true,time)[' + channel + '] * 10000';
                rgb.push(slider.valueAtTime(0,false)/10000);
                if (slider.expressionError) throw Error(slider.expressionError);
            }
            log("rgb\t" + app.project.bitsPerChannel + "\t" + rgb.join(",") + "\t" + String(prop(104).value));
            set(104,[0,0,1,1]); set(109,37.123);
        }
        white.remove(); probe.remove();
        app.project.bitsPerChannel = 8;
        set(109,100); set(101,5);
        set(107,13.5); set(206,27.25);
        for (j = 1; j <= 3; ++j) { set(108,j); frame("rotation" + j); }
        set(504,33); set(506,90); set(507,30);
        set(508,10); set(509,10); set(510,130); set(511,20); set(512,20);
        set(503,77); frame("seed77",1);
        set(503,78); frame("seed78");
        set(503,77); frame("seed77again",0.25);
        prop(105).setValueAtTime(0,10.123);
        prop(105).setValueAtTime(1,35.127);
        keyValues("keys");
        frame("middle",0.5);
        var copy = layer.duplicate();
        fx = copy.property("ADBE Effect Parade").property(effectName);
        keyValues("copy");
        layer.enabled = false;
        frame("copied",0.5);
        copy.remove();
        layer.enabled = true;

        comp = sub("MY Dot - sample");
        attach(comp.layers.addSolid([0.25,0.25,0.25], "gray", 192, 128, 1));
        set(202,64); set(203,64); set(105,40); set(301,2);
        frame("luma");
        set(302,1); frame("lumaInv");

        var partial=sub("MY Dot - partial input");
        rect(partial,96,128,48,64,50);
        var halfBlue=sub("MY Dot - reference foreground");
        halfBlue.layers.addSolid([0,0,1],"blue",192,128,1)
            .property("ADBE Transform Group").property("ADBE Opacity").setValue(50);
        var nativePartial=sub("MY Dot - reference partial");
        nativePartial.layers.add(partial);
        nativePartial.layers.add(halfBlue);
        comp=sub("MY Dot - over original");
        attach(comp.layers.add(partial));
        set(401,2); set(202,64); set(203,64); set(105,24);
        set(109,50); set(104,[0,0,1,1]);
        for (j=0;j<depths.length;++j) {
            app.project.bitsPerChannel=depths[j];
            set(601,1); frame("clearDots"+depths[j]);
            set(601,2); frame("overInput"+depths[j]);
            nativePartial.saveFrameToPng(0,new File(root+"frames/nativePartial"+depths[j]+".png"));
            set(401,1); frame("maskedInput"+depths[j]); set(401,2);
            set(601,1); frame("clearAgain"+depths[j]);
        }
        app.project.bitsPerChannel=8;

        var grey = sub("MY Dot - translucent grey");
        grey.layers.addSolid([0.5,0.5,0.5],"grey",192,128,1).property("ADBE Transform Group")
            .property("ADBE Opacity").setValue(50);
        comp = sub("MY Dot - luma through alpha");
        attach(comp.layers.add(grey));
        set(202,64); set(203,64); set(105,40); set(401,2); set(301,2);
        frame("partialGrey");
        var greyMap = comp.layers.add(grey);
        greyMap.enabled = false;
        set(301,1); set(701,1); set(706,1); set(707,greyMap.index); set(711,-100);
        frame("partialMap");

        comp = sub("MY Dot - alpha input");
        attach(comp.layers.add(mask));
        set(202,64); set(203,64); set(105,40);
        frame("defaultMask");
        set(401,2); frame("noMask");
        set(301,3); frame("alpha");
        set(302,1); frame("alphaInv");

        // Six sample levels, with isolated disks and off-center grid alignment.
        for (var input = 2; input <= 3; ++input) {
            var ramp = sub("MY Dot - ramp source " + input);
            for (var band = 0; band < 6; ++band) {
                var tone = input === 2 ? band / 5 : 1;
                var strip = ramp.layers.addSolid([tone,tone,tone],"step",32,128,1);
                var tx = strip.property("ADBE Transform Group");
                tx.property("ADBE Position").setValue([16+32*band,64]);
                if (input === 3) tx.property("ADBE Opacity").setValue(20*band);
            }
            comp = sub("MY Dot - ramp " + input);
            attach(comp.layers.add(ramp));
            set(204,[16,64]); set(202,32); set(203,64); set(105,24);
            set(401,2); set(301,input);
            frame("ramp" + input);
            set(302,1); frame("reversed" + input);
        }

        comp = sub("MY Dot - effector");
        attach(comp.layers.addSolid([1,1,1], "dots", 192, 128, 1));
        set(202,64); set(203,64); set(105,20); set(104,[1,0,0,1]);
        frame("off");
        set(701,1); frame("zero");
        set(703,256); set(711,-100);
        for (j = 1; j <= 5; ++j) { set(706,j); frame("field" + j); }
        set(706,1);
        var mapLayer = comp.layers.add(mask);
        mapLayer.enabled = false;
        set(707,mapLayer.index);
        frame("map");
        set(702,[160,64]); frame("mapRight");
        set(702,[0,0]); frame("mapOrigin");
        set(702,[96,64]); frame("mapReset");
        set(204,[80,64]); frame("gridMoved");
        log("independent\t" + String(prop(204).value) + "\t" + String(prop(702).value));
        set(204,[96,64]);
        set(703,0); frame("mapZero");
        set(703,256); set(706,2); set(711,0);
        set(709,100); frame("double"); set(709,0);
        set(713,120); frame("hue"); set(713,0);
        set(714,-100); frame("sat"); set(714,0);
        set(715,-50); frame("value"); set(715,0);
        set(101,5); frame("upright");
        set(712,36); frame("turn"); set(712,0);
        set(101,1); set(711,-100); set(706,4);
        function animate(id, first, last) {
            prop(id).setValueAtTime(0,first);
            prop(id).setValueAtTime(1,last);
            log("anim\t" + id + "\t" + String(prop(id).valueAtTime(0.5,false)));
        }
        animate(702,[64,64],[128,64]);
        animate(703,64,192); animate(704,-45,45); animate(705,50,100);
        // Use the host's own spatial interpolation as an independent reference.
        var control = comp.layers.addSolid([1,1,1], "reference", 192, 128, 1);
        control.enabled = false;
        var point = control.property("ADBE Effect Parade").addProperty("ADBE Point Control").property(1);
        point.setValueAtTime(0,[64,64]);
        point.setValueAtTime(1,[128,64]);
        // Mirror E02's evaluation order, including its first midpoint query.
        log("referenceMid\t" + String(point.valueAtTime(0.5,false)));
        for (j = 0; j <= 4; ++j) {
            log("reference\t" + j/4 + "\t" + String(point.valueAtTime(j/4,false)) +
                "\t" + String(prop(702).valueAtTime(j/4,false)));
        }
        frame("end",1); frame("start");
        var targetViewer = comp.openInViewer();
        if (!targetViewer) throw Error("Unable to open the effector composition");
        targetViewer.setActive();
        comp.time = 0.5;
        control.selected = false;
        mapLayer.selected = false;
        layer.selected = true;
        fx.selected = false;
        selectionState("midBefore");
        frame("mid",0.5);
        selectionState("midAfter");
        frame("repeat",1);
        fx.selected = true;
        selectionState("selectedBefore");
        frame("selected",0.5);
        selectionState("selectedAfter");
        fx.selected = false;
        for (j = 0; j < depths.length; ++j) {
            app.project.bitsPerChannel = depths[j];
            frame("anim" + depths[j] + "_end",1);
            frame("anim" + depths[j] + "_start",0);
            frame("anim" + depths[j] + "_mid",0.5);
        }
        app.project.bitsPerChannel = 8;
        comp.resolutionFactor = [2,2];
        comp.saveFrameToPng(0.5,new File(root+"half.png"));
        comp.resolutionFactor = [4,4];
        comp.saveFrameToPng(0.5,new File(root+"quarter.png"));
        comp.resolutionFactor = [1,1];

        var projectFile = new File(root + "fixture.aep");
        app.project.save(projectFile);
        app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        app.open(projectFile);
        for (j = 1; j <= app.project.numItems; ++j) {
            if (app.project.item(j).name === "MY Dot - grid") comp = app.project.item(j);
            if (app.project.item(j).name === "MY Dot - effector")
                app.project.item(j).saveFrameToPng(0.5,new File(root+"frames/reopenField.png"));
        }
        fx = comp.layer("target").property("ADBE Effect Parade").property(effectName);
        keyValues("reopened");
        frame("reopened",0.5);
        app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        if (!app.project || app.project.file || app.project.dirty || app.project.numItems) throw Error("Expected clean project");
        engine();
        comp = app.project.items.addComp("MY Dot - Orbit", 960, 540, 1, 4, 30);
        attach(comp.layers.addSolid([0.017,0.045,0.111], "MY Dot", 960, 540, 1));
        set(101,3); set(102,38); set(105,4); set(202,21); set(203,21); set(206,-23);
        prop(104).setValue([0.13,0.78,1,1]);
        set(504,9); set(506,6); set(510,6);
        set(601,2);
        set(701,1); set(706,3); set(709,355); set(712,90); set(713,160);
        prop(703).setValueAtTime(0,350); prop(703).setValueAtTime(2,850); prop(703).setValueAtTime(4,350);
        comp.time = 2;
        comp.saveFrameToPng(2,new File(root+"orbit.png"));
        app.project.save(new File(root + "MY Dot - Orbit.aep"));
        log("complete");
    } catch (ex) {
        log("ERROR\t" + ex.line + "\t" + ex.toString());
        app.exitCode = 1;
    } finally {
        if (app.project && (!app.project.file || app.project.file.parent.fsName === new Folder(root).fsName))
            app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        app.endSuppressDialogs(false);
    }
}());
