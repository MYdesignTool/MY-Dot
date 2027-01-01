// Generate native AE reference composites with the same source, RGB and
// per-pixel foreground alpha as the effect. Preserve 8-bit integer samples.
(function(root) {
    var name=$.global.myDotName;
    if (name!=="MY Dot QA" || !app.project || app.project.file || app.project.dirty ||
        app.project.numItems || app.project.renderQueue.numItems) throw Error("Expected blank QA host");
    function log(line) {
        var f=new File(root+"steps.tsv");
        if (!f.open("a")) throw Error("Cannot open report");
        f.writeln(line); f.close();
    }
    function footage(label) {
        var io=new ImportOptions(new File(root+label+".png"));
        io.sequence=false;
        var item=app.project.importFile(io);
        item.mainSource.alphaMode=AlphaMode.STRAIGHT;
        return item;
    }
    function comp(label) { return app.project.items.addComp(label,256,256,1,1,24); }
    function frame(c,label) {
        var path=root+"frames/"+label+".png";
        c.saveFrameToPng(0,new File(path));
        var limit=new Date().getTime()+10000;
        while (new File(path).length<100 && new Date().getTime()<limit) $.sleep(10);
        if (new File(path).length<100) throw Error("Missing "+label);
    }
    function test(i,r,g,b) {
        var base=footage("base"+i), ink=footage("ink"+i);
        var ref=comp("stack"+i);
        ref.layers.add(base); ref.layers.add(ink);
        frame(ref,"native"+i);
        var inspect=comp("straight"+i);
        var show=inspect.layers.add(ref).property("ADBE Effect Parade").addProperty("ADBE Shift Channels");
        show.property(1).setValue(9);
        frame(inspect,"straight"+i);
        var c=comp("effect"+i);
        var l=c.layers.add(base);
        var stamp=c.layers.add(ink); stamp.enabled=false;
        var fx=l.property("ADBE Effect Parade").addProperty(name);
        function set(n,x) { fx.property(name+"-"+("0000"+n).slice(-4)).setValue(x); }
        set(101,6); set(103,stamp.index); set(104,[r/255,g/255,b/255,1]);
        set(105,256); set(202,512); set(203,512); set(401,2);
        set(601,1); frame(c,"dots"+i);
        set(601,2); frame(c,"result"+i);
        var rgbOut=comp("rgb"+i);
        rgbOut.layers.add(c).property("ADBE Effect Parade").addProperty("ADBE Shift Channels")
              .property(1).setValue(9);
        frame(rgbOut,"rgb"+i);
        set(105,0); frame(c,"input"+i);
        var solo=comp("foreground"+i); solo.layers.add(ink); frame(solo,"ink"+i);
        log("scene\t"+i);
    }
    // Render actual dot shapes into a transparent layer. AE alone
    // performs the final blend for the independent reference.
    function grid(i,shape,mode,mask) {
        var base=footage("base7"), stamp=footage("ink6");
        function make(bg) {
            var c=comp("grid"+i+"-"+bg);
            var layer=c.layers.add(base);
            var aux=c.layers.add(stamp); aux.enabled=false;
            var fx=layer.property("ADBE Effect Parade").addProperty(name);
            function set(n,x) { fx.property(name+"-"+("0000"+n).slice(-4)).setValue(x); }
            set(101,shape); set(104,[.137,.826,.371,1]);
            set(105,16.25); set(202,12.5); set(203,11.25);
            set(204,[130.25,119.125]); set(206,17); set(107,-23);
            set(301,mode); set(401,mask); set(601,bg);
            if (shape===6) set(103,aux.index);
            if (mask===3) set(402,aux.index);
            set(504,25); set(506,51); set(507,22); set(510,37);
            set(109,73); set(701,1); set(703,136); set(709,42); set(713,97);
            return c;
        }
        var ref=comp("native-grid"+i);
        ref.layers.add(base); ref.layers.add(make(1));
        var result=make(2);
        frame(ref,"native"+i); frame(result,"result"+i);
        log("grid\t"+i);
    }
    app.beginSuppressDialogs();
    try {
        app.project.bitsPerChannel=8;
        var type=$.global.myDotCuda ? GpuAccelType.CUDA : GpuAccelType.SOFTWARE;
        app.project.gpuAccelType=type;
        if (app.project.gpuAccelType!==type) throw Error("Requested rendering engine unavailable");
        test(0,0,0,255);
        test(1,201,93,57);
        test(2,0,255,128);
        test(3,173,48,234);
        test(4,0,255,128);
        test(5,0,255,128);
        test(6,17,129,249);
        test(7,247,5,106);
        grid(8,5,1,2);
        grid(9,1,2,1);
        grid(10,6,3,3);
        log("complete");
    } catch(e) { log("ERROR\t"+e.line+"\t"+e.toString()); app.exitCode=1; }
    finally {
        if (!app.project.file) app.project.close(CloseOptions.DO_NOT_SAVE_CHANGES);
        app.endSuppressDialogs(false);
    }
})($.global.myDotRun);
