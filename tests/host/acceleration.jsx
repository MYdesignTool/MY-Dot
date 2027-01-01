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
    // Preserve the 24-frame reference and add work long enough to observe
    // scheduling even when the opaque-input fast path takes under 1 ms.
    var referenceFrames=24, stressFrames=12;
    function scene(label, depth, count, variant) {
        var w = count > 10 ? 960 : 480, h = count > 10 ? 540 : 270;
        var comp = app.project.items.addComp(label,w,h,1,count/24,24);
        // Each fixed-size test needs a distinct input cache key. Only alpha
        // is sampled in these cases, so changing red cannot affect output.
        var red=label==="serial" ? .25 : (label==="parallel" ? .5 : .75);
        // Exact 8-bit source values outside the mask avoid measuring TIFF
        // dithering across the entire untouched background on 16/32-bpc runs.
        // Preserve the sampled alpha while forcing fresh input pixels on
        // each run. A reused disk frame would have no matching callback.
        var tag=parseInt(root.slice(-5,-1),16);
        var layer = comp.layers.addSolid(variant ? [.4,.6,.2] : [red,(tag%256)/255,Math.floor(tag/256)/255],
                                         "target-"+label,w,h,1);
        var fx = layer.property("ADBE Effect Parade").addProperty(name);
        if (!fx || fx.matchName !== name) throw Error("Missing QA effect");
        function p(n) { return fx.property(name+"-"+("0000"+n).slice(-4)); }
        function set(n,v) { p(n).setValue(v); }
        function keys(n,first,last) {
            p(n).setValueAtTime(0,first);
            p(n).setValueAtTime(((variant ? count : referenceFrames)-1)/24,last);
        }
        set(104,[.17,.73,.95,1]); set(105,10); set(202,12); set(203,14);
        set(107,23); set(109,72); set(206,17.5); set(503,92);
        set(504,21); set(506,58); set(507,10); set(508,1.75); set(509,2.25);
        set(510,15); set(511,7); set(512,5);
        set(701,1); set(703,231); set(704,23); set(705,85);
        set(709,48); set(711,19); set(712,107); set(713,-112); set(714,-15); set(715,17);
        keys(702,[90.5,100.25],[w-90.5,h-70.125]);
        set(101,5); set(706,3);
        if (!variant) {
            function denser(n,initial,first,last) {
                p(n).setValueAtTime((referenceFrames-1)/24,initial);
                p(n).setValueAtTime(referenceFrames/24,first);
                p(n).setValueAtTime((count-1)/24,last);
            }
            denser(202,12,2.5,1.625);
            denser(203,14,2.75,1.875);
            denser(105,10,3,2.5);
        }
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
                p(601).setValueAtTime(t,i%2 ? 1 : 2);
                p(108).setValueAtTime(t,1+i%3);
                p(404).setValueAtTime(t,i===7 ? 1 : 0);
            }
            if (p(402).value!==map.index || p(707).value!==map.index)
                throw Error("Map or mask binding failed");
        }
        return comp;
    }
    function animatedStamp(count) {
        var comp=app.project.items.addComp("custom stress",192,128,1,count/24,24);
        var texture=app.project.items.addComp("animated alpha",257,173,1,count/24,24);
        function part(x,y,w,h,a) {
            var l=texture.layers.addSolid([1,.25,0],"part",w,h,1);
            var xf=l.property("ADBE Transform Group");
            xf.property("ADBE Position").setValue([x,y]);
            xf.property("ADBE Opacity").setValue(a);
            return l;
        }
        part(57,78,38,96,100);
        part(141,38,134,16,50);
        part(190,88,36,100,75);
        part(106,128,136,20,100);
        part(123,85,92,68,100).inPoint=4/24;
        var l=comp.layers.addSolid([.22,.63,.84],"grid",192,128,1);
        var stamp=comp.layers.add(texture);
        stamp.enabled=false;
        var fx=l.property("ADBE Effect Parade").addProperty(name);
        function p(n) { return fx.property(name+"-"+("0000"+n).slice(-4)); }
        p(101).setValue(6); p(103).setValue(stamp.index);
        p(104).setValue([.5,.9,.21,1]); p(109).setValue(69);
        p(401).setValue(2);
        for (var i=0;i<count;++i) {
            var t=i/24, dense=i>=6;
            p(206).setValueAtTime(t,13.5);
            p(105).setValueAtTime(t,dense ? 1.25 : 23);
            p(202).setValueAtTime(t,dense ? .5 : 28);
            p(203).setValueAtTime(t,dense ? .625 : 24);
            p(204).setValueAtTime(t,[94.75+i*.13,64.375+i*.11]);
            p(504).setValueAtTime(t,dense ? 11 : 0);
            p(506).setValueAtTime(t,dense ? 27 : 0);
            p(601).setValueAtTime(t,i%3===0 ? 2 : 1);
        }
        // Keep the final frame at the actual host minimum. Use explicit
        // key indices so no temporal interpolation can change the pitch.
        p(206).setValueAtKey(count,0);
        p(105).setValueAtKey(count,.24);
        p(202).setValueAtKey(count,p(202).minValue);
        p(203).setValueAtKey(count,p(203).minValue);
        p(504).setValueAtKey(count,0);
        p(506).setValueAtKey(count,0);
        log(["stampPitch",p(103).value,p(202).minValue,p(203).minValue,
             p(202).keyValue(count),p(203).keyValue(count),
             p(202).valueAtTime((count-1)/24,false),p(203).valueAtTime((count-1)/24,false)].join("\t"));
        if (p(103).value!==1 || Math.abs(p(202).valueAtTime((count-1)/24,false)-.1)>.000001 ||
            Math.abs(p(203).valueAtTime((count-1)/24,false)-.1)>.000001) throw Error("Invalid stamp or pitch");
        return comp;
    }
    var testComp=null, denseComp=null, turns=0;
    function render(label,depth,count,cuda,mfr,variant,stress) {
        app.project.bitsPerChannel=depth;
        var reference=(variant && !cuda && label.indexOf("cpu")===0) || (stress && !cuda);
        $.setenv("MYDOT_QA_FORCE_CPU",reference ? "1" : "0");
        var engine=(cuda || reference) ? GpuAccelType.CUDA : GpuAccelType.SOFTWARE;
        app.project.gpuAccelType=engine;
        if (app.project.gpuAccelType!==engine) throw Error("Engine unavailable: "+label);
        app.setMultiFrameRenderingConfig(mfr,100);
        app.purge(PurgeTarget.IMAGE_CACHES); // RAM image cache of this isolated process
        // Reuse the composition and its animated input for every depth.
        if (variant && !testComp) testComp=scene(label,depth,count,true);
        if (stress && !denseComp) denseComp=animatedStamp(count);
        var comp;
        if (stress) comp=denseComp;
        else if (variant) comp=testComp;
        else comp=scene(label,depth,count,false);
        if (stress && (comp.width!==192 || comp.height!==128)) throw Error("Invalid stress comp");
        if (variant || stress) {
            var fx=comp.layer(2).property("ADBE Effect Parade").property(name);
            fx.property(name+"-0107").setValue(23+360*turns++);
            if (variant) log(["config",label,fx.property(name+"-0401").value,fx.property(name+"-0402").value,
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
        if ((variant || stress) && (cuda || reference)) {
            // Independently exercise the full unmasked frame before TIFF conversion.
            if (variant) fx.property(name+"-0401").setValue(2);
            else fx.property(name+"-0107").setValue(23+360*turns++);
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
            if (variant) fx.property(name+"-0401").setValue(3);
        }
    }
    app.beginSuppressDialogs();
    try {
        log("host\t"+app.version+"\t"+app.buildNumber);
        var sequence=referenceFrames+stressFrames;
        render("serial",8,sequence,false,false,false);
        render("parallel",8,sequence,false,true,false);
        if ($.global.myDotCuda) {
            render("device",8,sequence,true,true,false);
            var depths=[8,16,32];
            for (var j=0;j<depths.length;++j) {
                render("software"+depths[j],depths[j],10,false,false,true);
                render("cpu"+depths[j],depths[j],10,false,true,true);
                render("cuda"+depths[j],depths[j],10,true,true,true);
                render("refStamp"+depths[j],depths[j],12,false,true,false,true);
                render("gpuStamp"+depths[j],depths[j],12,true,true,false,true);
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
