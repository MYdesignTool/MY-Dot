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
    function scene(label,w,h,shape,pitch,size) {
        var count=$.global.myDotProfile ? 32 : 8;
        var c=app.project.items.addComp(label,w,h,1,2,24);
        // The ordinary workloads use only source alpha. Vary the unused RGB
        // so even frame zero needs a fresh callback on repeated runs.
        var tag=parseInt(root.slice(-5,-1),16);
        var base=$.global.myDotProfile ? [.72,.26,.14] : [.72,(tag%256)/255,Math.floor(tag/256)/255];
        var l=c.layers.addSolid(base,"target",w,h,1);
        var fx=l.property("ADBE Effect Parade").addProperty(name);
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
        if ($.global.myDotProfile) set(503,parseInt(root.slice(-6,-1),16)%1000000);
        if (label==="unmasked4k") set(401,2);
        if (label==="original4k") set(601,2);
        for (var i=0;i<count;++i) p(204).setValueAtTime(i/24,[w/2+.123+i*.173,h/2+.047+i*.081]);
        for (var k=0;k<count;++k) {
            var path=root+"frames/"+label+"-"+k+".png";
            var before=offset(),start=new Date().getTime();
            c.saveFrameToPng(k/24,new File(path));
            while (new File(path).length<100 && new Date().getTime()-start<12000) $.sleep(10);
            if (new File(path).length<100) throw Error("Missing "+path);
            log(["sample",label,k,before,offset(),w,h]);
        }
    }
    app.beginSuppressDialogs();
    try {
        log(["host",app.version,app.buildNumber]);
        app.project.bitsPerChannel=8;
        app.project.gpuAccelType=GpuAccelType.CUDA;
        if (app.project.gpuAccelType!==GpuAccelType.CUDA) throw Error("CUDA unavailable");
        app.setMultiFrameRenderingConfig(false,100);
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
