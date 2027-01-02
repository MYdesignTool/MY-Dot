// Serial warm-frame timing. Native callback intervals exclude PNG compression.
(function (root) {
    var name=$.global.myDotName;
    if (name!=="MY Dot QA" || !app.project || app.project.file || app.project.dirty ||
        app.project.numItems || app.project.renderQueue.numItems) throw Error("Expected blank QA host");
    function log(row) {
        var f=new File(root+"steps.tsv");
        if (!f.open("a")) throw Error("Cannot open report");
        f.writeln(row.join("\t")); f.close();
    }
    function offset() {
        var f=new File(root+"render.tsv");
        return f.exists ? f.length : 0;
    }
    var staticRamp;
    function scene(label,w,h,shape,pitch,size) {
        var latency=$.global.myDotLatency;
        var measured=$.global.myDotThroughput || latency;
        var count=measured || $.global.myDotProfile ? 32 : 8;
        if ($.global.myDotIdle) count=32;
        if (latency) {
            count=label==="photo4k" ? 16 : 8;
            if (shape===5) count=48;
        }
        if ($.global.myDotQueue) count=w>=3840 ? 12 : 48;
        var edit=label==="edit4k";
        var c=edit ? staticRamp : app.project.items.addComp(label,w,h,1,$.global.myDotQueue ? count/24 : 2,24);
        if (label==="photo4k") staticRamp=c;
        // The ordinary workloads use only source alpha. Vary the unused RGB
        // so even frame zero needs a fresh callback on repeated runs.
        var tag=parseInt(root.slice(-5,-1),16);
        var original=label==="motion4k" || label==="edit4k" || label==="original4k" || label==="starOver" || label==="photo4k" || label==="alpha4k";
        var base=original || $.global.myDotProfile ? [.72,.26,.14] : [.72,(tag%256)/255,Math.floor(tag/256)/255];
        var l;
        if (edit) l=c.layer(1);
        else if (measured && (label==="starOver" || label==="alpha4k")) {
            var opts=new ImportOptions(new File(root+label+".png"));
            opts.sequence=false;
            var asset=app.project.importFile(opts);
            if (asset.mainSource.hasAlpha) asset.mainSource.alphaMode=AlphaMode.STRAIGHT;
            l=c.layers.add(asset);
        } else l=c.layers.addSolid(base,"target",w,h,1);
        if (label==="photo4k" || label==="motion4k" || label==="edit4k") {
            var stack=l.property("ADBE Effect Parade");
            var ramp=edit ? stack.property("ADBE Ramp") : stack.addProperty("ADBE Ramp");
            ramp.property(1).setValue([7,0]); ramp.property(3).setValue([w,h]);
            if (label==="motion4k") {
                ramp.property(1).setValueAtTime(0,[71,17]);
                ramp.property(1).setValueAtTime((count-1)/24,[w*.8,h*.6]);
            }
            if (label==="edit4k") ramp.property(2).setValue([.95,.12,.21,1]);
        }
        var addStart=new Date().getTime();
        var effects=l.property("ADBE Effect Parade");
        var fx=edit ? effects.property(name) : effects.addProperty(name);
        if (latency && !edit) log(["add",label,new Date().getTime()-addStart]);
        function p(n) { return fx.property(name+"-"+("0000"+n).slice(-4)); }
        function set(n,x) { p(n).setValue(x); }
        set(101,shape); set(105,size); set(202,pitch); set(203,pitch);
        set(104,[.17,.73,.95,1]); set(109,72);
        if (shape===6) {
            var stamp=app.project.items.addComp("stamp",512,512,1,1,24);
            function rect(x,y,a,b,alpha) {
                var t=stamp.layers.addSolid([1,1,1],"part",a,b,1).property("ADBE Transform Group");
                t.property("ADBE Position").setValue([x,y]);
                t.property("ADBE Opacity").setValue(alpha);
            }
            rect(160,64,256,64,100); rect(64,220,64,248,100);
            rect(256,320,320,48,50); rect(384,176,64,240,80);
            var map=c.layers.add(stamp); map.enabled=false;
            set(103,map.index); set(107,17);
        }
        if (shape===5) {
            set(206,17.5); set(504,21); set(506,58); set(510,37);
            set(508,pitch*.14); set(509,pitch*.14);
            set(701,1); set(703,h*.6); set(709,48); set(712,107);
        }
        // Vary the seed so the disk cache cannot serve an earlier run.
        // No randomness is enabled for these three profile scenes.
        if ($.global.myDotProfile || (measured && shape!==5)) set(503,parseInt(root.slice(-6,-1),16)%1000000);
        if (label==="bare") set(401,2);
        if (label==="unmasked4k") set(401,2);
        if (original) set(601,2);
        if (latency && (p(101).value!==shape || p(601).value!==(original ? 2 : 1) ||
            p(401).value!==(label==="bare" ? 2 : 1) || Math.abs(p(202).value-pitch)>.00001))
            throw Error("Unexpected settings in "+label);
        for (var i=0;i<count;++i) p(204).setValueAtTime(i/24,[w/2+.123+i*.173,h/2+.047+i*.081]);
        if ($.global.myDotQueue) {
            var queue=app.project.renderQueue, item=queue.items.add(c);
            item.logType=LogType.ERRORS_ONLY;
            var output=item.outputModule(1);
            output.applyTemplate("TIFF Sequence with Alpha");
            output.file=new File(root+"frames/"+label+"-[####].tif");
            var begin=offset(), first=new Date().getTime();
            queue.render();
            log(["queue",label,begin,offset(),count,w,h,new Date().getTime()-first]);
            if (item.status!==RQItemStatus.DONE) throw Error("Incomplete "+label);
            item.remove();
            return;
        }
        if (measured && original) {
            var dots=c.duplicate(), backdrop=c.duplicate(), ref=app.project.items.addComp("native"+label,w,h,1,2,24);
            dots.layer(1).property("ADBE Effect Parade").property(name).property(name+"-0601").setValue(1);
            backdrop.layer(1).property("ADBE Effect Parade").property(name).remove();
            ref.layers.add(backdrop); ref.layers.add(dots);
        }
        for (var k=0;k<count;++k) {
            var path=root+"frames/"+label+"-"+k+".png";
            if ($.global.myDotIdle && k%2===0) {
                var gap=k%4===0 ? 3000 : 1000;
                var pause=new Date().getTime();
                $.sleep(gap);
                log(["pause",label,k,gap,new Date().getTime()-pause]);
            }
            var before=offset(),start=new Date().getTime();
            c.saveFrameToPng(k/24,new File(path));
            while (new File(path).length<100 && new Date().getTime()-start<12000) $.sleep(10);
            if (new File(path).length<100) throw Error("Missing "+path);
            log(["sample",label,k,before,offset(),w,h]);
            if (measured || $.global.myDotIdle) log(["wall",label,k,new Date().getTime()-start]);
        }
        // Keep reference callbacks and PNG generation out of the timed spans.
        if (measured && original) for (var j=0;j<count;++j) {
            var outFile=root+"frames/native-"+label+"-"+j+".png";
            ref.saveFrameToPng(j/24,new File(outFile));
            var deadline=new Date().getTime()+12000;
            while (new File(outFile).length<100 && new Date().getTime()<deadline) $.sleep(10);
            if (new File(outFile).length<100) throw Error("Missing native reference");
        }
    }
    app.beginSuppressDialogs();
    try {
        log(["host",app.version,app.buildNumber]);
        app.project.bitsPerChannel=8;
        app.project.gpuAccelType=GpuAccelType.CUDA;
        if (app.project.gpuAccelType!==GpuAccelType.CUDA) throw Error("CUDA unavailable");
        app.setMultiFrameRenderingConfig($.global.myDotQueue===true,100);
        if ($.global.myDotIdle) {
            scene("ultra",512,288,5,.8,1.8);
            log(["complete"]);
            return;
        }
        if ($.global.myDotLatency) {
            scene("ultra",512,288,5,.8,1.8);
            scene("bare",512,288,5,.8,1.8);
            scene("photo4k",3840,2160,1,6,3);
            scene("motion4k",3840,2160,1,6,3);
            scene("edit4k",3840,2160,1,6,3);
            log(["complete"]);
            return;
        }
        if ($.global.myDotThroughput) {
            scene("original4k",3840,2160,1,6,3);
            scene("ultra",512,288,5,.8,1.8);
            scene("starOver",512,288,5,.8,1.8);
            scene("photo4k",3840,2160,1,6,3);
            scene("alpha4k",3840,2160,1,6,3);
            log(["complete"]);
            return;
        }
        if ($.global.myDotProfile) {
            scene("dense4k",3840,2160,1,6,3);
            scene("unmasked4k",3840,2160,1,6,3);
            scene("original4k",3840,2160,1,6,3);
            log(["complete"]);
            return;
        }
        scene("circle",1920,1080,1,20,10);
        scene("star",1920,1080,5,12,10);
        scene("dense4k",3840,2160,1,6,3);
        scene("custom",1920,1080,6,12,10);
        scene("ultra",512,288,5,.8,1.8);
        scene("customUltra",512,288,6,.5,1.5);
        log(["complete"]);
    } catch (e) {
        log(["ERROR",e.line,e.toString()]); app.exitCode=1;
    } finally {
        if (!app.project.file) app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        app.endSuppressDialogs(false);
    }
})($.global.myDotRun);
