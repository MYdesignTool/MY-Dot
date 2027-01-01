// Use only in a new QA process. File offsets bind native callbacks to a queue item.
(function (root) {
    var name = $.global.myDotName;
    function log(s) {
        var f = new File(root+"steps.tsv");
        if (!f.open("a")) throw Error("No result file");
        f.writeln(s);
        f.close();
    }
    function offset() {
        var f = new File(root+"render.tsv");
        return f.exists ? f.length : 0;
    }
    if (name !== "MY Dot QA" || !app.project || app.project.file || app.project.dirty ||
        app.project.numItems || app.project.renderQueue.numItems) throw Error("Expected blank QA host");
    function scene(label, depth, count, variant) {
        var w = count > 10 ? 960 : 480, h = count > 10 ? 540 : 270;
        var comp = app.project.items.addComp(label,w,h,1,count/24,24);
        // Each fixed-size test needs a distinct input cache key. Only alpha
        // is sampled in these cases, so changing red cannot affect output.
        var red=variant ? .41 : label==="serial" ? .25 : label==="parallel" ? .5 : .75;
        var layer = comp.layers.addSolid([red,0.66,0.22], "target-"+label,w,h,1);
        var fx = layer.property("ADBE Effect Parade").addProperty(name);
        if (!fx || fx.matchName !== name) throw Error("Missing QA effect");
        function p(n) { return fx.property(name+"-"+("0000"+n).slice(-4)); }
        function set(n,v) { p(n).setValue(v); }
        function keys(n,first,last) {
            p(n).setValueAtTime(0,first);
            p(n).setValueAtTime((count-1)/24,last);
        }
        set(104,[.17,.73,.95,1]); set(105,10); set(202,12); set(203,14);
        set(107,23); set(109,72); set(206,17.5); set(503,92);
        set(504,21); set(506,58); set(507,10); set(508,1.75); set(509,2.25);
        set(510,15); set(511,7); set(512,5);
        set(701,1); set(703,231); set(704,23); set(705,85);
        set(709,48); set(711,19); set(712,107); set(713,-112); set(714,-15); set(715,17);
        keys(702,[90.5,100.25],[w-90.5,h-70.125]);
        set(101,5); set(706,3);
        if (variant) {
            var source=app.project.items.addComp("map-"+label,w,h,1,count/24,24);
            source.layers.addSolid([1,.4,.1],"map",200,152,1)
                .property("ADBE Transform Group").property("ADBE Opacity").setValue(55);
            var map=comp.layers.add(source);
            map.enabled=false;
            set(706,1); set(707,map.index);
            set(401,3); set(402,map.index);
            for (var i=0; i<count; ++i) {
                var t=i/24;
                p(101).setValueAtTime(t,1+i%5);
                p(706).setValueAtTime(t,1+(i*3)%5);
                p(301).setValueAtTime(t,1+i%3);
                p(601).setValueAtTime(t,i%2);
                p(108).setValueAtTime(t,1+i%3);
                p(404).setValueAtTime(t,i===7 ? 1 : 0);
            }
            if (p(402).value!==map.index || p(707).value!==map.index)
                throw Error("Map or mask binding failed");
        }
        return comp;
    }
    var testComp=null, turns=0;
    function render(label,depth,count,cuda,mfr,variant) {
        app.project.bitsPerChannel=depth;
        var reference=variant && !cuda && label.indexOf("cpu")===0;
        $.setenv("MYDOT_QA_FORCE_CPU",reference ? "1" : "0");
        var engine=(cuda || reference) ? GpuAccelType.CUDA : GpuAccelType.SOFTWARE;
        app.project.gpuAccelType=engine;
        if (app.project.gpuAccelType!==engine) throw Error("Engine unavailable: "+label);
        app.setMultiFrameRenderingConfig(mfr,100);
        app.purge(PurgeTarget.IMAGE_CACHES); // RAM image cache of this isolated process
        // Reuse the composition and its animated input for every depth.
        if (variant && !testComp) testComp=scene(label,depth,count,true);
        var comp=variant ? testComp : scene(label,depth,count,false);
        if (variant) {
            var fx=comp.layer(2).property("ADBE Effect Parade").property(name);
            fx.property(name+"-0107").setValue(23+360*turns++);
            log(["config",label,fx.property(name+"-0401").value,fx.property(name+"-0402").value,
                 fx.property(name+"-0707").value].join("\t"));
        }
        var queue=app.project.renderQueue;
        var item=queue.items.add(comp);
        item.logType=LogType.ERRORS_ONLY;
        var output=item.outputModule(1);
        output.applyTemplate("TIFF Sequence with Alpha");
        output.file=new File(root+"frames/"+label+"-[####].tif");
        var before=offset(), start=new Date().getTime();
        queue.render();
        log(["queue",label,app.project.bitsPerChannel,count,cuda?1:0,mfr?1:0,
             before,offset(),new Date().getTime()-start,Number(item.status===RQItemStatus.DONE)].join("\t"));
        if (item.status!==RQItemStatus.DONE) throw Error("Incomplete "+label);
        item.remove();
        if (variant && (cuda || reference)) {
            // Independently exercise the full unmasked frame before TIFF conversion.
            fx.property(name+"-0401").setValue(2);
            var startPng=offset();
            for (var k=0;k<count;++k) {
                var path=root+"frames/"+label+"-"+k+".png";
                comp.saveFrameToPng(k/24,new File(path));
                // This call can return before the render worker starts.
                // Keep the same controls and engine until the file exists.
                var until=new Date().getTime()+5000;
                while (new File(path).length<100 && new Date().getTime()<until) $.sleep(20);
                if (new File(path).length<100) throw Error("Incomplete "+path);
            }
            log(["png",label,count,cuda?1:0,startPng,offset()].join("\t"));
            fx.property(name+"-0401").setValue(3);
        }
    }
    app.beginSuppressDialogs();
    try {
        log("host\t"+app.version+"\t"+app.buildNumber);
        render("serial",8,24,false,false,false);
        render("parallel",8,24,false,true,false);
        if ($.global.myDotCuda) {
            render("device",8,24,true,true,false);
            var depths=[8,16,32];
            for (var j=0;j<depths.length;++j) {
                render("software"+depths[j],depths[j],10,false,false,true);
                render("cpu"+depths[j],depths[j],10,false,true,true);
                render("cuda"+depths[j],depths[j],10,true,true,true);
            }
        }
        log("complete");
    } catch (err) {
        log("ERROR\t"+err.line+"\t"+err.toString());
        app.exitCode=1;
    } finally {
        if (!app.project.file) app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        app.endSuppressDialogs(false);
    }
})($.global.myDotRun);
